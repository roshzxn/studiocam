#include "intercom_engine.hpp"
#include "../hub/camera_hub.hpp"
#include "../../../shared-protocol/include/studiocam_proto.h"
#include <QMediaDevices>
#include <QMetaObject>
#include <QRandomGenerator>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <obs.h>

namespace studiocam {

static constexpr int SAMPLE_RATE = 48000;
static constexpr int CHANNELS = 1;
static constexpr int FRAME_SAMPLES = 960; // 20 ms @ 48 kHz
static constexpr int FRAME_BYTES = FRAME_SAMPLES * sizeof(int16_t);

IntercomEngine& IntercomEngine::instance() {
    static IntercomEngine inst;
    return inst;
}

bool IntercomEngine::start(uint16_t udp_port) {
    if (udp_) return true;
    udp_port_ = udp_port;
    seq_.store(QRandomGenerator::global()->generate()); // phones may still remember our last run's numbers

    int err = 0;
    enc_ = opus_encoder_create(SAMPLE_RATE, CHANNELS, OPUS_APPLICATION_VOIP, &err);
    if (!enc_ || err != OPUS_OK) {
        blog(LOG_WARNING, "[StudioCam] opus_encoder_create failed: %d", err);
        return false;
    }
    opus_encoder_ctl(enc_, OPUS_SET_BITRATE(24000));
    opus_encoder_ctl(enc_, OPUS_SET_INBAND_FEC(1));

    dec_ = opus_decoder_create(SAMPLE_RATE, CHANNELS, &err);
    if (!dec_ || err != OPUS_OK) {
        blog(LOG_WARNING, "[StudioCam] opus_decoder_create failed: %d", err);
        return false;
    }

    udp_ = new QUdpSocket(this);
    connect(udp_, &QUdpSocket::readyRead, this, &IntercomEngine::onUdpReadyRead);
    if (!udp_->bind(QHostAddress::AnyIPv4, udp_port_)) {
        blog(LOG_WARNING, "[StudioCam] IntercomEngine UDP bind :%u failed: %s",
             udp_port_, udp_->errorString().toUtf8().constData());
    } else {
        blog(LOG_INFO, "[StudioCam] IntercomEngine listening on UDP 0.0.0.0:%u (Opus + PCM16)", udp_port_);
    }

    in_dev_ = QMediaDevices::defaultAudioInput();
    out_dev_ = QMediaDevices::defaultAudioOutput();
    set_output_device(out_dev_);
    return true;
}

void IntercomEngine::stop() {
    set_ptt_active(false);
    if (audio_sink_) {
        audio_sink_->stop();
        delete audio_sink_;
        audio_sink_ = nullptr;
        spk_io_ = nullptr;
    }
    if (udp_) {
        udp_->close();
        delete udp_;
        udp_ = nullptr;
    }
    if (enc_) {
        opus_encoder_destroy(enc_);
        enc_ = nullptr;
    }
    if (dec_) {
        opus_decoder_destroy(dec_);
        dec_ = nullptr;
    }
}

void IntercomEngine::set_usb_relay(UsbIntercomRelayFn relay_fn) {
    std::lock_guard<std::mutex> lk(mu_);
    usb_relay_ = std::move(relay_fn);
}

void IntercomEngine::set_browser_relay(UsbIntercomRelayFn relay_fn) {
    std::lock_guard<std::mutex> lk(mu_);
    browser_relay_ = std::move(relay_fn);
}

void IntercomEngine::set_input_device(const QAudioDevice& dev) {
    bool was_active = ptt_active_.load();
    if (was_active) set_ptt_active(false);
    in_dev_ = dev;
    if (was_active) set_ptt_active(true);
}

void IntercomEngine::set_output_device(const QAudioDevice& dev) {
    out_dev_ = dev;
    if (audio_sink_) {
        audio_sink_->stop();
        delete audio_sink_;
        audio_sink_ = nullptr;
        spk_io_ = nullptr;
    }
    if (out_dev_.isNull()) return;

    QAudioFormat fmt;
    fmt.setSampleRate(SAMPLE_RATE);
    fmt.setChannelCount(CHANNELS);
    fmt.setSampleFormat(QAudioFormat::Int16);
    if (!out_dev_.isFormatSupported(fmt)) {
        fmt = out_dev_.preferredFormat();
    }
    active_out_fmt_ = fmt;
    audio_sink_ = new QAudioSink(out_dev_, fmt, this);
    audio_sink_->setBufferSize(std::max(FRAME_BYTES * 8, fmt.bytesForDuration(80000)));
    spk_io_ = audio_sink_->start();
}

void IntercomEngine::write_pcm16_to_sink(const int16_t* pcm, int sample_count) {
    if (!spk_io_ || !pcm || sample_count <= 0) return;
    const int out_rate = std::max(8000, active_out_fmt_.sampleRate());
    const int out_ch = std::max(1, active_out_fmt_.channelCount());
    const auto out_fmt = active_out_fmt_.sampleFormat();

    // Fast path when sink matches 48kHz mono Int16 directly
    if (out_rate == SAMPLE_RATE && out_ch == 1 && out_fmt == QAudioFormat::Int16) {
        spk_io_->write(reinterpret_cast<const char*>(pcm), sample_count * static_cast<int>(sizeof(int16_t)));
        return;
    }

    const int out_frames = std::max(1, static_cast<int>(
        (static_cast<int64_t>(sample_count) * out_rate + SAMPLE_RATE / 2) / SAMPLE_RATE));
    const int bps = std::max(2, active_out_fmt_.bytesPerSample());
    QByteArray buf(out_frames * out_ch * bps, 0);
    uint8_t* dst = reinterpret_cast<uint8_t*>(buf.data());

    for (int i = 0; i < out_frames; ++i) {
        const double src_pos = (static_cast<double>(i) * SAMPLE_RATE) / static_cast<double>(out_rate);
        const int idx0 = std::min(sample_count - 1, static_cast<int>(src_pos));
        const int idx1 = std::min(sample_count - 1, idx0 + 1);
        const double frac = src_pos - idx0;
        const float sample = static_cast<float>(
            ((1.0 - frac) * pcm[idx0] + frac * pcm[idx1]) / 32768.0);
        for (int c = 0; c < out_ch; ++c) {
            uint8_t* sp = dst + (i * out_ch + c) * bps;
            if (out_fmt == QAudioFormat::Float) {
                std::memcpy(sp, &sample, sizeof(float));
            } else if (out_fmt == QAudioFormat::Int16) {
                const int16_t s16 = static_cast<int16_t>(std::clamp(sample * 32767.0f, -32768.0f, 32767.0f));
                std::memcpy(sp, &s16, sizeof(int16_t));
            } else if (out_fmt == QAudioFormat::Int32) {
                const int32_t s32 = static_cast<int32_t>(std::clamp(sample, -1.0f, 1.0f) * 2147483647.0);
                std::memcpy(sp, &s32, sizeof(int32_t));
            }
        }
    }
    spk_io_->write(buf);
}

void IntercomEngine::set_target_cam_id(uint32_t cam_id) {
    target_cam_id_.store(cam_id);
}

void IntercomEngine::set_ptt_active(bool active) {
    if (ptt_active_.exchange(active) == active) return;
    emit pttStateChanged(active);

    if (active) {
        if (in_dev_.isNull()) {
            in_dev_ = QMediaDevices::defaultAudioInput();
        }
        if (!in_dev_.isNull() && !audio_src_) {
            QAudioFormat fmt;
            fmt.setSampleRate(SAMPLE_RATE);
            fmt.setChannelCount(CHANNELS);
            fmt.setSampleFormat(QAudioFormat::Int16);
            if (!in_dev_.isFormatSupported(fmt)) {
                fmt = in_dev_.preferredFormat();
            }
            active_in_fmt_ = fmt;
            resamp_pos_ = 0.0;
            pcm_accum_.clear();

            audio_src_ = new QAudioSource(in_dev_, fmt, this);
            audio_src_->setBufferSize(fmt.bytesForDuration(80000));
            mic_io_ = audio_src_->start();
            blog(LOG_INFO, "[StudioCam] PTT mic started '%s' rate=%d ch=%d fmt=%d io=%p",
                 in_dev_.description().toUtf8().constData(),
                 fmt.sampleRate(), fmt.channelCount(), static_cast<int>(fmt.sampleFormat()),
                 static_cast<void*>(mic_io_));
            if (mic_io_) {
                connect(mic_io_, &QIODevice::readyRead, this, &IntercomEngine::onMicAudioReady);
            }
        }
    } else {
        if (audio_src_) {
            audio_src_->stop();
            delete audio_src_;
            audio_src_ = nullptr;
            mic_io_ = nullptr;
        }
        pcm_accum_.clear();
        emit txLevelChanged(0.0f);
    }
}

void IntercomEngine::onMicAudioReady() {
    if (!mic_io_ || !ptt_active_.load() || !enc_) return;
    QByteArray raw = mic_io_->readAll();
    if (raw.isEmpty()) return;

    // Convert arbitrary PipeWire format (Float / Int16 / Int32, 1ch / 2ch, any rate) -> 48kHz mono Int16
    const int ch = std::max(1, active_in_fmt_.channelCount());
    const int bps = active_in_fmt_.bytesPerSample();
    if (bps <= 0) return;
    const int in_frames = raw.size() / (ch * bps);
    if (in_frames <= 0) return;

    std::vector<float> mono(static_cast<size_t>(in_frames));
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(raw.constData());
    for (int i = 0; i < in_frames; ++i) {
        double sum = 0.0;
        for (int c = 0; c < ch; ++c) {
            const uint8_t* sp = ptr + (i * ch + c) * bps;
            float v = 0.0f;
            if (active_in_fmt_.sampleFormat() == QAudioFormat::Float) {
                std::memcpy(&v, sp, sizeof(float));
            } else if (active_in_fmt_.sampleFormat() == QAudioFormat::Int16) {
                int16_t s16 = 0;
                std::memcpy(&s16, sp, sizeof(int16_t));
                v = s16 / 32768.0f;
            } else if (active_in_fmt_.sampleFormat() == QAudioFormat::Int32) {
                int32_t s32 = 0;
                std::memcpy(&s32, sp, sizeof(int32_t));
                v = static_cast<float>(s32 / 2147483648.0);
            }
            sum += v;
        }
        mono[static_cast<size_t>(i)] = static_cast<float>(sum / ch);
    }

    const double step = static_cast<double>(active_in_fmt_.sampleRate()) / static_cast<double>(SAMPLE_RATE);
    const float gain = std::clamp(input_gain_.load(), 0.2f, 4.0f);
    while (static_cast<int>(resamp_pos_) < in_frames) {
        const int idx = static_cast<int>(resamp_pos_);
        const float clamped = std::clamp(mono[static_cast<size_t>(idx)] * gain, -1.0f, 1.0f);
        const int16_t s16 = static_cast<int16_t>(clamped * 32767.0f);
        pcm_accum_.append(reinterpret_cast<const char*>(&s16), sizeof(int16_t));
        resamp_pos_ += step;
    }
    resamp_pos_ -= static_cast<double>(in_frames);

    const float gate = noise_gate_.load();
    while (pcm_accum_.size() >= FRAME_BYTES) {
        const auto* samples = reinterpret_cast<const opus_int16*>(pcm_accum_.constData());

        double sum_sq = 0.0;
        for (int i = 0; i < FRAME_SAMPLES; ++i) {
            double s = samples[i] / 32768.0;
            sum_sq += s * s;
        }
        float rms = static_cast<float>(std::sqrt(sum_sq / FRAME_SAMPLES));
        const bool gated = (gate > 0.001f && rms < gate);
        emit txLevelChanged(gated ? 0.0f : rms);

        if (gated) {
            pcm_accum_.remove(0, FRAME_BYTES);
            continue;
        }

        uint8_t opus_out[512];
        int nbytes = opus_encode(enc_, samples, FRAME_SAMPLES, opus_out, sizeof(opus_out));
        pcm_accum_.remove(0, FRAME_BYTES);

        if (nbytes > 0) {
            uint32_t seq = seq_.fetch_add(1);
            uint32_t target = target_cam_id_.load();
            auto pkt = encode_intercom_packet(0x03, 0, target, seq, opus_out, static_cast<uint16_t>(nbytes));
            route_packet_to_targets(pkt.data(), pkt.size(), 0, target);
        }
    }
}

void IntercomEngine::onUdpReadyRead() {
    while (udp_ && udp_->hasPendingDatagrams()) {
        QByteArray datagram;
        datagram.resize(static_cast<qsizetype>(udp_->pendingDatagramSize()));
        QHostAddress sender;
        quint16 port = 0;
        udp_->readDatagram(datagram.data(), datagram.size(), &sender, &port);
        handle_incoming_packet(reinterpret_cast<const uint8_t*>(datagram.constData()),
                               static_cast<size_t>(datagram.size()),
                               sender, port);
    }
}

void IntercomEngine::handle_incoming_packet(const uint8_t* data, size_t len, const QHostAddress& sender, uint16_t sender_port) {
    if (QThread::currentThread() != thread()) {
        // USB phones deliver talkback on the source's network thread
        const QByteArray copy(reinterpret_cast<const char*>(data), static_cast<qsizetype>(len));
        QMetaObject::invokeMethod(this, [this, copy, sender, sender_port]() {
            handle_incoming_packet(reinterpret_cast<const uint8_t*>(copy.constData()),
                                   static_cast<size_t>(copy.size()), sender, sender_port);
        }, Qt::QueuedConnection);
        return;
    }

    IntercomUdpHeader hdr{};
    if (!decode_intercom_header(data, len, hdr)) return;

    const bool is_director = (hdr.flags & 0x02) != 0;
    // Prevent OBS Director loopback freeze when talking to USB/localhost cameras (#1)
    if (is_director && hdr.src_cam_id == 0 && sender.isLoopback()) {
        return;
    }

    if (is_director && !sender.isNull()) {
        std::lock_guard<std::mutex> lk(mu_);
        last_director_addr_ = sender;
        last_director_port_ = sender_port;
    }

    if (is_director) {
        route_packet_to_targets(data, len, hdr.src_cam_id, hdr.target_cam_id);
    } else {
        // Drop duplicate incoming packets arriving via both UDP and TCP relay (#10)
        const uint64_t dedup_key = (static_cast<uint64_t>(hdr.src_cam_id) << 32) | hdr.seq;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (rx_seen_set_.count(dedup_key)) return;
            rx_seen_set_.insert(dedup_key);
            rx_seen_order_.push_back(dedup_key);
            if (rx_seen_order_.size() > 128) {
                rx_seen_set_.erase(rx_seen_order_.front());
                rx_seen_order_.pop_front();
            }
        }

        if ((hdr.flags & 0x08) != 0) {
            const int n_samples = static_cast<int>(hdr.opus_len / sizeof(int16_t));
            if (n_samples > 0 && sizeof(IntercomUdpHeader) + hdr.opus_len <= len) {
                std::vector<int16_t> aligned_pcm(static_cast<size_t>(n_samples));
                std::memcpy(aligned_pcm.data(), data + sizeof(IntercomUdpHeader), hdr.opus_len);
                write_pcm16_to_sink(aligned_pcm.data(), n_samples);
                emit rxActivityChanged(true, hdr.src_cam_id);
            }
        } else {
            decode_and_play_local(data + sizeof(IntercomUdpHeader), hdr.opus_len, hdr.src_cam_id);
        }
        std::lock_guard<std::mutex> lk(mu_);
        if (udp_ && !last_director_addr_.isNull() && last_director_port_ != 0 &&
            !(last_director_addr_.isLoopback() && last_director_port_ == udp_port_)) {
            udp_->writeDatagram(reinterpret_cast<const char*>(data), static_cast<qint64>(len),
                                last_director_addr_, last_director_port_);
        }
    }
}

