# PXB Preview

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Release](https://img.shields.io/github/v/release/codemzb/pixel-world-pxb-preview)](https://github.com/codemzb/pixel-world-pxb-preview/releases)
[![CI](https://github.com/codemzb/pixel-world-pxb-preview/actions/workflows/ci.yml/badge.svg)](https://github.com/codemzb/pixel-world-pxb-preview/actions/workflows/ci.yml)
![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux%20%7C%20macOS-blue)

轻量级跨平台 `.pxb` 像素画预览器（C++17）。支持 **2D / 2.5D / 3D** 格式解析与实时视图模式切换、多帧动画播放、逐图层实时显隐合成、同目录缩略图浏览，以及 Windows 文件关联与资源管理器缩略图。

## 界面预览

| 3D 体素预览与视图切换 | 2D 多帧动画与胶片条 |
| :---: | :---: |
| ![3D 体素预览界面](docs/images/preview-3d.png) | ![2D 多帧动画预览界面](docs/images/preview-2d.png) |
| 支持大型 3D 体素模型、`[2D \| 2.5D \| 3D]` 切换、预设视角与地面网格 | 支持像素级硬边缩放、鸟瞰小地图、帧时长徽标与胶片条预览 |

## 核心特性

- **2D / 2.5D / 3D 全格式与实时视图切换**：完整支持 PXB v1–v9（含 2D 合成图、`texture_table` 逐层预览、`v14` 二进制帧及 2.5D / 3D 体素场景）。顶部提供 `[2D | 2.5D | 3D]` 实时切换栏，2D 作品也可按需提升为体素模型在 2.5D / 3D 视角下浏览。
- **高性能、低占用渲染**：基于 OpenGL 2.1 实现 2D 贪心合批网格、6 向背面剔除、离屏 FBO 静态帧缓存、64 MB VBO 帧 LRU 与 32 MB 2D 帧纹理 LRU 缓存（`glTexSubImage2D` 原地更新），配合事件驱动空闲休眠循环，打开大型 3D 模型或长帧动画依然保持流畅与低 CPU/GPU 占用。
- **多帧动画与图层过滤**：支持播放 / 暂停、帧率控制与帧级时长（`duration`）、胶片条缩略图预览，以及 `texture_table` / `v14` / 体素图层的实时显隐合成。
- **现代桌面体验**：同目录文件缩略图异步预取与搜索、拖放打开、暗色 / 亮色 / 跟随系统主题、中英双语界面、高 DPI 缩放；Windows 支持在 GUI `文件` 菜单内一键注册 / 注销 `.pxb` 文件关联与资源管理器缩略图。
- **轻量自包含**：技术栈为 **SDL3（裁剪静态链接）+ Dear ImGui + OpenGL 2.1 + stb_image + miniz**，三方源码全部 vendored 于 `thirdparty/`，构建离线可复现，Windows 发行包体积精简。

## 下载与使用

前往 [GitHub Releases](https://github.com/codemzb/pixel-world-pxb-preview/releases) 下载最新版本：

- `pxb-preview-<version>-win64-setup.exe`：Windows 安装包，自动注册 `.pxb` 双击关联与资源管理器缩略图。
- `pxb-preview-<version>-win64-portable.zip`：免安装便携版，解压即用；如需系统关联可在菜单 `文件 → 注册文件关联` 中随时开启或取消。

快速使用：

1. 直接双击已关联的 `.pxb` 文件，或将文件拖入预览窗口打开。
2. 也支持命令行启动：`pxb-preview.exe <文件路径.pxb>`。
3. 通过顶部菜单栏可切换中英语言、主题、左右侧栏与文件关联状态。

> Linux 与 macOS 的源码及打包脚本已包含在仓库中，暂不随 GitHub Release 分发二进制包（未实机验证），有需要可按下方指南自行构建。

## 快捷键与交互

### 键盘快捷键

| 按键 | 功能 |
| --- | --- |
| `F1` / `F2` / `F3` | 切换 `2D` / `2.5D` / `3D` 视图模式 |
| `1`–`6` | 空间视图预设视角（`1` 等轴，仅 2.5D/3D；`2` 正 / `3` 背 / `4` 左 / `5` 右 / `6` 顶） |
| `R` | 重置空间视角 |
| `Space` | 播放 / 暂停动画（空间视口多帧时） |
| `←` / `→` | 切换同目录上一个 / 下一个 `.pxb` 文件 |
| `Esc` | 关闭关于窗口或退出程序 |

### 鼠标操作

- **2D 视图**：左键拖动画布平移，滚轮以光标为中心缩放，右上角提供 `适应` / `1:1` / `-` / `+` 控制条。
- **2.5D / 3D 视图**：左键拖拽旋转视角（`2D` 模式或按住 `Shift` 时平移），右键 / 中键平移，滚轮缩放，左键双击适应窗口。

## 从源码构建

Windows（MinGW-w64 GCC 13+、CMake 3.16+、Ninja）：

```powershell
# 1. 构建裁剪版静态 SDL3（仅首次需要，输出到 external/SDL3-slim）
powershell -ExecutionPolicy Bypass -File scripts\build_sdl3_slim.ps1

# 2. 编译主程序
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_PREFIX_PATH="$PWD/external/SDL3-slim"
cmake --build build

# 3. 一键打包安装包与便携 zip（输出到 dist/windows/）
powershell -ExecutionPolicy Bypass -File scripts\package_windows.ps1
```

缩略图处理器 DLL、Linux / macOS 构建与更多细节见 [构建指南](docs/BUILD.md)。

## 相关文档

- [构建指南](docs/BUILD.md)
- [技术架构](docs/architecture.md)
- [PXB 格式规范](docs/pxb-format-spec.md)
- [更新日志](CHANGELOG.md)
- [开发者与 AI 协作手册](AGENTS.md)

## 开源协议

本项目基于 [MIT License](LICENSE) 开源。
