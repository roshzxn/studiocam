#include "studiocam_source.hpp"
#include "../plugin.h"
#include "../net.h"
#include "../device_discovery.h"
#include "../effects/studiocam_filter.hpp"
#include "../ffmpeg_decode.h"
#include "../hub/camera_hub.hpp"
#include "../intercom/intercom_engine.hpp"
#include "../../../shared-protocol/include/studiocam_proto.h"

#include <QByteArray>
#include <QHostAddress>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <util/threading.h>

#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace studiocam {

struct StudioCamSource {
    obs_source_t* source = nullptr;
    AdbMgr adbMgr;
    USBMux iosMgr;
    MDNS mdnsMgr;
    std::mutex devices_mu; // the UI reads these lists while rx_loop reloads them
    Device ios_device;     // the iPhone proxy keeps a pointer to its device
    std::atomic<int> target_gen{0}; // bumped when the settings point at another phone

    std::string device_id = "auto";
    std::string bound_device_id;
    std::string usb_serial; // USB phone this source is using or trying
    std::atomic<bool> link_pending{false};
    std::string wifi_ip;
    int media_port = DEFAULT_MEDIA_PORT;
    bool use_hw = true;
    bool enable_audio = false;
    bool activated = true;
    std::atomic<bool> video_paused{false};

    std::atomic<bool> stop_flag{false};
    std::thread rx_thread;
    std::thread decode_thread;
    std::thread tx_thread;

    std::mutex sock_mu;
    std::condition_variable tx_cv;
    socket_t active_sock = INVALID_SOCKET;
    std::deque<std::vector<uint8_t>> high_prio_tx;

    std::mutex dec_mu;
    std::condition_variable dec_cv;
    FFMpegDecoder* video_dec = nullptr;
    AVCodecID active_codec = AV_CODEC_ID_NONE;
    bool got_keyframe = false;
    struct obs_source_frame2 obs_frame = {};
};

// Guards the source list plus each source's device_id, bound_device_id, wifi_ip and usb_serial
static std::mutex g_sources_mu;
static std::vector<StudioCamSource*> g_sources;
// USB serial -> device id the phone reported (they are unrelated, only the phone knows both)
static std::unordered_map<std::string, std::string> g_usb_device_ids;
static std::mutex g_adb_ports_mu;
static std::unordered_map<std::string, int> g_adb_ports;

static int alloc_adb_local_port(const std::string& serial) {
    std::lock_guard<std::mutex> lk(g_adb_ports_mu);
    auto it = g_adb_ports.find(serial);
    if (it != g_adb_ports.end()) return it->second;
    int candidate = 47550;
    while (true) {
        bool used = false;
        for (const auto& kv : g_adb_ports) {
            if (kv.second == candidate) {
                used = true;
                break;
            }
        }
        if (!used) break;
        candidate++;
    }
    g_adb_ports[serial] = candidate;
    return candidate;
}

static std::string strip_v4_prefix(const std::string& ip) {
    const std::string pfx = "::ffff:";
    if (ip.rfind(pfx, 0) == 0) return ip.substr(pfx.size());
    return ip;
}

static bool is_loopback_ip(const std::string& ip) {
    return ip == "127.0.0.1" || ip == "::1" || ip.rfind("127.", 0) == 0;
}

static std::vector<Device> list_devices(StudioCamSource* s, DeviceDiscovery& mgr, bool reload = false) {
    std::lock_guard<std::mutex> lk(s->devices_mu);
    if (reload) mgr.Reload();
    mgr.ResetIter();
    std::vector<Device> out;
    while (Device* dev = mgr.NextDevice()) out.push_back(*dev);
    return out;
}

static bool is_explicit_id(const std::string& id) {
    return !id.empty() && id != "auto" && id != "wifi";
}

// Caller holds g_sources_mu
static bool taken_by_other_source(const StudioCamSource* s, const std::string& device_id) {
    for (const auto* other : g_sources) {
        if (other != s && (other->bound_device_id == device_id || other->device_id == device_id)) return true;
    }
    return false;
}

// Points tally at this source. OBS only makes a duplicate name unique after the source is
// created, so wait for that: linking earlier would steal the other source's phone.
static void link_to_phone(StudioCamSource* s) {
    std::string name, dev_id;
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        const char* raw = obs_source_get_name(s->source);
        name = raw ? raw : "";
        dev_id = s->bound_device_id;
        s->link_pending.store(false);
        if (name.empty() || dev_id.empty()) return;
        for (const auto* other : g_sources) {
            const char* other_name = other != s ? obs_source_get_name(other->source) : nullptr;
            if (other_name && name == other_name) {
                s->link_pending.store(true); // rx_loop tries again
                return;
            }
        }
    }
    CameraHub::instance().bind_device_to_source(dev_id, name);
}

