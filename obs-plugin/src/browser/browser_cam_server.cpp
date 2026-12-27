#include "browser_cam_server.hpp"
#include "browser_cam_html.hpp"
#include "browser_cam_controller_html.hpp"
#include "../hub/camera_hub.hpp"
#include "../intercom/intercom_engine.hpp"
#include "../source/studiocam_source.hpp"
#include "../../../shared-protocol/include/studiocam_proto.h"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QNetworkInterface>
#include <QPointer>
#include <QProcess>
#include <QSslSocket>
#include <QUrl>
#include <obs.h>
#include <obs-module.h>
#include <util/bmem.h>
#include <util/platform.h>

namespace studiocam {

namespace {

constexpr qsizetype MAX_HTTP_HEADER = 64 << 10;
constexpr qsizetype MAX_WS_MSG = 16 << 20;

QByteArray build_ws_wire_frame(uint8_t opcode, const QByteArray& payload) {
    QByteArray out;
    out.append(static_cast<char>(0x80 | (opcode & 0x0F)));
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

std::string normalize_peer_ip(QTcpSocket* sock) {
    if (!sock) return "";
    bool ok = false;
    quint32 v4 = sock->peerAddress().toIPv4Address(&ok);
    return (ok ? QHostAddress(v4).toString() : sock->peerAddress().toString()).toStdString();
}

} // namespace

void BrowserCamServer::SslServer::incomingConnection(qintptr handle) {
    auto* ssl = new QSslSocket(this);
    ssl->setSslConfiguration(cfg_);
    if (!ssl->setSocketDescriptor(handle)) {
        delete ssl;
        return;
    }
    addPendingConnection(ssl);
    ssl->startServerEncryption();
}

BrowserCamServer& BrowserCamServer::instance() {
    static BrowserCamServer inst;
    return inst;
}

bool BrowserCamServer::ensure_tls_cert() {
    char* raw_cert = obs_module_config_path("studiocam_cert.pem");
    char* raw_key = obs_module_config_path("studiocam_key.pem");
    char* raw_cnf = obs_module_config_path("studiocam_openssl.cnf");
    char* raw_ips = obs_module_config_path("studiocam_cert_ips.txt");
    if (!raw_cert || !raw_key || !raw_cnf || !raw_ips) {
        if (raw_cert) bfree(raw_cert);
        if (raw_key) bfree(raw_key);
        if (raw_cnf) bfree(raw_cnf);
        if (raw_ips) bfree(raw_ips);
        return false;
    }
    QString cert_path = QString::fromUtf8(raw_cert);
    QString key_path = QString::fromUtf8(raw_key);
    QString cnf_path = QString::fromUtf8(raw_cnf);
    QString ips_path = QString::fromUtf8(raw_ips);
    bfree(raw_cert); bfree(raw_key); bfree(raw_cnf); bfree(raw_ips);

    QDir().mkpath(QFileInfo(cert_path).absolutePath());

    QStringList san_ips{"127.0.0.1"};
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        if (!iface.flags().testFlag(QNetworkInterface::IsUp)) continue;
        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            const QHostAddress addr = entry.ip();
            if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
                QString ip = addr.toString();
                if (!san_ips.contains(ip)) san_ips.append(ip);
            }
        }
    }
    const QString sig = san_ips.join(",");
    QString prev_sig;
    {
        QFile rf(ips_path);
        if (rf.open(QIODevice::ReadOnly)) prev_sig = QString::fromUtf8(rf.readAll());
    }

    if (!QFile::exists(cert_path) || !QFile::exists(key_path) || prev_sig != sig) {
        QString cnf = "[req]\ndistinguished_name=dn\nx509_extensions=v3_req\nprompt=no\n[dn]\nCN=StudioCam Local\n[v3_req]\nkeyUsage=digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\nsubjectAltName=@alt_names\n[alt_names]\nDNS.1=localhost\n";
        for (int i = 0; i < san_ips.size(); ++i) {
            cnf += QString("IP.%1=%2\n").arg(i + 1).arg(san_ips[i]);
        }
        QFile cf(cnf_path);
        if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            cf.write(cnf.toUtf8());
            cf.close();
        }
        int rc = QProcess::execute("openssl", {
            "req", "-x509", "-newkey", "rsa:2048", "-sha256", "-days", "365", "-nodes",
            "-keyout", key_path, "-out", cert_path, "-extensions", "v3_req", "-config", cnf_path
        });
        if (rc == 0) {
            QFile wf(ips_path);
            if (wf.open(QIODevice::WriteOnly | QIODevice::Truncate)) wf.write(sig.toUtf8());
        } else {
            blog(LOG_WARNING, "[StudioCam] openssl self-signed cert generation failed (rc=%d)", rc);
        }
    }

    auto certs = QSslCertificate::fromPath(cert_path, QSsl::Pem);
    QFile kf(key_path);
    if (!certs.isEmpty() && kf.open(QIODevice::ReadOnly)) {
        key_ = QSslKey(kf.readAll(), QSsl::Rsa, QSsl::Pem);
        cert_ = certs.first();
        return !cert_.isNull() && !key_.isNull();
    }
    return false;
}

