#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace studiocam {

static constexpr uint8_t PROTO_MAGIC_0 = 'S';
static constexpr uint8_t PROTO_MAGIC_1 = 'C';
static constexpr uint16_t PROTO_VERSION = 2;

static constexpr uint16_t DEFAULT_MEDIA_PORT    = 47470;
static constexpr uint16_t DEFAULT_CONTROL_PORT  = 47471;
static constexpr uint16_t DEFAULT_INTERCOM_PORT = 47472;
static constexpr const char* MDNS_SERVICE_TYPE  = "_studiocam._tcp.local.";

enum class PacketType : uint8_t {
    VideoNal      = 1, // Annex-B H.264/HEVC or MJPEG frame
    AudioCam      = 2, // Camera mic PCM/AAC (for broadcast if enabled)
    IntercomOpus  = 3, // Multiplexed Opus 20ms frame (over USB TCP)
    MetaFace      = 4, // Normalized face bounding box (float x,y,w,h,conf)
    PreviewThumb  = 5, // Low-FPS JPEG thumbnail for Director cards
    KeepAlive     = 6,
    DeviceId      = 7, // Phone's device id, sent first on every media connection
};

enum VideoCodecFlag : uint8_t {
    FLAG_CODEC_H264   = 0x01,
    FLAG_CODEC_HEVC   = 0x02,
    FLAG_CODEC_MJPEG  = 0x03,
    FLAG_KEYFRAME     = 0x10,
    FLAG_PRIORITY     = 0x20,
};

#pragma pack(push, 1)
struct MediaFrameHeader {
    uint8_t  magic[2];      // 'S', 'C'
    uint8_t  type;          // PacketType
    uint8_t  flags;         // VideoCodecFlag / priority bits
    uint64_t timestamp_us;  // Monotonic microseconds (big-endian on wire)
    uint32_t payload_len;   // Payload length in bytes (big-endian on wire)
};

struct IntercomUdpHeader {
    uint8_t  magic[2];      // 'S', 'I'
    uint8_t  version;       // 2
    uint8_t  flags;         // bit 0: ptt_active, bit 1: is_director, bit 2: ifb_program
    uint32_t src_cam_id;    // 0 = OBS PC Director, >=1 = mobile/director client id
    uint32_t target_cam_id; // 0 = ALL_CAMS, >=1 = specific camera id
    uint32_t seq;           // Monotonic sequence counter
    uint16_t opus_len;      // Encoded Opus frame byte length
};

struct FaceMetaPayload {
    float x;          // Normalized [0..1] left
    float y;          // Normalized [0..1] top
    float width;      // Normalized [0..1] width
    float height;     // Normalized [0..1] height
    float confidence; // [0..1]
};
#pragma pack(pop)

static_assert(sizeof(MediaFrameHeader) == 16, "MediaFrameHeader must be 16 bytes");
static_assert(sizeof(IntercomUdpHeader) == 18, "IntercomUdpHeader must be 18 bytes");
static_assert(sizeof(FaceMetaPayload) == 20, "FaceMetaPayload must be 20 bytes");

inline void write_be16(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>((v >> 8) & 0xFF);
    dst[1] = static_cast<uint8_t>(v & 0xFF);
}

inline void write_be32(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    dst[1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    dst[2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    dst[3] = static_cast<uint8_t>(v & 0xFF);
}

inline void write_be64(uint8_t* dst, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        dst[i] = static_cast<uint8_t>((v >> (56 - i * 8)) & 0xFF);
    }
}

inline uint16_t read_be16(const uint8_t* src) {
    return (static_cast<uint16_t>(src[0]) << 8) | static_cast<uint16_t>(src[1]);
}

inline uint32_t read_be32(const uint8_t* src) {
    return (static_cast<uint32_t>(src[0]) << 24) |
           (static_cast<uint32_t>(src[1]) << 16) |
           (static_cast<uint32_t>(src[2]) << 8)  |
           static_cast<uint32_t>(src[3]);
}

inline uint64_t read_be64(const uint8_t* src) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v = (v << 8) | static_cast<uint64_t>(src[i]);
    }
    return v;
}

inline std::vector<uint8_t> encode_media_frame(
    PacketType type, uint8_t flags, uint64_t timestamp_us,
    const uint8_t* payload, uint32_t payload_len)
{
    std::vector<uint8_t> out(sizeof(MediaFrameHeader) + payload_len);
    out[0] = PROTO_MAGIC_0;
    out[1] = PROTO_MAGIC_1;
    out[2] = static_cast<uint8_t>(type);
    out[3] = flags;
    write_be64(&out[4], timestamp_us);
    write_be32(&out[12], payload_len);
    if (payload_len > 0 && payload != nullptr) {
        std::memcpy(&out[16], payload, payload_len);
    }
    return out;
}

inline bool decode_media_header(const uint8_t* buf, size_t len, MediaFrameHeader& hdr) {
    if (len < sizeof(MediaFrameHeader)) return false;
    if (buf[0] != PROTO_MAGIC_0 || buf[1] != PROTO_MAGIC_1) return false;
    hdr.magic[0] = buf[0];
    hdr.magic[1] = buf[1];
    hdr.type = buf[2];
    hdr.flags = buf[3];
    hdr.timestamp_us = read_be64(&buf[4]);
    hdr.payload_len = read_be32(&buf[12]);
    return true;
}

inline std::vector<uint8_t> encode_intercom_packet(
    uint8_t flags, uint32_t src_cam_id, uint32_t target_cam_id,
    uint32_t seq, const uint8_t* opus_data, uint16_t opus_len)
{
    std::vector<uint8_t> out(sizeof(IntercomUdpHeader) + opus_len);
    out[0] = 'S';
    out[1] = 'I';
    out[2] = static_cast<uint8_t>(PROTO_VERSION);
    out[3] = flags;
    write_be32(&out[4], src_cam_id);
    write_be32(&out[8], target_cam_id);
    write_be32(&out[12], seq);
    write_be16(&out[16], opus_len);
    if (opus_len > 0 && opus_data != nullptr) {
        std::memcpy(&out[18], opus_data, opus_len);
    }
    return out;
}

inline bool decode_intercom_header(const uint8_t* buf, size_t len, IntercomUdpHeader& hdr) {
    if (len < sizeof(IntercomUdpHeader)) return false;
    if (buf[0] != 'S' || buf[1] != 'I') return false;
    hdr.magic[0] = buf[0];
    hdr.magic[1] = buf[1];
    hdr.version = buf[2];
    hdr.flags = buf[3];
    hdr.src_cam_id = read_be32(&buf[4]);
    hdr.target_cam_id = read_be32(&buf[8]);
    hdr.seq = read_be32(&buf[12]);
    hdr.opus_len = read_be16(&buf[16]);
    return len >= sizeof(IntercomUdpHeader) + hdr.opus_len;
}

} // namespace studiocam
