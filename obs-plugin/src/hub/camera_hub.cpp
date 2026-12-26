#include "camera_hub.hpp"
#include "../effects/studiocam_filter.hpp"
#include "../source/studiocam_source.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonDocument>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QThread>
#include <obs.h>
#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/bmem.h>

namespace studiocam {

namespace {

constexpr int64_t CLIENT_TIMEOUT_MS = 8000; // clients answer our 2s ping
constexpr qsizetype MAX_CONTROL_MSG = 1 << 20; // control traffic is small JSON

QByteArray make_ws_frame(const QByteArray& payload) {
    QByteArray out;
    out.append(static_cast<char>(0x81)); // FIN + Text frame
    const qsizetype len = payload.size();
    if (len < 126) {
        out.append(static_cast<char>(len));
    } else if (len <= 0xFFFF) {
        out.append(static_cast<char>(126));
        out.append(static_cast<char>((len >> 8) & 0xFF));
        out.append(static_cast<char>(len & 0xFF));
    } else {
        out.append(static_cast<char>(127));
        for (int i = 7; i >= 0; --i) {
            out.append(static_cast<char>((static_cast<uint64_t>(len) >> (i * 8)) & 0xFF));
        }
    }
    out.append(payload);
    return out;
}

} // namespace

CameraHub& CameraHub::instance() {
    static CameraHub inst;
    return inst;
}

bool CameraHub::start(uint16_t port) {
    if (server_) return true;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (director_pin_.empty()) {
            const int code = QRandomGenerator::global()->bounded(100000, 1000000);
            director_pin_ = std::to_string(code);
        }
    }
    hub_port_ = port;
    server_ = new QTcpServer(this);
    connect(server_, &QTcpServer::newConnection, this, &CameraHub::onNewConnection);
    if (!server_->listen(QHostAddress::Any, port)) {
        blog(LOG_WARNING, "[StudioCam] CameraHub failed to listen on port %u: %s",
             port, server_->errorString().toUtf8().constData());
        delete server_;
        server_ = nullptr;
        return false;
    }

    // UDP Auto-Discovery Beacon + Hub Heartbeat on port 47473 / 47471
    beacon_sock_ = new QUdpSocket(this);
    beacon_sock_->bind(QHostAddress::AnyIPv4, 47473, QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint);
    connect(beacon_sock_, &QUdpSocket::readyRead, this, [this]() {
        while (beacon_sock_ && beacon_sock_->hasPendingDatagrams()) {
            QByteArray dg;
            dg.resize(static_cast<qsizetype>(beacon_sock_->pendingDatagramSize()));
            QHostAddress sender;
            quint16 sport = 0;
            beacon_sock_->readDatagram(dg.data(), dg.size(), &sender, &sport);
            if (dg.contains("STUDIOCAM_DISCOVER")) {
                QJsonObject resp;
                resp["type"] = "hub_beacon";
                resp["port"] = static_cast<int>(hub_port_);
                resp["intercomPort"] = 47472;
                resp["hostName"] = QHostInfo::localHostName();
                resp["authRequired"] = true;
                beacon_sock_->writeDatagram(QJsonDocument(resp).toJson(QJsonDocument::Compact), sender, sport);
            }
        }
    });
    beacon_timer_ = new QTimer(this);
    connect(beacon_timer_, &QTimer::timeout, this, [this]() {
        if (beacon_sock_) {
            QJsonObject resp;
            resp["type"] = "hub_beacon";
            resp["port"] = static_cast<int>(hub_port_);
            resp["intercomPort"] = 47472;
            resp["hostName"] = QHostInfo::localHostName();
            resp["authRequired"] = true;
            beacon_sock_->writeDatagram(QJsonDocument(resp).toJson(QJsonDocument::Compact), QHostAddress::Broadcast, 47473);
        }
        drop_silent_clients();
        // Periodic heartbeat ping so phones immediately detect dead OBS links (#9)
        QJsonObject hb;
        hb["type"] = "ping";
        hb["ts"] = QDateTime::currentMSecsSinceEpoch();
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& kv : conns_) {
            if (kv.second.authenticated) {
                send_json_to(kv.second, hb);
            }
        }
    });
    beacon_timer_->start(2000);

    blog(LOG_INFO, "[StudioCam] CameraHub listening on 0.0.0.0:%u (WS + JSON TCP + Discovery :47473)", port);
    return true;
}

void CameraHub::drop_silent_clients() {
    const int64_t now = QDateTime::currentMSecsSinceEpoch();
    const bool obs_was_stalled = last_heartbeat_ms_ != 0 && now - last_heartbeat_ms_ > 4000;
    last_heartbeat_ms_ = now;

    std::vector<QTcpSocket*> dead_socks;
    std::vector<VirtualCloseFn> dead_virtual;
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& kv : conns_) {
            ClientConn& c = kv.second;
            if (obs_was_stalled) c.last_rx_ms = now; // OBS hung, not the phones; their data is still queued
            if (now - c.last_rx_ms <= CLIENT_TIMEOUT_MS) continue;
            blog(LOG_INFO, "[StudioCam] '%s' stopped responding, dropping it", c.device_id.c_str());
            if (c.sock) dead_socks.push_back(c.sock);
            else if (c.virtual_close) dead_virtual.push_back(c.virtual_close);
        }
    }
    for (QTcpSocket* s : dead_socks) s->abort();
    for (const auto& fn : dead_virtual) fn(true);
}

void CameraHub::stop() {
    if (beacon_timer_) {
        beacon_timer_->stop();
        delete beacon_timer_;
        beacon_timer_ = nullptr;
    }
    if (beacon_sock_) {
        beacon_sock_->close();
        delete beacon_sock_;
        beacon_sock_ = nullptr;
    }
    if (!server_) return;
    // Close & delete client sockets BEFORE deleting server_ to prevent QObject child UAF (#13)
    std::vector<QTcpSocket*> socks;
    std::vector<VirtualCloseFn> vcloses;
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& kv : conns_) {
            if (kv.second.sock) socks.push_back(kv.second.sock);
            else if (kv.second.virtual_close) vcloses.push_back(kv.second.virtual_close);
        }
        conns_.clear();
        sock_to_id_.clear();
        cameras_.clear();
    }
    for (QTcpSocket* s : socks) {
        s->disconnect(this);
        s->abort();
        delete s;
    }
    for (const auto& vc : vcloses) {
        vc(true);
    }
    server_->close();
    delete server_;
    server_ = nullptr;
    release_all_hidden_items();
}