bool BrowserCamServer::start(uint16_t http_port, uint16_t https_port) {
    if (http_srv_) return true;
    http_port_ = http_port;
    https_port_ = https_port;

    http_srv_ = new QTcpServer(this);
    connect(http_srv_, &QTcpServer::newConnection, this, &BrowserCamServer::onNewHttpConnection);
    if (http_srv_->listen(QHostAddress::Any, http_port_)) {
        blog(LOG_INFO, "[StudioCam] Browser Camera HTTP/WS listening on http://localhost:%u", http_port_);
    } else {
        blog(LOG_WARNING, "[StudioCam] Browser HTTP bind :%u failed: %s",
             http_port_, http_srv_->errorString().toUtf8().constData());
    }

    if (QSslSocket::supportsSsl() && ensure_tls_cert()) {
        QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
        cfg.setLocalCertificate(cert_);
        cfg.setPrivateKey(key_);
        cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
        https_srv_ = new SslServer(cfg, this);
        connect(https_srv_, &QTcpServer::newConnection, this, &BrowserCamServer::onNewHttpsConnection);
        if (https_srv_->listen(QHostAddress::Any, https_port_)) {
            tls_ready_ = true;
            blog(LOG_INFO, "[StudioCam] Browser Camera HTTPS/WSS listening on https://0.0.0.0:%u", https_port_);
        } else {
            blog(LOG_WARNING, "[StudioCam] Browser HTTPS bind :%u failed: %s",
                 https_port_, https_srv_->errorString().toUtf8().constData());
        }
    } else {
        blog(LOG_WARNING, "[StudioCam] Qt TLS/OpenSSL unavailable; LAN HTTPS disabled (localhost HTTP active)");
    }
    return true;
}

void BrowserCamServer::stop() {
    IntercomEngine::instance().set_browser_relay(nullptr);
    std::vector<QTcpSocket*> socks;
    std::vector<uint64_t> hub_ids;
    for (auto& kv : sessions_) {
        if (kv.first) socks.push_back(kv.first);
        if (kv.second.hub_conn_id != 0) hub_ids.push_back(kv.second.hub_conn_id);
    }
    sessions_.clear();
    // The hub shuts down after us, so it must forget these before the sockets are deleted
    for (uint64_t id : hub_ids) CameraHub::instance().remove_virtual_client(id);
    for (QTcpSocket* s : socks) {
        s->disconnect(this);
        s->abort();
        delete s;
    }
    if (http_srv_) {
        http_srv_->close();
        delete http_srv_;
        http_srv_ = nullptr;
    }
    if (https_srv_) {
        https_srv_->close();
        delete https_srv_;
        https_srv_ = nullptr;
    }
    tls_ready_ = false;
}

static void tune_realtime_socket(QTcpSocket* sock) {
    if (!sock) return;
    sock->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    sock->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, 1 << 20);
    sock->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, 512 << 10);
}

