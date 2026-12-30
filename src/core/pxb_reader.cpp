// pxb_reader.cpp
#include "pxb_reader.h"
#include "fileutil.h"
#include "gzip.h"
#include "image.h"
#include "json_min.h"
#include "pxb_voxel.h"
#include "miniz.h"   // mz_crc32

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace pxb {
namespace {

constexpr uint16_t kFlagHasTextures = 1u << 0;
constexpr uint16_t kFlagHasPreviews = 1u << 1;
constexpr uint16_t kFlagHasChecksum = 1u << 2;
constexpr size_t kMaxExpandedRunVoxels = 16000000u;

enum class PreviewKind { Unknown, Thumbnail, Frame };

struct PreviewItem {
    PreviewKind kind = PreviewKind::Unknown;
    int frame_index = -1;
    uint64_t offset = 0;
    uint64_t length = 0;
    int duration_ms = -1;
};

struct LayerHierMeta {
    std::string name;
    int32_t elevation = 0;
    bool is_group = false;
    bool is_reference = false;
};

struct PxbHeader {
    DocumentMeta meta;
    SceneInfo scene;
    uint16_t version_major = 0;
    uint16_t version_minor = 0;
    uint16_t header_flags = 0;
    uint32_t reserved = 0;
    int thumbnail_preview_index = 0;
    std::string thumbnail_data_uri;
    std::string color_mode;
    int32_t world_anchor[2] = {0, 0};
    std::vector<uint32_t> palette_rgba;       // packed R | (G<<8) | (B<<16) | (A<<24)
    std::vector<int> frame_durations_ms;      // optional override from frame_durations_us
    std::vector<LayerHierMeta> layer_hier;

    size_t data_start = 0;
    size_t preview_blob_off = 0;
    size_t binary_start = 0;
    std::vector<PreviewItem> previews;

    // Thumbnail selection for the lazy path.
    uint64_t thumb_off = 0, thumb_len = 0;
    int thumb_kind = -1;   // 0 = explicit thumbnail, -1 = none
    uint64_t frame0_off = 0, frame0_len = 0;
    std::string error;
};

inline uint16_t read_u16_le(const uint8_t* p) {
    uint16_t v = 0;
    memcpy(&v, p, 2);
    return v;
}

inline uint32_t read_u32_le(const uint8_t* p) {
    uint32_t v = 0;
    memcpy(&v, p, 4);
    return v;
}

inline int32_t read_i32_le(const uint8_t* p) {
    int32_t v = 0;
    memcpy(&v, p, 4);
    return v;
}

// Convert pixel-world-core packed RGBA ((r<<24)|(g<<16)|(b<<8)|a) to
// RgbaImage/GL little-endian packed RGBA (r|(g<<8)|(b<<16)|(a<<24)).
inline uint32_t unpack_core_rgba(uint32_t u) {
    const uint32_t r = (u >> 24) & 0xFFu;
    const uint32_t g = (u >> 16) & 0xFFu;
    const uint32_t b = (u >> 8) & 0xFFu;
    const uint32_t a = u & 0xFFu;
    return r | (g << 8) | (b << 16) | (a << 24);
}

inline uint32_t pack_rgba_f(double r, double g, double b, double a) {
    auto c8 = [](double v) -> uint32_t {
        if (v < 0.0) v = 0.0;
        if (v > 1.0) v = 1.0;
        return (uint32_t)(v * 255.0 + 0.5);
    };
    return c8(r) | (c8(g) << 8) | (c8(b) << 16) | (c8(a) << 24);
}

inline void read_header16(const uint8_t* p, uint16_t& vmaj, uint16_t& vmin,
                          uint16_t& flags, uint64_t& json_len, uint32_t& reserved) {
    memcpy(&vmaj, p + 4, 2);
    if (vmaj == 2) {
        memcpy(&vmin, p + 6, 2);
        flags = 0;
        memcpy(&json_len, p + 8, 8);
        reserved = 0;
    } else {
        vmin = 0;
        memcpy(&flags, p + 6, 2);
        uint32_t jl = 0;
        memcpy(&jl, p + 8, 4);
        json_len = jl;
        memcpy(&reserved, p + 12, 4);
    }
}

bool is_dim_25d(const std::string& dim) {
    return dim == "2.5" || dim == "2.5d" || dim == "2.5D";
}

bool is_spatial_dim(const std::string& dim) {
    return is_dim_25d(dim) || dim == "3" || dim == "3d" || dim == "3D";
}

PreviewKind kind_from_string(const std::string& s) {
    if (s == "thumbnail") return PreviewKind::Thumbnail;
    if (s == "frame") return PreviewKind::Frame;
    return PreviewKind::Unknown;
}

uint64_t max_table_end(const json::ValuePtr& arr) {
    if (!arr || !arr->is_array()) return 0;
    uint64_t end = 0;
    for (const auto& entry : arr->arr) {
        if (!entry) continue;
        uint64_t off = 0, len = 0;
        if (const auto ov = (*entry)["offset"]) {
            double v = ov->as_number(0);
            if (v > 0.0) off = (uint64_t)v;
        }
        if (const auto lv = (*entry)["length"]) {
            double v = lv->as_number(0);
            if (v > 0.0) len = (uint64_t)v;
        }
        if (len <= UINT64_MAX - off) end = std::max(end, off + len);
    }
    return end;
}

// Single-pass parser for the 16-byte header, JSON metadata, and optional
// texture_table / preview_table (shared by read_pxb and read_thumbnail_memory).
bool parse_pxb_header(const std::vector<uint8_t>& payload, PxbHeader& h) {
    h = PxbHeader{};
    if (payload.size() < 16) { h.error = "payload too small"; return false; }
    if (memcmp(payload.data(), kMagic, 4) != 0) { h.error = "bad magic"; return false; }

    uint64_t json_len = 0;
    read_header16(payload.data(), h.version_major, h.version_minor,
                  h.header_flags, json_len, h.reserved);
    if (json_len > payload.size() - 16) { h.error = "json length out of range"; return false; }

    std::string json_text((const char*)&payload[16], (size_t)json_len);
    std::string jerr;
    auto root = json::Parser::parse(json_text, &jerr);
    if (!root) { h.error = "JSON parse error: " + jerr; return false; }

    auto& m = h.meta;
    m.version = (h.version_major == 2)
                    ? (std::to_string(h.version_major) + "." + std::to_string(h.version_minor))
                    : ("v" + std::to_string(h.version_major));
    m.title = root->get("title");
    m.generator = root->get("generator");
    m.content_type = root->get("content_type");
    std::string json_version = root->get("version");
    if (!json_version.empty()) m.version = std::move(json_version);

    h.color_mode = root->get("color_mode");

    if (const auto meta = (*root)["metadata"]) {
        m.created_at = meta->get("created_at");
        m.updated_at = meta->get("updated_at");
        m.palette_id = meta->get("palette_id");
        m.palette_version = meta->get("palette_version");
        std::string g = meta->get("generator");
        if (!g.empty()) m.generator = std::move(g);
        std::string t = meta->get("title");
        if (!t.empty()) m.title = std::move(t);
        std::string turl = meta->get("thumbnail_url");
        if (turl.compare(0, 5, "data:") == 0) h.thumbnail_data_uri = std::move(turl);
        if (const auto ti = (*meta)["_thumbnail_preview_index"])
            h.thumbnail_preview_index = ti->as_int(0);
    }

    if (const auto scene = (*root)["scene"]) {
        if (const auto dv = (*scene)["dimension"]) {
            if (dv->is_number()) {
                if (fabs(dv->num - round(dv->num)) < 1e-6) {
                    h.scene.dimension = std::to_string((int)llround(dv->num));
                } else {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "%.6g", dv->num);
                    h.scene.dimension = buf;
                }
            } else {
                h.scene.dimension = dv->as_string("");
            }
        }
        if (const auto sz = (*scene)["size"]) {
            if (const auto wv = (*sz)["width"]) h.scene.width = wv->as_int(0);
            if (const auto hv = (*sz)["height"]) h.scene.height = hv->as_int(0);
            if (const auto dp = (*sz)["depth"]) h.scene.depth = dp->as_int(0);
        }
        h.scene.color_depth = scene->get("color_depth");
        h.scene.coordinate = scene->get("coordinate");
        h.scene.source_plane = scene->get("source_plane");
        h.scene.main_face = scene->get("main_face");
        h.world_anchor[0] = 0;
        h.world_anchor[1] = std::max(0, h.scene.height - 1);
        if (const auto wa = (*scene)["world_anchor"]; wa && wa->is_array() && wa->arr.size() >= 2) {
            if (wa->arr[0]) h.world_anchor[0] = wa->arr[0]->as_int(0);
            if (wa->arr[1]) h.world_anchor[1] = wa->arr[1]->as_int(h.world_anchor[1]);
        }
    }

    if (const auto pal = (*root)["palette"]; pal && pal->is_object()) {
        if (const auto cols = (*pal)["colors"]; cols && cols->is_array()) {
            h.palette_rgba.reserve(cols->arr.size());
            for (const auto& c : cols->arr) {
                if (!c || !c->is_object()) { h.palette_rgba.push_back(0); continue; }
                const double r = (*c)["r"] ? (*c)["r"]->as_number(0.0) : 0.0;
                const double g = (*c)["g"] ? (*c)["g"]->as_number(0.0) : 0.0;
                const double b = (*c)["b"] ? (*c)["b"]->as_number(0.0) : 0.0;
                const double a = (*c)["a"] ? (*c)["a"]->as_number(1.0) : 1.0;
                h.palette_rgba.push_back(pack_rgba_f(r, g, b, a));
            }
        }
    }

    if (const auto fdus = (*root)["frame_durations_us"]; fdus && fdus->is_array()) {
        h.frame_durations_ms.reserve(fdus->arr.size());
        for (const auto& v : fdus->arr) {
            double us = v ? v->as_number(0.0) : 0.0;
            if (us > 0.0) {
                int ms = (int)((us + 500.0) / 1000.0);
                h.frame_durations_ms.push_back(std::max(1, ms));
            } else {
                h.frame_durations_ms.push_back(-1);
            }
        }
    }

    if (const auto lh = (*root)["layer_hierarchy"]; lh && lh->is_array()) {
        h.layer_hier.reserve(lh->arr.size());
        for (const auto& item : lh->arr) {
            LayerHierMeta lm;
            if (item && item->is_object()) {
                lm.name = item->get("name");
                if (const auto ev = (*item)["elevation"]) lm.elevation = ev->as_int(0);
                lm.is_group = (item->get("type") == "group");
                if (const auto ir = (*item)["is_reference"]) lm.is_reference = ir->b;
            }
            h.layer_hier.push_back(std::move(lm));
        }
    }

    if (const auto ti = (*root)["thumbnail_preview_index"])
        h.thumbnail_preview_index = ti->as_int(0);

    h.data_start = 16 + (size_t)json_len;

    static constexpr uint64_t kMaxOff = (uint64_t)1 << 31;
    uint64_t tex_blob_len = 0;
    if (h.version_major != 2 && (h.header_flags & kFlagHasTextures)) {
        tex_blob_len = max_table_end((*root)["texture_table"]);
    }
    h.preview_blob_off = h.data_start;
    if (h.version_major != 2 && tex_blob_len <= kMaxOff - h.data_start)
        h.preview_blob_off = h.data_start + (size_t)tex_blob_len;

    uint64_t preview_blob_len = 0;
    // preview_table is optional (texture_table flavor uses thumbnail_url + source records).
    if (const auto pt = (*root)["preview_table"]; pt && pt->is_array()) {
        h.previews.reserve(pt->arr.size());
        for (const auto& entry : pt->arr) {
            if (!entry) continue;
            PreviewItem pi;
            pi.kind = kind_from_string(entry->get("type"));
            if (const auto ov = (*entry)["offset"]) {
                double v = ov->as_number(0);
                if (v > 0.0) pi.offset = (uint64_t)v;
            }
            if (const auto lv = (*entry)["length"]) {
                double v = lv->as_number(0);
                if (v > 0.0) pi.length = (uint64_t)v;
            }
            if (pi.length <= UINT64_MAX - pi.offset)
                preview_blob_len = std::max(preview_blob_len, pi.offset + pi.length);
            if (pi.kind == PreviewKind::Frame) {
                if (const auto fi = (*entry)["frame_index"]) pi.frame_index = fi->as_int(-1);
                const auto di = (*entry)["duration"];
                const auto ti = di ? di : (*entry)["time"];
                if (ti) {
                    int v = (int)ti->as_number(0);
                    if (v > 0) pi.duration_ms = v;
                }
                if (h.frame0_len == 0 || pi.frame_index == 0) {
                    h.frame0_off = pi.offset;
                    h.frame0_len = pi.length;
                }
            } else if (pi.kind == PreviewKind::Thumbnail) {
                h.thumb_off = pi.offset;
                h.thumb_len = pi.length;
                h.thumb_kind = 0;
            }
            h.previews.push_back(pi);
        }
    }

    h.binary_start = h.data_start;
    if (h.version_major != 2) {
        h.binary_start = h.preview_blob_off;
        if ((h.header_flags & kFlagHasPreviews) && preview_blob_len <= kMaxOff - h.preview_blob_off)
            h.binary_start = h.preview_blob_off + (size_t)preview_blob_len;
    }
    return true;
}

// Match a length-prefixed "Frame N" / "Layer N" marker at byte offset `i`.
bool match_marker(const std::vector<uint8_t>& r, size_t i, bool require_space,
                  bool& is_frame, size_t& name_end, int* idx_out) {
    if (i + 1 >= r.size()) return false;
    uint8_t L = r[i];
    if (L < (require_space ? 7 : 6) || L > 48 || i + 1 + L > r.size()) return false;
    const char* p = (const char*)&r[i + 1];
    if (p[0] != 'F' && p[0] != 'L') return false;
    is_frame = (memcmp(p, "Frame", 5) == 0);
    bool is_layer = !is_frame && (memcmp(p, "Layer", 5) == 0);
    if (!is_frame && !is_layer) return false;
    const char* q = p + 5;
    size_t rem = (size_t)L - 5;
    size_t k = 0;
    if (require_space) {
        if (rem < 2 || q[0] != ' ') return false;
        k = 1;
    } else {
        while (k < rem && (q[k] == ' ' || q[k] == '\t')) ++k;
    }
    if (k >= rem) return false;
    int idx = 0;
    for (; k < rem; ++k) {
        if (q[k] < '0' || q[k] > '9') return false;
        if (idx_out && idx < 100000000) idx = idx * 10 + (q[k] - '0');
    }
    name_end = i + 1 + L;
    if (idx_out) *idx_out = idx;
    return true;
}

void scan_source_names(const std::vector<uint8_t>& r, size_t source_off,
                       std::vector<std::string>& layers) {
    std::set<std::string> seen;
    for (size_t i = source_off; i + 1 < r.size(); ++i) {
        bool is_frame = false;
        size_t name_end = 0;
        if (!match_marker(r, i, false, is_frame, name_end, nullptr) || is_frame) continue;
        std::string s((const char*)&r[i + 1], r[i]);
        if (seen.insert(s).second) layers.push_back(std::move(s));
    }
}

bool verify_gzip_trailer(const std::vector<uint8_t>& file_bytes,
                         const std::vector<uint8_t>& payload) {
    if (file_bytes.size() < 18) return false;
    size_t t = file_bytes.size() - 8;
    auto le32 = [&](size_t o) {
        return (uint32_t)file_bytes[o] | ((uint32_t)file_bytes[o + 1] << 8) |
               ((uint32_t)file_bytes[o + 2] << 16) | ((uint32_t)file_bytes[o + 3] << 24);
    };
    uint32_t calc = (uint32_t)mz_crc32(MZ_CRC32_INIT, payload.data(), payload.size());
    return calc == le32(t) && (uint32_t)(payload.size() & 0xffffffffULL) == le32(t + 4);
}

bool extract_json_string_field(const uint8_t* buf, size_t len,
                               const char* key, std::string& out) {
    const size_t klen = strlen(key);
    if (len < klen + 4) return false;
    for (size_t i = 0; i + klen + 2 < len; ++i) {
        if (buf[i] != '"' || memcmp(buf + i + 1, key, klen) != 0) continue;
        size_t j = i + 1 + klen;
        if (j >= len || buf[j] != '"') continue;
        while (j < len && buf[j] != ':') ++j;
        while (j < len && buf[j] != '"') ++j;
        if (j >= len) return false;
        size_t start = ++j;
        while (j < len && buf[j] != '"') ++j;
        if (j >= len) return false;
        out.assign((const char*)buf + start, j - start);
        return true;
    }
    return false;
}

std::vector<std::pair<std::string, RgbaImage>>
extract_record_previews(const std::vector<uint8_t>& r, size_t source_off, bool want_frame) {
    std::vector<std::pair<std::string, RgbaImage>> out;
    struct Mark { size_t rec_start, name_end; int idx; std::string name; };
    std::vector<Mark> marks;
    for (size_t i = source_off; i + 1 < r.size(); ++i) {
        bool is_frame = false;
        size_t name_end = 0;
        int idx = 0;
        if (!match_marker(r, i, true, is_frame, name_end, &idx) || is_frame != want_frame)
            continue;
        marks.push_back({i, name_end, idx, std::string((const char*)&r[i + 1], r[i])});
    }
    if (marks.empty()) return out;

    std::map<int, std::pair<std::string, RgbaImage>> by_index;
    for (size_t m = 0; m < marks.size(); ++m) {
        size_t start = marks[m].name_end;
        size_t end = (m + 1 < marks.size()) ? marks[m + 1].rec_start : r.size();
        if (end <= start) continue;
        // Stop before a following record of either kind.
        for (size_t k = start; k + 7 < end; ++k) {
            uint8_t Lb = r[k];
            if (Lb >= 6 && Lb <= 48 && k + 1 + Lb <= end &&
                (memcmp(&r[k + 1], "Frame ", 6) == 0 ||
                 memcmp(&r[k + 1], "Layer ", 6) == 0)) {
                end = k;
                break;
            }
        }
        std::string uri;
        if (!extract_json_string_field(r.data() + start, end - start, "preview_data_url", uri))
            continue;
        RgbaImage img = decode_data_uri_rgba(uri);
        if (!img.empty())
            by_index.emplace(marks[m].idx, std::make_pair(marks[m].name, std::move(img)));
    }
    for (auto& kv : by_index) out.push_back(std::move(kv.second));
    return out;
}

inline int base_axis_for_plane(const std::string& source_plane) {
    return (source_plane == "front") ? 1 : 2;
}

inline void pixel_to_voxel(int32_t x, int32_t y, int base_axis,
                           const int32_t anchor[2], int32_t out[3]) {
    const int64_t px = (int64_t)anchor[0] + (int64_t)x;
    const int64_t v  = (int64_t)anchor[1] - (int64_t)y;
    const int32_t px32 = (int32_t)std::clamp<int64_t>(px, INT32_MIN + 1, INT32_MAX - 1);
    const int32_t v32  = (int32_t)std::clamp<int64_t>(v, INT32_MIN + 1, INT32_MAX - 1);
    if (base_axis == 1) {
        out[0] = px32; out[1] = 0; out[2] = v32;
    } else {
        out[0] = px32; out[1] = v32; out[2] = 0;
    }
}

inline uint32_t resolve_entry_rgba(uint32_t val, bool indexed, bool raw_rgba,
                                   const std::vector<uint32_t>& doc_pal,
                                   const std::vector<uint32_t>& asset_pal) {
    if (indexed) {
        if (val == 0 || val >= doc_pal.size()) return 0;
        return doc_pal[val];
    }
    if (raw_rgba) return unpack_core_rgba(val);
    if (val == 0 || val >= asset_pal.size()) return 0;
    return asset_pal[val];
}

// Unified PXB v1-v9 binary data-section parser (2D RLE/sparse + 2.5D/3D voxels).
bool parse_binary_scene(const uint8_t* data, size_t len, const PxbHeader& h,
                        bool want_spatial, bool frame0_only,
                        V14Scene* out_2d, VoxelScene* out_voxel, std::string& err) {
    if (!want_spatial && (h.scene.width <= 0 || h.scene.height <= 0 ||
                          h.scene.width > 16384 || h.scene.height > 16384)) {
        err = "invalid canvas size";
        return false;
    }

    if (out_2d) {
        *out_2d = V14Scene{};
        out_2d->width = h.scene.width;
        out_2d->height = h.scene.height;
    }
    if (out_voxel) {
        *out_voxel = VoxelScene{};
        out_voxel->is_25d = is_dim_25d(h.scene.dimension);
        out_voxel->width = std::max(1, h.scene.width);
        out_voxel->height = std::max(1, h.scene.height);
        out_voxel->depth = (h.scene.depth > 0)
                               ? h.scene.depth
                               : (out_voxel->is_25d ? 1 : out_voxel->width);
        out_voxel->source_plane = h.scene.source_plane.empty() ? "ground" : h.scene.source_plane;
        out_voxel->main_face = h.scene.main_face.empty()
                                   ? (out_voxel->source_plane == "front" ? "front" : "top")
                                   : h.scene.main_face;
    }

    const int base_axis = base_axis_for_plane(h.scene.source_plane);
    const bool wide_coords = (h.version_major >= 3);
    const bool is_y_up = (h.scene.coordinate.find("y_up") != std::string::npos);

    size_t pos = 0;
    auto need = [&](size_t n) -> bool { return n <= len - pos; };

    if (!need(2)) { err = "truncated palette count"; return false; }
    const uint16_t color_count = read_u16_le(data + pos);
    pos += 2;

    std::vector<uint32_t> asset_pal(1, 0);
    for (uint16_t i = 0; i < color_count; ++i) {
        if (!need(7)) { err = "truncated palette entry"; return false; }
        const uint16_t cid = read_u16_le(data + pos);
        const uint32_t rgba = unpack_core_rgba(read_u32_le(data + pos + 2));
        const uint8_t nlen = data[pos + 6];
        pos += 7;
        if (!need(nlen)) { err = "truncated palette name"; return false; }
        pos += nlen;
        if ((size_t)cid >= asset_pal.size()) asset_pal.resize((size_t)cid + 1, 0);
        asset_pal[cid] = rgba;
    }

    if (!need(2)) { err = "truncated frame count"; return false; }
    const uint16_t frame_count = read_u16_le(data + pos);
    pos += 2;
    if (frame_count == 0) { err = "file contains zero frames"; return false; }
    const uint16_t to_read = frame0_only ? 1 : frame_count;

    if (out_2d) out_2d->frames.reserve(to_read);
    if (out_voxel) out_voxel->frames.reserve(to_read);

    auto read_val = [&](bool raw_rgba) -> uint32_t {
        if (raw_rgba) { uint32_t v = read_u32_le(data + pos); pos += 4; return v; }
        uint32_t v = read_u16_le(data + pos); pos += 2; return v;
    };
    auto read_coord = [&](bool wide) -> int32_t {
        if (wide) { int32_t v = read_i32_le(data + pos); pos += 4; return v; }
        int32_t v = (int32_t)read_u16_le(data + pos); pos += 2; return v;
    };

    for (uint16_t f = 0; f < to_read; ++f) {
        if (!need(1)) { err = "truncated frame header"; return false; }
        const uint8_t fnlen = data[pos++];
        if (!need((size_t)fnlen + 10)) { err = "truncated frame metadata"; return false; }
        pos += fnlen;
        const uint32_t dur_ms = read_u32_le(data + pos);
        pos += 4;
        (void)read_i32_le(data + pos); // preview index
        pos += 4;
        const uint16_t layer_count = read_u16_le(data + pos);
        pos += 2;

        int eff_dur = (dur_ms > 0 && dur_ms <= 600000) ? (int)dur_ms : -1;
        if (f < h.frame_durations_ms.size() && h.frame_durations_ms[f] > 0)
            eff_dur = h.frame_durations_ms[f];

        V14FrameData f2d;
        VoxelFrameData fv;
        f2d.duration_ms = eff_dur;
        fv.duration_ms = eff_dur;
        if (out_2d) f2d.layers.reserve(layer_count);
        if (out_voxel) fv.layers.reserve(layer_count);

        for (uint16_t l = 0; l < layer_count; ++l) {
            if (!need(1)) { err = "truncated layer name length"; return false; }
            const uint8_t lnlen = data[pos++];
            if (!need((size_t)lnlen + 7)) { err = "truncated layer header"; return false; }
            std::string lname((const char*)(data + pos), lnlen);
            pos += lnlen;
            const bool vis = (data[pos++] != 0);
            float opacity = 1.0f;
            memcpy(&opacity, data + pos, 4);
            pos += 4;
            if (std::isnan(opacity)) opacity = 1.0f;
            opacity = std::clamp(opacity, 0.0f, 1.0f);
            (void)data[pos++]; // locked
            const uint8_t enc = data[pos++];

            V14LayerData ly2d;
            VoxelLayerData lyv;
            ly2d.name = lname;
            ly2d.visible = vis;
            ly2d.opacity = opacity;
            lyv.name = std::move(lname);
            lyv.visible = vis;
            lyv.opacity = opacity;
            if (l < h.layer_hier.size()) {
                lyv.elevation = h.layer_hier[l].elevation;
                if (h.layer_hier[l].is_group) {
                    ly2d.is_group = true;
                    lyv.is_group = true;
                }
            }

            if (enc == 0xFD) {
                if (!need(4)) { err = "truncated group payload length"; return false; }
                const uint32_t plen = read_u32_le(data + pos);
                pos += 4;
                if (!need(plen)) { err = "group payload out of range"; return false; }
                pos += plen;
                ly2d.is_group = true;
                lyv.is_group = true;
            } else if (enc == 0xFE) {
                if (!need(4)) { err = "truncated ref payload length"; return false; }
                const uint32_t plen = read_u32_le(data + pos);
                pos += 4;
                if (!need(plen)) { err = "ref payload out of range"; return false; }
                if (plen == 4) {
                    const uint32_t rf = read_u32_le(data + pos);
                    if (rf < frame_count) {
                        ly2d.ref_frame = (int)rf;
                        lyv.ref_frame = (int)rf;
                    }
                }
                pos += plen;
            } else if (h.version_major >= 4 &&
                       (want_spatial ? (enc == 4 || enc == 6 || enc == 7)
                                     : (enc == 6 || enc == 7))) {
                // Spatial v4-v9: u32 count, entries of (u32 value, i32 x, i32 y, i32 z).
                if (!need(4)) { err = "truncated voxel count"; return false; }
                const uint32_t count = read_u32_le(data + pos);
                pos += 4;
                if (count > (len - pos) / 16u) {
                    err = "voxel payload out of range";
                    return false;
                }
                if (out_voxel) lyv.voxels.reserve(count);
                for (uint32_t k = 0; k < count; ++k) {
                    const uint32_t val = read_u32_le(data + pos);
                    const int32_t rx = read_i32_le(data + pos + 4);
                    const int32_t ry = read_i32_le(data + pos + 8);
                    const int32_t rz = read_i32_le(data + pos + 12);
                    pos += 16;

                    if (!out_voxel) continue;
                    int32_t p3[3];
                    if (h.version_major == 4) {
                        pixel_to_voxel(rx, ry, base_axis, h.world_anchor, p3);
                        p3[base_axis] = rz;
                    } else {
                        p3[0] = rx; p3[1] = ry; p3[2] = rz;
                    }
                    uint32_t rgba = 0;
                    if (enc == 4) {
                        rgba = unpack_core_rgba(val);
                    } else if (enc == 6) {
                        if (p3[base_axis] == 0) {
                            rgba = (val > 0 && val < h.palette_rgba.size()) ? h.palette_rgba[val] : 0;
                        } else {
                            rgba = unpack_core_rgba(val);
                        }
                    } else {
                        rgba = (val > 0 && val < h.palette_rgba.size()) ? h.palette_rgba[val] : 0;
                    }
                    if (((rgba >> 24) & 0xFFu) == 0) continue;
                    lyv.voxels.push_back({p3[0], p3[1], p3[2], rgba});
                }
            } else if (want_spatial && h.version_major < 4 &&
                       (enc == 0 || enc == 2 || enc == 4)) {
                // Legacy spatial v1-v3 sparse: val + x + y + z(u16).
                if (!need(4)) { err = "truncated spatial sparse count"; return false; }
                const uint32_t count = read_u32_le(data + pos);
                pos += 4;
                const bool indexed = (enc == 2);
                const bool raw_rgba = (enc == 4);
                const size_t entry_sz = (raw_rgba ? 4u : 2u) + (wide_coords ? 8u : 4u) + 2u;
                if (count > (len - pos) / entry_sz) {
                    err = "spatial sparse payload out of range";
                    return false;
                }
                if (out_voxel) lyv.voxels.reserve(count);
                for (uint32_t k = 0; k < count; ++k) {
                    const uint32_t val = read_val(raw_rgba);
                    const int32_t px = read_coord(wide_coords);
                    const int32_t py = read_coord(wide_coords);
                    const int32_t pz = (int32_t)read_u16_le(data + pos);
                    pos += 2;
                    if (!out_voxel) continue;
                    const uint32_t rgba = resolve_entry_rgba(val, indexed, raw_rgba,
                                                             h.palette_rgba, asset_pal);
                    if (((rgba >> 24) & 0xFFu) == 0) continue;
                    int32_t p3[3];
                    pixel_to_voxel(px, py, base_axis, h.world_anchor, p3);
                    p3[base_axis] = pz;
                    lyv.voxels.push_back({p3[0], p3[1], p3[2], rgba});
                }
            } else if (enc == 0 || enc == 2 || enc == 4) {
                // 2D sparse: val + x + y.
                if (!need(4)) { err = "truncated sparse pixel count"; return false; }
                const uint32_t count = read_u32_le(data + pos);
                pos += 4;
                const bool indexed = (enc == 2);
                const bool raw_rgba = (enc == 4);
                const size_t entry_sz = (raw_rgba ? 4u : 2u) + (wide_coords ? 8u : 4u);
                if (count > (len - pos) / entry_sz) {
                    err = "sparse payload out of range";
                    return false;
                }
                if (out_2d) ly2d.runs.reserve(count);
                if (out_voxel) lyv.voxels.reserve(count);
                for (uint32_t k = 0; k < count; ++k) {
                    const uint32_t val = read_val(raw_rgba);
                    const int32_t px = read_coord(wide_coords);
                    const int32_t py = read_coord(wide_coords);
                    const uint32_t rgba = resolve_entry_rgba(val, indexed, raw_rgba,
                                                             h.palette_rgba, asset_pal);
                    if (((rgba >> 24) & 0xFFu) == 0) continue;
                    if (out_2d) ly2d.runs.push_back({rgba, py, px, 1});
                    if (out_voxel) {
                        int32_t p3[3];
                        pixel_to_voxel(px, py, base_axis, h.world_anchor, p3);
                        lyv.voxels.push_back({p3[0], p3[1], p3[2], rgba});
                    }
                }
            } else if (enc == 1 || enc == 3 || enc == 5) {
                // 2D horizontal RLE: val + y + x + run_len (expanded onto base plane if spatial).
                if (!need(4)) { err = "truncated RLE count"; return false; }
                const uint32_t count = read_u32_le(data + pos);
                pos += 4;
                const bool indexed = (enc == 3);
                const bool raw_rgba = (enc == 5);
                const size_t entry_sz = (raw_rgba ? 4u : 2u) + (wide_coords ? 12u : 6u);
                if (count > (len - pos) / entry_sz) {
                    err = "RLE payload out of range";
                    return false;
                }
                if (out_2d) ly2d.runs.reserve(count);
                size_t expanded = 0;
                for (uint32_t k = 0; k < count; ++k) {
                    const uint32_t val = read_val(raw_rgba);
                    const int32_t ry = read_coord(wide_coords);
                    const int32_t rx = read_coord(wide_coords);
                    const uint32_t rlen = wide_coords ? read_u32_le(data + pos)
                                                      : (uint32_t)read_u16_le(data + pos);
                    pos += wide_coords ? 4u : 2u;
                    if (rlen == 0) continue;
                    const uint32_t rgba = resolve_entry_rgba(val, indexed, raw_rgba,
                                                             h.palette_rgba, asset_pal);
                    if (((rgba >> 24) & 0xFFu) == 0) continue;
                    if (out_2d) ly2d.runs.push_back({rgba, ry, rx, rlen});
                    if (out_voxel) {
                        const uint32_t max_add = (expanded < kMaxExpandedRunVoxels)
                                                     ? (uint32_t)(kMaxExpandedRunVoxels - expanded)
                                                     : 0u;
                        const uint32_t n = std::min(rlen, max_add);
                        for (uint32_t dx = 0; dx < n; ++dx) {
                            int32_t p3[3];
                            pixel_to_voxel(rx + (int32_t)dx, ry, base_axis, h.world_anchor, p3);
                            lyv.voxels.push_back({p3[0], p3[1], p3[2], rgba});
                        }
                        expanded += n;
                    }
                }
            } else {
                err = "unsupported layer encoding";
                return false;
            }

            if (out_voxel) {
                // For 2.5D layers whose voxels all sit on the base plane, lift by layer elevation.
                if (out_voxel->is_25d && lyv.elevation != 0 && !lyv.voxels.empty()) {
                    bool all_base = true;
                    for (const auto& vx : lyv.voxels) {
                        const int32_t c = (base_axis == 1) ? vx.y : vx.z;
                        if (c != 0) { all_base = false; break; }
                    }
                    if (all_base) {
                        for (auto& vx : lyv.voxels) {
                            if (base_axis == 1) vx.y += lyv.elevation;
                            else vx.z += lyv.elevation;
                        }
                    }
                }
                if (is_y_up) {
                    // Right-handed Y-up -> right-handed Z-up: (x, y, z) -> (x, -z, y).
                    for (auto& vx : lyv.voxels) {
                        const int32_t oy = vx.y;
                        const int32_t oz = vx.z;
                        vx.y = -oz;
                        vx.z = oy;
                    }
                }
                fv.layers.push_back(std::move(lyv));
            }
            if (out_2d) f2d.layers.push_back(std::move(ly2d));
        }

        if (out_2d) out_2d->frames.push_back(std::move(f2d));
        if (out_voxel) out_voxel->frames.push_back(std::move(fv));
    }

    if (out_voxel) {
        bool first = true;
        int32_t min_x = 0, min_y = 0, min_z = 0;
        int32_t max_x = 0, max_y = 0, max_z = 0;
        size_t total_f0 = 0;
        for (size_t fi = 0; fi < out_voxel->frames.size(); ++fi) {
            const auto& fr = out_voxel->frames[fi];
            for (const auto& ly : fr.layers) {
                if (ly.is_group) continue;
                if (fi == 0) total_f0 += ly.voxels.size();
                for (const auto& vx : ly.voxels) {
                    if (first) {
                        min_x = max_x = vx.x;
                        min_y = max_y = vx.y;
                        min_z = max_z = vx.z;
                        first = false;
                    } else {
                        min_x = std::min(min_x, vx.x);
                        min_y = std::min(min_y, vx.y);
                        min_z = std::min(min_z, vx.z);
                        max_x = std::max(max_x, vx.x);
                        max_y = std::max(max_y, vx.y);
                        max_z = std::max(max_z, vx.z);
                    }
                }
            }
        }
        out_voxel->bounds_valid = !first;
        out_voxel->min_x = min_x; out_voxel->min_y = min_y; out_voxel->min_z = min_z;
        out_voxel->max_x = max_x; out_voxel->max_y = max_y; out_voxel->max_z = max_z;
        out_voxel->total_voxels = total_f0;
    }
    return true;
}

bool parse_pxb_payload(const std::vector<uint8_t>& payload, ReadResult& res) {
    PxbHeader h;
    if (!parse_pxb_header(payload, h)) { res.error = h.error; return false; }

    size_t body_end = payload.size();
    if (h.version_major != 2 && (h.header_flags & kFlagHasChecksum)) {
        if (payload.size() < 20 || payload.size() - 4 < h.data_start) {
            res.error = "file truncated before CRC32 trailer";
            return false;
        }
        body_end = payload.size() - 4;
        const uint32_t expected = read_u32_le(payload.data() + body_end);
        const uint32_t actual = (uint32_t)mz_crc32(MZ_CRC32_INIT, payload.data(), body_end);
        if (expected != actual) {
            res.error = "CRC32 checksum mismatch";
            return false;
        }
    }

    auto& d = res.doc;
    d.version_major = h.version_major;
    d.version_minor = h.version_minor;
    d.header_flags = h.header_flags;
    d.meta = std::move(h.meta);
    d.scene = h.scene;
    d.thumbnail_preview_index = h.thumbnail_preview_index;

    const size_t preview_off = std::min(h.preview_blob_off, body_end);
    size_t source_off = h.data_start;
    struct FrameItem { int frame_index; RgbaImage img; int duration_ms; };
    std::vector<FrameItem> frames;

    const uint64_t avail = (uint64_t)(body_end - preview_off);
    for (const auto& pe : h.previews) {
        if (pe.length > avail || pe.offset > avail - pe.length) continue;
        RgbaImage img = decode_image_rgba(payload.data() + preview_off + (size_t)pe.offset,
                                          (size_t)pe.length);
        if (img.empty()) continue;
        if (pe.kind == PreviewKind::Thumbnail)
            d.thumbnail = std::move(img);
        else if (pe.kind == PreviewKind::Frame)
            frames.push_back({pe.frame_index, std::move(img), pe.duration_ms});
        source_off = std::max(source_off, preview_off + (size_t)pe.offset + (size_t)pe.length);
    }
    std::stable_sort(frames.begin(), frames.end(),
                     [](const FrameItem& a, const FrameItem& b) {
                         return a.frame_index < b.frame_index;
                     });
    for (auto& f : frames) d.frame_images.push_back({std::move(f.img), f.duration_ms});

    if (h.version_major == 2) {
        std::vector<std::string> layer_names;
        scan_source_names(payload, source_off, layer_names);
        for (size_t i = 0; i < layer_names.size(); ++i) {
            LayerInfo li;
            li.name = std::move(layer_names[i]);
            li.id = (int)i;
            d.layers.push_back(std::move(li));
        }

        if (d.frame_images.empty() && d.thumbnail.empty()) {
            // texture_table flavor fallback: inline data URI + source-region previews.
            d.thumbnail = decode_data_uri_rgba(h.thumbnail_data_uri);
            auto tail_frames = extract_record_previews(payload, h.data_start, true);
            if (tail_frames.size() == 1 && !d.thumbnail.empty()) {
                d.frame_images.push_back({d.thumbnail, -1});
            } else if (!tail_frames.empty()) {
                for (auto& im : tail_frames) d.frame_images.push_back({std::move(im.second), -1});
            } else if (!d.thumbnail.empty()) {
                d.frame_images.push_back({d.thumbnail, -1});
            }
            for (auto& rec : extract_record_previews(payload, h.data_start, false)) {
                for (auto& ly : d.layers) {
                    if (ly.name == rec.first && ly.preview.empty())
                        ly.preview = std::move(rec.second);
                }
            }
        }
    }

    const bool want_spatial = is_spatial_dim(h.scene.dimension);
    if (want_spatial && h.binary_start < body_end) {
        auto vox = std::make_shared<VoxelScene>();
        std::string verr;
        if (!parse_binary_scene(payload.data() + h.binary_start, body_end - h.binary_start,
                                h, true, false, nullptr, vox.get(), verr)) {
            res.error = verr;
            return false;
        }
        d.frame_images.clear();
        d.frame_images.reserve(vox->frames.size());
        for (const auto& f : vox->frames) {
            FrameInfo fi;
            fi.image.width = vox->width;
            fi.image.height = vox->height;
            fi.duration_ms = f.duration_ms;
            d.frame_images.push_back(std::move(fi));
        }
        d.layers.clear();
        if (!vox->frames.empty()) {
            d.layers.reserve(vox->frames[0].layers.size());
            for (size_t i = 0; i < vox->frames[0].layers.size(); ++i) {
                LayerInfo li;
                li.name = vox->frames[0].layers[i].name;
                li.id = (int)i;
                li.visible = vox->frames[0].layers[i].visible;
                d.layers.push_back(std::move(li));
            }
        }
        d.voxel = std::move(vox);
        if (d.thumbnail.empty())
            render_voxel_cpu(*d.voxel, 0, nullptr, 256, 256, nullptr, d.thumbnail);
    } else if (d.frame_images.empty() && h.version_major != 2 &&
               h.scene.width > 0 && h.scene.height > 0 && h.binary_start < body_end) {
        auto v14 = std::make_shared<V14Scene>();
        std::string v14_err;
        if (!parse_binary_scene(payload.data() + h.binary_start, body_end - h.binary_start,
                                h, false, false, v14.get(), nullptr, v14_err)) {
            res.error = v14_err;
            return false;
        }
        d.frame_images.reserve(v14->frames.size());
        for (const auto& f : v14->frames) {
            FrameInfo fi;
            fi.image.width = v14->width;
            fi.image.height = v14->height;
            fi.duration_ms = f.duration_ms;
            d.frame_images.push_back(std::move(fi));
        }
        d.layers.clear();
        if (!v14->frames.empty()) {
            d.layers.reserve(v14->frames[0].layers.size());
            for (size_t i = 0; i < v14->frames[0].layers.size(); ++i) {
                LayerInfo li;
                li.name = v14->frames[0].layers[i].name;
                li.id = (int)i;
                li.visible = v14->frames[0].layers[i].visible;
                d.layers.push_back(std::move(li));
            }
        }
        d.v14 = std::move(v14);
        if (d.thumbnail.empty()) {
            RgbaImage f0;
            if (render_v14_frame(*d.v14, 0, nullptr, f0))
                d.thumbnail = fit_square_nearest(f0, 256);
        }
    }

    if (!d.ok())
        res.error = "no preview images found in file";
    return res.error.empty();
}

} // namespace

