# AGENTS.md — 给 AI 协作者的项目手册

本文件供 AI 代理（及人类贡献者）快速理解 pxb-preview 的架构、决策、构建与坑。修改代码前请先读本文件；遇到"怪问题"先查 §7 已知坑。

## 1. 项目是什么

PXB 像素画预览器（C++17，App 版本 **0.0.3**，支持 PXB v1–v9 格式）。
读取 gzip 压缩的二进制像素画文件（`.pxb`，MZB.ONE 生成），在 GUI 中预览 **2D / 2.5D / 3D** 作品与多帧动画，支持实时视图模式切换、同级文件管理、Windows 文件关联与资源管理器缩略图。

关键事实：
- pxb 文件 = gzip → 16 字节头（`PXB1` + 版本 + flags/json_len）+ JSON 元数据 + 数据区（支持 2D `preview_table` / `texture_table` / `v14` 二进制帧，以及 2.5D/3D 体素帧；`flags & 4` 附尾部 CRC32）。详见 [docs/pxb-format-spec.md](docs/pxb-format-spec.md)。
- 图层显隐：`texture_table` 逐层预览、`v14` 二进制帧与 2.5D/3D 体素图层均可实时合成/过滤画面；仅早期只内嵌"合成整帧 PNG"的 `preview_table` 导出无逐层像素。
- 帧时长：优先使用可选的帧级 `duration` 字段，缺失时回退全局 `fps`。
- 视图模式：所有 `.pxb` 文件均支持顶部 `[2D | 2.5D | 3D]` 实时切换（`F1/F2/F3`），2D 文档在切至 2.5D/3D 时按需提升为体素模型。

## 2. 目录结构

```
src/
  main.cpp           入口；--register/--unregister headless 模式（UAC 子进程）
  core/              纯逻辑层，无 UI/GL，被 app 与缩略图 DLL 复用
    gzip.cpp           gzip 头自解析 + GzipInflater 增量解压（miniz raw inflate，MZ_NO_FLUSH！）
    pxb_cache.cpp      同级文件缩略图缓存（内容指纹 key、LRU、shared_ptr 出口）
    json_min.h         极简 JSON 解析器（仅覆盖 pxb 元数据子集）
    image.cpp          stb_image 解码 → RgbaImage + fit_square_nearest
    fileutil.cpp       UTF-8 路径辅助 + exe_path/exe_dir + list_directory + read_file_bytes
    pxb_reader.cpp     pxb v1–v9 解析 + 懒读取缩略图（2D/2.5D/3D、CRC32、duration 前向兼容、texture_table 回退、CPU 体素缩略图回退）
    pxb_voxel.h/cpp    体素相机、统一 blend_projection、2D→体素提升、2D 贪心合批网格、纯 CPU 正交渲染器（供缩略图器复用）
    pxb_format.h     RgbaImage/SceneInfo/FrameInfo/VoxelScene/PxbDocument
    pxb_reg_contract.h  ★文件关联契约（CLSID/ProgID/shellex 键）唯一权威
  app/
    app.h/cpp        App 状态机：load_file/refresh_siblings/tick/set_view_mode/v14 帧纹理 LRU
    ui.cpp           render_ui：三栏 + 2D/2.5D/3D 视口切换 + 胶片条 + 状态栏 + 菜单 + About（布局常量按 ui_scale() 缩放）
    renderer.*       GL 纹理（GL_NEAREST + glTexSubImage2D）+ 深度缓冲协商 + ImGui 初始化 + DPI 感知（ini 已禁用）
    voxel_gl.h/cpp   OpenGL 2.1 GLSL 1.20 体素渲染器（静态 16k-quad IBO、64 MB VBO LRU、6 向桶背面剔除、可选 ARB/EXT FBO 缓存）
    gl_loader.cpp    SDL_GL_GetProcAddress 运行时解析 GL 1.1/2.0/FBO 函数
    regutil.*        .pxb 文件关联：查询/注册/注销/提权（Win32）
    settings.h/cpp   便携优先 config.ini 持久化（布局/主题/语言）
    theme.h/cpp      暗色/亮色/跟随系统主题配色与 Windows AppsUseLightTheme 实时检测
    i18n.h/cpp       ★中英双语：Str 枚举 + zh/en 表 + tr()/trw()/set_lang()
assets/
  icon.png           应用图标（随 dist 分发，About 窗口加载）
  icon-source.png    源图（1920×1920）
  icon.ico           多尺寸 Windows 图标（PIL 生成）
  icon.rc            ★exe 资源：ICON + IDD_ABOUT 原生对话框模板
integrations/
  windows/PxbThumbnailHandler/  COM 缩略图 DLL（DllRegisterServer 拥有注册契约）
  windows/package.iss           Inno Setup 6 安装包脚本（路径/版本/契约由打包脚本以 /D 注入）
  windows/ChineseSimplified.isl Inno Setup 6 简体中文语言覆盖文件（UTF-8 BOM）
  linux/  macos/                其他平台集成（未实机验证）
scripts/              build_sdl3_slim.ps1（裁剪静态 SDL3 到 external/SDL3-slim）、fetch_sdl3.ps1（可选预编译动态版）、package_windows.ps1（一键打包）
.github/workflows/    GitHub Actions CI（Windows 构建+打包+tag 自动 Release；Linux/macOS 尽力而为）
thirdparty/           vendored: imgui/stb/miniz（构建离线）
docs/                 文档（BUILD.md、architecture.md、pxb-format-spec.md）与 README 截图（images/）
CMakeLists.txt        CMake 构建配置
```