// Ends the stream without closing the fd. rx_loop owns the fd and closes it exactly once.
static void hang_up(StudioCamSource* s) {
    std::lock_guard<std::mutex> lk(s->sock_mu);
    if (s->active_sock != INVALID_SOCKET) {
        shutdown(s->active_sock, SHUT_RDWR);
        s->active_sock = INVALID_SOCKET;
    }
}

std::vector<std::string> set_source_paused(
    const std::string& device_id,
    const std::string& source_name,
    const std::string& peer_ip,
    bool paused)
{
    std::vector<std::string> matched_names;
    const std::string norm_peer = strip_v4_prefix(peer_ip);

    std::lock_guard<std::mutex> lk(g_sources_mu);
    for (auto* src : g_sources) {
        if (!src || !src->source) continue;
        const char* raw_sname = obs_source_get_name(src->source);
        const std::string sname = raw_sname ? raw_sname : "";
        const std::string norm_src_ip = strip_v4_prefix(src->wifi_ip);
        const bool is_manual_wifi = (src->device_id == "wifi" || src->device_id == "auto" || src->device_id.empty());

        // Never match on 127.0.0.1 loopback so pausing one USB phone doesn't pause others (#11)
        const bool ip_match = is_manual_wifi && !norm_peer.empty() && !is_loopback_ip(norm_peer) &&
                              !norm_src_ip.empty() && norm_src_ip == norm_peer;
        const bool dev_match = !device_id.empty() &&
                               (src->device_id == device_id || src->bound_device_id == device_id);
        const bool name_match = !sname.empty() && !source_name.empty() && sname == source_name;

        if (!name_match && !dev_match && !ip_match) continue;

        if (!sname.empty()) matched_names.push_back(sname);
        src->video_paused.store(paused);
        src->activated = !paused;

        // Reflect activated state in OBS source settings & enable/disable state
        obs_data_t* settings = obs_source_get_settings(src->source);
        if (settings) {
            obs_data_set_bool(settings, "activated", !paused);
            obs_data_release(settings);
        }
        obs_source_set_enabled(src->source, !paused);

        if (paused) {
            // Deactivate: clear async frame immediately and close media socket cleanly
            obs_source_output_video2(src->source, nullptr);
            hang_up(src);
            blog(LOG_INFO, "[StudioCam] Source '%s' DEACTIVATED (paused by phone)", sname.c_str());
        } else {
            blog(LOG_INFO, "[StudioCam] Source '%s' ACTIVATED (resumed by phone)", sname.c_str());
        }
    }
    return matched_names;
}

void relay_usb_intercom_to_sources(uint32_t target_cam_id, const uint8_t* framed_pkt, size_t len) {
    auto wrapped = encode_media_frame(
        PacketType::IntercomOpus,
        FLAG_PRIORITY,
        os_gettime_ns() / 1000ULL,
        framed_pkt,
        static_cast<uint32_t>(len));

    std::lock_guard<std::mutex> lk(g_sources_mu);
    for (auto* src : g_sources) {
        if (!src || src->stop_flag.load()) continue;
        const std::string& match_id = !src->bound_device_id.empty() ? src->bound_device_id : src->device_id;
        if (target_cam_id != 0 && !match_id.empty() && match_id != "auto" && match_id != "wifi") {
            CameraRecord rec;
            if (CameraHub::instance().find_camera_by_device(match_id, rec)) {
                if (rec.cam_id != target_cam_id) continue;
            }
        }
        {
            std::lock_guard<std::mutex> slk(src->sock_mu);
            if (src->active_sock == INVALID_SOCKET) continue;
            // Enqueue non-blocking for dedicated tx_thread so OBS UI never blocks (#2)
            if (src->high_prio_tx.size() >= 32) {
                src->high_prio_tx.pop_front();
            }
            src->high_prio_tx.push_back(wrapped);
        }
        src->tx_cv.notify_one();
    }
}

