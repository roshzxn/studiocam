#include "studiocam_filter.hpp"
#include <graphics/graphics.h>
#include <util/platform.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace studiocam {

struct FaceTarget {
    float cx = 0.5f;
    float cy = 0.5f;
    float size = 0.35f;
    uint64_t updated_ms = 0;
};

struct FilterControlOverride {
    bool has_ptz = false;
    float zoom = 1.0f;
    float pan_x = 0.0f;
    float pan_y = 0.0f;
    bool auto_frame = false;

    bool has_grade = false;
    float exposure = 0.0f;
    float contrast = 1.0f;
    float saturation = 1.0f;
    float warmth = 0.0f;
    float tint = 0.0f;
    std::string lut_path;
    float lut_amount = 1.0f;
};

static std::mutex g_filter_mu;
static std::unordered_map<std::string, FaceTarget> g_faces;
static std::unordered_map<std::string, FilterControlOverride> g_overrides;

void update_autoframe_face(const std::string& source_name, float x, float y, float w, float h, float conf) {
    if (conf < 0.45f) return;
    std::lock_guard<std::mutex> lk(g_filter_mu);
    FaceTarget ft;
    ft.cx = std::clamp(x + w * 0.5f, 0.1f, 0.9f);
    ft.cy = std::clamp(y + h * 0.42f, 0.1f, 0.9f);
    ft.size = std::clamp(std::max(w, h), 0.12f, 0.85f);
    ft.updated_ms = os_gettime_ns() / 1000000ULL;
    g_faces[source_name] = ft;
}

void apply_filter_ptz(const std::string& source_name, float zoom, float pan_x, float pan_y, bool auto_frame) {
    std::lock_guard<std::mutex> lk(g_filter_mu);
    auto& ov = g_overrides[source_name];
    ov.has_ptz = true;
    ov.zoom = std::clamp(zoom, 1.0f, 4.0f);
    ov.pan_x = std::clamp(pan_x, -1.0f, 1.0f);
    ov.pan_y = std::clamp(pan_y, -1.0f, 1.0f);
    ov.auto_frame = auto_frame;
}

void apply_filter_grade(const std::string& source_name, float exposure, float contrast, float saturation, float warmth, float tint, const std::string& lut_path, float lut_amount) {
    std::lock_guard<std::mutex> lk(g_filter_mu);
    auto& ov = g_overrides[source_name];
    ov.has_grade = true;
    ov.exposure = std::clamp(exposure, -2.0f, 2.0f);
    ov.contrast = std::clamp(contrast, 0.5f, 1.5f);
    ov.saturation = std::clamp(saturation, 0.0f, 2.0f);
    ov.warmth = std::clamp(warmth, -0.5f, 0.5f);
    ov.tint = std::clamp(tint, -0.5f, 0.5f);
    if (!lut_path.empty()) ov.lut_path = lut_path;
    ov.lut_amount = std::clamp(lut_amount, 0.0f, 1.0f);
}

struct StudioCamFilterData {
    obs_source_t* context = nullptr;
    gs_effect_t* effect = nullptr;
    gs_texture_t* lut_tex = nullptr;
    int lut_dim = 0;
    std::string loaded_lut_path;

    // PTZ state (smoothed)
    float target_zoom = 1.0f;
    float target_pan_x = 0.0f;
    float target_pan_y = 0.0f;
    float cur_zoom = 1.0f;
    float cur_pan_x = 0.0f;
    float cur_pan_y = 0.0f;
    bool auto_frame = false;

    // Grade state
    float exposure = 0.0f;
    float contrast = 1.0f;
    float saturation = 1.0f;
    float warmth = 0.0f;
    float tint = 0.0f;
    std::string lut_path;
    float lut_amount = 1.0f;
};