## 3. 技术选型与决策记录（不要推翻，除非有充分理由）

1. **渲染 = SDL3 + Dear ImGui + OpenGL 2.1，拒绝 bgfx**。2D 走 `GL_NEAREST` 贴图 + `glTexSubImage2D` 原地更新；2.5D/3D 走 `voxel_gl.*`（GLSL 1.20、VBO 帧 LRU、可选 ARB/EXT FBO 静态帧缓存），三平台缩略图器与无 GL 环境复用纯 CPU `pxb_voxel.*` 渲染器。GL 函数运行时解析，无 glad。完整选型论证见 [docs/architecture.md](docs/architecture.md)。
2. **单一事实源**：
   - 注册契约（CLSID/ProgID/shellex）只在 `src/core/pxb_reg_contract.h`；app（regutil）与 DLL 都 include 它。**禁止**在别处硬编码 `{A1B2C3D4-...}` 等（`{E357FCCD-...}` shellex 键也是）。
   - 文件关联注册动作由 DLL 的 `DllRegisterServer/DllUnregisterServer` 执行（等同 regsvr32），exe 通过 `LoadLibrary` 调用——不在 exe 里复制键名逻辑。
3. **文件关联收编进 GUI**（File 菜单注册/取消/实时状态），分发不带 install.bat/uninstall.bat。UAC 提权路径：GUI → `ShellExecuteW(runas, --register/--unregister)` → main.cpp headless 分支（SDL 初始化前，纯 Win32 + MessageBox）。
4. **i18n**：新文案必须加 `Str` 枚举 + zh/en 两表（i18n.cpp，顺序一致，`static_assert` 校验）。格式串注意：
   - 传给 `ImGui::SliderInt` 的 format 要保留 `%%d`（如 `"帧 %%d/%d"`）；
   - 传给 `snprintf`/`ImGui::TextWrapped`/`SetTooltip` 的格式串直接含 `%d/%s` 并在调用点传参。
