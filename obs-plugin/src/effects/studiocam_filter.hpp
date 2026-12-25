#pragma once

#include <obs-module.h>
#include <string>

namespace studiocam {

void register_studiocam_filter();

// Push normalized face box [0..1] from phone Vision / ML Kit to auto-frame filter(s)
void update_autoframe_face(const std::string& source_name, float x, float y, float w, float h, float conf);

// Update Virtual PTZ or LUT parameters programmatically from CameraHub / Dock / Director
void apply_filter_ptz(const std::string& source_name, float zoom, float pan_x, float pan_y, bool auto_frame);
void apply_filter_grade(const std::string& source_name, float exposure, float contrast, float saturation, float warmth, float tint, const std::string& lut_path, float lut_amount);

} // namespace studiocam