void CameraHub::load_config() {
    char* raw_path = obs_module_config_path("studiocam_config.json");
    if (!raw_path) return;
    QString path = QString::fromUtf8(raw_path);
    bfree(raw_path);

    QFile f(path);
    bool need_save = false;
    if (!f.open(QIODevice::ReadOnly)) {
        const int code = QRandomGenerator::global()->bounded(100000, 1000000);
        {
            std::lock_guard<std::mutex> lk(mu_);
            director_pin_ = std::to_string(code);
        }
        save_config();
        return;
    }
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;

    QJsonObject root = doc.object();
    {
        std::lock_guard<std::mutex> lk(mu_);
        allow_mobile_scene_switch_ = root.value("allowMobileSceneSwitch").toBool(false);
        pause_action_ = root.value("pauseAction").toString("deactivate_hide").toStdString();
        pause_fallback_scene_ = root.value("pauseFallbackScene").toString().toStdString();
        pref_mic_desc_ = root.value("prefMicDesc").toString().toStdString();
        pref_ear_desc_ = root.value("prefEarDesc").toString().toStdString();
        pref_gain_x10_ = root.value("prefGainX10").toInt(12);
        pref_gate_x1000_ = root.value("prefGateX1000").toInt(8);
        director_pin_ = root.value("directorPin").toString().toStdString();
        if (director_pin_.empty()) {
            const int code = QRandomGenerator::global()->bounded(100000, 1000000);
            director_pin_ = std::to_string(code);
            need_save = true;
        }
        custom_scenes_.clear();
        for (const QJsonValue& v : root.value("customScenes").toArray()) {
            QJsonObject o = v.toObject();
            CustomSceneSlot slot;
            slot.label = o.value("label").toString().toStdString();
            slot.scene = o.value("scene").toString().toStdString();
            slot.mode = o.value("mode").toString("program_or_cut").toStdString();
            if (!slot.scene.empty()) {
                if (slot.label.empty()) slot.label = slot.scene;
                custom_scenes_.push_back(slot);
            }
        }
    }
    if (need_save) save_config();
}

void CameraHub::save_config() {
    char* raw_path = obs_module_config_path("studiocam_config.json");
    if (!raw_path) return;
    QString path = QString::fromUtf8(raw_path);
    bfree(raw_path);

    QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());

    QJsonObject root;
    {
        std::lock_guard<std::mutex> lk(mu_);
        root["allowMobileSceneSwitch"] = allow_mobile_scene_switch_;
        root["pauseAction"] = QString::fromStdString(pause_action_);
        root["pauseFallbackScene"] = QString::fromStdString(pause_fallback_scene_);
        root["prefMicDesc"] = QString::fromStdString(pref_mic_desc_);
        root["prefEarDesc"] = QString::fromStdString(pref_ear_desc_);
        root["prefGainX10"] = pref_gain_x10_;
        root["prefGateX1000"] = pref_gate_x1000_;
        root["directorPin"] = QString::fromStdString(director_pin_);
        QJsonArray arr;
        for (const auto& s : custom_scenes_) {
            QJsonObject o;
            o["label"] = QString::fromStdString(s.label);
            o["scene"] = QString::fromStdString(s.scene);
            o["mode"] = QString::fromStdString(s.mode);
            arr.append(o);
        }
        root["customScenes"] = arr;
    }

    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    }
}

void CameraHub::set_custom_scenes(const std::vector<CustomSceneSlot>& scene_slots) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        custom_scenes_ = scene_slots;
    }
    save_config();
    broadcast_roster();
}

std::vector<CustomSceneSlot> CameraHub::custom_scenes() const {
    std::lock_guard<std::mutex> lk(mu_);
    return custom_scenes_;
}

void CameraHub::set_allow_mobile_scene_switch(bool allow) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        allow_mobile_scene_switch_ = allow;
    }
    save_config();
    broadcast_roster();
}

bool CameraHub::allow_mobile_scene_switch() const {
    std::lock_guard<std::mutex> lk(mu_);
    return allow_mobile_scene_switch_;
}

void CameraHub::set_pause_policy(const std::string& action, const std::string& fallback_scene) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        pause_action_ = action;
        pause_fallback_scene_ = fallback_scene;
    }
    save_config();
    broadcast_roster();
}

std::string CameraHub::pause_action() const {
    std::lock_guard<std::mutex> lk(mu_);
    return pause_action_;
}

std::string CameraHub::pause_fallback_scene() const {
    std::lock_guard<std::mutex> lk(mu_);
    return pause_fallback_scene_;
}

void CameraHub::set_audio_prefs(const std::string& mic_desc, const std::string& ear_desc, int gain_x10, int gate_x1000) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        pref_mic_desc_ = mic_desc;
        pref_ear_desc_ = ear_desc;
        pref_gain_x10_ = gain_x10;
        pref_gate_x1000_ = gate_x1000;
    }
    save_config();
}

std::string CameraHub::pref_mic_desc() const {
    std::lock_guard<std::mutex> lk(mu_);
    return pref_mic_desc_;
}

std::string CameraHub::pref_ear_desc() const {
    std::lock_guard<std::mutex> lk(mu_);
    return pref_ear_desc_;
}

int CameraHub::pref_gain_x10() const {
    std::lock_guard<std::mutex> lk(mu_);
    return pref_gain_x10_;
}

int CameraHub::pref_gate_x1000() const {
    std::lock_guard<std::mutex> lk(mu_);
    return pref_gate_x1000_;
}

void CameraHub::set_director_pin(const std::string& pin) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        director_pin_ = pin;
    }
    save_config();
}

std::string CameraHub::director_pin() const {
    std::lock_guard<std::mutex> lk(mu_);
    return director_pin_;
}

std::string CameraHub::regenerate_director_pin() {
    const int code = QRandomGenerator::global()->bounded(100000, 1000000);
    std::string next = std::to_string(code);
    {
        std::lock_guard<std::mutex> lk(mu_);
        director_pin_ = next;
    }
    save_config();
    return next;
}

uint32_t CameraHub::assign_cam_id(const std::string& device_id) {
    auto it = id_map_.find(device_id);
    if (it != id_map_.end()) return it->second;
    uint32_t id = next_cam_id_++;
    id_map_[device_id] = id;
    return id;
}

void CameraHub::onNewConnection() {
    while (server_ && server_->hasPendingConnections()) {
        QTcpSocket* sock = server_->nextPendingConnection();
        connect(sock, &QTcpSocket::readyRead, this, &CameraHub::onSocketReadyRead);
        connect(sock, &QTcpSocket::disconnected, this, &CameraHub::onSocketDisconnected);
        std::lock_guard<std::mutex> lk(mu_);
        uint64_t cid = next_conn_id_++;
        ClientConn c;
        c.conn_id = cid;
        c.sock = sock;
        c.last_rx_ms = QDateTime::currentMSecsSinceEpoch();
        conns_[cid] = std::move(c);
        sock_to_id_[sock] = cid;
    }
}

