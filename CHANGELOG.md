# Changelog

All notable changes to PXB Preview are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.0.3] - 2026-12-30

### Added

- **Cross-platform 2.5D & 3D `.pxb` format support (PXB v1–v9)**:
  - Unified 16-byte header parsing (`v2` `u64 json_len` vs `v1`/`v3–v9`
    `u16 flags + u32 json_len + u32 reserved`), trailing CRC32 validation
    (`flags & 4`), and texture/preview blob offset skipping.
  - Binary scene decoding for 2D (`0/1/2/3/4/5`) and 2.5D/3D (`4/6/7`, `0xFD`,
    `0xFE`, legacy `u16 z`), `elevation` and `y_up -> z_up` conversion, and live
    voxel layer filtering.
  - Pure-CPU orthographic voxel renderer (`src/core/pxb_voxel.*`) reused as
    thumbnail fallback on Windows, Linux, and macOS thumbnailers.
- **Live `2D / 2.5D / 3D` view mode switching**:
  - Floating `[2D | 2.5D | 3D]` mode switcher pill and `View` menu `F1/F2/F3`
    items across all `.pxb` documents, with unified OpenGL `blend_projection`
    and on-demand 2D-to-voxel promotion (`max_edge = 512`).
  - Added 3D camera presets (`1–6`, `R` reset), orbit/pan/zoom controls, and
    adaptive ground grid / XYZ axes / shading toggles.

### Changed

- **Codebase trimming & deduplication**: merged `gzip_partial` into `gzip` and
  `pxb_meta` into `pxb_reader` (single-pass `preview_table` parsing, dropped
  unused `CachedMeta::meta`, dead functions, and redundant Win32 UTF-8 / exe-path
  helpers); removed deprecated `install.bat` / `uninstall.bat`; slimmed `ui.cpp`,
  `renderer.cpp`, `app.*`, `i18n.*`, and platform thumbnailers.
- **Package-size optimization (static slim SDL3 & Inno Setup 6)**:
  - Added `scripts/build_sdl3_slim.ps1` to build a static SDL3 (VIDEO + OpenGL
    only), removing the 5.26 MB `SDL3.dll` from Windows distributions.
  - Enabled `-Os`, `-ffunction-sections`, `-fdata-sections`, `-fno-rtti`,
    `--gc-sections`, and stripping on Release builds (`-fno-exceptions` on the
    thumbnail DLL; `-flto` intentionally omitted due to GCC 16 MinGW LTO ICE).
  - Stripped unused decoders/APIs from `stb_image` (`STBI_ONLY_PNG`,
    `STBI_NO_STDIO`), `miniz` (inflate-only, dropped `miniz_tdef.c`), and ImGui
    (demo/debug/obsolete disabled).
  - Replaced `std::filesystem` directory listing on Windows with `FindFirstFileW`.
  - Migrated Windows installer from NSIS (`package.nsi`) to **Inno Setup 6**
    (`package.iss` + `ChineseSimplified.isl`, solid LZMA2 compression) and
    stopped shipping unused loose `icon.png` on Windows.
- **CPU & GPU optimization**:
  - Added slice-bucketed **2D greedy voxel meshing**, conservative 6-direction
    bucket back-face culling, static 192 KB quad IBO, **64 MB / 64-slot VBO
    frame LRU cache** (with immediate CPU mesh release), and optional ARB/EXT
    **offscreen FBO static-frame cache**.
  - Added **32 MB / 64-slot `v14` 2D active-frame texture LRU** with
    `glTexSubImage2D` in-place uploads and filmstrip upload rate-limiting
    (`thumb_budget = 3`).
  - Switched `main.cpp` to event-driven rendering (`SDL_WaitEventTimeout`): sleeps
    when idle/minimized, wakes once on passive mouse motion, avoids stationary
    mouse-down busy-waits, wakes at actual animation frame cadence while playing,
    and throttles memory polling (with VSync-failure 60 FPS fallback).
  - Upgraded `MetaCache` to O(1) LRU (`splice`/`erase`), throttled `file_stat`
    checks to 2 s per slot, and fixed unsynchronized `MetaCache::size()`.
  - Made `PrefetchPool` lazy (0 threads until the file list opens, 1–2 workers
    max) and added fast paths for `alpha == 0` / `255` in layer compositing.
  - Cached filtered sibling indices, wrapped display names, and metadata strings
    in `ui.cpp` with `PushID`-based zero-alloc widget IDs and 4-row lookahead.

### Fixed

- Removed a redundant second font-atlas upload during startup in
  `Renderer::init()`.
- Fixed missing core source files in Linux/macOS thumbnailer build scripts
  after merging `gzip_partial` and `pxb_meta`.
- Added overflow guard on `json_len` in `parse_pxb_header()`.

## [0.0.2] - 2026-09-04

### Added

- **UI themes**: dark / light / follow-system appearance via the new
  `主题 / Theme` menu. System mode follows Windows `AppsUseLightTheme` live
  (re-checked while running), and the choice is persisted in `config.ini`.
  The light palette is a tuned neutral scheme; the dark theme keeps the
  exact 0.0.1 look.
- **Layer visibility that actually filters the picture**: for
  `texture_table` exports that carry per-layer previews, hiding a layer now
  alpha-blends the remaining visible layers and displays the result —
  instead of only recording checkbox state.
- **`texture_table` format support** (exports without `preview_table`):
  decode the inline `metadata.thumbnail_url` data URI as the document
  thumbnail, scan the source region for per-frame / per-layer
  `preview_data_url` records, order frames by index and honor explicit
  per-frame `duration` field.
- **File-list metadata rows**: each sibling row shows the file size and
  last-modified time in a smaller font below the (two-line, ellipsis-clamped)
  title.
- **View-layout persistence**: pane toggles, splitter widths, minimap
  placement and the theme survive restarts via a portable-first
  `config.ini` (exe directory when writable, `%APPDATA%` fallback).

### Changed

- File-list thumbnails are no longer stretched: the 44×44 box letterboxes
  the art (aspect ratio preserved, centered, transparent margins).
- Windows Explorer thumbnails are decoded at 256 px instead of 88 px and
  letterboxed, so rectangular images no longer render squeezed and stay
  sharp at large icon sizes.
- The preview panel dropped its title bar and separator — the canvas now
  runs edge-to-edge.
- Default file-list width increased from 170 px to 200 px.
- Switching files inside one directory no longer re-decompresses and
  re-uploads every sibling thumbnail (metadata cache is kept when the
  directory is unchanged).

### Fixed

- The focused file's row kept showing the first file's thumbnail forever:
  the document thumbnail GPU texture (key `-999`) was never cleared on file
  switch and was reused by key without re-uploading.
- `path_parent()` mishandled backslash-only Windows paths (open dialog,
  drag & drop, argv), collapsing them to the current directory.

### Docs

- `docs/pxb-format-spec.md`: document the `texture_table` (no
  `preview_table`) variant, its data-URI landscape and the reader fallback
  strategy.
- `AGENTS.md`: font-atlas guidance (common CJK subset + `zh_strings()`
  merge) and the texture-key conventions.

## [0.0.1] - 2026-08-21

- Initial release: multi-frame PXB previewer (C++17, SDL3 + Dear ImGui),
  gzip-compressed `.pxb` parsing, sibling file navigation, Windows
  double-click association and Explorer thumbnail handler, zh/en UI.