static bool load_cube_lut(StudioCamFilterData* f, const std::string& path) {
    if (path == f->loaded_lut_path) return f->lut_tex != nullptr;
    f->loaded_lut_path = path;

    obs_enter_graphics();
    if (f->lut_tex) {
        gs_texture_destroy(f->lut_tex);
        f->lut_tex = nullptr;
        f->lut_dim = 0;
    }
    obs_leave_graphics();

    if (path.empty()) return false;

    std::ifstream in(path);
    if (!in.is_open()) return false;

    int dim = 0;
    std::vector<uint8_t> rgba_data;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string key;
        iss >> key;
        if (key == "LUT_3D_SIZE") {
            iss >> dim;
            if (dim <= 1 || dim > 64) return false;
            rgba_data.reserve(static_cast<size_t>(dim) * dim * dim * 4);
            continue;
        }
        if (key == "TITLE" || key == "DOMAIN_MIN" || key == "DOMAIN_MAX" || key == "LUT_1D_SIZE") {
            continue;
        }
        // Try parsing R G B floats
        try {
            float r = std::stof(key);
            float g = 0.0f, b = 0.0f;
            if (!(iss >> g >> b)) continue;
            rgba_data.push_back(static_cast<uint8_t>(std::clamp(r, 0.0f, 1.0f) * 255.0f));
            rgba_data.push_back(static_cast<uint8_t>(std::clamp(g, 0.0f, 1.0f) * 255.0f));
            rgba_data.push_back(static_cast<uint8_t>(std::clamp(b, 0.0f, 1.0f) * 255.0f));
            rgba_data.push_back(255);
        } catch (...) {
            continue;
        }
    }

    size_t expected = static_cast<size_t>(dim) * dim * dim * 4;
    if (dim == 0 || rgba_data.size() < expected) return false;

    const uint8_t* ptr = rgba_data.data();
    obs_enter_graphics();
    f->lut_tex = gs_voltexture_create(dim, dim, dim, GS_RGBA, 1, &ptr, 0);
    f->lut_dim = dim;
    obs_leave_graphics();
    return f->lut_tex != nullptr;
}

static const char* filter_get_name(void*) {
    return "StudioCam Pro Color & Virtual PTZ";
}

static void filter_update(void* data, obs_data_t* s) {
    auto* f = static_cast<StudioCamFilterData*>(data);
    f->target_zoom = static_cast<float>(obs_data_get_double(s, "ptz_zoom"));
    f->target_pan_x = static_cast<float>(obs_data_get_double(s, "ptz_pan_x"));
    f->target_pan_y = static_cast<float>(obs_data_get_double(s, "ptz_pan_y"));
    f->auto_frame = obs_data_get_bool(s, "auto_frame");

    f->exposure = static_cast<float>(obs_data_get_double(s, "exposure"));
    f->contrast = static_cast<float>(obs_data_get_double(s, "contrast"));
    f->saturation = static_cast<float>(obs_data_get_double(s, "saturation"));
    f->warmth = static_cast<float>(obs_data_get_double(s, "warmth"));
    f->tint = static_cast<float>(obs_data_get_double(s, "tint"));
    f->lut_path = obs_data_get_string(s, "lut_path");
    f->lut_amount = static_cast<float>(obs_data_get_double(s, "lut_amount"));
    load_cube_lut(f, f->lut_path);
}

static void* filter_create(obs_data_t* s, obs_source_t* context) {
    auto* f = new StudioCamFilterData();
    f->context = context;

    char* effect_path = obs_module_file("effects/studiocam_fx.effect");
    if (effect_path) {
        obs_enter_graphics();
        f->effect = gs_effect_create_from_file(effect_path, nullptr);
        obs_leave_graphics();
        bfree(effect_path);
    }

    filter_update(f, s);
    return f;
}

static void filter_destroy(void* data) {
    auto* f = static_cast<StudioCamFilterData*>(data);
    obs_enter_graphics();
    if (f->effect) gs_effect_destroy(f->effect);
    if (f->lut_tex) gs_texture_destroy(f->lut_tex);
    obs_leave_graphics();
    delete f;
}