void CameraHub::onSocketDisconnected() {
    auto* sock = qobject_cast<QTcpSocket*>(sender());
    if (!sock) return;
    uint64_t cid = 0;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto sit = sock_to_id_.find(sock);
        if (sit != sock_to_id_.end()) {
            cid = sit->second;
            sock_to_id_.erase(sit);
        }
    }
    sock->deleteLater();
    if (cid != 0) {
        remove_virtual_client(cid);
    }
}

uint64_t CameraHub::add_virtual_client(const std::string& peer_ip, VirtualSendFn send_fn, VirtualCloseFn close_fn) {
    std::lock_guard<std::mutex> lk(mu_);
    uint64_t cid = next_conn_id_++;
    ClientConn c;
    c.conn_id = cid;
    c.virtual_peer_ip = peer_ip;
    c.last_rx_ms = QDateTime::currentMSecsSinceEpoch();
    c.virtual_send = std::move(send_fn);
    c.virtual_close = std::move(close_fn);
    conns_[cid] = std::move(c);
    return cid;
}

void CameraHub::process_virtual_json(uint64_t conn_id, const QJsonObject& obj) {
    std::vector<VirtualCloseFn> close_after_unlock;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = conns_.find(conn_id);
        if (it != conns_.end()) {
            it->second.last_rx_ms = QDateTime::currentMSecsSinceEpoch();
            handle_json_message(it->second, obj, close_after_unlock);
        }
    }
    for (const auto& fn : close_after_unlock) {
        if (fn) fn(false);
    }
}

void CameraHub::remove_virtual_client(uint64_t conn_id) {
    std::string removed_dev;
    bool still_connected = false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = conns_.find(conn_id);
        if (it != conns_.end()) {
            removed_dev = it->second.device_id;
            if (it->second.sock) {
                sock_to_id_.erase(it->second.sock);
            }
            conns_.erase(it);
        }
        if (!removed_dev.empty()) {
            // Only remove camera if no newer socket holds this device_id (#4)
            for (const auto& kv : conns_) {
                if (kv.second.authenticated && kv.second.role == "camera" && kv.second.device_id == removed_dev) {
                    still_connected = true;
                    break;
                }
            }
            if (!still_connected) {
                cameras_.erase(removed_dev);
            }
        }
    }
    if (!removed_dev.empty() && !still_connected) {
        release_hidden_items_for(removed_dev);
        broadcast_roster();
        emit rosterUpdated();
    }
}

void CameraHub::onSocketReadyRead() {
    auto* sock = qobject_cast<QTcpSocket*>(sender());
    if (!sock) return;
    QByteArray incoming = sock->readAll();
    if (incoming.isEmpty()) return;

    std::vector<QJsonObject> parsed_msgs;
    std::vector<VirtualCloseFn> close_after_unlock;
    bool close_this_sock = false;
    uint64_t cid = 0;

    {
        std::lock_guard<std::mutex> lk(mu_);
        auto sit = sock_to_id_.find(sock);
        if (sit == sock_to_id_.end()) return;
        cid = sit->second;
        auto it = conns_.find(cid);
        if (it == conns_.end()) return;
        ClientConn& c = it->second;
        c.rx_buf.append(incoming);
        c.last_rx_ms = QDateTime::currentMSecsSinceEpoch();

        if (!c.is_websocket && !c.ws_handshake_done) {
            if (c.rx_buf.startsWith("GET ")) {
                c.is_websocket = true;
                handle_ws_upgrade(c, close_this_sock);
            }
        }

        if (c.is_websocket && !close_this_sock) {
            if (!c.ws_handshake_done) {
                handle_ws_upgrade(c, close_this_sock);
            }
            if (c.ws_handshake_done && !close_this_sock) {
                // Decode WS frames into parsed_msgs
                while (c.rx_buf.size() >= 2) {
                    const uint8_t* d = reinterpret_cast<const uint8_t*>(c.rx_buf.constData());
                    uint8_t opcode = d[0] & 0x0F;
                    bool masked = (d[1] & 0x80) != 0;
                    uint64_t plen = d[1] & 0x7F;
                    qsizetype offset = 2;
                    if (plen == 126) {
                        if (c.rx_buf.size() < 4) break;
                        plen = (static_cast<uint64_t>(d[2]) << 8) | d[3];
                        offset = 4;
                    } else if (plen == 127) {
                        if (c.rx_buf.size() < 10) break;
                        plen = 0;
                        for (int i = 0; i < 8; ++i) plen = (plen << 8) | d[2 + i];
                        offset = 10;
                    }
                    if (plen > MAX_CONTROL_MSG) {
                        close_this_sock = true;
                        break;
                    }
                    qsizetype mask_len = masked ? 4 : 0;
                    if (c.rx_buf.size() < offset + mask_len + static_cast<qsizetype>(plen)) break;

                    QByteArray payload;
                    payload.resize(static_cast<qsizetype>(plen));
                    if (masked) {
                        const uint8_t* mask = d + offset;
                        const uint8_t* src = d + offset + 4;
                        for (qsizetype i = 0; i < static_cast<qsizetype>(plen); ++i) {
                            payload[i] = static_cast<char>(src[i] ^ mask[i % 4]);
                        }
                    } else {
                        payload = c.rx_buf.mid(offset, static_cast<qsizetype>(plen));
                    }
                    c.rx_buf.remove(0, offset + mask_len + static_cast<qsizetype>(plen));

                    if (opcode == 0x8) {
                        // Never call sock->close() while mu_ is locked (#3 deadlock fix)
                        close_this_sock = true;
                        break;
                    }
                    if (opcode == 0x9) { // Ping -> Pong
                        QByteArray pong;
                        pong.append(static_cast<char>(0x8A));
                        pong.append(static_cast<char>(0x00));
                        sock->write(pong);
                        continue;
                    }
                    if (opcode == 0x1 || opcode == 0x2) {
                        QJsonDocument doc = QJsonDocument::fromJson(payload);
                        if (doc.isObject()) parsed_msgs.push_back(doc.object());
                    }
                }
            }
        } else if (!close_this_sock) {
            // Newline-delimited JSON TCP client
            int nl = -1;
            while ((nl = c.rx_buf.indexOf('\n')) >= 0) {
                QByteArray line = c.rx_buf.left(nl).trimmed();
                c.rx_buf.remove(0, nl + 1);
                if (line.isEmpty()) continue;
                QJsonDocument doc = QJsonDocument::fromJson(line);
                if (doc.isObject()) parsed_msgs.push_back(doc.object());
            }
        }
        if (c.rx_buf.size() > MAX_CONTROL_MSG + 16) close_this_sock = true;
    }

    if (close_this_sock) {
        sock->close();
        return;
    }

    for (const auto& msg : parsed_msgs) {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = conns_.find(cid);
        if (it != conns_.end()) {
            handle_json_message(it->second, msg, close_after_unlock);
        }
    }
    for (const auto& fn : close_after_unlock) {
        if (fn) fn(false);
    }
}