5. **About = Win32 原生 DialogBox**（`IDD_ABOUT` 资源 + `DialogBoxParamW`），真正独立 OS 窗口。**不要**用 ImGui popup/modal 弹 About（菜单关闭同帧创建 popup 会被 ImGui 吞掉，表现为"点击无反应"）。非 Win 平台回退 ImGui 浮窗（`app.show_about`）。
6. **imgui.ini 全局禁用**（`io.IniFilename = nullptr`）；所有窗口 NoSavedSettings。不要恢复 ini 机制。
7. **DPI 感知**：窗口创建尺寸 = 逻辑尺寸 × 显示缩放（Apple 平台除外）；`ui.cpp` 的一切手写布局常量按 `ui_scale()` 缩放，新增布局代码必须同样乘系数（详见 renderer.cpp/ui.cpp 注释）。
8. 版本号：App 版本在 `src/app/i18n.h` 的 `kAppVersion`（唯一权威）。所有平台消费方从它派生：Windows 打包脚本解析后注入 Inno Setup 的 `AppVersion`；Linux deb/AppImage 与 macOS dmg 走 `scripts/app_version.sh`；macOS .app 的 Info.plist 由 CMake 解析（`PXB_APP_VERSION` → `MACOSX_BUNDLE_*` 占位符）。**不要在任何脚本里写死版本号。**
9. **低 CPU/GPU 架构**：`main.cpp` 采用事件驱动 `SDL_WaitEventTimeout` 循环（被动鼠标移动仅触发 1 帧、静止按住鼠标不空转、内存轮询降频）；`v14` 2D 帧纹理 LRU 限制 32 MB / 64 槽（`kV14FrameTexBase = -880`），3D VBO 帧 LRU 限制 64 MB / 64 槽并在上传后立即释放 CPU 网格顶点；胶片条缩略图每帧限流（`thumb_budget = 3`）；`src/core/` 保持 `-fno-exceptions -fno-rtti` 可编译。

## 4. 构建

SDL3 不在仓库里（唯一外部二进制依赖，gitignored）。首次构建前（默认用裁剪静态版，仅保留 VIDEO+OpenGL，免带 `SDL3.dll`）：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_sdl3_slim.ps1   # → external/SDL3-slim（推荐）
# 或快速开发用官方预编译动态版：
powershell -ExecutionPolicy Bypass -File scripts\fetch_sdl3.ps1        # → external/SDL3
```

configure 时 `-DCMAKE_PREFIX_PATH` 指向 `external/SDL3-slim`（或 `external/SDL3` / 任何已安装的 SDL3 前缀）。工具链要求：CMake 3.16+、Ninja、C++17 编译器（Windows 推荐 MinGW-w64 GCC 13+）。

### 主程序

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="<SDL3 前缀>"
cmake --build build
```
产物：`build/pxb-preview.exe`

### 缩略图处理器（Windows）

```bash
cmake -S integrations/windows/PxbThumbnailHandler -B build_thumb -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build_thumb
```
产物：`build_thumb/PxbThumbnailHandler.dll`（不依赖 SDL3，只用 src/core + GDI）

⚠️ **Ninja 时间戳坑**：改动源码后偶尔报 "no work to do"（文件系统 mtime 粒度），此时 `touch 源文件` 强制重编——**务必确认 exe 时间戳已更新再打包**。

## 5. 打包 / 分发流程

**唯一标准路径（本地与 CI 相同）：**

```powershell
powershell -ExecutionPolicy Bypass -File scripts\package_windows.ps1
```

自动完成：清理并组装 `dist/windows/pxb-preview-<版本>-win64/`（exe、缩略图 DLL、winpthread、README；若检测到 exe 动态导入 `SDL3.dll` 则一并拷入并 strip，静态版自动跳过；Windows 不分发 `icon.png`）→ 按需 `strip --strip-all` → 以固实 LZMA2 生成 `dist/windows/pxb-preview-<版本>-win64-setup.exe` 与 `...-portable.zip`。**所有产物集中在 `dist/<系统>/`**，文件名带版本与架构；exe 本体名保持 `pxb-preview.exe`（文件关联、DefaultIcon、快捷方式引用它，不要改名）。版本号从 `i18n.h` 的 `kAppVersion` 解析并以 `/DAppVersion` 注入 Inno Setup，契约值从 `pxb_reg_contract.h` 解析并以 `/DPxb*` 注入。所有 `ISCC.exe` 输入都是绝对路径 `/D`；如需手动调用，必须显式传齐 `/DAppVersion /DSourceDir /DAssetsDir /DProjectRoot /DOutputDir /DOutputBaseFilename`。

注意：`libwinpthread-1.dll` 是 exe 与缩略图 DLL 的**动态导入**（`objdump -p` 实证），打包脚本会自动从 MinGW 工具链获取；探测失败时用 `-MingwBin` 显式指定。

## 6. 测试方法

