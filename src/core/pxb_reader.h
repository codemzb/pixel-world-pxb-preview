// pxb_reader.h - full and lazy-thumbnail .pxb readers.
#pragma once

#include "pxb_format.h"
#include <cstdint>
#include <string>
#include <vector>

namespace pxb {

struct ReadResult {
    PxbDocument doc;
    std::string error;
    bool ok() const { return error.empty() && doc.ok(); }
};

ReadResult read_pxb(const std::vector<uint8_t>& file_bytes);
ReadResult read_pxb_file(const std::string& path);

// Render one frame of a PXB1 binary 2D scene into RGBA pixels (zero-cleared first).
// If `layer_vis` is non-null, its entries override each layer's stored visibility.
bool render_v14_frame(const V14Scene& scene, int frame_idx,
                      const std::vector<bool>* layer_vis, RgbaImage& out);

// Lazy partial read of just the thumbnail (or frame0 / data-URI / CPU voxel fallback),
// fitted onto a square canvas of edge `thumb_n`.
RgbaImage read_thumbnail_memory(const std::vector<uint8_t>& file_bytes,
                                int thumb_n = 256);

} // namespace pxb