bool render_v14_frame(const V14Scene& scene, int frame_idx,
                      const std::vector<bool>* layer_vis, RgbaImage& out) {
    if (scene.width <= 0 || scene.height <= 0 ||
        frame_idx < 0 || frame_idx >= (int)scene.frames.size())
        return false;
    const size_t w = (size_t)scene.width;
    const size_t h = (size_t)scene.height;
    out.width = scene.width;
    out.height = scene.height;
    out.pixels.assign(w * h * 4u, 0);
    uint8_t* dst = out.pixels.data();
    const auto& frame = scene.frames[frame_idx];

    for (size_t l = 0; l < frame.layers.size(); ++l) {
        if (frame.layers[l].is_group) continue;
        const bool vis = (layer_vis && l < layer_vis->size())
                             ? (*layer_vis)[l]
                             : frame.layers[l].visible;
        if (!vis) continue;
        const float opacity = std::clamp(frame.layers[l].opacity, 0.0f, 1.0f);
        if (opacity <= 0.0f) continue;

        const V14LayerData* src_ly = &frame.layers[l];
        int hops = 0;
        while (src_ly->ref_frame >= 0 && hops < 4) {
            const int rf = src_ly->ref_frame;
            if (rf < 0 || rf >= (int)scene.frames.size() ||
                l >= scene.frames[rf].layers.size()) {
                src_ly = nullptr;
                break;
            }
            src_ly = &scene.frames[rf].layers[l];
            ++hops;
        }
        if (!src_ly) continue;

        const bool full_opac = (opacity >= 0.999f);
        for (const auto& run : src_ly->runs) {
            if (run.len == 0 || run.y < 0 || run.y >= scene.height) continue;
            const int64_t x0 = std::max<int64_t>(0, run.x);
            const int64_t x1 = std::min<int64_t>(scene.width, (int64_t)run.x + (int64_t)run.len);
            if (x1 <= x0) continue;
            const uint32_t rgba = run.rgba;
            const uint8_t sa8 = (uint8_t)(rgba >> 24);
            if (sa8 == 0) continue;
            const size_t n = (size_t)(x1 - x0);
            uint8_t* row = dst + ((size_t)run.y * w + (size_t)x0) * 4u;
            if (full_opac && sa8 == 255) {
                for (size_t k = 0; k < n; ++k) memcpy(row + k * 4u, &rgba, 4);
            } else {
                const uint8_t sr = (uint8_t)(rgba & 0xFFu);
                const uint8_t sg = (uint8_t)((rgba >> 8) & 0xFFu);
                const uint8_t sb = (uint8_t)((rgba >> 16) & 0xFFu);
                const float sa = (sa8 / 255.0f) * opacity;
                const float inv_sa = 1.0f - sa;
                for (size_t k = 0; k < n; ++k) {
                    uint8_t* p = row + k * 4u;
                    const float da = p[3] / 255.0f;
                    const float oa = sa + da * inv_sa;
                    if (oa <= 0.0f) continue;
                    const float inv_oa = 1.0f / oa;
                    p[0] = (uint8_t)((sr * sa + p[0] * da * inv_sa) * inv_oa + 0.5f);
                    p[1] = (uint8_t)((sg * sa + p[1] * da * inv_sa) * inv_oa + 0.5f);
                    p[2] = (uint8_t)((sb * sa + p[2] * da * inv_sa) * inv_oa + 0.5f);
                    p[3] = (uint8_t)(oa * 255.0f + 0.5f);
                }
            }
        }
    }
    return true;
}