static void tx_loop(StudioCamSource* s) {
    while (!s->stop_flag.load()) {
        std::vector<uint8_t> pkt;
        socket_t sock = INVALID_SOCKET;
        {
            std::unique_lock<std::mutex> lk(s->sock_mu);
            s->tx_cv.wait(lk, [s]() {
                return s->stop_flag.load() || (!s->high_prio_tx.empty() && s->active_sock != INVALID_SOCKET);
            });
            if (s->stop_flag.load()) break;
            pkt = std::move(s->high_prio_tx.front());
            s->high_prio_tx.pop_front();
            sock = s->active_sock;
        }
        if (sock != INVALID_SOCKET && !pkt.empty()) {
            // Bounded send timeout so a stalled phone never hangs tx_thread teardown
            struct timeval snd_to{};
            snd_to.tv_sec = 0;
            snd_to.tv_usec = 250000;
            setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&snd_to), sizeof(snd_to));
            if (net_send_all(sock, pkt.data(), pkt.size()) <= 0) {
                blog(LOG_DEBUG, "[StudioCam] USB intercom tx stalled/dropped (%d)", errno);
            }
        }
    }
}

// Connects to a USB phone no other source is using. want = device id to look for, empty = any.
static socket_t connect_usb_phone(StudioCamSource* s, const std::string& want) {
    auto claim = [&](const std::string& serial) {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        for (const auto* other : g_sources) {
            if (other != s && (other->usb_serial == serial || other->device_id == serial)) return false;
        }
        auto known = g_usb_device_ids.find(serial);
        if (known != g_usb_device_ids.end()) {
            if (want.empty() ? taken_by_other_source(s, known->second) : known->second != want) return false;
        }
        s->usb_serial = serial;
        return true;
    };

    for (Device& dev : list_devices(s, s->adbMgr, true)) {
        if (s->adbMgr.DeviceOffline(&dev) || !claim(dev.serial)) continue;
        const int local_port = alloc_adb_local_port(dev.serial);
        if (s->adbMgr.AddForward(&dev, local_port, s->media_port)) {
            socket_t sock = net_connect("127.0.0.1", static_cast<uint16_t>(local_port));
            if (sock != INVALID_SOCKET) return sock;
        }
    }
    for (const Device& dev : list_devices(s, s->iosMgr, true)) {
        if (!claim(dev.serial)) continue;
        s->ios_device = dev;
        int iproxy_port = 0;
        socket_t sock = s->iosMgr.Connect(&s->ios_device, s->media_port, &iproxy_port);
        if (sock != INVALID_SOCKET) return sock;
    }
    std::lock_guard<std::mutex> lk(g_sources_mu);
    s->usb_serial.clear();
    return INVALID_SOCKET;
}