void BrowserCamServer::onNewHttpConnection() {
    while (http_srv_ && http_srv_->hasPendingConnections()) {
        QTcpSocket* sock = http_srv_->nextPendingConnection();
        tune_realtime_socket(sock);
        connect(sock, &QTcpSocket::readyRead, this, &BrowserCamServer::onSocketReadyRead);
        connect(sock, &QTcpSocket::disconnected, this, &BrowserCamServer::onSocketDisconnected);
        Session s;
        s.sock = sock;
        s.peer_ip = normalize_peer_ip(sock);
        sessions_[sock] = std::move(s);
    }
}

void BrowserCamServer::onNewHttpsConnection() {
    while (https_srv_ && https_srv_->hasPendingConnections()) {
        QTcpSocket* sock = https_srv_->nextPendingConnection();
        tune_realtime_socket(sock);
        connect(sock, &QTcpSocket::readyRead, this, &BrowserCamServer::onSocketReadyRead);
        connect(sock, &QTcpSocket::disconnected, this, &BrowserCamServer::onSocketDisconnected);
        Session s;
        s.sock = sock;
        s.is_tls = true;
        s.peer_ip = normalize_peer_ip(sock);
        sessions_[sock] = std::move(s);
    }
}

void BrowserCamServer::cleanup_socket(QTcpSocket* sock) {
    auto it = sessions_.find(sock);
    if (it == sessions_.end()) return;
    uint64_t hub_id = it->second.hub_conn_id;
    sessions_.erase(it);
    if (hub_id != 0) {
        CameraHub::instance().remove_virtual_client(hub_id);
    }
}

void BrowserCamServer::onSocketDisconnected() {
    auto* sock = qobject_cast<QTcpSocket*>(sender());
    if (!sock) return;
    cleanup_socket(sock);
    sock->deleteLater();
}

void BrowserCamServer::send_ws_frame(QTcpSocket* sock, uint8_t opcode, const QByteArray& payload) {
    if (!sock || sock->state() != QAbstractSocket::ConnectedState) return;
    sock->write(build_ws_wire_frame(opcode, payload));
}

void BrowserCamServer::onSocketReadyRead() {
    auto* sock = qobject_cast<QTcpSocket*>(sender());
    if (!sock) return;
    auto it = sessions_.find(sock);
    if (it == sessions_.end()) return;

    it->second.rx_buf.append(sock->readAll());
    bool close_conn = false;

    if (!it->second.is_websocket) {
        handle_http_or_upgrade(it->second, close_conn);
    }
    if (!close_conn && sessions_.count(sock) && sessions_[sock].is_websocket) {
        handle_ws_frames(sessions_[sock], close_conn);
    }
    if (close_conn) {
        sock->close();
    }
}

