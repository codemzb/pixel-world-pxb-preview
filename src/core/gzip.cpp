// gzip.cpp
#include "gzip.h"
#include "miniz.h"

#include <cstring>
#include <new>

namespace pxb {

// IMPORTANT (miniz 11.0.2): incremental inflate MUST use MZ_NO_FLUSH, not
// MZ_FINISH. With MZ_FINISH, once the initial 64 KiB buffer fills and grows,
// miniz returns MZ_DATA_ERROR instead of continuing (breaks >64 KiB .pxb files).

bool is_gzip(const uint8_t* data, size_t size) {
    return size >= 10 && data[0] == 0x1f && data[1] == 0x8b && data[2] == 0x08;
}

size_t gzip_deflate_offset(const uint8_t* d, size_t n) {
    if (n < 10) return 0;
    uint8_t flg = d[3];
    if (flg & 0x01) return 0;   // reserved bit per RFC 1952
    size_t i = 10;
    if (flg & 0x04) {           // FEXTRA
        if (i + 2 > n) return 0;
        size_t xlen = (size_t)d[i] | ((size_t)d[i + 1] << 8);
        i += 2;
        if (xlen > n - i) return 0;
        i += xlen;
    }
    if (flg & 0x08) {           // FNAME (NUL-terminated)
        while (i < n && d[i] != 0) ++i;
        if (i >= n) return 0;
        ++i;
    }
    if (flg & 0x10) {           // FCOMMENT (NUL-terminated)
        while (i < n && d[i] != 0) ++i;
        if (i >= n) return 0;
        ++i;
    }
    if (flg & 0x02) {           // FHCRC
        if (i + 2 > n) return 0;
        i += 2;
    }
    return i;
}

GzipInflater::GzipInflater(size_t max_out) : max_out_(max_out) {}

GzipInflater::~GzipInflater() {
    auto* s = static_cast<mz_stream*>(strm_);
    if (inited_ && s) mz_inflateEnd(s);
    delete s;
}

bool GzipInflater::init(const uint8_t* data, size_t size) {
    if (!is_gzip(data, size)) return false;
    size_t off = gzip_deflate_offset(data, size);
    if (off == 0 || off >= size) return false;

    auto* s = static_cast<mz_stream*>(strm_);
    if (!s) {
        s = new (std::nothrow) mz_stream();
        if (!s) return false;
        strm_ = s;
    }
    memset(s, 0, sizeof(*s));

    // Raw DEFLATE (-MZ_DEFAULT_WINDOW_BITS); caller verifies the gzip trailer.
    if (mz_inflateInit2(s, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK) {
        delete s;
        strm_ = nullptr;
        return false;
    }
    inited_ = true;

    s->next_in = const_cast<uint8_t*>(data + off);
    s->avail_in = (unsigned int)(size - off);

    cap_ = 1 << 16;   // 64 KiB initial
    out_.resize(cap_);
    s->next_out = out_.data();
    s->avail_out = (unsigned int)cap_;
    return true;
}

bool GzipInflater::pump(size_t target) {
    auto* s = static_cast<mz_stream*>(strm_);
    if (failed_ || !s) return false;

    // Track produced bytes via s->total_out, NOT out_.size() (out_ is sized to
    // cap_ during init/growth before decoding writes into it).
    while ((size_t)s->total_out < target && !finished_) {
        if (s->avail_out == 0) {
            if (cap_ >= max_out_) {
                failed_ = true;
                mz_inflateEnd(s);
                inited_ = false;
                return false;
            }
            size_t used = (size_t)s->total_out;
            cap_ *= 2;
            if (cap_ > max_out_) cap_ = max_out_;
            out_.resize(cap_);
            s->next_out = out_.data() + used;
            s->avail_out = (unsigned int)(cap_ - used);
        }

        size_t before = (size_t)s->total_out;
        int status = mz_inflate(s, MZ_NO_FLUSH);
        if (status == MZ_STREAM_END) {
            finished_ = true;
            break;
        } else if (status == MZ_OK || status == MZ_BUF_ERROR) {
            if (s->avail_out == 0) continue;
            if ((size_t)s->total_out == before) {
                failed_ = true;
                mz_inflateEnd(s);
                inited_ = false;
                return false;
            }
        } else {
            failed_ = true;
            mz_inflateEnd(s);
            inited_ = false;
            return false;
        }
    }

    out_.resize((size_t)s->total_out);
    return !failed_;
}

bool GzipInflater::inflate_until(size_t wanted) {
    bool ok = pump(wanted);
    return ok && out_.size() >= wanted;
}

bool GzipInflater::inflate_more(size_t extra) {
    return pump(out_.size() + extra);
}

bool GzipInflater::inflate_all() {
    return pump(max_out_);
}

} // namespace pxb