static socket_t connect_source_socket(StudioCamSource* s) {
    std::string id, bound, wifi_ip;
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        id = s->device_id;
        bound = s->bound_device_id;
        wifi_ip = s->wifi_ip;
    }
    const uint16_t port = static_cast<uint16_t>(s->media_port);

    auto bind_live = [&](const std::string& dev_id) {
        {
            std::lock_guard<std::mutex> lk(g_sources_mu);
            s->bound_device_id = dev_id;
        }
        link_to_phone(s);
    };
    auto set_usb_serial = [&](const std::string& serial) {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        s->usb_serial = serial;
    };

    if (id == "auto") {
        // 1. Stay with the phone we already have while it is on the network
        CameraRecord rec;
        if (!bound.empty() && CameraHub::instance().find_camera_by_device(bound, rec)) {
            const std::string ip = strip_v4_prefix(rec.peer_ip);
            if (!ip.empty() && !is_loopback_ip(ip)) {
                set_usb_serial("");
                return net_connect(ip.c_str(), port);
            }
        }
        // 2. Take the first Wi-Fi phone that no other source is using
        for (const auto& cam : CameraHub::instance().cameras()) {
            const std::string ip = strip_v4_prefix(cam.peer_ip);
            if (ip.empty() || is_loopback_ip(ip) || cam.transport == "browser_ws") continue;
            {
                std::lock_guard<std::mutex> lk(g_sources_mu);
                if (taken_by_other_source(s, cam.device_id)) continue;
                s->bound_device_id = cam.device_id;
            }
            socket_t sock = net_connect(ip.c_str(), port);
            if (sock != INVALID_SOCKET) {
                set_usb_serial("");
                bind_live(cam.device_id);
                return sock;
            }
            std::lock_guard<std::mutex> lk(g_sources_mu);
            s->bound_device_id = bound;
        }
        // 3. Take a free USB phone
        socket_t usb_sock = connect_usb_phone(s, "");
        if (usb_sock != INVALID_SOCKET) return usb_sock;
        // 4. Explicit manual IP if configured
        if (!wifi_ip.empty() && !is_loopback_ip(wifi_ip)) {
            return net_connect(wifi_ip.c_str(), port);
        }
        return INVALID_SOCKET;
    }

    if (id.empty() || id == "wifi") {
        if (!wifi_ip.empty()) {
            socket_t sock = net_connect(wifi_ip.c_str(), port);
            if (sock != INVALID_SOCKET) {
                if (!is_loopback_ip(strip_v4_prefix(wifi_ip))) {
                    for (const auto& rec : CameraHub::instance().cameras()) {
                        if (strip_v4_prefix(rec.peer_ip) == strip_v4_prefix(wifi_ip)) {
                            bind_live(rec.device_id);
                            break;
                        }
                    }
                }
                return sock;
            }
        }
        // Fallback when user left wifi_ip blank/default: resolve active CameraHub Wi-Fi peer
        if (wifi_ip.empty() || is_loopback_ip(wifi_ip)) {
            for (const auto& rec : CameraHub::instance().cameras()) {
                const std::string ip = strip_v4_prefix(rec.peer_ip);
                if (rec.transport == "browser_ws") continue;
                {
                    std::lock_guard<std::mutex> lk(g_sources_mu);
                    if (taken_by_other_source(s, rec.device_id)) continue;
                }
                if (!ip.empty() && !is_loopback_ip(ip)) {
                    socket_t sock = net_connect(ip.c_str(), port);
                    if (sock != INVALID_SOCKET) {
                        bind_live(rec.device_id);
                        return sock;
                    }
                }
            }
        }
        return INVALID_SOCKET;
    }

    // Check Android ADB (unique port per device serial, #12)
    for (Device& dev : list_devices(s, s->adbMgr)) {
        if (id == dev.serial) {
            int local_port = alloc_adb_local_port(dev.serial);
            if (s->adbMgr.AddForward(&dev, local_port, s->media_port)) {
                socket_t sock = net_connect("127.0.0.1", static_cast<uint16_t>(local_port));
                if (sock != INVALID_SOCKET) {
                    set_usb_serial(id);
                    bind_live(id);
                    return sock;
                }
            }
        }
    }

    // Check Apple usbmuxd
    for (const Device& dev : list_devices(s, s->iosMgr)) {
        if (id == dev.serial) {
            s->ios_device = dev;
            int iproxy_port = 0;
            socket_t sock = s->iosMgr.Connect(&s->ios_device, s->media_port, &iproxy_port);
            if (sock != INVALID_SOCKET) {
                set_usb_serial(id);
                bind_live(id);
                return sock;
            }
        }
    }

    // Check CameraHub live peer IP (supports DHCP changes & manual device_id binding, #5)
    {
        CameraRecord rec;
        if (CameraHub::instance().find_camera_by_device(id, rec)) {
            const std::string ip = strip_v4_prefix(rec.peer_ip);
            if (is_loopback_ip(ip)) return connect_usb_phone(s, id);
            if (!ip.empty()) {
                set_usb_serial("");
                socket_t sock = net_connect(ip.c_str(), port);
                if (sock != INVALID_SOCKET) {
                    bind_live(id);
                    return sock;
                }
            }
        }
    }

    // Check mDNS Wi-Fi
    for (const Device& dev : list_devices(s, s->mdnsMgr)) {
        if (id == dev.serial && dev.address[0] != '\0') {
            socket_t sock = net_connect(dev.address, port);
            if (sock != INVALID_SOCKET) {
                bind_live(id);
                return sock;
            }
        }
    }

    if (!wifi_ip.empty()) {
        return net_connect(wifi_ip.c_str(), port);
    }
    return INVALID_SOCKET;
}

// The phone told us who it is. Returns false if this source should not be using it.
static bool on_device_identified(StudioCamSource* s, const std::string& dev_id) {
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        if (!s->usb_serial.empty()) {
            g_usb_device_ids[s->usb_serial] = dev_id;
            const bool wrong_phone = is_explicit_id(s->device_id) && s->device_id != s->usb_serial && s->device_id != dev_id;
            const bool in_use = s->device_id == "auto" && taken_by_other_source(s, dev_id);
            if (wrong_phone || in_use) {
                s->usb_serial.clear();
                return false;
            }
        }
        s->bound_device_id = dev_id;
    }
    link_to_phone(s);
    return true;
}