static void filter_tick(void* data, float seconds) {
    auto* f = static_cast<StudioCamFilterData*>(data);

    obs_source_t* parent = obs_filter_get_parent(f->context);
    std::string parent_name = parent ? obs_source_get_name(parent) : "";

    float desired_zoom = f->target_zoom;
    float desired_px = f->target_pan_x;
    float desired_py = f->target_pan_y;

    if (!parent_name.empty()) {
        std::lock_guard<std::mutex> lk(g_filter_mu);
        auto it_ov = g_overrides.find(parent_name);
        if (it_ov != g_overrides.end()) {
            if (it_ov->second.has_ptz) {
                desired_zoom = it_ov->second.zoom;
                desired_px = it_ov->second.pan_x;
                desired_py = it_ov->second.pan_y;
                f->auto_frame = it_ov->second.auto_frame;
            }
            if (it_ov->second.has_grade) {
                f->exposure = it_ov->second.exposure;
                f->contrast = it_ov->second.contrast;
                f->saturation = it_ov->second.saturation;
                f->warmth = it_ov->second.warmth;
                f->tint = it_ov->second.tint;
                f->lut_amount = it_ov->second.lut_amount;
                if (!it_ov->second.lut_path.empty() && it_ov->second.lut_path != f->lut_path) {
                    f->lut_path = it_ov->second.lut_path;
                }
            }
        }
        if (f->auto_frame) {
            auto it_face = g_faces.find(parent_name);
            uint64_t now_ms = os_gettime_ns() / 1000000ULL;
            if (it_face != g_faces.end() && (now_ms - it_face->second.updated_ms) < 2500ULL) {
                float target_z = std::clamp(0.45f / it_face->second.size, 1.0f, 2.2f);
                desired_zoom = target_z;
                desired_px = (it_face->second.cx - 0.5f) * 2.0f;
                desired_py = (it_face->second.cy - 0.45f) * 2.0f;
            }
        }
    }

    // Exponential damping for broadcast-smooth PTZ motion
    float alpha = 1.0f - std::exp(-6.0f * std::clamp(seconds, 0.001f, 0.1f));
    f->cur_zoom += (desired_zoom - f->cur_zoom) * alpha;
    f->cur_pan_x += (desired_px - f->cur_pan_x) * alpha;
    f->cur_pan_y += (desired_py - f->cur_pan_y) * alpha;
}

static void filter_render(void* data, gs_effect_t*) {
    auto* f = static_cast<StudioCamFilterData*>(data);
    if (!f->effect) {
        obs_source_skip_video_filter(f->context);
        return;
    }
    if (!f->lut_path.empty() && f->lut_path != f->loaded_lut_path) {
        load_cube_lut(f, f->lut_path);
    }

    if (!obs_source_process_filter_begin(f->context, GS_RGBA, OBS_ALLOW_DIRECT_RENDERING))
        return;

    float inv_z = 1.0f / std::max(1.0f, f->cur_zoom);
    float max_shift = (1.0f - inv_z) * 0.5f;
    float off_x = max_shift + f->cur_pan_x * max_shift;
    float off_y = max_shift + f->cur_pan_y * max_shift;

    vec2 scale{inv_z, inv_z};
    vec2 offset{std::clamp(off_x, 0.0f, 1.0f - inv_z), std::clamp(off_y, 0.0f, 1.0f - inv_z)};

    gs_effect_set_vec2(gs_effect_get_param_by_name(f->effect, "ptz_scale"), &scale);
    gs_effect_set_vec2(gs_effect_get_param_by_name(f->effect, "ptz_offset"), &offset);
    gs_effect_set_float(gs_effect_get_param_by_name(f->effect, "exposure"), f->exposure);
    gs_effect_set_float(gs_effect_get_param_by_name(f->effect, "contrast"), f->contrast);
    gs_effect_set_float(gs_effect_get_param_by_name(f->effect, "saturation"), f->saturation);
    gs_effect_set_float(gs_effect_get_param_by_name(f->effect, "warmth"), f->warmth);
    gs_effect_set_float(gs_effect_get_param_by_name(f->effect, "tint"), f->tint);
    gs_effect_set_float(gs_effect_get_param_by_name(f->effect, "lut_amount"), f->lut_amount);

    int use_lut = (f->lut_tex && f->lut_dim > 1) ? 1 : 0;
    gs_effect_set_int(gs_effect_get_param_by_name(f->effect, "use_lut"), use_lut);
    if (use_lut) {
        float s = static_cast<float>(f->lut_dim - 1) / static_cast<float>(f->lut_dim);
        float o = 0.5f / static_cast<float>(f->lut_dim);
        vec3 cscale{s, s, s};
        vec3 coffset{o, o, o};
        gs_effect_set_texture(gs_effect_get_param_by_name(f->effect, "clut_3d"), f->lut_tex);
        gs_effect_set_vec3(gs_effect_get_param_by_name(f->effect, "clut_scale"), &cscale);
        gs_effect_set_vec3(gs_effect_get_param_by_name(f->effect, "clut_offset"), &coffset);
    } else {
        vec3 cscale{1.0f, 1.0f, 1.0f};
        vec3 coffset{0.0f, 0.0f, 0.0f};
        gs_effect_set_vec3(gs_effect_get_param_by_name(f->effect, "clut_scale"), &cscale);
        gs_effect_set_vec3(gs_effect_get_param_by_name(f->effect, "clut_offset"), &coffset);
    }

    obs_source_process_filter_end(f->context, f->effect, 0, 0);
}

