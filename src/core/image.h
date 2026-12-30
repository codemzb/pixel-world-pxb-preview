// image.h - PNG / data-URI decoding and nearest-neighbour thumbnail scaling.
#pragma once

#include "pxb_format.h"
#include <cstdint>
#include <string>

namespace pxb {

RgbaImage decode_image_rgba(const uint8_t* data, size_t size);
inline RgbaImage decode_image_rgba(const std::vector<uint8_t>& buf) {
    return buf.empty() ? RgbaImage{} : decode_image_rgba(buf.data(), buf.size());
}

RgbaImage decode_data_uri_rgba(const std::string& uri);
RgbaImage load_png_file(const std::string& path);

// Scale `src` onto a transparent NxN canvas preserving aspect ratio.
RgbaImage fit_square_nearest(const RgbaImage& src, int n);

bool is_png(const uint8_t* data, size_t size);

} // namespace pxb