// Returns false when the decoder cannot use this frame until it gets a keyframe
static bool enqueue_decoded_video_payload(StudioCamSource* s, uint8_t codec_flags, const uint8_t* data, size_t len) {
    if (!s || !data || len == 0 || s->stop_flag.load() || !s->activated || s->video_paused.load()) return true;

    const uint8_t codec_bits = codec_flags & 0x0F;
    const bool is_keyframe = (codec_flags & FLAG_KEYFRAME) != 0;
    AVCodecID want_codec = AV_CODEC_ID_H264;
    if (codec_bits == FLAG_CODEC_HEVC) want_codec = AV_CODEC_ID_HEVC;
    else if (codec_bits == FLAG_CODEC_MJPEG) want_codec = AV_CODEC_ID_MJPEG;

    std::lock_guard<std::mutex> dlk(s->dec_mu);
    if (!s->video_dec || s->active_codec != want_codec) {
        s->got_keyframe = false;
        delete s->video_dec;
        s->video_dec = new FFMpegDecoder();
        s->active_codec = want_codec;
        std::memset(&s->obs_frame, 0, sizeof(s->obs_frame));
        if (s->video_dec->init(nullptr, want_codec, s->use_hw && want_codec != AV_CODEC_ID_MJPEG) < 0) {
            blog(LOG_WARNING, "[StudioCam] Failed to init FFmpeg decoder for codec %d", static_cast<int>(want_codec));
            delete s->video_dec;
            s->video_dec = nullptr;
            return true;
        }
    }
    if (is_keyframe || want_codec == AV_CODEC_ID_MJPEG) s->got_keyframe = true;

    // Drop stale buffered backlog immediately on fresh keyframe / MJPEG so latency stays minimal
    if ((is_keyframe || want_codec == AV_CODEC_ID_MJPEG) && s->video_dec->decodeQueue.items.size() > 4) {
        while (DataPacket* stale = s->video_dec->decodeQueue.next_item()) {
            s->video_dec->push_empty_packet(stale);
        }
    }

    DataPacket* dp = s->video_dec->pull_empty_packet(len);
    if (dp) {
        std::memcpy(dp->data, data, len);
        dp->used = len;
        dp->pts = os_gettime_ns();
        s->video_dec->push_ready_packet(dp);
        s->dec_cv.notify_one();
    }
    return s->got_keyframe && !s->video_dec->catchup;
}

bool push_browser_video_frame(
    const std::string& device_id,
    uint8_t codec_flags,
    const uint8_t* payload,
    size_t len,
    uint64_t /*pts_us*/)
{
    if (device_id.empty() || !payload || len == 0) return true;
    bool decodable = true;
    std::string auto_bind_source_name;
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        bool matched_explicit = false;
        for (auto* src : g_sources) {
            if (!src || src->stop_flag.load()) continue;
            if (src->bound_device_id == device_id || src->device_id == device_id) {
                if (!enqueue_decoded_video_payload(src, codec_flags, payload, len)) decodable = false;
                matched_explicit = true;
            }
        }
        if (!matched_explicit) {
            // Auto-attach browser feed to an unbound "auto" StudioCam source if idle
            for (auto* src : g_sources) {
                if (!src || src->stop_flag.load() || !src->activated || src->video_paused.load()) continue;
                if (src->device_id == "auto" && src->bound_device_id.empty() && src->active_sock == INVALID_SOCKET) {
                    src->bound_device_id = device_id;
                    if (src->source) {
                        if (const char* sname = obs_source_get_name(src->source)) {
                            auto_bind_source_name = sname;
                        }
                    }
                    if (!enqueue_decoded_video_payload(src, codec_flags, payload, len)) decodable = false;
                    break;
                }
            }
        }
    }
    if (!auto_bind_source_name.empty()) {
        CameraHub::instance().bind_device_to_source(device_id, auto_bind_source_name);
    }
    return decodable;
}

static void decode_loop(StudioCamSource* s) {
    while (!s->stop_flag.load()) {
        DataPacket* pkt = nullptr;
        FFMpegDecoder* dec = nullptr;
        {
            std::unique_lock<std::mutex> dlk(s->dec_mu);
            s->dec_cv.wait(dlk, [s, &dec, &pkt]() {
                if (s->stop_flag.load()) return true;
                dec = s->video_dec;
                if (dec && dec->ready) {
                    pkt = dec->decodeQueue.next_item();
                    if (pkt) return true;
                }
                return false;
            });
            if (s->stop_flag.load()) break;
            if (pkt && dec && s->video_dec == dec && dec->ready) {
                bool got_output = false;
                if (dec->decode_video(&s->obs_frame, pkt, &got_output) && got_output) {
                    if (!s->video_paused.load()) {
                        s->obs_frame.timestamp = pkt->pts;
                        obs_source_output_video2(s->source, &s->obs_frame);
                    }
                }
                dec->push_empty_packet(pkt);
            }
        }
    }
}

