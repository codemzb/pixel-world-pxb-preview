// pxb_thumbnailer.cpp
//
// Freedesktop thumbnailer for .pxb files.
// Reads the source path (%i), writes a scaled PNG to the output path (%o) at the
// requested size (%s). Reuses the shared pxb core (gzip + PNG decode) so the
// rendered thumbnail is pixel-identical to the preview app.
//
// Build:
//   c++ -std=c++17 -O2 pxb_thumbnailer.cpp \
//       ../../src/core/gzip.cpp ../../src/core/image.cpp \
//       ../../src/core/fileutil.cpp ../../src/core/pxb_reader.cpp \
//       ../../src/core/pxb_voxel.cpp \
//       <miniz.c> -I../../src/core -I<stb_dir> -I<miniz_dir> -o pxb-thumbnailer
//
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "pxb_reader.h"
#include "fileutil.h"   // pxb::read_file_bytes — single UTF-8-safe read path

static std::string StripFileURI(const std::string& s) {
    if (s.rfind("file://", 0) == 0) {
        std::string p = s.substr(7);
        // Handle URL-encoded characters minimally (spaces).
        std::string out;
        for (size_t i = 0; i < p.size(); i++) {
            if (p[i] == '%' && i + 2 < p.size()) {
                int v = 0;
                sscanf(p.substr(i + 1, 2).c_str(), "%2x", &v);
                out += (char)v; i += 2;
            } else out += p[i];
        }
        return out;
    }
    return s;
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s <input> <output> [size]\n", argv[0]); return 1; }
    std::string input = StripFileURI(argv[1]);
    std::string output = argv[2];
    int size = (argc >= 4) ? atoi(argv[3]) : 128;
    if (size <= 0) size = 128;

    std::string err;
    std::vector<uint8_t> bytes = pxb::read_file_bytes(input, &err);
    if (bytes.empty()) {
        fprintf(stderr, "cannot open %s: %s\n", input.c_str(), err.c_str());
        return 1;
    }

    pxb::RgbaImage img = pxb::read_thumbnail_memory(bytes, size);
    if (img.empty()) { fprintf(stderr, "no preview in %s\n", input.c_str()); return 1; }

    if (!stbi_write_png(output.c_str(), img.width, img.height, 4,
                        img.pixels.data(), img.width * 4)) {
        fprintf(stderr, "failed to write %s\n", output.c_str());
        return 1;
    }
    return 0;
}
