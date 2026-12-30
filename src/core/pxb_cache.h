// pxb_cache.h - thread-safe O(1) LRU thumbnail cache keyed by (file_size, crc32).
#pragma once

#include "pxb_format.h"

#include <chrono>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace pxb {

struct CachedMeta {
    RgbaImage thumb;          // pixels may be cleared after GPU upload
    int gl_tex_key = -1;      // negative namespace (starts at -1000000)
    uint64_t file_size = 0;
    int64_t mtime_ns = 0;
    uint32_t crc32 = 0;
};

using CacheKey = std::pair<uint64_t, uint32_t>;

class MetaCache {
public:
    explicit MetaCache(size_t cap = 512) : cap_(cap) {}

    // Non-blocking lookup; throttles OS stat checks to once per ~2 s per slot.
    std::shared_ptr<CachedMeta> find(const std::string& path);

    // Blocking partial decompress (thumbnail only). Thread-safe.
    bool prefetch(const std::string& path);

    void clear();
    void collect_dropped_textures(std::vector<int>& out);

    size_t size() const {
        std::lock_guard<std::mutex> lk(mu_);
        return map_.size();
    }
    size_t cap() const { return cap_; }
    size_t mem_bytes() const;

private:
    struct Slot {
        std::shared_ptr<CachedMeta> entry;
        std::list<CacheKey>::iterator lru_it;
        std::chrono::steady_clock::time_point checked_at;
    };

    std::shared_ptr<CachedMeta> do_load(const std::string& path);
    void erase_key(CacheKey k);

    mutable std::mutex mu_;
    std::map<CacheKey, Slot> map_;
    std::list<CacheKey> lru_;                       // front = oldest
    std::unordered_map<std::string, CacheKey> path_keys_;
    std::map<CacheKey, std::string> key_paths_;
    std::vector<int> pending_drops_;
    size_t cap_;
    int next_key_ = -1000000;
};

} // namespace pxb