static void rx_loop(StudioCamSource* s) {
    std::vector<uint8_t> payload;
    while (!s->stop_flag.load()) {
        if (s->link_pending.load()) link_to_phone(s);
        if (!s->activated || s->video_paused.load()) {
            os_sleep_ms(50);
            continue;
        }

        // Browser cameras push WebSocket video frames directly via push_browser_video_frame()
        std::string check_id;
        {
            std::lock_guard<std::mutex> lk(g_sources_mu);
            check_id = !s->bound_device_id.empty() ? s->bound_device_id : s->device_id;
        }
        if (check_id.rfind("browser-", 0) == 0 && check_id == s->device_id) {
            os_sleep_ms(100);
            continue;
        }
        {
            CameraRecord rec;
            if (!check_id.empty() && CameraHub::instance().find_camera_by_device(check_id, rec) &&
                rec.transport == "browser_ws") {
                os_sleep_ms(100);
                continue;
            }
        }

        const int gen = s->target_gen.load();
        socket_t sock = connect_source_socket(s);
        if (sock == INVALID_SOCKET) {
            os_sleep_ms(1000);
            continue;
        }
        set_recv_timeout(sock, 4);
        set_recv_buf_len(sock, 1 << 20);
        int nodelay = 1;
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
        {
            std::lock_guard<std::mutex> lk(s->sock_mu);
            if (s->target_gen.load() != gen) { // pointed at another phone while we were connecting
                net_close(sock);
                continue;
            }
            s->active_sock = sock;
        }
        blog(LOG_INFO, "[StudioCam] Source '%s' connected to media stream",
             obs_source_get_name(s->source));

        uint8_t hdr_buf[sizeof(MediaFrameHeader)];
        bool logged_first_video = false;
        bool logged_first_audio = false;
        while (!s->stop_flag.load() && s->activated) {
            ssize_t r = net_recv_all(sock, hdr_buf, sizeof(hdr_buf));
            if (r != static_cast<ssize_t>(sizeof(hdr_buf))) {
                blog(LOG_INFO, "[StudioCam] Media stream ended (r=%zd, errno=%d %s)", r, errno, std::strerror(errno));
                break;
            }

            MediaFrameHeader hdr{};
            if (!decode_media_header(hdr_buf, sizeof(hdr_buf), hdr)) {
                blog(LOG_WARNING, "[StudioCam] Invalid media header magic, resetting stream");
                break;
            }
            if (hdr.payload_len > (32u * 1024u * 1024u)) {
                blog(LOG_WARNING, "[StudioCam] Oversized payload %u, resetting", hdr.payload_len);
                break;
            }

            payload.resize(hdr.payload_len);
            if (hdr.payload_len > 0) {
                ssize_t pr = net_recv_all(sock, payload.data(), hdr.payload_len);
                if (pr != static_cast<ssize_t>(hdr.payload_len)) break;
            }

            if (s->link_pending.load()) link_to_phone(s);

            auto ptype = static_cast<PacketType>(hdr.type);
            if (ptype == PacketType::VideoNal && !payload.empty()) {
                enqueue_decoded_video_payload(s, hdr.flags, payload.data(), payload.size());
                if (!logged_first_video) {
                    logged_first_video = true;
                    blog(LOG_INFO, "[StudioCam] Receiving video stream (%zu bytes)", payload.size());
                }
            } else if (ptype == PacketType::AudioCam && !payload.empty()) {
                // Intentionally ignored: phone audio is not routed into OBS Audio Mixer
                continue;
            } else if (ptype == PacketType::KeepAlive) {
                continue;
            } else if (ptype == PacketType::DeviceId && !payload.empty() && payload.size() <= 128) {
                if (!on_device_identified(s, std::string(payload.begin(), payload.end()))) break;
            } else if (ptype == PacketType::MetaFace && payload.size() >= sizeof(FaceMetaPayload)) {
                const uint8_t* p = payload.data();
                auto read_f = [](const uint8_t* b) -> float {
                    uint32_t u = read_be32(b);
                    float f = 0.0f;
                    std::memcpy(&f, &u, sizeof(float));
                    return f;
                };
                float fx = read_f(p);
                float fy = read_f(p + 4);
                float fw = read_f(p + 8);
                float fh = read_f(p + 12);
                float fc = read_f(p + 16);
                const char* sname = obs_source_get_name(s->source);
                if (sname) update_autoframe_face(sname, fx, fy, fw, fh, fc);
            } else if (ptype == PacketType::PreviewThumb && !payload.empty()) {
                QByteArray b64 = QByteArray(reinterpret_cast<const char*>(payload.data()),
                                            static_cast<qsizetype>(payload.size())).toBase64();
                const char* sname = obs_source_get_name(s->source);
                if (sname) CameraHub::instance().update_preview_thumb(sname, b64.toStdString());
            } else if (ptype == PacketType::IntercomOpus && !payload.empty()) {
                IntercomEngine::instance().handle_incoming_packet(
                    payload.data(), payload.size(), QHostAddress::LocalHost, DEFAULT_INTERCOM_PORT);
            }
        }

        {
            std::lock_guard<std::mutex> lk(s->sock_mu);
            s->active_sock = INVALID_SOCKET;
        }
        {
            std::lock_guard<std::mutex> dlk(s->dec_mu);
            delete s->video_dec;
            s->video_dec = nullptr;
            s->active_codec = AV_CODEC_ID_NONE;
        }
        net_close(sock);
        os_sleep_ms(500);
    }
}

