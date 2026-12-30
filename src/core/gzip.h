// gzip.h - gzip header validation and incremental (streaming) DEFLATE inflater.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pxb {

bool is_gzip(const uint8_t* data, size_t size);

// Byte offset of the raw DEFLATE stream past the gzip header, or 0 on error.
size_t gzip_deflate_offset(const uint8_t* data, size_t size);

class GzipInflater {
public:
    explicit GzipInflater(size_t max_out = (size_t)1 << 30);
    ~GzipInflater();

    bool init(const uint8_t* data, size_t size);

    // Inflate until out_size() >= wanted or stream ends; returns true only if
    // no error occurred and at least `wanted` bytes were produced.
    bool inflate_until(size_t wanted);
    bool inflate_more(size_t extra = (1u << 16));
    bool inflate_all();

    bool finished() const { return finished_; }
    bool failed() const { return failed_; }
    const std::vector<uint8_t>& out() const { return out_; }
    size_t out_size() const { return out_.size(); }

private:
    bool pump(size_t target);

    void* strm_ = nullptr;   // mz_stream*, opaque to avoid leaking miniz.h macros
    bool inited_ = false;
    bool finished_ = false;
    bool failed_ = false;
    std::vector<uint8_t> out_;
    size_t cap_ = 0;
    size_t max_out_;
};

} // namespace pxb