void BrowserCamServer::handle_http_or_upgrade(Session& s, bool& close_conn) {
    const qsizetype hdr_end = s.rx_buf.indexOf("\r\n\r\n");
    if (hdr_end < 0) {
        if (s.rx_buf.size() > MAX_HTTP_HEADER) close_conn = true;
        return;
    }

    const QString hdr = QString::fromUtf8(s.rx_buf.left(hdr_end));
    s.rx_buf.remove(0, hdr_end + 4);

    const QStringList lines = hdr.split("\r\n");
    if (lines.isEmpty()) {
        close_conn = true;
        return;
    }

    const QString req_line = lines.first();
    QString ws_key, host, origin;
    for (const QString& line : lines) {
        if (line.startsWith("Sec-WebSocket-Key:", Qt::CaseInsensitive)) {
            ws_key = line.mid(18).trimmed();
        } else if (line.startsWith("Host:", Qt::CaseInsensitive)) {
            host = line.mid(5).trimmed();
        } else if (line.startsWith("Origin:", Qt::CaseInsensitive)) {
            origin = line.mid(7).trimmed();
        }
    }

    if (req_line.startsWith("GET /ws ") && !ws_key.isEmpty()) {
        // Only our own pages may connect, not some other website open in the same browser
        if (!origin.isEmpty() && QUrl(origin).authority().compare(host, Qt::CaseInsensitive) != 0) {
            s.sock->write("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            close_conn = true;
            return;
        }
        const QByteArray accept = QCryptographicHash::hash(
            (ws_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").toUtf8(),
            QCryptographicHash::Sha1).toBase64();
        const QByteArray resp =
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
        s.sock->write(resp);
        s.is_websocket = true;

        QTcpSocket* raw_sock = s.sock;
        s.hub_conn_id = CameraHub::instance().add_virtual_client(
            s.peer_ip,
            [this, raw_sock](const QJsonObject& obj) {
                auto sit = sessions_.find(raw_sock);
                if (sit == sessions_.end() || !sit->second.is_websocket) return;
                if (obj.value("type").toString() == "hello_ack") {
                    sit->second.authenticated = obj.value("authenticated").toBool(false);
                    sit->second.cam_id = static_cast<uint32_t>(obj.value("camId").toInt(0));
                    sit->second.device_id = obj.value("deviceId").toString().toStdString();
                }
                send_ws_frame(raw_sock, 0x1, QJsonDocument(obj).toJson(QJsonDocument::Compact));
            },
            [guard = QPointer<QTcpSocket>(raw_sock)](bool force) {
                if (!guard) return;
                if (force) guard->abort();
                else guard->close();
            });
        return;
    }

    if (req_line.startsWith("GET /health ")) {
        const QByteArray body = QString("{\"ok\":true,\"httpPort\":%1,\"httpsPort\":%2,\"tls\":%3}")
            .arg(http_port_).arg(https_port_).arg(tls_ready_ ? "true" : "false").toUtf8();
        const QByteArray resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nContent-Length: " +
            QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        s.sock->write(resp);
        s.sock->flush();
        close_conn = true;
        return;
    }

    if (req_line.startsWith("GET /manifest.webmanifest ")) {
        const QByteArray manifest = R"JSON({
  "name": "StudioCam Camera",
  "short_name": "StudioCam",
  "start_url": "/",
  "display": "fullscreen",
  "orientation": "landscape",
  "background_color": "#000000",
  "theme_color": "#06080d",
  "icons": [{ "src": "/icon.svg", "sizes": "any", "type": "image/svg+xml", "purpose": "any maskable" }]
})JSON";
        const QByteArray resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/manifest+json; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: " +
            QByteArray::number(manifest.size()) + "\r\nConnection: close\r\n\r\n" + manifest;
        s.sock->write(resp);
        s.sock->flush();
        close_conn = true;
        return;
    }

    if (req_line.startsWith("GET /icon.svg ") || req_line.startsWith("GET /favicon.ico ")) {
        const QByteArray svg = R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 128"><rect width="128" height="128" rx="28" fill="#090c12"/><circle cx="64" cy="64" r="40" fill="none" stroke="#ef4444" stroke-width="10"/><circle cx="64" cy="64" r="16" fill="#38bdf8"/></svg>)SVG";
        const QByteArray resp =
            "HTTP/1.1 200 OK\r\nContent-Type: image/svg+xml\r\nCache-Control: public, max-age=3600\r\nContent-Length: " +
            QByteArray::number(svg.size()) + "\r\nConnection: close\r\n\r\n" + svg;
        s.sock->write(resp);
        s.sock->flush();
        close_conn = true;
        return;
    }

    if (req_line.startsWith("GET /cert.pem ")) {
        QByteArray pem;
        if (!cert_.isNull()) pem = cert_.toPem();
        const QByteArray resp = pem.isEmpty()
            ? QByteArray("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            : ("HTTP/1.1 200 OK\r\nContent-Type: application/x-pem-file\r\nContent-Disposition: attachment; filename=\"studiocam-local.pem\"\r\nContent-Length: " +
               QByteArray::number(pem.size()) + "\r\nConnection: close\r\n\r\n" + pem);
        s.sock->write(resp);
        s.sock->flush();
        close_conn = true;
        return;
    }

    if (req_line.startsWith("GET /controller ") || req_line.startsWith("GET /controller?") || req_line.startsWith("GET /ctrl ")) {
        const QByteArray html = QByteArray(studiocam_browser_controller_html());
        const QByteArray resp =
            "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: " +
            QByteArray::number(html.size()) + "\r\nConnection: close\r\n\r\n" + html;
        s.sock->write(resp);
        s.sock->flush();
        close_conn = true;
        return;
    }

    const QByteArray html = QByteArray(studiocam_browser_html());
    const QByteArray resp =
        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: " +
        QByteArray::number(html.size()) + "\r\nConnection: close\r\n\r\n" + html;
    s.sock->write(resp);
    s.sock->flush();
    close_conn = true;
}

