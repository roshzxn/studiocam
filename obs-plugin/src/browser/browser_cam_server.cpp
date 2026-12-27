#include "browser_cam_server.hpp"
#include "browser_cam_html.hpp"
#include "browser_cam_controller_html.hpp"
#include "browser_cam_setup_html.hpp"
#include "../hub/camera_hub.hpp"
#include "../intercom/intercom_engine.hpp"
#include "../source/studiocam_source.hpp"
#include "../../../shared-protocol/include/studiocam_proto.h"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QDateTime>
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
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSslSocket>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <obs.h>
#include <obs-module.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <algorithm>
#include <cstring>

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

// Our own small certificate authority, made once per PC and kept. A phone that installs it
// trusts this PC for good, even after the PC gets a new IP: only the server certificate changes.
bool BrowserCamServer::ensure_tls_cert() {
    auto config_path = [](const char* name) {
        char* raw = obs_module_config_path(name);
        const QString path = QString::fromUtf8(raw ? raw : "");
        bfree(raw);
        return path;
    };
    const QString ca_path = config_path("studiocam_ca.pem");
    const QString ca_key_path = config_path("studiocam_ca_key.pem");
    const QString cert_path = config_path("studiocam_server.pem");
    const QString key_path = config_path("studiocam_server_key.pem");
    const QString csr_path = config_path("studiocam_server.csr");
    const QString cnf_path = config_path("studiocam_openssl.cnf");
    if (ca_path.isEmpty()) return false;
    QDir().mkpath(QFileInfo(ca_path).absolutePath());

    auto openssl = [](const QStringList& args) {
        QProcess p;
        p.start("openssl", args);
        const bool ok = p.waitForFinished(20000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
        if (!ok) {
            blog(LOG_WARNING, "[StudioCam] openssl %s failed: %s", args.value(0).toUtf8().constData(),
                 (p.error() == QProcess::FailedToStart ? QByteArray("is the 'openssl' command installed?")
                                                       : p.readAllStandardError().trimmed()).constData());
        }
        return ok;
    };
    auto load_cert = [](const QString& path) {
        const auto certs = QSslCertificate::fromPath(path, QSsl::Pem);
        return certs.isEmpty() ? QSslCertificate() : certs.first();
    };

    QString host = QSysInfo::machineHostName().section('.', 0, 0);
    host.remove(QRegularExpression("[^A-Za-z0-9-]"));
    if (host.isEmpty()) host = "obs-pc";

    ca_cert_ = load_cert(ca_path);
    const bool new_ca = ca_cert_.isNull() || !QFile::exists(ca_key_path) ||
                        ca_cert_.expiryDate() < QDateTime::currentDateTime().addDays(60);
    QStringList ips = lan_ipv4s();
    cert_ = load_cert(cert_path);
    const QStringList covered = cert_.subjectAlternativeNames().values(QSsl::IpAddressEntry);
    const bool ips_covered = std::all_of(ips.begin(), ips.end(), [&](const QString& ip) { return covered.contains(ip); });
    const bool new_cert = new_ca || cert_.isNull() || !ips_covered || !QFile::exists(key_path) ||
                          cert_.expiryDate() < QDateTime::currentDateTime().addDays(30);

    if (new_cert) {
        // Keep the addresses we already had, so moving between networks doesn't bring warnings back
        if (!new_ca) {
            for (const QString& ip : covered) {
                if (ips.size() < 24 && !ips.contains(ip)) ips.append(ip);
            }
        }
        // The CA may only sign names of this PC, never real websites
        QString cnf = QString(
            "[req]\ndistinguished_name=dn\nprompt=no\n[dn]\nCN=StudioCam %1\n"
            "[ca]\nbasicConstraints=critical,CA:TRUE,pathlen:0\nkeyUsage=critical,keyCertSign,cRLSign\nsubjectKeyIdentifier=hash\n"
            "nameConstraints=permitted;DNS:localhost,permitted;DNS:local,permitted;DNS:%1\n"
            "[server]\nbasicConstraints=CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\n"
            "subjectKeyIdentifier=hash\nauthorityKeyIdentifier=keyid\nsubjectAltName=@names\n"
            "[names]\nDNS.1=localhost\nDNS.2=%1\nDNS.3=%1.local\n").arg(host);
        for (int i = 0; i < ips.size(); ++i) cnf += QString("IP.%1=%2\n").arg(i + 1).arg(ips[i]);
        QFile cf(cnf_path);
        if (!cf.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        cf.write(cnf.toUtf8());
        cf.close();

        auto serial = [] { return QString::number(QRandomGenerator::system()->generate64() >> 1); };
        if (new_ca && !openssl({"req", "-x509", "-newkey", "rsa:2048", "-sha256", "-days", "3650", "-nodes", "-set_serial", serial(),
                                "-keyout", ca_key_path, "-out", ca_path, "-extensions", "ca", "-config", cnf_path})) return false;
        if (!QFile::exists(key_path) && !openssl({"genrsa", "-out", key_path, "2048"})) return false;
        // iPhones refuse server certificates that are valid for more than 825 days
        if (!openssl({"req", "-new", "-key", key_path, "-out", csr_path, "-config", cnf_path}) ||
            !openssl({"x509", "-req", "-in", csr_path, "-CA", ca_path, "-CAkey", ca_key_path, "-set_serial", serial(),
                      "-days", "800", "-sha256", "-extfile", cnf_path, "-extensions", "server", "-out", cert_path})) return false;
        for (const QString& k : {ca_key_path, key_path}) QFile::setPermissions(k, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QFile::remove(csr_path);
        QFile::remove(cnf_path);
        ca_cert_ = load_cert(ca_path);
        cert_ = load_cert(cert_path);
        blog(LOG_INFO, "[StudioCam] New server certificate for %s", ips.join(", ").toUtf8().constData());
    }

    QFile kf(key_path);
    if (kf.open(QIODevice::ReadOnly)) key_ = QSslKey(kf.readAll(), QSsl::Rsa, QSsl::Pem);
    return !ca_cert_.isNull() && !cert_.isNull() && !key_.isNull();
}

QSslConfiguration BrowserCamServer::tls_config() const {
    QSslConfiguration cfg = QSslConfiguration::defaultConfiguration();
    cfg.setLocalCertificateChain({cert_, ca_cert_});
    cfg.setPrivateKey(key_);
    cfg.setPeerVerifyMode(QSslSocket::VerifyNone);
    return cfg;
}

QStringList BrowserCamServer::lan_ipv4s() {
    static const QRegularExpression virtual_iface("^(docker|br-|veth|virbr|vmnet|vboxnet|podman|cni)");
    QStringList ips{"127.0.0.1"};
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack) || virtual_iface.match(iface.name()).hasMatch()) continue;
        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            const QString ip = entry.ip().toString();
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && !ips.contains(ip)) ips.append(ip);
        }
    }
    return ips;
}