void IntercomEngine::route_packet_to_targets(const uint8_t* raw_pkt, size_t len, uint32_t /*src_cam_id*/, uint32_t target_cam_id) {
    IntercomUdpHeader hdr{};
    bool decoded_pcm_ready = false;
    int16_t pcm_buf[FRAME_SAMPLES];
    int decoded_samples = 0;
    if (decode_intercom_header(raw_pkt, len, hdr) && (hdr.flags & 0x08) == 0 && dec_) {
        decoded_samples = opus_decode(dec_, raw_pkt + sizeof(IntercomUdpHeader), hdr.opus_len, pcm_buf, FRAME_SAMPLES, 0);
        decoded_pcm_ready = (decoded_samples > 0);
    }

    // Build Android-ready PCM16 packet(s) so BOTH UDP and TCP media relay deliver playable audio to Android
    std::vector<std::vector<uint8_t>> android_pkts;
    if (decoded_pcm_ready) {
        const int half = decoded_samples / 2;
        for (int part = 0; part < 2; ++part) {
            const int offset = part * half;
            const int count = (part == 0) ? half : (decoded_samples - half);
            android_pkts.push_back(encode_intercom_packet(
                static_cast<uint8_t>(hdr.flags | 0x08),
                hdr.src_cam_id,
                hdr.target_cam_id,
                hdr.seq * 2 + static_cast<uint32_t>(part),
                reinterpret_cast<const uint8_t*>(&pcm_buf[offset]),
                static_cast<uint16_t>(count * sizeof(int16_t))));
        }
    }

    // 1. Send over TCP media relay & Browser WebSocket relay (works without UDP 47472!)
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (usb_relay_) {
            if (!android_pkts.empty()) {
                for (const auto& ap : android_pkts) {
                    usb_relay_(target_cam_id, ap.data(), ap.size());
                }
            } else {
                usb_relay_(target_cam_id, raw_pkt, len);
            }
        }
        if (browser_relay_) {
            if (!android_pkts.empty()) {
                for (const auto& ap : android_pkts) {
                    browser_relay_(target_cam_id, ap.data(), ap.size());
                }
            } else {
                browser_relay_(target_cam_id, raw_pkt, len);
            }
        }
    }

    // 2. Also send over Wi-Fi UDP to matched camera(s), never looping back to our own port (#1)
    if (!udp_) return;
    const auto cams = CameraHub::instance().cameras();
    for (const auto& cam : cams) {
        if (target_cam_id != 0 && cam.cam_id != target_cam_id) continue;
        if (cam.peer_ip.empty()) continue;
        QHostAddress addr(QString::fromStdString(cam.peer_ip));
        if (addr.isNull()) continue;
        if (addr.isLoopback() && cam.intercom_udp_port == udp_port_) continue;

        if (!android_pkts.empty()) {
            for (const auto& ap : android_pkts) {
                udp_->writeDatagram(reinterpret_cast<const char*>(ap.data()),
                                    static_cast<qint64>(ap.size()),
                                    addr, cam.intercom_udp_port);
            }
        } else {
            udp_->writeDatagram(reinterpret_cast<const char*>(raw_pkt), static_cast<qint64>(len),
                                addr, cam.intercom_udp_port);
        }
    }
}

void IntercomEngine::decode_and_play_local(const uint8_t* opus_data, uint16_t opus_len, uint32_t src_cam_id) {
    if (!dec_ || !spk_io_) return;
    int16_t pcm[FRAME_SAMPLES];
    int decoded = opus_decode(dec_, opus_data, opus_len, pcm, FRAME_SAMPLES, 0);
    if (decoded > 0) {
        write_pcm16_to_sink(pcm, decoded);
        emit rxActivityChanged(true, src_cam_id);
    }
}

} // namespace studiocam