void CameraHub::handle_ws_upgrade(ClientConn& c, bool& should_close) {
    int end_hdr = c.rx_buf.indexOf("\r\n\r\n");
    if (end_hdr < 0) return;
    QByteArray hdr_bytes = c.rx_buf.left(end_hdr + 4);
    c.rx_buf.remove(0, end_hdr + 4);

    QString hdr_str = QString::fromUtf8(hdr_bytes);
    QString ws_key;
    for (const QString& line : hdr_str.split("\r\n")) {
        if (line.startsWith("Sec-WebSocket-Key:", Qt::CaseInsensitive)) {
            ws_key = line.mid(18).trimmed();
            break;
        }
    }
    if (ws_key.isEmpty()) {
        should_close = true;
        return;
    }

    QByteArray accept = QCryptographicHash::hash(
        (ws_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").toUtf8(),
        QCryptographicHash::Sha1).toBase64();

    QByteArray resp = "HTTP/1.1 101 Switching Protocols\r\n"
                      "Upgrade: websocket\r\n"
                      "Connection: Upgrade\r\n"
                      "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
    c.sock->write(resp);
    c.ws_handshake_done = true;
}

void CameraHub::send_json_to(ClientConn& c, const QJsonObject& obj) {
    if (c.virtual_send) {
        c.virtual_send(obj);
        return;
    }
    if (!c.sock || c.sock->state() != QAbstractSocket::ConnectedState) return;
    QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (c.is_websocket) {
        if (!c.ws_handshake_done) return;
        c.sock->write(make_ws_frame(bytes));
    } else {
        bytes.append('\n');
        c.sock->write(bytes);
    }
}

void CameraHub::handle_json_message(ClientConn& c, const QJsonObject& obj, std::vector<VirtualCloseFn>& close_after_unlock) {
    const QString type = obj.value("type").toString();

    if (type == "ping") {
        QJsonObject pong;
        pong["type"] = "pong";
        pong["ts"] = obj.value("ts");
        send_json_to(c, pong);
        return;
    }
    if (type == "pong") {
        return;
    }

    if (type == "hello") {
        const std::string pin = obj.value("pin").toString().toStdString();
        if (require_pin_ && (pin.empty() || pin != director_pin_)) {
            c.authenticated = false;
            c.role = "untrusted";
            QJsonObject err;
            err["type"] = "auth_error";
            err["reason"] = "Invalid StudioCam PIN. Check the PIN shown in OBS StudioCam Dock.";
            send_json_to(c, err);
            if (c.sock) {
                QTcpSocket* s = c.sock;
                close_after_unlock.push_back([s](bool) { if (s) s->close(); });
            } else if (c.virtual_close) {
                close_after_unlock.push_back(c.virtual_close);
            }
            return;
        }

        c.authenticated = true;
        c.role = obj.value("role").toString("camera").toStdString();
        if (c.role != "director") c.role = "camera";
        c.device_id = obj.value("deviceId").toString().toStdString();
        if (c.device_id.empty()) {
            c.device_id = QString("dev-%1").arg(c.conn_id).toStdString();
        }

        // Supersede any old lingering connection with the same deviceId (#4)
        for (auto it = conns_.begin(); it != conns_.end(); ) {
            if (it->first != c.conn_id && it->second.device_id == c.device_id) {
                if (it->second.sock) {
                    QTcpSocket* old_s = it->second.sock;
                    sock_to_id_.erase(old_s);
                    close_after_unlock.push_back([old_s](bool) { if (old_s) old_s->close(); });
                } else if (it->second.virtual_close) {
                    close_after_unlock.push_back(it->second.virtual_close);
                }
                it = conns_.erase(it);
            } else {
                ++it;
            }
        }

        if (c.role == "camera") {
            c.cam_id = assign_cam_id(c.device_id);
            CameraRecord& rec = cameras_[c.device_id];
            rec.cam_id = c.cam_id;
            rec.device_id = c.device_id;
            rec.name = obj.value("name").toString(QString("Cam %1").arg(c.cam_id)).toStdString();
            // Check explicit source binding first; avoid colliding multiple same-model phones (#5/#6)
            for (const auto& s2d : source_to_device_) {
                if (s2d.second == c.device_id) {
                    rec.source_name = s2d.first;
                    break;
                }
            }
            rec.os = obj.value("os").toString("ios").toStdString();
            rec.transport = obj.value("transport").toString("wifi").toStdString();
            if (c.sock) {
                bool ipv4_ok = false;
                quint32 ipv4 = c.sock->peerAddress().toIPv4Address(&ipv4_ok);
                rec.peer_ip = (ipv4_ok ? QHostAddress(ipv4).toString() : c.sock->peerAddress().toString()).toStdString();
            } else {
                rec.peer_ip = c.virtual_peer_ip;
            }
            rec.intercom_udp_port = static_cast<uint16_t>(obj.value("intercomUdpPort").toInt(47472));
            rec.battery_pct = obj.value("batteryPct").toInt(-1);
            rec.thermal = obj.value("thermal").toString("nominal").toStdString();
            rec.headset_connected = obj.value("headsetConnected").toBool(false);
            rec.intercom_mode = obj.value("intercomMode").toString("ifb_one_way").toStdString();
            rec.lenses.clear();
            for (const QJsonValue& v : obj.value("lenses").toArray()) {
                rec.lenses.push_back(v.toString().toStdString());
            }

            QJsonObject ack;
            ack["type"] = "hello_ack";
            ack["authenticated"] = true;
            ack["camId"] = static_cast<int>(rec.cam_id);
            ack["deviceId"] = QString::fromStdString(rec.device_id);
            ack["intercomPort"] = 47472;
            send_json_to(c, ack);

            TallySnapshot snap = TallyEngine::instance().snapshot();
            send_tally_to_camera(c, rec, snap);
        } else {
            QJsonObject ack;
            ack["type"] = "hello_ack";
            ack["authenticated"] = true;
            ack["role"] = "director";
            send_json_to(c, ack);
        }

        // Send roster immediately to directors/cameras, and notify UI
        QMetaObject::invokeMethod(this, [this]() {
            broadcast_roster();
            emit rosterUpdated();
        }, Qt::QueuedConnection);
        return;
    }

    // Require successful PIN pairing for all control/telemetry/OBS actions (#14)
    if (!c.authenticated) {
        QJsonObject err;
        err["type"] = "auth_error";
        err["reason"] = "Client is not paired. Send hello with valid StudioCam PIN first.";
        send_json_to(c, err);
        return;
    }

    if (type == "telemetry") {
        auto it = cameras_.find(c.device_id);
        if (it != cameras_.end()) {
            if (obj.contains("batteryPct")) it->second.battery_pct = obj.value("batteryPct").toInt();
            if (obj.contains("thermal")) it->second.thermal = obj.value("thermal").toString().toStdString();
            if (obj.contains("headsetConnected")) it->second.headset_connected = obj.value("headsetConnected").toBool();
            if (obj.contains("intercomMode")) it->second.intercom_mode = obj.value("intercomMode").toString().toStdString();
            bool pause_changed = false;
            bool paused_now = it->second.video_paused;
            if (obj.contains("videoPaused")) {
                bool p = obj.value("videoPaused").toBool();
                if (p != it->second.video_paused) {
                    it->second.video_paused = p;
                    paused_now = p;
                    pause_changed = true;
                }
            }
            const std::string dev_id = it->second.device_id;
            const std::string src_name = it->second.source_name.empty() ? it->second.name : it->second.source_name;
            const QString disp_name = QString::fromStdString(it->second.name);
            QMetaObject::invokeMethod(this, [this, dev_id, src_name, disp_name, pause_changed, paused_now]() {
                if (pause_changed) {
                    apply_pause_in_obs(dev_id, src_name, paused_now);
                    emit cameraPauseChanged(disp_name, paused_now);
                }
                broadcast_roster();
                emit rosterUpdated();
            }, Qt::QueuedConnection);
        }
        return;
    }

    if (type == "cam_set") {
        const std::string target = obj.value("targetDeviceId").toString().toStdString();
        auto it = cameras_.find(target);
        if (it != cameras_.end()) {
            it->second.last_cam_settings = obj;
        }
        for (auto& kv : conns_) {
            if (kv.second.role == "camera" && kv.second.device_id == target) {
                send_json_to(kv.second, obj);
            }
        }
        if (obj.contains("ptz") && it != cameras_.end()) {
            QJsonObject ptz = obj.value("ptz").toObject();
            apply_filter_ptz(
                it->second.source_name,
                static_cast<float>(ptz.value("zoom").toDouble(1.0)),
                static_cast<float>(ptz.value("panX").toDouble(0.0)),
                static_cast<float>(ptz.value("panY").toDouble(0.0)),
                ptz.value("autoFrame").toBool(false));
        }
        return;
    }

    if (type == "director_cue") {
        const std::string target = obj.value("targetDeviceId").toString().toStdString();
        const QString cue = obj.value("cue").toString();
        const QString from = obj.value("from").toString("Director");
        const bool ptt = obj.value("pttActive").toBool(false);
        uint32_t target_id = 0;

        for (auto& kv : conns_) {
            if (kv.second.role == "camera" && (target.empty() || target == "ALL" || kv.second.device_id == target)) {
                send_json_to(kv.second, obj);
                if (kv.second.device_id == target) target_id = kv.second.cam_id;
            }
        }
        auto it = cameras_.find(target);
        if (it != cameras_.end()) {
            it->second.last_cue = cue.toStdString();
            it->second.last_ack.clear();
        }
        QMetaObject::invokeMethod(this, [this, ptt, target_id, from]() {
            broadcast_roster();
            emit directorPttStateChanged(ptt, target_id, from);
        }, Qt::QueuedConnection);
        return;
    }

    if (type == "cue_ack") {
        const QString dev = obj.value("deviceId").toString(QString::fromStdString(c.device_id));
        const QString cue = obj.value("cue").toString();
        auto it = cameras_.find(dev.toStdString());
        if (it != cameras_.end()) {
            it->second.last_ack = cue.isEmpty() ? "COPY" : ("COPY: " + cue.toStdString());
        }
        for (auto& kv : conns_) {
            if (kv.second.role == "director") send_json_to(kv.second, obj);
        }
        QMetaObject::invokeMethod(this, [this, dev, cue]() {
            broadcast_roster();
            emit cueAcknowledged(dev, cue);
        }, Qt::QueuedConnection);
        return;
    }

    if (type == "obs_cmd") {
        const bool from_director = (c.authenticated && c.role == "director");
        const QString action = obj.value("action").toString();
        const std::string scene_str = obj.value("scene").toString().toStdString();

        bool allowed_custom = false;
        const bool is_preview_op = (action == "set_preview_scene");
        const bool is_live_scene_op = (action == "switch_custom_scene" ||
                                        action == "set_program_scene" ||
                                        action == "transition");
        if ((is_preview_op || is_live_scene_op) && allow_mobile_scene_switch_) {
            if (action == "transition" || custom_scenes_.empty()) {
                allowed_custom = true;
            } else {
                for (const auto& s : custom_scenes_) {
                    if (s.scene == scene_str) {
                        // Respect preview_only slot mode so cameras cannot put it live (#15)
                        if (is_live_scene_op && s.mode == "preview_only") {
                            allowed_custom = false;
                        } else {
                            allowed_custom = true;
                        }
                        break;
                    }
                }
            }
        }
        if (from_director || allowed_custom) {
            QJsonObject cmd = obj;
            QMetaObject::invokeMethod(this, [this, cmd]() {
                execute_obs_cmd(cmd);
            }, Qt::QueuedConnection);
        }
        return;
    }

    if (type == "get_roster") {
        QMetaObject::invokeMethod(this, [this]() { broadcast_roster(); }, Qt::QueuedConnection);
    }
}

obs_source_t* CameraHub::editing_scene() {
    if (obs_frontend_preview_program_mode_active()) {
        if (obs_source_t* preview = obs_frontend_get_current_preview_scene()) return preview;
    }
    return obs_frontend_get_current_scene();
}

void CameraHub::execute_obs_cmd(const QJsonObject& obj) {
    const QString action = obj.value("action").toString();
    const QString scene_name = obj.value("scene").toString();

    auto find_scene = [](const QString& target) -> obs_source_t* {
        struct obs_frontend_source_list list = {};
        obs_frontend_get_scenes(&list);
        obs_source_t* found = nullptr;
        for (size_t i = 0; i < list.sources.num; ++i) {
            obs_source_t* s = list.sources.array[i];
            if (QString::fromUtf8(obs_source_get_name(s)) == target) {
                obs_source_get_ref(s);
                found = s;
                break;
            }
        }
        obs_frontend_source_list_free(&list);
        return found;
    };

    if (action == "switch_custom_scene" && !scene_name.isEmpty()) {
        if (obs_source_t* s = find_scene(scene_name)) {
            if (obs_frontend_preview_program_mode_active()) {
                obs_frontend_set_current_preview_scene(s);
                obs_frontend_preview_program_trigger_transition();
            } else {
                obs_frontend_set_current_scene(s);
            }
            obs_source_release(s);
        }
    } else if (action == "set_program_scene" && !scene_name.isEmpty()) {
        if (obs_source_t* s = find_scene(scene_name)) {
            if (obs_frontend_preview_program_mode_active()) {
                obs_frontend_set_current_preview_scene(s);
                obs_frontend_preview_program_trigger_transition();
            } else {
                obs_frontend_set_current_scene(s);
            }
            obs_source_release(s);
        }
    } else if (action == "set_preview_scene" && !scene_name.isEmpty()) {
        if (!obs_frontend_preview_program_mode_active()) {
            obs_frontend_set_preview_program_mode(true);
        }
        if (obs_source_t* s = find_scene(scene_name)) {
            obs_frontend_set_current_preview_scene(s);
            obs_source_release(s);
        }
    } else if (action == "transition") {
        obs_frontend_preview_program_trigger_transition();
    } else if (action == "start_recording") {
        if (!obs_frontend_recording_active()) obs_frontend_recording_start();
    } else if (action == "stop_recording") {
        if (obs_frontend_recording_active()) obs_frontend_recording_stop();
    } else if (action == "start_streaming") {
        if (!obs_frontend_streaming_active()) obs_frontend_streaming_start();
    } else if (action == "stop_streaming") {
        if (obs_frontend_streaming_active()) obs_frontend_streaming_stop();
    } else if (action == "toggle_studio_mode") {
        obs_frontend_set_preview_program_mode(!obs_frontend_preview_program_mode_active());
    } else if (action == "add_camera_to_scene") {
        const std::string dev_id = obj.value("deviceId").toString().toStdString();
        CameraRecord rec;
        if (!dev_id.empty() && find_camera_by_device(dev_id, rec)) {
            obs_source_t* scene_src = editing_scene();
            obs_scene_t* scene = scene_src ? obs_scene_from_source(scene_src) : nullptr;
            if (scene) {
                std::string desired = !rec.source_name.empty()
                    ? rec.source_name
                    : ("StudioCam #" + std::to_string(rec.cam_id) + " " + rec.name);
                obs_source_t* existing = obs_get_source_by_name(desired.c_str());
                if (existing && std::string(obs_source_get_id(existing)) != "studiocam_obs") {
                    obs_source_release(existing);
                    existing = nullptr;
                    desired += " (" + dev_id.substr(0, 4) + ")";
                }
                obs_data_t* settings = obs_data_create();
                obs_data_set_string(settings, "device_id", dev_id.c_str());
                if (!rec.peer_ip.empty()) obs_data_set_string(settings, "wifi_ip", rec.peer_ip.c_str());
                obs_data_set_int(settings, "media_port", 47470);
                obs_data_set_bool(settings, "use_hw", true);
                obs_data_set_bool(settings, "activated", true);
                obs_source_t* cam_src = existing
                    ? existing
                    : obs_source_create("studiocam_obs", desired.c_str(), settings, nullptr);
                if (existing) obs_source_update(cam_src, settings);
                obs_data_release(settings);
                if (cam_src) {
                    const char* actual_name = obs_source_get_name(cam_src);
                    if (!obs_scene_find_source(scene, actual_name)) obs_scene_add(scene, cam_src);
                    obs_source_set_enabled(cam_src, true);
                    if (actual_name && actual_name[0]) bind_device_to_source(dev_id, actual_name);
                    obs_source_release(cam_src);
                }
            }
            if (scene_src) obs_source_release(scene_src);
            broadcast_roster();
            emit rosterUpdated();
        }
    }
}

void CameraHub::release_all_hidden_items() {
    std::vector<std::string> devs;
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& kv : hidden_items_by_dev_) devs.push_back(kv.first);
    }
    for (const auto& d : devs) release_hidden_items_for(d);
}