QString BrowserCamServer::lan_url(const QString& path) const {
    const QStringList ips = lan_ipv4s();
    if (!tls_ready_ || ips.size() < 2) return QString("http://localhost:%1%2").arg(http_port_).arg(path);
    // Plain http on purpose: that page checks the certificate and then moves on to https
    return QString("http://%1:%2%3").arg(ips[1]).arg(http_port_).arg(path);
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
        https_srv_ = new SslServer(tls_config(), this);
        connect(https_srv_, &QTcpServer::newConnection, this, &BrowserCamServer::onNewHttpsConnection);
        if (https_srv_->listen(QHostAddress::Any, https_port_)) {
            tls_ready_ = true;
            blog(LOG_INFO, "[StudioCam] Browser Camera HTTPS/WSS listening on https://0.0.0.0:%u", https_port_);
            // The PC may join another network while OBS is open
            auto* ip_check = new QTimer(https_srv_);
            connect(ip_check, &QTimer::timeout, this, [this, last = lan_ipv4s()]() mutable {
                const QStringList now = lan_ipv4s();
                if (now == last) return;
                last = now;
                if (ensure_tls_cert()) https_srv_->set_config(tls_config());
            });
            ip_check->start(5000);
        } else {
            blog(LOG_WARNING, "[StudioCam] Browser HTTPS bind :%u failed: %s",
                 https_port_, https_srv_->errorString().toUtf8().constData());
        }
    } else {
        blog(LOG_WARNING, "[StudioCam] No HTTPS, so browsers on other devices cannot use their camera (localhost still works)");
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
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nAccess-Control-Allow-Origin: *\r\nCache-Control: no-store\r\nContent-Length: " +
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

    // .crt opens the install dialog on phones, .pem is for computers
    const bool want_crt = req_line.startsWith("GET /studiocam.crt ");
    if (want_crt || req_line.startsWith("GET /cert.pem ")) {
        const QByteArray body = ca_cert_.isNull() ? QByteArray() : (want_crt ? ca_cert_.toDer() : ca_cert_.toPem());
        const QByteArray resp = body.isEmpty()
            ? QByteArray("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            : ("HTTP/1.1 200 OK\r\nContent-Type: " + QByteArray(want_crt ? "application/x-x509-ca-cert" : "application/x-pem-file") +
               "\r\nContent-Disposition: attachment; filename=\"" + (want_crt ? "studiocam.crt" : "studiocam-ca.pem") +
               "\"\r\nCache-Control: no-store\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        s.sock->write(resp);
        s.sock->flush();
        close_conn = true;
        return;
    }

    // Browsers only allow the camera on https (or on this PC itself), so other devices
    // that arrive on plain http get the page that takes them there
    const QString host_name = QUrl("http://" + host).host();
    const bool this_pc = host_name == "localhost" || host_name.startsWith("127.");
    if (!s.is_tls && tls_ready_ && !this_pc) {
        const QByteArray html = QByteArray(studiocam_browser_setup_html()).replace("__HTTPS_PORT__", QByteArray::number(https_port_));
        s.sock->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: " +
                      QByteArray::number(html.size()) + "\r\nConnection: close\r\n\r\n" + html);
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