static obs_properties_t* filter_properties(void*) {
    obs_properties_t* p = obs_properties_create();
    obs_properties_add_float_slider(p, "ptz_zoom", "Virtual PTZ Zoom", 1.0, 4.0, 0.05);
    obs_properties_add_float_slider(p, "ptz_pan_x", "Pan X", -1.0, 1.0, 0.02);
    obs_properties_add_float_slider(p, "ptz_pan_y", "Tilt Y", -1.0, 1.0, 0.02);
    obs_properties_add_bool(p, "auto_frame", "Auto-Frame Face (Phone Vision/MLKit)");
    obs_properties_add_float_slider(p, "exposure", "Exposure (EV)", -2.0, 2.0, 0.05);
    obs_properties_add_float_slider(p, "contrast", "Contrast", 0.5, 1.5, 0.02);
    obs_properties_add_float_slider(p, "saturation", "Saturation", 0.0, 2.0, 0.02);
    obs_properties_add_float_slider(p, "warmth", "Warmth (Temp Trim)", -0.5, 0.5, 0.02);
    obs_properties_add_float_slider(p, "tint", "Tint Trim", -0.5, 0.5, 0.02);
    obs_properties_add_path(p, "lut_path", "3D LUT (.cube)", OBS_PATH_FILE, "3D LUT (*.cube)", nullptr);
    obs_properties_add_float_slider(p, "lut_amount", "LUT Intensity", 0.0, 1.0, 0.05);
    return p;
}

static void filter_defaults(obs_data_t* s) {
    obs_data_set_default_double(s, "ptz_zoom", 1.0);
    obs_data_set_default_double(s, "ptz_pan_x", 0.0);
    obs_data_set_default_double(s, "ptz_pan_y", 0.0);
    obs_data_set_default_bool(s, "auto_frame", false);
    obs_data_set_default_double(s, "exposure", 0.0);
    obs_data_set_default_double(s, "contrast", 1.0);
    obs_data_set_default_double(s, "saturation", 1.0);
    obs_data_set_default_double(s, "warmth", 0.0);
    obs_data_set_default_double(s, "tint", 0.0);
    obs_data_set_default_double(s, "lut_amount", 1.0);
}

void register_studiocam_filter() {
    static struct obs_source_info info = {};
    info.id = "studiocam_fx";
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_VIDEO;
    info.get_name = filter_get_name;
    info.create = filter_create;
    info.destroy = filter_destroy;
    info.update = filter_update;
    info.video_tick = filter_tick;
    info.video_render = filter_render;
    info.get_properties = filter_properties;
    info.get_defaults = filter_defaults;
    obs_register_source(&info);
}

} // namespace studiocam