- **解析核心与体素回归**：用 `-fno-exceptions -fno-rtti` 编译独立测试程序调 `read_pxb_file`、`build_voxel_mesh` 与 `blend_projection`，验证 PXB v1–v9 帧数/尺寸/CRC32 拒收、2D 贪心合批网格总面积与每块 CCW 外法线、以及 2D→3D 按需提升。
- **UTF-8 路径**：构造中文路径文件测试 `path_exists/read_file_bytes/load_file`。
- **headless 模式**：`./build/pxb-preview.exe --register` 不初始化 SDL，可测 UAC 子进程路径。
- **UI 验证**：启动 exe 验证基本界面功能；高分屏（125%–200%）下检查 DPI 缩放。
- **CI**：推 tag 前先看 GitHub Actions 是否绿——Windows 是发版必经路径。

## 7. 已知坑（按重要性排序——改到相关代码必读）

1. **miniz 增量 inflate 必须用 `MZ_NO_FLUSH`**。`MZ_FINISH` 在输出缓冲（初值 64KB）填满扩容后返回 `MZ_DATA_ERROR` → 解压 >64KB 的 pxb 全部失败（曾导致 72 帧动画打不开）。gzip.cpp 已修复，别改回去。
2. **MinGW "C" locale 会破坏 UTF-8 路径**：`std::filesystem::path::string()` 把 UTF-8 当 ANSI。路径辅助函数必须手动切分 UTF-8（`/`、`\` 是 ASCII 安全），文件读取/存在检查用 Win32 宽字符 API（`CreateFileW`/`GetFileAttributesW`）。
3. **Win32 文件对话框 filter 是双 NUL 分隔列表**：不能用 `L"\0*.pxb\0"` 字面量拼接（编译期被 \0 截断成空串，导致"看不到 .pxb 文件"）。要逐字符 `filter += L"*.pxb"; filter += L'\0';`。
4. **Inno Setup 脚本含中文必须 UTF-8 BOM**（`package.iss` 与 `ChineseSimplified.isl` 均须带 BOM）；`[Registry]` 与 `AppId` 中的字面量 `{` 必须双写为 `{{`；`SetupIconFile` 用 `assets/icon.ico`；64 位 COM 缩略图 DLL 用 `Flags: regserver 64bit`。
5. **`RgbaImage` 字段名是 `pixels`**（不是 data），且没有 (w,h) 构造函数——手动 `width/height/pixels.assign`。
6. **`refresh_siblings()` 有目录缓存**（`dir == siblings_dir_` 短路）——`load_file` 后必须 `siblings_dir_.clear()` 强制重扫，否则打开同目录文件列表不刷新。
7. **ImGui popup 在菜单关闭同帧创建会被吞** → 独立窗口用普通 `Begin` + bool 开关（见决策 5）。
8. **缩略图与帧纹理 key**：当前文档帧用 `0..n-1`、`v14` 活动帧 LRU 用 `-880` 起（`kV14FrameTexBase`）、文档缩略图用 `-999`；同级缩略图由 `MetaCache` 分配递减负 key（起点 `-1000000`，即 `gl_tex_key`，`-1` = 未上传）。同级列表的 cache miss 不在 UI 线程同步解压：`sibling_meta()` 只做非阻塞 `find()`，miss 入队预取线程异步补（见 app.cpp / pxb_cache）。
9. 文件读取（pxb/png）一律走 UTF-8 → wide → Win32 API；`std::ifstream` 在中文路径下会失败。
10. **SDL3 拖放事件字符串不要 SDL_free**：`SDL_DropEvent.data`（及 `source`）是 SDL3 的 "temporary memory"，SDL 在下一次事件 pump 时自动释放（SDL_FreeTemporaryMemory）。应用只保证在本次同步回调内使用有效；手动 free 会 double free（与 SDL2 约定相反）。
11. **ImGui GL3 后端初始化顺序**：`rebuild_fonts()` 里的字体图集上传调用 `ImGui_ImplOpenGL3_CreateFontsTexture()`，而该后端的 GL 函数指针表由 `ImGui_ImplOpenGL3_Init()` 解析——**Init 必须先于 rebuild_fonts**（renderer.cpp 用 `gl3_backend_ready_` 标志兜底）。顺序颠倒 = 调空函数指针 → 0xc0000005 崩溃（曾发生在"init 阶段急切上传字体"的未验证改动里）。
12. **DPI 缩放要成套改**：新增 UI 元素的手写像素常量必须乘 `ui_scale()`（ui.cpp），窗口尺寸逻辑在 renderer.cpp init()（Apple 平台除外——SDL 那边坐标是逻辑点，乘了会错一倍）。只改字体不改布局，或反之，都会在 175% 屏上出现截断/错位。
13. **改完源码 ≠ 改完产物**：曾发生"源码已修、build 未编、dist 未同步 → 分发版完全不含修复"的事故。发版前检查链条：build exe 时间戳 > 源码 mtime → `scripts/package_windows.ps1` 重打 → `dist/windows/` 下产物时间戳更新。用户实际运行的是 dist/ 或安装版 exe，不是 build/ 里的。
14. **CJK 字形范围别用完整 `0x4E00-0x9FFF`**：那是全套 ~21k 汉字，启动时 stb 栅格化 ~300ms + 图集上传 ~270ms（合计 ~0.6s，曾构成"打开软件白屏 1 秒"的全部根因）。renderer.cpp rebuild_fonts 的正确做法：`GetGlyphRangesChineseSimplifiedCommon()`（2500 常用字）+ `zh_strings()` 全量并入（i18n 文案自动覆盖"帧/剔/瞰"这类漏网字，新文案加进 kZh 即自动生效）。改字体必须同时保留这两步，否则要么慢、要么中文出 '?'。
15. **`src/core/` 必须兼容 `-fno-exceptions -fno-rtti`**：Windows 缩略图 DLL 开启 `-fno-exceptions`，主程序开启 `-fno-rtti`，核心层禁止引入异常或 RTTI。
16. **PXB 16 字节头版本差异与 CRC32**：仅 `v2` 在偏移 8 为 `u64 json_len`；`v1` 与 `v3–v9` 为 `u16 flags + u32 json_len + u32 reserved`，且 `flags & 4` 表示载荷末尾含 4 字节 CRC32 校验。
17. **OpenGL 离屏 FBO 与 ImGui 绘制**：FBO 颜色纹理原点在左下角，`AddImage` 必须翻转 V `(0,1) -> (1,0)`；`draw_voxel_view` 中 FBO 与 `AddCallback` 回退分支必须对称配对 `ChannelsSplit(2)` / `ChannelsMerge()`。
18. **GCC 16 MinGW 禁用 `-flto`**：`CMakeLists.txt` 刻意关闭 LTO 以规避 GCC 16 MinGW `symtab.cc` ICE；Release 体积优化依赖 `-Os -ffunction-sections -fdata-sections -Wl,--gc-sections,-s`。

## 8. 编码规范

- C++17；头文件 `#pragma once`；命名空间 `pxb`；snake_case 函数/变量、CamelCase 类型。
- 平台差异用 `#ifdef _WIN32`（默认 Windows 优先），非 Win 提供桩/回退，保持可编译。
- UI 文案**必须走 i18n**（禁止硬编码中英文字符串到 ui.cpp/app.cpp）。
- 注册相关值必须引用 `pxb_reg_contract.h`。
- 内存：RgbaImage 用 vector，纹理经 Renderer 缓存（clear_document_textures 在切文件时调用）。

## 9. 跨平台现状

- Windows：✅ 实机验证（构建/运行/注册/缩略图/安装包）。
- Linux：代码 + 打包脚本齐（deb/AppImage/thumbnailer），CI 有构建作业，**未实机验证**。
- macOS：代码 + dmg/QuickLook 齐，CI 有构建作业，**未实机验证**；OpenGL 2.1 已被 Apple 标记 deprecated（唯一可能需要动代码的点）。
- CI：`.github/workflows/ci.yml`——Windows 完整构建+打包（MSYS2 MinGW + 裁剪静态 SDL3 + Inno Setup 6），`v*` tag 自动发 Release（仅 Windows 产物）；Linux/macOS 为构建作业且 `continue-on-error`，失败不影响发版。
