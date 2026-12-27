#include "tally_engine.hpp"
#include "camera_hub.hpp"
#include <QMetaObject>
#include <QThread>
#include <util/bmem.h>

namespace studiocam {

namespace {
// OBS fires scene/transition signals from its video and audio threads too, but the
// tally ends up on Qt sockets, which only work from the thread that owns them.
void refresh_on_ui_thread(TallyEngine* self) {
    QObject& ui = CameraHub::instance();
    if (QThread::currentThread() == ui.thread()) {
        self->refresh();
    } else {
        QMetaObject::invokeMethod(&ui, [self]() { self->refresh(); }, Qt::QueuedConnection);
    }
}
} // namespace

TallyEngine& TallyEngine::instance() {
    static TallyEngine inst;
    return inst;
}

void TallyEngine::start(TallyCallback on_change) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        callback_ = std::move(on_change);
        running_ = true;
    }
    obs_frontend_add_event_callback(frontend_event_cb, this);
    attach_scene_signals();
    attach_transition_signals();
    refresh();
}

void TallyEngine::stop() {
    obs_frontend_remove_event_callback(frontend_event_cb, this);
    detach_transition_signals();
    detach_scene_signals();
    std::lock_guard<std::mutex> lk(mu_);
    running_ = false;
    callback_ = nullptr;
}

void TallyEngine::frontend_event_cb(enum obs_frontend_event event, void* param) {
    static_cast<TallyEngine*>(param)->on_frontend_event(event);
}

void TallyEngine::scene_signal_cb(void* param, calldata_t*) {
    refresh_on_ui_thread(static_cast<TallyEngine*>(param));
}

void TallyEngine::transition_start_cb(void* param, calldata_t*) {
    auto* self = static_cast<TallyEngine*>(param);
    {
        std::lock_guard<std::mutex> lk(self->mu_);
        self->transition_active_ = true;
        if (self->outgoing_program_sources_.empty()) {
            self->outgoing_program_sources_ = self->last_settled_program_sources_;
        }
    }
    refresh_on_ui_thread(self);
}

void TallyEngine::transition_stop_cb(void* param, calldata_t*) {
    auto* self = static_cast<TallyEngine*>(param);
    {
        std::lock_guard<std::mutex> lk(self->mu_);
        self->transition_active_ = false;
        self->outgoing_program_sources_.clear();
    }
    refresh_on_ui_thread(self);
}

namespace {
bool is_obs_transition_running(obs_source_t* trans) {
    if (!trans) return false;
#if defined(LIBOBS_API_MAJOR_VER) && LIBOBS_API_MAJOR_VER >= 31
    return obs_transition_is_active(trans);
#else
    const float t = obs_transition_get_time(trans);
    return (t > 0.0f && t < 1.0f);
#endif
}
} // namespace

void TallyEngine::on_frontend_event(enum obs_frontend_event event) {
    switch (event) {
        case OBS_FRONTEND_EVENT_SCENE_CHANGED: {
            // In non-Studio Mode, SCENE_CHANGED fires when transition begins; keep outgoing
            // camera LIVE if active transition is running until transition_stop (#7).
            if (!obs_frontend_preview_program_mode_active()) {
                obs_source_t* trans = obs_frontend_get_current_transition();
                const bool is_running = is_obs_transition_running(trans);
                if (trans) obs_source_release(trans);
                if (is_running) {
                    std::lock_guard<std::mutex> lk(mu_);
                    transition_active_ = true;
                    if (outgoing_program_sources_.empty()) {
                        outgoing_program_sources_ = last_settled_program_sources_;
                    }
                }
            }
            refresh();
            break;
        }
        case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
        case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
        case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
        case OBS_FRONTEND_EVENT_STREAMING_STARTED:
        case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
        case OBS_FRONTEND_EVENT_RECORDING_STARTED:
        case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
            refresh();
            break;
        case OBS_FRONTEND_EVENT_FINISHED_LOADING:
            attach_scene_signals();
            attach_transition_signals();
            refresh();
            break;
        case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
        case OBS_FRONTEND_EVENT_EXIT:
            // OBS is about to free every scene, and can't while we hold references
            scenes_closing_ = true;
            detach_transition_signals();
            detach_scene_signals();
            CameraHub::instance().release_all_hidden_items();
            break;
        case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
            scenes_closing_ = false;
            [[fallthrough]];
        case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
            attach_scene_signals();
            attach_transition_signals();
            refresh();
            break;
        case OBS_FRONTEND_EVENT_TBAR_VALUE_CHANGED: {
            int pos = obs_frontend_get_tbar_position();
            {
                std::lock_guard<std::mutex> lk(mu_);
                transition_active_ = (pos > 0 && pos < 1024);
                if (!transition_active_) {
                    outgoing_program_sources_.clear();
                } else if (outgoing_program_sources_.empty()) {
                    outgoing_program_sources_ = last_settled_program_sources_;
                }
            }
            refresh();
            break;
        }
        case OBS_FRONTEND_EVENT_TRANSITION_CHANGED:
            // Changing active transition type does NOT start a transition (#8); just re-hook signals
            attach_transition_signals();
            refresh();
            break;
        case OBS_FRONTEND_EVENT_TRANSITION_STOPPED:
            {
                std::lock_guard<std::mutex> lk(mu_);
                transition_active_ = false;
                outgoing_program_sources_.clear();
            }
            refresh();
            break;
        default:
            break;
    }
}

