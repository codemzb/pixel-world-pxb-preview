// pxb_cache.cpp
#include "pxb_cache.h"
#include "fileutil.h"
#include "pxb_reader.h"
#include "miniz.h"
// miniz.h aliases `crc32` to `mz_crc32`, which breaks CachedMeta::crc32.
#undef crc32

#include <iterator>

namespace pxb {

std::shared_ptr<CachedMeta> MetaCache::find(const std::string& path) {
    using clock = std::chrono::steady_clock;
    const auto now = clock::now();

    std::lock_guard<std::mutex> lk(mu_);
    auto pit = path_keys_.find(path);
    if (pit == path_keys_.end()) return nullptr;
    CacheKey k = pit->second;
    auto it = map_.find(k);
    if (it == map_.end()) {
        path_keys_.erase(pit);
        key_paths_.erase(k);
        return nullptr;
    }

    if (now - it->second.checked_at >= std::chrono::seconds(2)) {
        int64_t mt = 0;
        uint64_t sz = 0;
        if (file_stat(path, &mt, &sz) &&
            (it->second.entry->file_size != sz || it->second.entry->mtime_ns != mt)) {
            erase_key(k);
            return nullptr;
        }
        it->second.checked_at = now;
    }
    lru_.splice(lru_.end(), lru_, it->second.lru_it);
    return it->second.entry;
}

std::shared_ptr<CachedMeta> MetaCache::do_load(const std::string& path) {
    std::vector<uint8_t> buf = read_file_bytes(path);
    if (buf.empty()) return nullptr;

    uint32_t crc = (uint32_t)mz_crc32(MZ_CRC32_INIT, buf.data(), buf.size());
    int64_t mt = 0;
    uint64_t sz = 0;
    if (!file_stat(path, &mt, &sz)) { sz = buf.size(); mt = 0; }

    RgbaImage thumb = read_thumbnail_memory(buf, 88);
    if (thumb.empty()) return nullptr;

    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(mu_);
    CacheKey key{sz, crc};
    if (auto existing = map_.find(key); existing != map_.end()) {
        existing->second.checked_at = now;
        lru_.splice(lru_.end(), lru_, existing->second.lru_it);
        path_keys_[path] = key;
        return existing->second.entry;
    }
    while (map_.size() >= cap_ && !lru_.empty()) erase_key(lru_.front());

    auto entry = std::make_shared<CachedMeta>();
    entry->thumb = std::move(thumb);
    entry->file_size = sz;
    entry->mtime_ns = mt;
    entry->crc32 = crc;
    entry->gl_tex_key = next_key_--;

    lru_.push_back(key);
    map_.emplace(key, Slot{entry, std::prev(lru_.end()), now});

    if (auto pit = path_keys_.find(path); pit != path_keys_.end()) {
        if (pit->second != key) key_paths_.erase(pit->second);
        path_keys_.erase(pit);
    }
    path_keys_[path] = key;
    key_paths_[key] = path;
    return entry;
}

bool MetaCache::prefetch(const std::string& path) {
    return find(path) || do_load(path) != nullptr;
}

void MetaCache::erase_key(CacheKey k) {
    auto it = map_.find(k);
    if (it == map_.end()) return;
    if (it->second.entry->gl_tex_key != -1)
        pending_drops_.push_back(it->second.entry->gl_tex_key);
    if (auto kp = key_paths_.find(k); kp != key_paths_.end()) {
        path_keys_.erase(kp->second);
        key_paths_.erase(kp);
    }
    lru_.erase(it->second.lru_it);
    map_.erase(it);
}

void MetaCache::clear() {
    std::lock_guard<std::mutex> lk(mu_);
    while (!lru_.empty()) erase_key(lru_.front());
}

void MetaCache::collect_dropped_textures(std::vector<int>& out) {
    std::lock_guard<std::mutex> lk(mu_);
    if (pending_drops_.empty()) return;
    out.swap(pending_drops_);
    pending_drops_.clear();
}

size_t MetaCache::mem_bytes() const {
    std::lock_guard<std::mutex> lk(mu_);
    size_t total = map_.size() * 256;
    for (const auto& kv : map_) total += kv.second.entry->thumb.byte_size();
    return total;
}

} // namespace pxb