ReadResult read_pxb(const std::vector<uint8_t>& file_bytes) {
    ReadResult res;
    if (file_bytes.size() < 16) { res.error = "file too small"; return res; }

    // Uncompressed PXB1 payload (pixel-world-core v1-v9).
    if (memcmp(file_bytes.data(), kMagic, 4) == 0) {
        if (!parse_pxb_payload(file_bytes, res) && res.error.empty())
            res.error = "parse failed";
        return res;
    }

    GzipInflater inf((size_t)1 << 30);
    if (!inf.init(file_bytes.data(), file_bytes.size())) {
        res.error = "not a gzip stream";
        return res;
    }
    inf.inflate_all();
    if (inf.failed() || inf.out().empty()) {
        res.error = "gzip decompression failed";
        return res;
    }
    if (!verify_gzip_trailer(file_bytes, inf.out())) {
        res.error = "gzip integrity check failed (CRC mismatch)";
        return res;
    }
    if (!parse_pxb_payload(inf.out(), res) && res.error.empty())
        res.error = "parse failed";
    return res;
}

ReadResult read_pxb_file(const std::string& path) {
    std::string err;
    std::vector<uint8_t> buf = read_file_bytes(path, &err);
    if (buf.empty()) {
        ReadResult r;
        r.error = err.empty() ? "cannot read file: " + path : err;
        return r;
    }
    return read_pxb(buf);
}