void CameraHub::release_hidden_items_for(const std::string& device_id) {
    std::vector<obs_sceneitem_t*> items;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = hidden_items_by_dev_.find(device_id);
        if (it != hidden_items_by_dev_.end()) {
            items = std::move(it->second);
            hidden_items_by_dev_.erase(it);
        }
    }
    for (obs_sceneitem_t* item : items) {
        if (item) {
            obs_sceneitem_set_visible(item, true);
            obs_sceneitem_release(item);
        }
    }
}

void CameraHub::apply_pause_in_obs(const std::string& device_id, const std::string& source_name, bool paused) {
    std::string peer_ip;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = cameras_.find(device_id);
        if (it != cameras_.end()) peer_ip = it->second.peer_ip;
    }

    std::vector<std::string> target_names = set_source_paused(device_id, source_name, peer_ip, paused);
    if (target_names.empty() && !source_name.empty()) {
        target_names.push_back(source_name);
    }

    std::string action;
    std::string fallback;
    {
        std::lock_guard<std::mutex> lk(mu_);
        action = pause_action_;
        fallback = pause_fallback_scene_;
    }

    auto find_scene_by_name = [](const std::string& target) -> obs_source_t* {
        if (target.empty()) return nullptr;
        struct obs_frontend_source_list list = {};
        obs_frontend_get_scenes(&list);
        obs_source_t* found = nullptr;
        for (size_t i = 0; i < list.sources.num; ++i) {
            obs_source_t* s = list.sources.array[i];
            const char* n = obs_source_get_name(s);
            if (n && target == n) {
                obs_source_get_ref(s);
                found = s;
                break;
            }
        }
        obs_frontend_source_list_free(&list);
        return found;
    };

    if (paused) {
        // Deactivate & hide matching visible scene items in OBS so underlying layers show cleanly
        std::vector<obs_sceneitem_t*> to_hide;
        struct obs_frontend_source_list list = {};
        obs_frontend_get_scenes(&list);

        struct CollectCtx {
            std::vector<std::string> targets;
            std::vector<obs_sceneitem_t*>* out;
            bool matches(const char* name) const {
                if (!name) return false;
                for (const auto& t : targets) {
                    if (t == name) return true;
                }
                return false;
            }
        } ctx{target_names, &to_hide};

        for (size_t i = 0; i < list.sources.num; ++i) {
            obs_scene_t* sc = obs_scene_from_source(list.sources.array[i]);
            if (!sc) continue;
            obs_scene_enum_items(sc, [](obs_scene_t*, obs_sceneitem_t* item, void* param) -> bool {
                auto* c = static_cast<CollectCtx*>(param);
                obs_source_t* src = obs_sceneitem_get_source(item);
                const char* n = src ? obs_source_get_name(src) : nullptr;
                if (c->matches(n) && obs_sceneitem_visible(item)) {
                    obs_sceneitem_addref(item);
                    c->out->push_back(item);
                } else if (obs_sceneitem_is_group(item)) {
                    obs_sceneitem_group_enum_items(item, [](obs_scene_t*, obs_sceneitem_t* sub, void* p2) -> bool {
                        auto* c2 = static_cast<CollectCtx*>(p2);
                        obs_source_t* s2 = obs_sceneitem_get_source(sub);
                        const char* n2 = s2 ? obs_source_get_name(s2) : nullptr;
                        if (c2->matches(n2) && obs_sceneitem_visible(sub)) {
                            obs_sceneitem_addref(sub);
                            c2->out->push_back(sub);
                        }
                        return true;
                    }, param);
                }
                return true;
            }, &ctx);
        }
        obs_frontend_source_list_free(&list);

        for (obs_sceneitem_t* item : to_hide) {
            obs_sceneitem_set_visible(item, false);
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto& stored = hidden_items_by_dev_[device_id];
            stored.insert(stored.end(), to_hide.begin(), to_hide.end());
        }

        if (action == "switch_fallback_scene" && !fallback.empty()) {
            obs_source_t* cur = obs_frontend_get_current_scene();
            if (cur) {
                const char* cur_name = obs_source_get_name(cur);
                if (cur_name && fallback != cur_name) {
                    std::lock_guard<std::mutex> lk(mu_);
                    pre_pause_scene_by_dev_[device_id] = cur_name;
                }
                obs_source_release(cur);
            }
            if (obs_source_t* fb = find_scene_by_name(fallback)) {
                if (obs_frontend_preview_program_mode_active()) {
                    obs_frontend_set_current_preview_scene(fb);
                    obs_frontend_preview_program_trigger_transition();
                } else {
                    obs_frontend_set_current_scene(fb);
                }
                obs_source_release(fb);
            }
        }
    } else {
        // Reactivate & restore hidden scene items on Play!
        release_hidden_items_for(device_id);
        std::string prev_scene;
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = pre_pause_scene_by_dev_.find(device_id);
            if (it != pre_pause_scene_by_dev_.end()) {
                prev_scene = it->second;
                pre_pause_scene_by_dev_.erase(it);
            }
        }
        if (action == "switch_fallback_scene" && !prev_scene.empty()) {
            if (obs_source_t* ps = find_scene_by_name(prev_scene)) {
                if (obs_frontend_preview_program_mode_active()) {
                    obs_frontend_set_current_preview_scene(ps);
                    obs_frontend_preview_program_trigger_transition();
                } else {
                    obs_frontend_set_current_scene(ps);
                }
                obs_source_release(ps);
            }
        }
    }

    TallyEngine::instance().refresh();
}

