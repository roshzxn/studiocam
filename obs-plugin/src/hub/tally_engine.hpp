#pragma once

#include <obs.h>
#include <obs-frontend-api.h>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace studiocam {

enum class TallyState {
    Standby,
    Preview,
    Program,
};

struct SourceTally {
    std::string source_name;
    TallyState state = TallyState::Standby;
    bool in_program = false;
    bool in_preview = false;
    bool in_transition = false;
};

struct TallySnapshot {
    std::string program_scene;
    std::string preview_scene;
    bool studio_mode = false;
    bool streaming = false;
    bool recording = false;
    bool in_transition = false;
    std::vector<std::string> scene_names;
    std::unordered_map<std::string, SourceTally> sources;
};

using TallyCallback = std::function<void(const TallySnapshot&)>;

// Pure recursive visibility walker (unit-testable and used live against OBS scenes)
class TallyEngine {
public:
    static TallyEngine& instance();

    void start(TallyCallback on_change);
    void stop();
    void refresh();

    TallySnapshot snapshot() const;
    SourceTally tally_for_source(const std::string& source_name) const;

    // Frontend event hook
    void on_frontend_event(enum obs_frontend_event event);

private:
    TallyEngine() = default;
    ~TallyEngine() = default;

    void attach_scene_signals();
    void detach_scene_signals();
    void attach_transition_signals();
    void detach_transition_signals();
    void collect_visible_sources(obs_source_t* scene_source,
                                 std::unordered_set<std::string>& out_sources,
                                 std::unordered_set<obs_source_t*>& visited);

    static void frontend_event_cb(enum obs_frontend_event event, void* param);
    static void scene_signal_cb(void* param, calldata_t* data);
    static void transition_start_cb(void* param, calldata_t* data);
    static void transition_stop_cb(void* param, calldata_t* data);

    mutable std::mutex mu_;
    TallySnapshot current_;
    TallyCallback callback_;
    std::vector<obs_source_t*> hooked_scenes_;
    obs_source_t* hooked_transition_ = nullptr;
    std::unordered_set<std::string> last_settled_program_sources_;
    std::unordered_set<std::string> outgoing_program_sources_;
    bool running_ = false;
    bool transition_active_ = false;
    bool scenes_closing_ = false; // UI thread only
};

inline const char* tally_state_str(TallyState st) {
    switch (st) {
        case TallyState::Program: return "program";
        case TallyState::Preview: return "preview";
        default: return "standby";
    }
}

} // namespace studiocam
