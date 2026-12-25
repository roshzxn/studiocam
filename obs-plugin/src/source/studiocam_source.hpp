#pragma once

#include <obs-module.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace studiocam {

void register_studiocam_source();
void relay_usb_intercom_to_sources(uint32_t target_cam_id, const uint8_t* framed_pkt, size_t len);
std::vector<std::string> set_source_paused(
    const std::string& device_id,
    const std::string& source_name,
    const std::string& peer_ip,
    bool paused);

} // namespace studiocam