RgbaImage read_thumbnail_memory(const std::vector<uint8_t>& file_bytes, int thumb_n) {
    if (file_bytes.size() < 16 || thumb_n <= 0) return {};
    static constexpr size_t kMaxPrefix = (size_t)1 << 30;

    auto thumb_from_header = [&](const PxbHeader& h, const std::vector<uint8_t>& buf,
                                 bool is_complete) -> RgbaImage {
        if (h.thumb_kind == 0 || h.frame0_len > 0) {
            const uint64_t blob_off = (h.thumb_kind == 0) ? h.thumb_off : h.frame0_off;
            const uint64_t blob_len = (h.thumb_kind == 0) ? h.thumb_len : h.frame0_len;
            if (blob_off <= kMaxPrefix - h.preview_blob_off &&
                blob_len <= kMaxPrefix - h.preview_blob_off - (size_t)blob_off) {
                const size_t need = h.preview_blob_off + (size_t)blob_off + (size_t)blob_len;
                if (need <= buf.size()) {
                    RgbaImage img = decode_image_rgba(buf.data() + h.preview_blob_off + (size_t)blob_off,
                                                      (size_t)blob_len);
                    return fit_square_nearest(img, thumb_n);
                }
            }
            return {};
        }
        if (!h.thumbnail_data_uri.empty())
            return fit_square_nearest(decode_data_uri_rgba(h.thumbnail_data_uri), thumb_n);

        if (!is_complete) return {};
        size_t body_end = buf.size();
        if (h.version_major != 2 && (h.header_flags & kFlagHasChecksum)) {
            if (buf.size() < 20) return {};
            body_end = buf.size() - 4;
        }
        if (h.binary_start >= body_end) return {};

        if (is_spatial_dim(h.scene.dimension)) {
            VoxelScene vox;
            std::string err;
            if (parse_binary_scene(buf.data() + h.binary_start, body_end - h.binary_start,
                                   h, true, true, nullptr, &vox, err)) {
                RgbaImage out;
                if (render_voxel_cpu(vox, 0, nullptr, thumb_n, thumb_n, nullptr, out))
                    return out;
            }
            return {};
        }
        if (h.scene.width > 0 && h.scene.height > 0) {
            V14Scene v14;
            std::string err;
            if (parse_binary_scene(buf.data() + h.binary_start, body_end - h.binary_start,
                                   h, false, true, &v14, nullptr, err)) {
                RgbaImage f0;
                if (render_v14_frame(v14, 0, nullptr, f0))
                    return fit_square_nearest(f0, thumb_n);
            }
        }
        return {};
    };

    // Uncompressed PXB1 (v1-v9)
    if (memcmp(file_bytes.data(), kMagic, 4) == 0) {
        PxbHeader h;
        if (!parse_pxb_header(file_bytes, h)) return {};
        return thumb_from_header(h, file_bytes, true);
    }

    GzipInflater inf(kMaxPrefix);
    if (!inf.init(file_bytes.data(), file_bytes.size())) return {};
    if (!inf.inflate_until(16)) return {};

    uint16_t vmaj = 0, vmin = 0, flags = 0;
    uint64_t json_len = 0;
    uint32_t reserved = 0;
    read_header16(inf.out().data(), vmaj, vmin, flags, json_len, reserved);
    if (json_len > kMaxPrefix - 16) return {};
    if (!inf.inflate_until(16 + (size_t)json_len)) return {};

    PxbHeader h;
    if (!parse_pxb_header(inf.out(), h)) return {};

    if (h.thumb_kind == 0 || h.frame0_len > 0) {
        const uint64_t blob_off = (h.thumb_kind == 0) ? h.thumb_off : h.frame0_off;
        const uint64_t blob_len = (h.thumb_kind == 0) ? h.thumb_len : h.frame0_len;
        if (blob_off > kMaxPrefix - h.preview_blob_off ||
            blob_len > kMaxPrefix - h.preview_blob_off - (size_t)blob_off)
            return {};
        const size_t need = h.preview_blob_off + (size_t)blob_off + (size_t)blob_len;
        if (!inf.inflate_until(need)) return {};
        return thumb_from_header(h, inf.out(), false);
    }
    if (!h.thumbnail_data_uri.empty())
        return thumb_from_header(h, inf.out(), false);

    // Gzipped binary fallback: inflate remainder and decode frame 0 only.
    inf.inflate_all();
    if (inf.failed()) return {};
    return thumb_from_header(h, inf.out(), true);
}

} // namespace pxb
