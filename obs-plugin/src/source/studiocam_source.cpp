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
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace studiocam {

struct StudioCamSource {
    obs_source_t* source = nullptr;
    AdbMgr adbMgr;
    USBMux iosMgr;
    MDNS mdnsMgr;

    std::string device_id;
    std::string wifi_ip = "127.0.0.1";
    int media_port = DEFAULT_MEDIA_PORT;
    bool use_hw = true;
    bool enable_audio = false;
    bool activated = true;
    std::atomic<bool> video_paused{false};

    std::atomic<bool> stop_flag{false};
    std::thread rx_thread;
    std::thread decode_thread;

    std::mutex sock_mu;
    socket_t active_sock = INVALID_SOCKET;
    std::deque<std::vector<uint8_t>> high_prio_tx;

    std::mutex dec_mu;
    FFMpegDecoder* video_dec = nullptr;
    AVCodecID active_codec = AV_CODEC_ID_NONE;
    struct obs_source_frame2 obs_frame = {};
};

static std::mutex g_sources_mu;
static std::vector<StudioCamSource*> g_sources;

static std::string strip_v4_prefix(const std::string& ip) {
    const std::string pfx = "::ffff:";
    if (ip.rfind(pfx, 0) == 0) return ip.substr(pfx.size());
    return ip;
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

        bool matches = (!sname.empty() && sname == source_name) ||
                       (!device_id.empty() && src->device_id == device_id) ||
                       (!norm_peer.empty() && !norm_src_ip.empty() && norm_src_ip == norm_peer);
        if (!matches) continue;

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
            std::lock_guard<std::mutex> slk(src->sock_mu);
            if (src->active_sock != INVALID_SOCKET) {
                net_close(src->active_sock);
                src->active_sock = INVALID_SOCKET;
            }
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
        if (target_cam_id != 0 && !src->device_id.empty()) {
            CameraRecord rec;
            if (CameraHub::instance().find_camera_by_device(src->device_id, rec)) {
                if (rec.cam_id != target_cam_id) continue;
            }
        }
        std::lock_guard<std::mutex> slk(src->sock_mu);
        if (src->active_sock != INVALID_SOCKET) {
            // Send immediately over USB/TCP ahead of any background traffic
            net_send_all(src->active_sock, wrapped.data(), wrapped.size());
        }
    }
}

