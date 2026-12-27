#pragma once

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QAudioSource>
#include <QIODevice>
#include <QObject>
#include <QUdpSocket>
#include <opus/opus.h>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace studiocam {

using UsbIntercomRelayFn = std::function<void(uint32_t target_cam_id, const uint8_t* framed_pkt, size_t len)>;

// Isolated Opus Walkie-Talkie / IFB Router (48 kHz mono, 20 ms frames).
// Audio here NEVER touches obs_source_output_audio or OBS broadcast tracks.
class IntercomEngine : public QObject {
    Q_OBJECT
public:
    static IntercomEngine& instance();

    bool start(uint16_t udp_port = 47472);
    void stop();

    void set_usb_relay(UsbIntercomRelayFn relay_fn);
    void set_browser_relay(UsbIntercomRelayFn relay_fn);
    void set_input_device(const QAudioDevice& dev);
    void set_output_device(const QAudioDevice& dev);

    void set_target_cam_id(uint32_t cam_id); // 0 = ALL
    uint32_t target_cam_id() const { return target_cam_id_.load(); }

    void set_input_gain(float gain) { input_gain_.store(gain); }
    float input_gain() const { return input_gain_.load(); }
    void set_noise_gate(float gate_rms) { noise_gate_.store(gate_rms); }
    float noise_gate() const { return noise_gate_.load(); }

    void set_ptt_active(bool active);
    bool is_ptt_active() const { return ptt_active_.load(); }

    // Inject incoming Intercom Opus packet (from USB TCP stream)
    void handle_incoming_packet(const uint8_t* data, size_t len, const QHostAddress& sender, uint16_t sender_port);

signals:
    void rxActivityChanged(bool active, uint32_t srcCamId);
    void txLevelChanged(float rms);
    void pttStateChanged(bool active);

private slots:
    void onUdpReadyRead();
    void onMicAudioReady();

private:
    IntercomEngine() = default;
    ~IntercomEngine() override = default;

    void route_packet_to_targets(const uint8_t* raw_pkt, size_t len, uint32_t src_cam_id, uint32_t target_cam_id);
    void decode_and_play_local(const uint8_t* opus_data, uint16_t opus_len, uint32_t src_cam_id);
    void write_pcm16_to_sink(const int16_t* pcm, int sample_count);

    QUdpSocket* udp_ = nullptr;
    uint16_t udp_port_ = 47472;

    OpusEncoder* enc_ = nullptr;
    OpusDecoder* dec_ = nullptr;

    QAudioDevice in_dev_;
    QAudioDevice out_dev_;
    QAudioSource* audio_src_ = nullptr;
    QIODevice* mic_io_ = nullptr;
    QAudioSink* audio_sink_ = nullptr;
    QIODevice* spk_io_ = nullptr;
    QAudioFormat active_in_fmt_;
    QAudioFormat active_out_fmt_;
    double resamp_pos_ = 0.0;

    QByteArray pcm_accum_;
    std::deque<uint64_t> rx_seen_order_;
    std::unordered_set<uint64_t> rx_seen_set_;
    std::atomic<bool> ptt_active_{false};
    std::atomic<uint32_t> target_cam_id_{0};
    std::atomic<float> input_gain_{1.2f};
    std::atomic<float> noise_gate_{0.008f};
    std::atomic<uint32_t> seq_{0};

    std::mutex mu_;
    UsbIntercomRelayFn usb_relay_;
    UsbIntercomRelayFn browser_relay_;
    QHostAddress last_director_addr_;
    uint16_t last_director_port_ = 0;
};

} // namespace studiocam