void TallyEngine::detach_transition_signals() {
    if (hooked_transition_) {
        if (signal_handler_t* sh = obs_source_get_signal_handler(hooked_transition_)) {
            signal_handler_disconnect(sh, "transition_start", transition_start_cb, this);
            signal_handler_disconnect(sh, "transition_stop", transition_stop_cb, this);
        }
        obs_source_release(hooked_transition_);
        hooked_transition_ = nullptr;
    }
}

void TallyEngine::attach_transition_signals() {
    detach_transition_signals();
    if (scenes_closing_) return;
    obs_source_t* trans = obs_frontend_get_current_transition();
    if (!trans) return;
    if (signal_handler_t* sh = obs_source_get_signal_handler(trans)) {
        signal_handler_connect(sh, "transition_start", transition_start_cb, this);
        signal_handler_connect(sh, "transition_stop", transition_stop_cb, this);
    }
    hooked_transition_ = trans; // retains reference from obs_frontend_get_current_transition
    const bool active = is_obs_transition_running(trans);
    std::lock_guard<std::mutex> lk(mu_);
    transition_active_ = active;
    if (!active) outgoing_program_sources_.clear();
}

void TallyEngine::detach_scene_signals() {
    for (obs_source_t* s : hooked_scenes_) {
        signal_handler_t* sh = obs_source_get_signal_handler(s);
        if (sh) {
            signal_handler_disconnect(sh, "item_visible", scene_signal_cb, this);
            signal_handler_disconnect(sh, "item_add", scene_signal_cb, this);
            signal_handler_disconnect(sh, "item_remove", scene_signal_cb, this);
            signal_handler_disconnect(sh, "reorder", scene_signal_cb, this);
        }
        obs_source_release(s);
    }
    hooked_scenes_.clear();
}

void TallyEngine::attach_scene_signals() {
    detach_scene_signals();
    if (scenes_closing_) return;
    struct obs_frontend_source_list list = {};
    obs_frontend_get_scenes(&list);
    for (size_t i = 0; i < list.sources.num; ++i) {
        obs_source_t* s = list.sources.array[i];
        obs_source_get_ref(s);
        signal_handler_t* sh = obs_source_get_signal_handler(s);
        if (sh) {
            signal_handler_connect(sh, "item_visible", scene_signal_cb, this);
            signal_handler_connect(sh, "item_add", scene_signal_cb, this);
            signal_handler_connect(sh, "item_remove", scene_signal_cb, this);
            signal_handler_connect(sh, "reorder", scene_signal_cb, this);
        }
        hooked_scenes_.push_back(s);
    }
    obs_frontend_source_list_free(&list);
}