static socket_t connect_source_socket(StudioCamSource* s) {
    const std::string& id = s->device_id;
    const uint16_t port = static_cast<uint16_t>(s->media_port);

    if (id == "auto") {
        // 1. Try connected CameraHub cameras first (USB or Wi-Fi)
        for (const auto& rec : CameraHub::instance().cameras()) {
            const std::string ip = strip_v4_prefix(rec.peer_ip);
            if (!ip.empty() && ip != "127.0.0.1") {
                socket_t sock = net_connect(ip.c_str(), port);
                if (sock != INVALID_SOCKET) {
                    const char* sname = obs_source_get_name(s->source);
                    if (sname && sname[0]) {
                        CameraHub::instance().bind_device_to_source(rec.device_id, sname);
                    }
                    return sock;
                }
            }
        }
        // 2. Try local USB forward (127.0.0.1)
        socket_t local = net_connect("127.0.0.1", port);
        if (local != INVALID_SOCKET) return local;
        // 3. Fallback to configured Wi-Fi IP if explicitly set
        if (!s->wifi_ip.empty() && s->wifi_ip != "127.0.0.1") {
            return net_connect(s->wifi_ip.c_str(), port);
        }
        return INVALID_SOCKET;
    }

    if (id.empty() || id == "wifi") {
        if (!s->wifi_ip.empty()) {
            socket_t sock = net_connect(s->wifi_ip.c_str(), port);
            if (sock != INVALID_SOCKET) return sock;
        }
        // Convenience fallback: if left at default localhost with no USB tunnel,
        // connect automatically to the first camera registered in CameraHub.
        if (s->wifi_ip.empty() || s->wifi_ip == "127.0.0.1") {
            for (const auto& rec : CameraHub::instance().cameras()) {
                const std::string ip = strip_v4_prefix(rec.peer_ip);
                if (!ip.empty() && ip != "127.0.0.1") {
                    socket_t sock = net_connect(ip.c_str(), port);
                    if (sock != INVALID_SOCKET) {
                        const char* sname = obs_source_get_name(s->source);
                        if (sname && sname[0]) {
                            CameraHub::instance().bind_device_to_source(rec.device_id, sname);
                        }
                        return sock;
                    }
                }
            }
        }
        return INVALID_SOCKET;
    }

    // Check Android ADB
    s->adbMgr.ResetIter();
    while (Device* dev = s->adbMgr.NextDevice()) {
        if (id == dev->serial) {
            int local_port = 47480 + (s->media_port % 100);
            if (s->adbMgr.AddForward(dev, local_port, s->media_port)) {
                socket_t sock = net_connect("127.0.0.1", static_cast<uint16_t>(local_port));
                if (sock != INVALID_SOCKET) return sock;
            }
        }
    }

    // Check Apple usbmuxd
    s->iosMgr.ResetIter();
    while (Device* dev = s->iosMgr.NextDevice()) {
        if (id == dev->serial) {
            int iproxy_port = 0;
            socket_t sock = s->iosMgr.Connect(dev, s->media_port, &iproxy_port);
            if (sock != INVALID_SOCKET) return sock;
        }
    }

    // Check CameraHub live peer IP (tracks DHCP IP changes automatically)
    {
        CameraRecord rec;
        if (CameraHub::instance().find_camera_by_device(id, rec)) {
            const std::string ip = strip_v4_prefix(rec.peer_ip);
            if (!ip.empty()) {
                socket_t sock = net_connect(ip.c_str(), port);
                if (sock != INVALID_SOCKET) return sock;
            }
        }
    }

    // Check mDNS Wi-Fi
    s->mdnsMgr.ResetIter();
    while (Device* dev = s->mdnsMgr.NextDevice()) {
        if (id == dev->serial && dev->address[0] != '\0') {
            return net_connect(dev->address, port);
        }
    }

    if (!s->wifi_ip.empty()) {
        return net_connect(s->wifi_ip.c_str(), port);
    }
    return INVALID_SOCKET;
}

