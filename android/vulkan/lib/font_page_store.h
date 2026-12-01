/* Lossless row-local BGRA backing for unrealized font pages. No Vulkan or guest pointers.
 * A row is raw or a stream of literal/repeated-byte packets in four planes; empty rows cost no payload.
 * Partial writes decode only the affected rows. Raw fallback bounds incompressible storage. */
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <vector>
#include "font_spill_file.h"

namespace rdvk {
class FontPageStore {
    struct Row { bool raw = false; std::vector<uint8_t> bytes; };
    uint32_t width_, height_;
    std::vector<Row> rows_;
    mutable std::mutex mutex_;
    FontSpillFile::Record spill_{};
    uint32_t page_;
    bool uploaded_ = false;
    using Trace = void (*)(uint32_t, size_t, double, bool);
    struct State {
        std::mutex mutex;
        FontSpillFile file;
        std::vector<FontPageStore*> pages;
        Trace trace = nullptr;
        bool available = false;
    };
    static State& state() { static State s; return s; }
    static void spill_pressure() {
        auto& s = state();
        if (!s.available) return;
        std::lock_guard lock(s.mutex);
        size_t total = 0;
        for (auto* page : s.pages) total += page->bytes();
        if (total < (32u << 20)) return;
        for (auto* page : s.pages) page->spill();
    }
    bool read_rows(std::vector<Row>& rows) const {
        rows.resize(height_);
        uint64_t at = 0, hash = FontSpillFile::hash_seed;
        for (Row& row : rows) {
            uint8_t header[5]; uint32_t length;
            if (spill_.length - at < sizeof(header) || !state().file.read(spill_.offset + at, header, sizeof(header))) return false;
            memcpy(&length, header + 1, 4);
            at += sizeof(header); hash = FontSpillFile::hash_bytes(hash, header, sizeof(header));
            if (header[0] > 1 || length > size_t(width_) * 4 || length > spill_.length - at ||
                (header[0] && length != size_t(width_) * 4)) return false;
            row.raw = header[0] != 0; row.bytes.resize(length);
            if (!state().file.read(spill_.offset + at, row.bytes.data(), length)) return false;
            hash = FontSpillFile::hash_bytes(hash, row.bytes.data(), length); at += length;
        }
        // Verify before a single compressed byte is interpreted by the decoder.
        return at == spill_.length && hash == spill_.hash;
    }
    size_t bytes_locked() const {
        size_t n = rows_.capacity() * sizeof(Row);
        for (const Row& r : rows_) n += r.bytes.capacity();
        return n;
    }
    bool spill_locked() {
        if (!state().available || spill_.length || !uploaded_) return false;
        const auto begin = std::chrono::steady_clock::now();
        FontSpillFile::Record record;
        bool ok = state().file.append([&](auto write) {
            for (const Row& row : rows_) {
                uint8_t header[5] = {uint8_t(row.raw)};
                uint32_t length = uint32_t(row.bytes.size());
                memcpy(header + 1, &length, 4);
                if (!write(header, sizeof(header)) || !write(row.bytes.data(), length)) return false;
            }
            return true;
        }, record);
        size_t released = bytes_locked();
        if (ok) { spill_ = record; std::vector<Row>().swap(rows_); }
        if (state().trace) state().trace(page_, ok ? record.length : released,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count(), ok);
        return ok;
    }
    void decode(const Row& row, uint32_t* out) const {
        if (row.bytes.empty()) { std::fill(out, out + width_, 0); return; }
        if (row.raw) { memcpy(out, row.bytes.data(), size_t(width_) * 4); return; }
        auto* pixels = reinterpret_cast<uint8_t*>(out);
        size_t at = 0;
        for (uint32_t channel = 0; channel < 4; ++channel) {
            if (!row.bytes[at++]) {
                uint8_t value = row.bytes[at++];
                for (uint32_t x = 0; x < width_; ++x) pixels[x * 4 + channel] = value;
                continue;
            }
            uint32_t x = 0;
            while (x < width_) {
                uint8_t tag = row.bytes[at++]; uint32_t count = (tag & 127u) + 1;
                if (tag & 128u) {
                    uint8_t value = row.bytes[at++];
                    for (uint32_t n = 0; n < count; ++n) pixels[(x + n) * 4 + channel] = value;
                } else {
                    for (uint32_t n = 0; n < count; ++n) pixels[(x + n) * 4 + channel] = row.bytes[at++];
                }
                x += count;
            }
        }
    }
    void encode(uint32_t y, const uint32_t* values) {
        Row next;
        if (std::all_of(values, values + width_, [](uint32_t p) { return p == 0; })) { rows_[y] = std::move(next); return; }
        const auto* pixels = reinterpret_cast<const uint8_t*>(values);
        // Separate byte planes make the ubiquitous zero alpha (and constant RGB backgrounds)
        // cheap without assuming any channel is redundant. Every byte, including alpha, survives.
        for (uint32_t channel = 0; channel < 4; ++channel) {
            auto pixel = [&](uint32_t x) { return pixels[x * 4 + channel]; };
            bool uniform = true;
            for (uint32_t x = 1; x < width_; ++x) if (pixel(x) != pixel(0)) { uniform = false; break; }
            next.bytes.push_back(uniform ? 0 : 1);
            if (uniform) { next.bytes.push_back(pixel(0)); continue; }
            uint32_t x = 0;
            while (x < width_) {
                uint32_t end = x + 1;
                while (end < width_ && end - x < 128 && pixel(end) == pixel(x)) ++end;
                if (end - x >= 3) {
                    next.bytes.push_back(uint8_t(128u | (end - x - 1))); next.bytes.push_back(pixel(x)); x = end;
                } else {
                    uint32_t start = x;
                    x = end;
                    while (x < width_ && x - start < 128) {
                        end = x + 1;
                        while (end < width_ && end - x < 3 && pixel(end) == pixel(x)) ++end;
                        if (end - x >= 3) break;
                        x = std::min(end, start + 128);
                    }
                    next.bytes.push_back(uint8_t(x - start - 1));
                    for (uint32_t n = start; n < x; ++n) next.bytes.push_back(pixel(n));
                }
            }
        }
        if (next.bytes.size() >= size_t(width_) * 4) {
            next.raw = true; next.bytes.assign(pixels, pixels + size_t(width_) * 4);
        }
        // Do not retain vector growth slack or the previous uncompressed row.
        next.bytes.shrink_to_fit(); rows_[y] = std::move(next);
    }
public:
    // dir is the renderer's existing app-private files directory. Configuration
    // precedes texture creation; there is no public-storage fallback.
    static bool configure_spill(const char* dir, bool enabled, Trace trace = nullptr) {
        auto& s = state(); std::lock_guard lock(s.mutex);
        if (!s.pages.empty()) return false;
        s.trace = enabled ? trace : nullptr;
        s.available = s.file.open(dir, enabled);
        return s.available;
    }
    static void spill_checkpoint() {
        auto& s = state(); std::lock_guard lock(s.mutex);
        for (auto* page : s.pages) page->spill();
    }
    FontPageStore(uint32_t w, uint32_t h, uint32_t page = 0) : width_(w), height_(h), rows_(h), page_(page) {
        auto& s = state(); std::lock_guard lock(s.mutex); s.pages.push_back(this);
    }
    ~FontPageStore() {
        auto& s = state(); std::lock_guard lock(s.mutex);
        s.pages.erase(std::remove(s.pages.begin(), s.pages.end(), this), s.pages.end());
    }
    bool spill() { std::lock_guard lock(mutex_); return spill_locked(); }
    bool spilled() const { std::lock_guard lock(mutex_); return spill_.length != 0; }
    size_t spill_bytes() const { std::lock_guard lock(mutex_); return size_t(spill_.length); }
    bool update(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const void* src, uint32_t pitch) {
        std::unique_lock lock(mutex_);
        if (!src || x > width_ || y > height_ || w > width_ - x || h > height_ - y || pitch < size_t(w) * 4) return false;
        if (spill_.length) {
            std::vector<Row> restored;
            if (!read_rows(restored)) return false; // Keep the sole file record on read/hash failure.
            rows_.swap(restored); spill_ = {};
        }
        std::vector<uint32_t> row(width_);
        for (uint32_t r = 0; r < h; ++r) {
            if (x || w != width_) decode(rows_[y + r], row.data());
            memcpy(row.data() + x, static_cast<const uint8_t*>(src) + size_t(r) * pitch, size_t(w) * 4);
            encode(y + r, row.data());
        }
        uploaded_ = true;
        // A complete upload is the normal font-task terminal write. Later legal
        // patches restore/verify the backing first. Fragmented small uploads are
        // spilled at the scene checkpoint or under aggregate 32 MiB pressure.
        if ((!x && !y && w == width_ && h == height_) || bytes_locked() >= (32u << 20)) spill_locked();
        lock.unlock();
        // Never acquire the registry lock while holding a page lock: checkpoints
        // acquire them in the opposite order to protect concurrent destruction.
        spill_pressure();
        return true;
    }
    std::vector<uint32_t> pixels() const {
        std::lock_guard lock(mutex_);
        std::vector<Row> restored;
        if (spill_.length && !read_rows(restored)) return {};
        const auto& rows = spill_.length ? restored : rows_;
        std::vector<uint32_t> out(size_t(width_) * height_);
        for (uint32_t y = 0; y < height_; ++y) decode(rows[y], out.data() + size_t(y) * width_);
        return out;
    }
    size_t bytes() const {
        std::lock_guard lock(mutex_); return bytes_locked();
    }
};
}  // namespace rdvk