static const char* sc_get_name(void*) {
    return "StudioCam Camera (iPhone / Android)";
}

static void sc_update(void* data, obs_data_t* settings) {
    auto* s = static_cast<StudioCamSource*>(data);
    const std::string device_id = obs_data_get_string(settings, "device_id");
    const std::string wifi_ip = obs_data_get_string(settings, "wifi_ip");
    const int media_port = static_cast<int>(obs_data_get_int(settings, "media_port"));
    const char* raw_sname = obs_source_get_name(s->source);
    const std::string sname = raw_sname ? raw_sname : "";

    bool target_changed = false;
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        target_changed = s->device_id != device_id || s->wifi_ip != wifi_ip || s->media_port != media_port;
        s->device_id = device_id;
        s->wifi_ip = wifi_ip;
        s->media_port = media_port;
        if (target_changed) {
            s->bound_device_id = is_explicit_id(device_id) ? device_id : "";
            s->usb_serial.clear();
        }
    }
    if (target_changed) {
        s->target_gen++;
        hang_up(s);
        // Not while creating: a duplicate name still belongs to the other source then
        if (s->rx_thread.joinable()) CameraHub::instance().unbind_source(sname);
    }

    s->use_hw = obs_data_get_bool(settings, "use_hw");
    s->enable_audio = obs_data_get_bool(settings, "enable_audio");
    bool next_activated = obs_data_get_bool(settings, "activated");
    s->activated = next_activated;
    if (!next_activated) {
        s->video_paused.store(true);
        obs_source_output_video2(s->source, nullptr);
        hang_up(s);
    } else {
        s->video_paused.store(false);
    }

    // Link by IP right away when we can, otherwise the phone identifies itself once connected
    const std::string ip = strip_v4_prefix(wifi_ip);
    const auto cams = CameraHub::instance().cameras();
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        if (s->bound_device_id.empty() && !ip.empty() && !is_loopback_ip(ip)) {
            for (const auto& rec : cams) {
                if (strip_v4_prefix(rec.peer_ip) == ip) {
                    s->bound_device_id = rec.device_id;
                    break;
                }
            }
        }
    }
    link_to_phone(s);
}

static void sc_rename_cb(void* param, calldata_t* data) {
    auto* s = static_cast<StudioCamSource*>(param);
    const char* prev_name = calldata_string(data, "prev_name");
    const char* new_name = calldata_string(data, "new_name");
    if (prev_name && prev_name[0]) {
        CameraHub::instance().unbind_source(prev_name);
    }
    if (!s || !new_name) return;
    std::string dev;
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        dev = !s->bound_device_id.empty() ? s->bound_device_id : s->device_id;
    }
    if (!dev.empty() && dev != "wifi" && dev != "auto") {
        CameraHub::instance().bind_device_to_source(dev, new_name);
    }
}

static void* sc_create(obs_data_t* settings, obs_source_t* source) {
    auto* s = new StudioCamSource();
    s->source = source;
    s->adbMgr.Reload();
    s->iosMgr.Reload();
    s->mdnsMgr.Reload();

    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        g_sources.push_back(s);
    }

    if (signal_handler_t* sh = obs_source_get_signal_handler(source)) {
        signal_handler_connect(sh, "rename", sc_rename_cb, s);
    }

    sc_update(s, settings);
    obs_source_set_async_decoupled(source, true);
    obs_source_set_async_unbuffered(source, true);
    s->tx_thread = std::thread(tx_loop, s);
    s->decode_thread = std::thread(decode_loop, s);
    s->rx_thread = std::thread(rx_loop, s);
    return s;
}