static void decode_loop(StudioCamSource* s) {
    while (!s->stop_flag.load()) {
        DataPacket* pkt = nullptr;
        FFMpegDecoder* dec = nullptr;
        {
            std::lock_guard<std::mutex> dlk(s->dec_mu);
            dec = s->video_dec;
            if (dec && dec->ready) {
                pkt = dec->decodeQueue.next_item();
            }
        }
        if (!pkt || !dec) {
            os_sleep_ms(3);
            continue;
        }
        bool got_output = false;
        {
            std::lock_guard<std::mutex> dlk(s->dec_mu);
            if (s->video_dec == dec && dec->ready) {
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
        if (!s->activated || s->video_paused.load()) {
            os_sleep_ms(50);
            continue;
        }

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

            auto ptype = static_cast<PacketType>(hdr.type);
            if (ptype == PacketType::VideoNal && !payload.empty()) {
                AVCodecID want_codec = AV_CODEC_ID_H264;
                uint8_t codec_bits = hdr.flags & 0x0F;
                if (codec_bits == FLAG_CODEC_HEVC) want_codec = AV_CODEC_ID_HEVC;
                else if (codec_bits == FLAG_CODEC_MJPEG) want_codec = AV_CODEC_ID_MJPEG;

                std::lock_guard<std::mutex> dlk(s->dec_mu);
                if (!s->video_dec || s->active_codec != want_codec) {
                    delete s->video_dec;
                    s->video_dec = new FFMpegDecoder();
                    s->active_codec = want_codec;
                    std::memset(&s->obs_frame, 0, sizeof(s->obs_frame));
                    if (s->video_dec->init(nullptr, want_codec, s->use_hw && want_codec != AV_CODEC_ID_MJPEG) < 0) {
                        blog(LOG_WARNING, "[StudioCam] Failed to init FFmpeg decoder for codec %d", static_cast<int>(want_codec));
                        delete s->video_dec;
                        s->video_dec = nullptr;
                        continue;
                    }
                }

                DataPacket* dp = s->video_dec->pull_empty_packet(payload.size());
                if (dp) {
                    std::memcpy(dp->data, payload.data(), payload.size());
                    dp->used = payload.size();
                    dp->pts = os_gettime_ns();
                    s->video_dec->push_ready_packet(dp);
                    if (!logged_first_video) {
                        logged_first_video = true;
                        blog(LOG_INFO, "[StudioCam] Receiving video stream (%zu bytes)", payload.size());
                    }
                }
            } else if (ptype == PacketType::AudioCam && !payload.empty()) {
                // Intentionally ignored: phone audio is not routed into OBS Audio Mixer
                continue;
            } else if (ptype == PacketType::KeepAlive) {
                continue;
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
    s->device_id = obs_data_get_string(settings, "device_id");
    s->wifi_ip = obs_data_get_string(settings, "wifi_ip");
    s->media_port = static_cast<int>(obs_data_get_int(settings, "media_port"));
    s->use_hw = obs_data_get_bool(settings, "use_hw");
    s->enable_audio = obs_data_get_bool(settings, "enable_audio");
    bool next_activated = obs_data_get_bool(settings, "activated");
    s->activated = next_activated;
    if (!next_activated) {
        s->video_paused.store(true);
        obs_source_output_video2(s->source, nullptr);
        std::lock_guard<std::mutex> slk(s->sock_mu);
        if (s->active_sock != INVALID_SOCKET) {
            net_close(s->active_sock);
            s->active_sock = INVALID_SOCKET;
        }
    } else {
        s->video_paused.store(false);
    }

    const char* sname = obs_source_get_name(s->source);
    if (!s->device_id.empty() && s->device_id != "wifi" && s->device_id != "auto" && sname) {
        CameraHub::instance().bind_device_to_source(s->device_id, sname);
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

    sc_update(s, settings);
    obs_source_set_async_decoupled(source, true);
    obs_source_set_async_unbuffered(source, true);
    s->decode_thread = std::thread(decode_loop, s);
    s->rx_thread = std::thread(rx_loop, s);
    return s;
}

static void sc_destroy(void* data) {
    auto* s = static_cast<StudioCamSource*>(data);
    s->stop_flag.store(true);
    {
        std::lock_guard<std::mutex> lk(s->sock_mu);
        if (s->active_sock != INVALID_SOCKET) {
            net_close(s->active_sock);
            s->active_sock = INVALID_SOCKET;
        }
    }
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
    obs_property_list_add_string(list, "Auto (First Connected StudioCam)", "auto");
    for (const auto& rec : CameraHub::instance().cameras()) {
        const std::string ip = strip_v4_prefix(rec.peer_ip);
        std::string label = "#" + std::to_string(rec.cam_id) + " " + rec.name;
        if (!ip.empty()) label += " (" + ip + ")";
        obs_property_list_add_string(list, label.c_str(), rec.device_id.c_str());
    }
    obs_property_list_add_string(list, "Wi-Fi (Manual IP)", "wifi");
    if (s) {
        s->iosMgr.ResetIter();
        while (Device* d = s->iosMgr.NextDevice()) {
            obs_property_list_add_string(list, d->model[0] ? d->model : d->serial, d->serial);
        }
        s->adbMgr.ResetIter();
        while (Device* d = s->adbMgr.NextDevice()) {
            obs_property_list_add_string(list, d->model[0] ? d->model : d->serial, d->serial);
        }
        s->mdnsMgr.ResetIter();
        while (Device* d = s->mdnsMgr.NextDevice()) {
            obs_property_list_add_string(list, d->model[0] ? d->model : d->serial, d->serial);
        }
    }
    obs_properties_add_button2(p, "refresh", "Refresh USB & Wi-Fi Devices", [](obs_properties_t*, obs_property_t*, void* d) -> bool {
        auto* src = static_cast<StudioCamSource*>(d);
        if (src) {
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
    obs_data_set_default_string(s, "wifi_ip", "127.0.0.1");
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