void TallyEngine::collect_visible_sources(obs_source_t* scene_source,
                                          std::unordered_set<std::string>& out_sources,
                                          std::unordered_set<obs_source_t*>& visited) {
    if (!scene_source || visited.count(scene_source)) return;
    visited.insert(scene_source);

    obs_scene_t* scene = obs_scene_from_source(scene_source);
    if (!scene) return;

    struct WalkCtx {
        TallyEngine* self;
        std::unordered_set<std::string>* out;
        std::unordered_set<obs_source_t*>* visited;
    } ctx{this, &out_sources, &visited};

    obs_scene_enum_items(scene, [](obs_scene_t*, obs_sceneitem_t* item, void* param) -> bool {
        auto* c = static_cast<WalkCtx*>(param);
        if (!obs_sceneitem_visible(item)) {
            return true;
        }
        obs_source_t* src = obs_sceneitem_get_source(item);
        if (!src) return true;

        const char* name = obs_source_get_name(src);
        if (name && name[0] != '\0') {
            c->out->insert(name);
        }

        if (obs_sceneitem_is_group(item)) {
            obs_sceneitem_group_enum_items(item, [](obs_scene_t*, obs_sceneitem_t* sub, void* p2) -> bool {
                auto* c2 = static_cast<WalkCtx*>(p2);
                if (!obs_sceneitem_visible(sub)) return true;
                obs_source_t* sub_src = obs_sceneitem_get_source(sub);
                if (!sub_src) return true;
                const char* sub_name = obs_source_get_name(sub_src);
                if (sub_name && sub_name[0] != '\0') {
                    c2->out->insert(sub_name);
                }
                if (obs_scene_from_source(sub_src)) {
                    c2->self->collect_visible_sources(sub_src, *c2->out, *c2->visited);
                }
                return true;
            }, param);
        } else if (obs_scene_from_source(src)) {
            c->self->collect_visible_sources(src, *c->out, *c->visited);
        }
        return true;
    }, &ctx);
}

void TallyEngine::refresh() {
    bool is_trans = false;
    std::unordered_set<std::string> outgoing;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!running_) return; // a queued refresh can land after stop()
        is_trans = transition_active_;
        outgoing = outgoing_program_sources_;
    }

    TallySnapshot snap;
    snap.studio_mode = obs_frontend_preview_program_mode_active();
    snap.streaming = obs_frontend_streaming_active();
    snap.recording = obs_frontend_recording_active();
    snap.in_transition = is_trans;

    char** names = obs_frontend_get_scene_names();
    if (names) {
        for (size_t i = 0; names[i] != nullptr; ++i) {
            snap.scene_names.emplace_back(names[i]);
        }
        bfree(names);
    }

    std::unordered_set<std::string> program_sources;
    std::unordered_set<std::string> preview_sources;

    obs_source_t* pgm = obs_frontend_get_current_scene();
    if (pgm) {
        const char* pname = obs_source_get_name(pgm);
        if (pname) snap.program_scene = pname;
        std::unordered_set<obs_source_t*> visited;
        collect_visible_sources(pgm, program_sources, visited);
        obs_source_release(pgm);
    }

    if (snap.studio_mode) {
        obs_source_t* pvw = obs_frontend_get_current_preview_scene();
        if (pvw) {
            const char* vname = obs_source_get_name(pvw);
            if (vname) snap.preview_scene = vname;
            std::unordered_set<obs_source_t*> visited;
            collect_visible_sources(pvw, preview_sources, visited);
            obs_source_release(pvw);
        }
    }

    // Keep outgoing program sources RED during active non-Studio transitions (#7)
    std::unordered_set<std::string> settled_pgm = program_sources;
    if (snap.in_transition && !snap.studio_mode) {
        program_sources.insert(outgoing.begin(), outgoing.end());
    }

    // Merge all active/preview sources
    std::unordered_set<std::string> all_names = program_sources;
    all_names.insert(preview_sources.begin(), preview_sources.end());

    for (const auto& sname : all_names) {
        SourceTally st;
        st.source_name = sname;
        st.in_program = program_sources.count(sname) > 0;
        st.in_preview = preview_sources.count(sname) > 0;
        st.in_transition = snap.in_transition;

        if (st.in_program || (snap.in_transition && st.in_preview)) {
            st.state = TallyState::Program;
        } else if (st.in_preview) {
            st.state = TallyState::Preview;
        } else {
            st.state = TallyState::Standby;
        }
        snap.sources[sname] = st;
    }

    TallyCallback cb;
    {
        std::lock_guard<std::mutex> lk(mu_);
        current_ = snap;
        if (!transition_active_) {
            last_settled_program_sources_ = std::move(settled_pgm);
        }
        if (running_) cb = callback_;
    }
    if (cb) cb(snap);
}

TallySnapshot TallyEngine::snapshot() const {
    std::lock_guard<std::mutex> lk(mu_);
    return current_;
}

SourceTally TallyEngine::tally_for_source(const std::string& source_name) const {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = current_.sources.find(source_name);
    if (it != current_.sources.end()) return it->second;
    SourceTally st;
    st.source_name = source_name;
    st.state = TallyState::Standby;
    return st;
}

} // namespace studiocam
