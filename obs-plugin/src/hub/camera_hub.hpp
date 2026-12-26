#pragma once

#include "tally_engine.hpp"
#include <obs.h>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUdpSocket>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace studiocam {

struct CustomSceneSlot {
    std::string label;
    std::string scene;
    std::string mode = "program_or_cut"; // "program_or_cut" | "preview_only"
};

struct CameraRecord {
    uint32_t cam_id = 0;
    std::string device_id;
    std::string name;
    std::string source_name;
    std::string os;
    std::string transport;
    std::string peer_ip;
    uint16_t intercom_udp_port = 47472;
    int battery_pct = -1;
    std::string thermal = "nominal";
    bool headset_connected = false;
    bool video_paused = false;
    std::string intercom_mode = "ifb_one_way";
    std::vector<std::string> lenses;
    std::string last_cue;
    std::string last_ack;
    std::string thumb_b64;
    QJsonObject last_cam_settings;
};

using VirtualSendFn = std::function<void(const QJsonObject&)>;
using VirtualCloseFn = std::function<void(bool force)>; // force = drop now, don't wait to flush

struct ClientConn {
    uint64_t conn_id = 0;
    QTcpSocket* sock = nullptr;
    bool is_websocket = false;
    bool ws_handshake_done = false;
    bool authenticated = false;
    std::string role; // "camera" | "director" | "untrusted"
    std::string device_id;
    std::string virtual_peer_ip;
    uint32_t cam_id = 0;
    int64_t last_rx_ms = 0;
    QByteArray rx_buf;
    VirtualSendFn virtual_send;
    VirtualCloseFn virtual_close;
};

class CameraHub : public QObject {
    Q_OBJECT
public:
    static CameraHub& instance();

    bool start(uint16_t port = 47471);
    void stop();

    void load_config();
    void save_config();

    void set_director_pin(const std::string& pin);
    std::string director_pin() const;
    std::string regenerate_director_pin();
    void set_require_pin(bool req) { require_pin_ = req; }
    bool require_pin() const { return require_pin_; }
    void bind_device_to_source(const std::string& device_id, const std::string& source_name);
    void unbind_source(const std::string& source_name);
    void update_preview_thumb(const std::string& source_name, const std::string& jpeg_b64);

    // Virtual / Browser WebSocket client bridge (shares exact PIN auth, tally & roster)
    uint64_t add_virtual_client(const std::string& peer_ip, VirtualSendFn send_fn, VirtualCloseFn close_fn);
    void process_virtual_json(uint64_t conn_id, const QJsonObject& obj);
    void remove_virtual_client(uint64_t conn_id);

    // Custom scenes & pause policy configured in OBS Dock
    void set_custom_scenes(const std::vector<CustomSceneSlot>& scene_slots);
    std::vector<CustomSceneSlot> custom_scenes() const;
    void set_allow_mobile_scene_switch(bool allow);
    bool allow_mobile_scene_switch() const;
    void set_pause_policy(const std::string& action, const std::string& fallback_scene);
    std::string pause_action() const;
    std::string pause_fallback_scene() const;

    // Persistent OBS Dock intercom preferences
    void set_audio_prefs(const std::string& mic_desc, const std::string& ear_desc, int gain_x10, int gate_x1000);
    std::string pref_mic_desc() const;
    std::string pref_ear_desc() const;
    int pref_gain_x10() const;
    int pref_gate_x1000() const;

    // Commands from OBS Dock or Director
    void send_cam_settings(const std::string& device_id, const QJsonObject& params);
    void send_director_cue(const std::string& device_id, const std::string& from, const std::string& cue, bool ptt_active);
    void broadcast_roster();
    void push_tally_snapshot(const TallySnapshot& snap);

    // Scene the operator is working on: preview in Studio Mode, so nothing pops up on air.
    // Caller releases it.
    static obs_source_t* editing_scene();

    void release_all_hidden_items();

    std::vector<CameraRecord> cameras() const;
    bool find_camera_by_id(uint32_t cam_id, CameraRecord& out) const;
    bool find_camera_by_device(const std::string& device_id, CameraRecord& out) const;

signals:
    void rosterUpdated();
    void cueAcknowledged(const QString& deviceId, const QString& cue);
    void directorPttStateChanged(bool active, uint32_t targetCamId, const QString& from);
    void cameraPauseChanged(const QString& deviceName, bool paused);

private slots:
    void onNewConnection();
    void onSocketReadyRead();
    void onSocketDisconnected();

private:
    CameraHub() = default;
    ~CameraHub() override = default;

    void handle_ws_upgrade(ClientConn& c, bool& should_close);
    void handle_json_message(ClientConn& c, const QJsonObject& obj, std::vector<VirtualCloseFn>& close_after_unlock);
    void send_json_to(ClientConn& c, const QJsonObject& obj);
    void send_tally_to_camera(ClientConn& c, const CameraRecord& rec, const TallySnapshot& snap);
    SourceTally resolve_tally_locked(const CameraRecord& rec, const TallySnapshot& snap) const;
    void execute_obs_cmd(const QJsonObject& obj);
    void apply_pause_in_obs(const std::string& device_id, const std::string& source_name, bool paused);
    void release_hidden_items_for(const std::string& device_id);
    void drop_silent_clients();
    uint32_t assign_cam_id(const std::string& device_id);

    QTcpServer* server_ = nullptr;
    QUdpSocket* beacon_sock_ = nullptr;
    QTimer* beacon_timer_ = nullptr;
    uint16_t hub_port_ = 47471;
    mutable std::mutex mu_;
    std::unordered_map<uint64_t, ClientConn> conns_;
    std::unordered_map<QTcpSocket*, uint64_t> sock_to_id_;
    uint64_t next_conn_id_ = 1;
    std::unordered_map<std::string, CameraRecord> cameras_;
    std::unordered_map<std::string, std::string> source_to_device_;
    std::unordered_map<std::string, uint32_t> id_map_;
    std::unordered_map<std::string, std::vector<obs_sceneitem_t*>> hidden_items_by_dev_;
    std::unordered_map<std::string, std::string> pre_pause_scene_by_dev_;

    std::vector<CustomSceneSlot> custom_scenes_;
    bool allow_mobile_scene_switch_ = false; // Safe default: cameraman cannot switch live (#15)
    std::string pause_action_ = "deactivate_hide"; // "deactivate_hide" | "switch_fallback_scene"
    std::string pause_fallback_scene_;
    std::string pref_mic_desc_;
    std::string pref_ear_desc_;
    int pref_gain_x10_ = 12;
    int pref_gate_x1000_ = 8;

    int64_t last_heartbeat_ms_ = 0;
    uint32_t next_cam_id_ = 1;
    std::string director_pin_;
    bool require_pin_ = true;
};

} // namespace studiocam