void CameraHub::bind_device_to_source(const std::string& device_id, const std::string& source_name) {
    if (device_id.empty() || source_name.empty()) return;
    {
        std::lock_guard<std::mutex> lk(mu_);
        source_to_device_[source_name] = device_id;
        // Clear any stale collision on another device claiming the same source_name (#6)
        for (auto& kv : cameras_) {
            if (kv.first != device_id && kv.second.source_name == source_name) {
                kv.second.source_name.clear();
            }
        }
        auto it = cameras_.find(device_id);
        if (it != cameras_.end()) it->second.source_name = source_name;
    }
    push_tally_snapshot(TallyEngine::instance().snapshot());
    broadcast_roster();
}

void CameraHub::unbind_source(const std::string& source_name) {
    if (source_name.empty()) return;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = source_to_device_.find(source_name);
        if (it != source_to_device_.end()) {
            const std::string dev_id = it->second;
            source_to_device_.erase(it);
            auto cit = cameras_.find(dev_id);
            if (cit != cameras_.end() && cit->second.source_name == source_name) {
                cit->second.source_name.clear();
                for (const auto& s2d : source_to_device_) {
                    if (s2d.second == dev_id) {
                        cit->second.source_name = s2d.first;
                        break;
                    }
                }
            }
            changed = true;
        }
    }
    if (changed) {
        push_tally_snapshot(TallyEngine::instance().snapshot());
        broadcast_roster();
    }
}