void BrowserCamServer::handle_ws_frames(Session& s, bool& close_conn) {
    QTcpSocket* raw_sock = s.sock;
    qsizetype rx_pos = 0;
    auto compact_buf = [&]() {
        auto it = sessions_.find(raw_sock);
        if (it == sessions_.end() || rx_pos <= 0) return;
        if (rx_pos >= it->second.rx_buf.size()) {
            it->second.rx_buf.clear();
        } else {
            it->second.rx_buf.remove(0, rx_pos);
        }
        rx_pos = 0;
    };

    while (sessions_.count(raw_sock)) {
        Session& cur = sessions_[raw_sock];
        const qsizetype avail = cur.rx_buf.size() - rx_pos;
        if (avail < 2) break;

        const uint8_t* d = reinterpret_cast<const uint8_t*>(cur.rx_buf.constData()) + rx_pos;
        const bool fin = (d[0] & 0x80) != 0;
        const uint8_t opcode = d[0] & 0x0F;
        const bool masked = (d[1] & 0x80) != 0;
        uint64_t plen = d[1] & 0x7F;
        qsizetype offset = 2;
        if (plen == 126) {
            if (avail < 4) break;
            plen = (static_cast<uint64_t>(d[2]) << 8) | d[3];
            offset = 4;
        } else if (plen == 127) {
            if (avail < 10) break;
            plen = 0;
            for (int i = 0; i < 8; ++i) plen = (plen << 8) | d[2 + i];
            offset = 10;
        }
        if (plen > static_cast<uint64_t>(MAX_WS_MSG)) {
            close_conn = true;
            return;
        }
        const qsizetype mask_len = masked ? 4 : 0;
        const qsizetype frame_len = offset + mask_len + static_cast<qsizetype>(plen);
        if (avail < frame_len) break;

        QByteArray payload;
        payload.resize(static_cast<qsizetype>(plen));
        if (masked) {
            const uint8_t* mask = d + offset;
            const uint8_t* src = d + offset + 4;
            uint8_t* dst = reinterpret_cast<uint8_t*>(payload.data());
            const qsizetype n = static_cast<qsizetype>(plen);
            uint32_t mask32 = 0;
            std::memcpy(&mask32, mask, 4);
            qsizetype i = 0;
            for (; i + 4 <= n; i += 4) {
                uint32_t chunk = 0;
                std::memcpy(&chunk, src + i, 4);
                chunk ^= mask32;
                std::memcpy(dst + i, &chunk, 4);
            }
            for (; i < n; ++i) dst[i] = src[i] ^ mask[i & 3];
        } else if (plen > 0) {
            std::memcpy(payload.data(), d + offset, static_cast<size_t>(plen));
        }
        rx_pos += frame_len;

        if (opcode == 0x8) {
            compact_buf();
            close_conn = true;
            return;
        }
        if (opcode == 0x9) {
            send_ws_frame(raw_sock, 0xA, payload);
            continue;
        }
        if (opcode == 0xA) {
            continue;
        }

        if (opcode != 0x0) {
            cur.frag_opcode = opcode;
            cur.frag_buf = std::move(payload);
        } else {
            cur.frag_buf.append(payload);
            if (cur.frag_buf.size() > MAX_WS_MSG) {
                close_conn = true;
                return;
            }
        }
        if (!fin) continue;

        const uint8_t full_op = cur.frag_opcode;
        const QByteArray full_payload = std::move(cur.frag_buf);
        cur.frag_buf.clear();

        if (full_op == 0x1) {
            compact_buf(); // Ensure buffer is consistent before re-entrant JSON handler
            QJsonDocument doc = QJsonDocument::fromJson(full_payload);
            if (doc.isObject()) {
                CameraHub::instance().process_virtual_json(cur.hub_conn_id, doc.object());
            }
        } else if (full_op == 0x2 && cur.authenticated) {
            MediaFrameHeader hdr{};
            const auto* raw = reinterpret_cast<const uint8_t*>(full_payload.constData());
            if (!decode_media_header(raw, static_cast<size_t>(full_payload.size()), hdr)) continue;
            if (full_payload.size() < static_cast<qsizetype>(sizeof(MediaFrameHeader) + hdr.payload_len)) continue;
            const uint8_t* body = raw + sizeof(MediaFrameHeader);
            const auto ptype = static_cast<PacketType>(hdr.type);
            if (ptype == PacketType::VideoNal && hdr.payload_len > 0) {
                const bool ok = push_browser_video_frame(cur.device_id, hdr.flags, body, hdr.payload_len, hdr.timestamp_us);
                // The page paces itself on these, see onFrameAck()
                send_ws_frame(raw_sock, 0x1, QByteArray("{\"type\":\"vack\",\"ts\":") +
                    QByteArray::number(static_cast<qulonglong>(hdr.timestamp_us)) + (ok ? "}" : ",\"key\":true}"));
            } else if (ptype == PacketType::IntercomOpus && hdr.payload_len > 0) {
                const QByteArray fwd(reinterpret_cast<const char*>(full_payload.constData()), full_payload.size());
                if (cur.cam_id == 0 && hdr.payload_len >= sizeof(IntercomUdpHeader) && body[0] == 'S' && body[1] == 'I' && (body[3] & 0x02) != 0) {
                    // Browser Controller Director -> relay immediately to target Browser Camera(s) + USB/WiFi apps
                    const uint32_t target_id = read_be32(body + 8);
                    for (auto& kv : sessions_) {
                        const Session& dst = kv.second;
                        if (!dst.is_websocket || !dst.authenticated || dst.cam_id == 0) continue;
                        if (target_id != 0 && dst.cam_id != target_id) continue;
                        send_ws_frame(dst.sock, 0x2, fwd);
                    }
                    IntercomEngine::instance().handle_incoming_packet(
                        body, hdr.payload_len,
                        QHostAddress(QString::fromStdString(cur.peer_ip)), DEFAULT_INTERCOM_PORT);
                } else {
                    // Camera operator PTT -> play on OBS Speaker + forward to active Browser Controllers
                    for (auto& kv : sessions_) {
                        const Session& dst = kv.second;
                        if (!dst.is_websocket || !dst.authenticated || dst.cam_id != 0) continue;
                        send_ws_frame(dst.sock, 0x2, fwd);
                    }
                    IntercomEngine::instance().handle_incoming_packet(
                        body, hdr.payload_len,
                        QHostAddress(QString::fromStdString(cur.peer_ip)), DEFAULT_INTERCOM_PORT);
                }
            }
        }
    }
    compact_buf();
}

void BrowserCamServer::relay_intercom_to_browsers(uint32_t target_cam_id, const uint8_t* framed_si_pkt, size_t len) {
    if (!framed_si_pkt || len == 0) return;
    auto wrapped = encode_media_frame(
        PacketType::IntercomOpus,
        FLAG_PRIORITY,
        os_gettime_ns() / 1000ULL,
        framed_si_pkt,
        static_cast<uint32_t>(len));
    const QByteArray payload(reinterpret_cast<const char*>(wrapped.data()), static_cast<qsizetype>(wrapped.size()));

    QMetaObject::invokeMethod(this, [this, target_cam_id, payload]() {
        for (auto& kv : sessions_) {
            const Session& s = kv.second;
            if (!s.is_websocket || !s.authenticated || s.cam_id == 0) continue; // cam 0 = a director, would hear themselves
            if (target_cam_id != 0 && s.cam_id != target_cam_id) continue;
            send_ws_frame(s.sock, 0x2, payload);
        }
    }, Qt::AutoConnection);
}

} // namespace studiocam
