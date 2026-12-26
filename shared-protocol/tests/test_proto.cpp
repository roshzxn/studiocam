#include "../include/studiocam_proto.h"
#include "../../obs-plugin/src/browser/mini_qr.hpp"
#include <cassert>
#include <iostream>
#include <vector>

using namespace studiocam;

int main() {
    // 1. Media frame round-trip
    const uint8_t sample_nal[] = {0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x1F};
    uint64_t ts = 1234567890123ULL;
    auto frame = encode_media_frame(
        PacketType::VideoNal,
        FLAG_CODEC_H264 | FLAG_KEYFRAME,
        ts,
        sample_nal,
        sizeof(sample_nal));

    assert(frame.size() == sizeof(MediaFrameHeader) + sizeof(sample_nal));
    MediaFrameHeader hdr{};
    assert(decode_media_header(frame.data(), frame.size(), hdr));
    assert(hdr.type == static_cast<uint8_t>(PacketType::VideoNal));
    assert(hdr.flags == (FLAG_CODEC_H264 | FLAG_KEYFRAME));
    assert(hdr.timestamp_us == ts);
    assert(hdr.payload_len == sizeof(sample_nal));
    assert(std::memcmp(frame.data() + sizeof(MediaFrameHeader), sample_nal, sizeof(sample_nal)) == 0);

    // 2. Intercom Opus round-trip
    const uint8_t fake_opus[] = {0xF8, 0xFF, 0xFE, 0x11, 0x22, 0x33};
    auto icom = encode_intercom_packet(0x03, 0, 2, 42, fake_opus, sizeof(fake_opus));
    IntercomUdpHeader ihdr{};
    assert(decode_intercom_header(icom.data(), icom.size(), ihdr));
    assert(ihdr.version == PROTO_VERSION);
    assert(ihdr.flags == 0x03);
    assert(ihdr.src_cam_id == 0);
    assert(ihdr.target_cam_id == 2);
    assert(ihdr.seq == 42);
    assert(ihdr.opus_len == sizeof(fake_opus));

    // 3. Browser MJPEG frame round-trip
    const uint8_t fake_jpeg[] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0xFF, 0xD9};
    auto mjpeg_frame = encode_media_frame(
        PacketType::VideoNal,
        FLAG_CODEC_MJPEG | FLAG_KEYFRAME,
        456789ULL,
        fake_jpeg,
        sizeof(fake_jpeg));
    MediaFrameHeader mhdr{};
    assert(decode_media_header(mjpeg_frame.data(), mjpeg_frame.size(), mhdr));
    assert((mhdr.flags & 0x0F) == FLAG_CODEC_MJPEG);
    assert(mhdr.payload_len == sizeof(fake_jpeg));

    // 4. QR Matrix encoding verification
    auto qr = encode_qr_l("https://192.168.1.50:47475/#pin=123456");
    assert(qr.size == 29);
    const int expected_top[29] = {
        1,1,1,1,1,1,1, 0, 0,1,0,0,1,0,0,1,1,0,0,1,1, 0, 1,1,1,1,1,1,1
    };
    for (int x = 0; x < 29; ++x) {
        assert(qr.get(x, 0) == (expected_top[x] != 0));
    }

    // 5. Invalid magic rejection
    uint8_t bad[32] = {0};
    assert(!decode_media_header(bad, sizeof(bad), hdr));
    assert(!decode_intercom_header(bad, sizeof(bad), ihdr));

    std::cout << "All StudioCam protocol unit tests passed.\n";
    return 0;
}
