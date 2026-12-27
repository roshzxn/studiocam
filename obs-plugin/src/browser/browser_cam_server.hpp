#pragma once

#include <QObject>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QString>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace studiocam {

class BrowserCamServer : public QObject {
    Q_OBJECT
public:
    static BrowserCamServer& instance();

    bool start(uint16_t http_port = 47474, uint16_t https_port = 47475);
    void stop();

    uint16_t http_port() const { return http_port_; }
    uint16_t https_port() const { return https_port_; }
    bool has_tls() const { return tls_ready_; }
    // Address to open on another device. Falls back to localhost without TLS or network.
    QString lan_url(const QString& path = "/") const;
    static QStringList lan_ipv4s(); // 127.0.0.1 first, then the real network cards

    void relay_intercom_to_browsers(uint32_t target_cam_id, const uint8_t* framed_si_pkt, size_t len);

private slots:
    void onNewHttpConnection();
    void onNewHttpsConnection();
    void onSocketReadyRead();
    void onSocketDisconnected();

private:
    struct Session {
        QTcpSocket* sock = nullptr;
        bool is_tls = false;
        bool is_websocket = false;
        bool authenticated = false;
        uint64_t hub_conn_id = 0;
        uint32_t cam_id = 0;
        std::string device_id;
        std::string peer_ip;
        QByteArray rx_buf;
        uint8_t frag_opcode = 0;
        QByteArray frag_buf;
    };

    BrowserCamServer() = default;
    ~BrowserCamServer() override = default;

    bool ensure_tls_cert();
    QSslConfiguration tls_config() const;
    void handle_http_or_upgrade(Session& s, bool& close_conn);
    void handle_ws_frames(Session& s, bool& close_conn);
    void send_ws_frame(QTcpSocket* sock, uint8_t opcode, const QByteArray& payload);
    void cleanup_socket(QTcpSocket* sock);

    class SslServer final : public QTcpServer {
    public:
        SslServer(const QSslConfiguration& cfg, QObject* parent = nullptr)
            : QTcpServer(parent), cfg_(cfg) {}
        void set_config(const QSslConfiguration& cfg) { cfg_ = cfg; }
    protected:
        void incomingConnection(qintptr handle) override;
    private:
        QSslConfiguration cfg_;
    };

    QTcpServer* http_srv_ = nullptr;
    SslServer* https_srv_ = nullptr;
    uint16_t http_port_ = 47474;
    uint16_t https_port_ = 47475;
    bool tls_ready_ = false;
    QSslCertificate ca_cert_;
    QSslCertificate cert_;
    QSslKey key_;
    std::unordered_map<QTcpSocket*, Session> sessions_;
};

} // namespace studiocam