SourceTally CameraHub::resolve_tally_locked(const CameraRecord& rec, const TallySnapshot& snap) const {
    SourceTally best;
    best.state = TallyState::Standby;

    auto consider = [&](const std::string& src_name) {
        if (src_name.empty()) return;
        auto it = snap.sources.find(src_name);
        if (it == snap.sources.end()) return;
        const SourceTally& cand = it->second;
        if (cand.in_program) best.in_program = true;
        if (cand.in_preview) best.in_preview = true;
        if (cand.in_transition) best.in_transition = true;
        if (cand.state == TallyState::Program) {
            best.state = TallyState::Program;
            best.source_name = src_name;
        } else if (cand.state == TallyState::Preview && best.state != TallyState::Program) {
            best.state = TallyState::Preview;
            best.source_name = src_name;
        } else if (best.source_name.empty()) {
            best.source_name = src_name;
        }
    };

    bool has_explicit_binding = false;
    for (const auto& s2d : source_to_device_) {
        if (s2d.second == rec.device_id) {
            has_explicit_binding = true;
            consider(s2d.first);
        }
    }

    if (!rec.source_name.empty()) {
        auto owner = source_to_device_.find(rec.source_name);
        if (owner == source_to_device_.end() || owner->second == rec.device_id) {
            consider(rec.source_name);
        }
    }

    if (!has_explicit_binding && rec.source_name.empty() && !rec.name.empty()) {
        auto owner = source_to_device_.find(rec.name);
        int name_dups = 0;
        for (const auto& kv : cameras_) {
            if (kv.second.name == rec.name) name_dups++;
        }
        if ((owner == source_to_device_.end() || owner->second == rec.device_id) && name_dups <= 1) {
            consider(rec.name);
        }
    }

    return best;
}

void CameraHub::update_preview_thumb(const std::string& source_name, const std::string& jpeg_b64) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        for (auto& kv : cameras_) {
            if (kv.second.source_name == source_name || kv.second.name == source_name) {
                kv.second.thumb_b64 = jpeg_b64;
            }
        }
    }
    broadcast_roster();
}

void CameraHub::send_cam_settings(const std::string& device_id, const QJsonObject& params) {
    QJsonObject msg = params;
    msg["type"] = "cam_set";
    msg["targetDeviceId"] = QString::fromStdString(device_id);
    std::lock_guard<std::mutex> lk(mu_);
    for (auto& kv : conns_) {
        if (kv.second.role == "camera" && kv.second.device_id == device_id) {
            send_json_to(kv.second, msg);
        }
    }
}

