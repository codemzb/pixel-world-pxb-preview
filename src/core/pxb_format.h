// pxb_format.h - shared PXB container and decoded-image types.
// Payload layout (after gzip): "PXB1" + u16 major + u16 minor + u64 json_len
// + UTF-8 JSON metadata + data section (all integers little-endian).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pxb {

static constexpr char kMagic[4] = {'P', 'X', 'B', '1'};

struct SceneInfo {
    std::string dimension;       // raw, e.g. "2", "2.5", "3"
    int width = 0;
    int height = 0;
    int depth = 0;               // 3D depth (0 for 2D/2.5D)
    std::string color_depth;     // e.g. "8-bit"
    std::string coordinate;      // e.g. "cartesian_top_left", "cartesian_z_up"
    std::string source_plane;    // "ground" or "front"
    std::string main_face;       // "top", "front", "back", "left", "right", "bottom"
};

struct DocumentMeta {
    std::string title;
    std::string generator;
    std::string created_at;
    std::string updated_at;
    std::string palette_id;
    std::string palette_version;
    std::string version;
    std::string content_type;
};

struct RgbaImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // width*height*4, row-major, RGBA

    // Dimensions stay valid after CPU pixels are discarded post-GPU upload.
    bool empty() const { return width <= 0 || height <= 0; }
    size_t byte_size() const { return (size_t)width * (size_t)height * 4u; }
};

struct LayerInfo {
    std::string name;
    int id = 0;
    bool visible = true;
    RgbaImage preview;           // texture_table flavor only; empty for classic
};

struct FrameInfo {
    RgbaImage image;
    int duration_ms = -1;        // -1 = unspecified -> fall back to global fps
};

struct V14Run {
    uint32_t rgba = 0;           // packed R | (G<<8) | (B<<16) | (A<<24)
    int32_t y = 0;
    int32_t x = 0;
    uint32_t len = 0;
};

struct V14LayerData {
    std::string name;
    bool visible = true;
    bool is_group = false;       // 0xFD group layer placeholder
    float opacity = 1.0f;
    uint8_t blend_mode = 0;
    int ref_frame = -1;          // >= 0: reuse this layer from ref_frame (0xFE)
    std::vector<V14Run> runs;    // horizontal RLE or expanded sparse runs
};

struct V14FrameData {
    int duration_ms = -1;
    std::vector<V14LayerData> layers;
};

struct V14Scene {
    int width = 0;
    int height = 0;
    std::vector<V14FrameData> frames;
};

struct Voxel {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    uint32_t rgba = 0;           // packed R | (G<<8) | (B<<16) | (A<<24)
};

struct VoxelLayerData {
    std::string name;
    bool visible = true;
    bool is_group = false;
    float opacity = 1.0f;
    int32_t elevation = 0;
    int ref_frame = -1;
    std::vector<Voxel> voxels;
};

struct VoxelFrameData {
    int duration_ms = -1;
    std::vector<VoxelLayerData> layers;
};

struct VoxelScene {
    bool is_25d = false;
    int width = 0;
    int height = 0;
    int depth = 0;
    std::string source_plane;
    std::string main_face;
    int32_t min_x = 0, min_y = 0, min_z = 0;
    int32_t max_x = 0, max_y = 0, max_z = 0;
    bool bounds_valid = false;
    size_t total_voxels = 0;
    std::vector<VoxelFrameData> frames;
};

struct PxbDocument {
    uint16_t version_major = 0;
    uint16_t version_minor = 0;
    uint16_t header_flags = 0;
    DocumentMeta meta;
    SceneInfo scene;
    std::vector<FrameInfo> frame_images;
    RgbaImage thumbnail;
    int thumbnail_preview_index = 0;
    std::vector<LayerInfo> layers;
    std::shared_ptr<V14Scene> v14;      // non-null for PXB1 v1-v9 2D binary format
    std::shared_ptr<VoxelScene> voxel;  // non-null for PXB1 2.5D/3D spatial voxel format

    bool is_spatial() const { return voxel != nullptr; }
    bool ok() const { return !frame_images.empty() || !thumbnail.empty() || voxel != nullptr; }
    int frame_count() const { return (int)frame_images.size(); }
    bool has_layer_previews() const {
        if ((v14 || voxel) && !layers.empty()) return true;
        for (const auto& l : layers)
            if (!l.preview.empty()) return true;
        return false;
    }
};

} // namespace pxb
