// pxb_voxel.h - pure-CPU voxel camera, face-culled mesher, and software renderer.
// Safe under -fno-exceptions -fno-rtti (shared by GUI app and thumbnail handlers).
#pragma once

#include "pxb_format.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pxb {

enum class VoxelViewPreset {
    Iso,
    Front,
    Back,
    Left,
    Right,
    Top,
    Bottom,
};

enum class ViewMode {
    Mode2D = 0,
    Mode25D = 1,
    Mode3D = 2,
};

struct VoxelCamera {
    float yaw = 0.0f;           // radians; 0 looks from -Y toward +Y (Front)
    float pitch = 0.0f;         // radians; +pi/2 looks down -Z (Top)
    float distance = 100.0f;
    float target[3] = {0.0f, 0.0f, 0.0f};
    float fov_deg = 35.0f;
    float perspective_weight = 1.0f; // 0=ortho(2D), 0.35=blend(2.5D), 1=persp(3D)
    bool unlit = false;
    bool show_grid = true;

    bool is_ortho() const { return perspective_weight < 0.01f; }
};

struct VoxelVertex {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;
};

struct VoxelFaceRange {
    uint32_t first_quad = 0;
    uint32_t quad_count = 0;
};

// Face order: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z.
struct VoxelMesh {
    std::vector<VoxelVertex> vertices;
    VoxelFaceRange opaque_faces[6];
    VoxelFaceRange trans_faces[6];
    size_t visible_voxel_count = 0;
    float bounds_min[3] = {0.0f, 0.0f, 0.0f};
    float bounds_max[3] = {1.0f, 1.0f, 1.0f};
    bool has_bounds = false;
};

// Z-up orthonormal right-handed basis (dir points from target toward eye).
void voxel_camera_basis(float yaw, float pitch,
                        float right[3], float up[3], float dir[3]);

// Fit camera distance and target to scene bounds; optionally reset angle/projection.
void voxel_camera_fit(const VoxelScene& scene, VoxelCamera& cam, bool reset_angles);

// Apply 2D / 2.5D / 3D projection, lighting, grid, and default angle for scene.
void voxel_camera_apply_mode(const VoxelScene& scene, ViewMode mode,
                             VoxelCamera& cam, bool reset_fit);

// Set a preset angle and recenter target on scene bounds.
void voxel_camera_set_preset(const VoxelScene& scene, VoxelCamera& cam,
                             VoxelViewPreset preset);

// Build a single-frame planar VoxelScene from a 2D RGBA image for live 2.5D/3D preview.
bool build_voxel_scene_from_rgba(const RgbaImage& img, bool ground_plane,
                                 int max_edge, VoxelScene& out);

// Build column-major OpenGL clip matrix (proj * view).
void voxel_camera_mvp(const VoxelCamera& cam, float aspect,
                      float near_z, float far_z, float out_mvp[16]);

// Compute camera-relative directional light vector (normalized).
void voxel_light_dir(const VoxelCamera& cam, float out_dir[3]);

// Face shading multiplier matching Z-up voxel convention.
float voxel_face_shade(int face_idx, const float light_dir[3]);

// Build neighbor-culled (with side-face Z-run merging) voxel mesh for one frame.
bool build_voxel_mesh(const VoxelScene& scene, int frame_idx,
                      const std::vector<bool>* layer_vis, VoxelMesh& out);

// Pure-CPU orthographic software renderer for thumbnails and GL fallback.
// When `cam_opt` is null, auto-fits hero isometric angle to 90% of min(out_w, out_h).
bool render_voxel_cpu(const VoxelScene& scene, int frame_idx,
                      const std::vector<bool>* layer_vis,
                      int out_w, int out_h,
                      const VoxelCamera* cam_opt, RgbaImage& out);

} // namespace pxb