void CameraHub::send_director_cue(const std::string& device_id, const std::string& from, const std::string& cue, bool ptt_active) {
    QJsonObject msg;
    msg["type"] = "director_cue";
    msg["targetDeviceId"] = QString::fromStdString(device_id);
    msg["from"] = QString::fromStdString(from);
    msg["cue"] = QString::fromStdString(cue);
    msg["pttActive"] = ptt_active;
    msg["durationMs"] = 4000;

    std::lock_guard<std::mutex> lk(mu_);
    for (auto& kv : conns_) {
        if (kv.second.role == "camera" && (device_id.empty() || device_id == "ALL" || kv.second.device_id == device_id)) {
            send_json_to(kv.second, msg);
        }
    }
}

void CameraHub::send_tally_to_camera(ClientConn& c, const CameraRecord& rec, const TallySnapshot& snap) {
    const SourceTally st = resolve_tally_locked(rec, snap);

    QJsonObject msg;
    msg["type"] = "tally_state";
    msg["sourceName"] = QString::fromStdString(!st.source_name.empty() ? st.source_name : rec.source_name);
    msg["state"] = QString::fromLatin1(tally_state_str(st.state));
    msg["inProgram"] = st.in_program;
    msg["inPreview"] = st.in_preview;
    msg["inTransition"] = st.in_transition;
    msg["programScene"] = QString::fromStdString(snap.program_scene);
    msg["previewScene"] = QString::fromStdString(snap.preview_scene);

    QJsonObject on_air;
    on_air["streaming"] = snap.streaming;
    on_air["recording"] = snap.recording;
    msg["onAir"] = on_air;
    send_json_to(c, msg);
}

void CameraHub::push_tally_snapshot(const TallySnapshot& snap) {
    if (QThread::currentThread() != thread()) {
        // Sources call this from their network threads. Send the latest state, not a stale copy.
        QMetaObject::invokeMethod(this, [this]() {
            push_tally_snapshot(TallyEngine::instance().snapshot());
        }, Qt::QueuedConnection);
        return;
    }
    std::lock_guard<std::mutex> lk(mu_);
    for (auto& kv : conns_) {
        if (kv.second.authenticated && kv.second.role == "camera") {
            auto it = cameras_.find(kv.second.device_id);
            if (it != cameras_.end()) {
                send_tally_to_camera(kv.second, it->second, snap);
            }
        }
    }
    // Also broadcast updated roster to directors
    QJsonObject roster;
    roster["type"] = "roster_sync";
    roster["programScene"] = QString::fromStdString(snap.program_scene);
    roster["previewScene"] = QString::fromStdString(snap.preview_scene);
    roster["studioMode"] = snap.studio_mode;
    roster["streaming"] = snap.streaming;
    roster["recording"] = snap.recording;

    if (custom_scenes_.empty() && !snap.scene_names.empty()) {
        for (size_t i = 0; i < snap.scene_names.size() && i < 6; ++i) {
            CustomSceneSlot def;
            def.label = snap.scene_names[i];
            def.scene = snap.scene_names[i];
            def.mode = "program_or_cut";
            custom_scenes_.push_back(def);
        }
    }

    QJsonArray scenes_arr;
    for (const auto& s : snap.scene_names) scenes_arr.append(QString::fromStdString(s));
    roster["scenes"] = scenes_arr;
    roster["allowMobileSceneSwitch"] = allow_mobile_scene_switch_;
    roster["pauseAction"] = QString::fromStdString(pause_action_);
    roster["pauseFallbackScene"] = QString::fromStdString(pause_fallback_scene_);

    QJsonArray custom_arr;
    for (const auto& cs : custom_scenes_) {
        QJsonObject co;
        co["label"] = QString::fromStdString(cs.label);
        co["scene"] = QString::fromStdString(cs.scene);
        co["mode"] = QString::fromStdString(cs.mode);
        custom_arr.append(co);
    }
    roster["customScenes"] = custom_arr;

    QJsonArray cams_arr;
    for (const auto& ckv : cameras_) {
        const auto& rec = ckv.second;
        const SourceTally st = resolve_tally_locked(rec, snap);

        QJsonObject cj;
        cj["camId"] = static_cast<int>(rec.cam_id);
        cj["deviceId"] = QString::fromStdString(rec.device_id);
        cj["name"] = QString::fromStdString(rec.name);
        cj["sourceName"] = QString::fromStdString(rec.source_name);
        cj["os"] = QString::fromStdString(rec.os);
        cj["transport"] = QString::fromStdString(rec.transport);
        cj["batteryPct"] = rec.battery_pct;
        cj["thermal"] = QString::fromStdString(rec.thermal);
        cj["headsetConnected"] = rec.headset_connected;
        cj["videoPaused"] = rec.video_paused;
        cj["intercomMode"] = QString::fromStdString(rec.intercom_mode);
        cj["tally"] = QString::fromLatin1(tally_state_str(st.state));
        cj["inTransition"] = st.in_transition;
        cj["lastCue"] = QString::fromStdString(rec.last_cue);
        cj["lastAck"] = QString::fromStdString(rec.last_ack);
        if (!rec.thumb_b64.empty()) cj["thumbB64"] = QString::fromStdString(rec.thumb_b64);

        QJsonArray lenses_arr;
        for (const auto& l : rec.lenses) lenses_arr.append(QString::fromStdString(l));
        cj["lenses"] = lenses_arr;
        cams_arr.append(cj);
    }
    roster["cameras"] = cams_arr;

    for (auto& kv : conns_) {
        if (kv.second.authenticated && (kv.second.role == "director" || kv.second.role == "camera")) {
            send_json_to(kv.second, roster);
        }
    }
}

void CameraHub::broadcast_roster() {
    push_tally_snapshot(TallyEngine::instance().snapshot());
}

std::vector<CameraRecord> CameraHub::cameras() const {
    std::lock_guard<std::mutex> lk(mu_);
    std::vector<CameraRecord> out;
    out.reserve(cameras_.size());
    for (const auto& kv : cameras_) out.push_back(kv.second);
    return out;
}

bool CameraHub::find_camera_by_id(uint32_t cam_id, CameraRecord& out) const {
    std::lock_guard<std::mutex> lk(mu_);
    for (const auto& kv : cameras_) {
        if (kv.second.cam_id == cam_id) {
            out = kv.second;
            return true;
        }
    }
    return false;
}

bool CameraHub::find_camera_by_device(const std::string& device_id, CameraRecord& out) const {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = cameras_.find(device_id);
    if (it == cameras_.end()) return false;
    out = it->second;
    return true;
}

} // namespace studiocam
