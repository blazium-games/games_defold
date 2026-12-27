#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace blazium {

// A small baseline JPEG encoder (4:4:4) for the picture in a bug report.
// rgb holds width * height * 3 bytes, the top row first. Returns "" for wrong sizes.
std::string encode_jpeg(const std::vector<uint8_t>& rgb, int width, int height, int quality);

// Turns tightly packed BGRA into RGB, and makes it smaller when a side is longer than most.
std::vector<uint8_t> shrink_picture(const uint8_t* bgra, int width, int height, int most, int& out_width, int& out_height);

} // namespace blazium