static void sc_destroy(void* data) {
    auto* s = static_cast<StudioCamSource*>(data);
    if (const char* sname = s->source ? obs_source_get_name(s->source) : nullptr) {
        CameraHub::instance().unbind_source(sname);
    }
    if (signal_handler_t* sh = obs_source_get_signal_handler(s->source)) {
        signal_handler_disconnect(sh, "rename", sc_rename_cb, s);
    }
    s->stop_flag.store(true);
    hang_up(s);
    s->tx_cv.notify_all();
    {
        std::lock_guard<std::mutex> lk(s->dec_mu); // decode_loop may be about to wait
    }
    s->dec_cv.notify_all();
    if (s->tx_thread.joinable()) s->tx_thread.join();
    if (s->rx_thread.joinable()) s->rx_thread.join();
    if (s->decode_thread.joinable()) s->decode_thread.join();
    delete s->video_dec;
    {
        std::lock_guard<std::mutex> lk(g_sources_mu);
        g_sources.erase(std::remove(g_sources.begin(), g_sources.end(), s), g_sources.end());
    }
    delete s;
}

static obs_properties_t* sc_properties(void* data) {
    auto* s = static_cast<StudioCamSource*>(data);
    obs_properties_t* p = obs_properties_create();
    obs_property_t* list = obs_properties_add_list(p, "device_id", "Phone Device", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    obs_property_list_add_string(list, "Auto (Connected Phone / USB / Wi-Fi)", "auto");
    obs_property_list_add_string(list, "Wi-Fi (Manual IP)", "wifi");
    for (const auto& rec : CameraHub::instance().cameras()) {
        const std::string label = rec.name + " (" + (rec.peer_ip.empty() ? "USB" : rec.peer_ip) + ")";
        obs_property_list_add_string(list, label.c_str(), rec.device_id.c_str());
    }
    if (s) {
        for (const Device& d : list_devices(s, s->iosMgr)) {
            obs_property_list_add_string(list, d.model[0] ? d.model : d.serial, d.serial);
        }
        for (const Device& d : list_devices(s, s->adbMgr)) {
            obs_property_list_add_string(list, d.model[0] ? d.model : d.serial, d.serial);
        }
        for (const Device& d : list_devices(s, s->mdnsMgr)) {
            obs_property_list_add_string(list, d.model[0] ? d.model : d.serial, d.serial);
        }
    }
    obs_properties_add_button2(p, "refresh", "Refresh USB & Wi-Fi Devices", [](obs_properties_t*, obs_property_t*, void* d) -> bool {
        auto* src = static_cast<StudioCamSource*>(d);
        if (src) {
            std::lock_guard<std::mutex> lk(src->devices_mu);
            src->iosMgr.Reload();
            src->adbMgr.Reload();
            src->mdnsMgr.Reload();
        }
        return true;
    }, s);
    obs_properties_add_text(p, "wifi_ip", "Wi-Fi IP Address", OBS_TEXT_DEFAULT);
    obs_properties_add_int(p, "media_port", "Media Port", 1024, 65535, 1);
    obs_properties_add_bool(p, "use_hw", "Hardware Video Decode (VAAPI/NVDEC)");
    obs_properties_add_bool(p, "activated", "Stream Active");
    return p;
}

static void sc_defaults(obs_data_t* s) {
    obs_data_set_default_string(s, "device_id", "auto");
    obs_data_set_default_string(s, "wifi_ip", "");
    obs_data_set_default_int(s, "media_port", DEFAULT_MEDIA_PORT);
    obs_data_set_default_bool(s, "use_hw", true);
    obs_data_set_default_bool(s, "enable_audio", false);
    obs_data_set_default_bool(s, "activated", true);
}

void register_studiocam_source() {
    static struct obs_source_info info = {};
    info.id = "studiocam_obs";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_DO_NOT_DUPLICATE | OBS_SOURCE_ASYNC_VIDEO;
    info.get_name = sc_get_name;
    info.create = sc_create;
    info.destroy = sc_destroy;
    info.update = sc_update;
    info.icon_type = OBS_ICON_TYPE_CAMERA;
    info.get_defaults = sc_defaults;
    info.get_properties = sc_properties;
    obs_register_source(&info);
}

} // namespace studiocam
