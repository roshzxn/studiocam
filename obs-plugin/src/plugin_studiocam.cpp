#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QMainWindow>
#include "effects/studiocam_filter.hpp"
#include "browser/browser_cam_server.hpp"
#include "hub/camera_hub.hpp"
#include "hub/tally_engine.hpp"
#include "intercom/intercom_engine.hpp"
#include "net.h"
#include "plugin.h"
#include "source.h"
#include "source/studiocam_source.hpp"
#include "ui/studiocam_dock.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
}

const char* bindIP = nullptr;
char os_name_version[64] = {0};
struct obs_source_info droidcam_obs_info;
QMainWindow* main_window = nullptr;
static obs_hotkey_id g_ptt_hotkey = OBS_INVALID_HOTKEY_ID;
static studiocam::StudioCamDock* g_dock = nullptr;

OBS_DECLARE_MODULE()
OBS_MODULE_AUTHOR("StudioCam")
OBS_MODULE_USE_DEFAULT_LOCALE("studiocam-obs", "en-US")

MODULE_EXPORT const char* obs_module_description(void) {
    return "StudioCam Multi-Cam (iPhone & Android) + Director Intercom + GPU LUT/PTZ";
}

MODULE_EXPORT const char* obs_module_name(void) {
    return "StudioCam";
}

static const char* legacy_getname(void*) {
    return "DroidCam Legacy";
}

static void ptt_hotkey_cb(void*, obs_hotkey_id, obs_hotkey_t*, bool pressed) {
    studiocam::IntercomEngine::instance().set_ptt_active(pressed);
}

bool obs_module_load(void) {
    net_init();
    get_os_name_version(os_name_version, sizeof(os_name_version));
    main_window = static_cast<QMainWindow*>(obs_frontend_get_main_window());

    // Register StudioCam v2 source + GPU FX filter
    studiocam::register_studiocam_source();
    studiocam::register_studiocam_filter();

    // Register legacy DroidCam source for compatibility
    memset(&droidcam_obs_info, 0, sizeof(droidcam_obs_info));
    droidcam_obs_info.id           = "droidcam_obs";
    droidcam_obs_info.type         = OBS_SOURCE_TYPE_INPUT;
    droidcam_obs_info.output_flags = OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_ASYNC_VIDEO;
    droidcam_obs_info.get_name     = legacy_getname;
    droidcam_obs_info.create       = source_create;
    droidcam_obs_info.destroy      = source_destroy;
    droidcam_obs_info.show         = source_show;
    droidcam_obs_info.hide         = source_hide;
    droidcam_obs_info.activate     = source_show_main;
    droidcam_obs_info.deactivate   = source_hide_main;
    droidcam_obs_info.update       = source_update;
    droidcam_obs_info.icon_type    = OBS_ICON_TYPE_CAMERA;
    droidcam_obs_info.get_defaults = source_defaults;
    droidcam_obs_info.get_properties = source_properties;
    obs_register_source(&droidcam_obs_info);

    // Start Hub + Browser Camera Server + Isolated Intercom + Broadcast Tally Engine
    studiocam::CameraHub::instance().load_config();
    studiocam::CameraHub::instance().start(47471);
    studiocam::BrowserCamServer::instance().start(47474, 47475);
    studiocam::IntercomEngine::instance().start(47472);
    studiocam::IntercomEngine::instance().set_usb_relay(studiocam::relay_usb_intercom_to_sources);
    studiocam::IntercomEngine::instance().set_browser_relay([](uint32_t target, const uint8_t* pkt, size_t len) {
        studiocam::BrowserCamServer::instance().relay_intercom_to_browsers(target, pkt, len);
    });
    studiocam::TallyEngine::instance().start([](const studiocam::TallySnapshot& snap) {
        studiocam::CameraHub::instance().push_tally_snapshot(snap);
    });

    // Register Qt6 Broadcast Multi-Cam & Director Dock
    g_dock = new studiocam::StudioCamDock();
    obs_frontend_add_dock_by_id("studiocam_dock", "StudioCam Pro Console", g_dock);

    // Register global Push-to-Talk hotkey
    g_ptt_hotkey = obs_hotkey_register_frontend(
        "studiocam_intercom_ptt",
        "StudioCam Push-to-Talk (All / Selected Cam)",
        ptt_hotkey_cb,
        nullptr);

    blog(LOG_INFO, "[StudioCam] module loaded (OBS 33 / %s)", os_name_version);
    return true;
}

void obs_module_unload(void) {
    if (g_ptt_hotkey != OBS_INVALID_HOTKEY_ID) {
        obs_hotkey_unregister(g_ptt_hotkey);
    }
    studiocam::TallyEngine::instance().stop();
    studiocam::IntercomEngine::instance().stop();
    studiocam::BrowserCamServer::instance().stop();
    studiocam::CameraHub::instance().stop();
    net_cleanup();
}
