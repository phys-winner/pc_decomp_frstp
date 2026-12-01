/* One anonymous app-private file per renderer process. Never discard the RAM source
 * until all writes AND a readback hash check have succeeded. No durability promise:
 * the file is only useful during this process and needs no fsync. */
#pragma once
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace rdvk {
class FontSpillFile {
    std::mutex mutex_;
    int fd_ = -1;
    uint64_t end_ = 0;
    bool writable_ = false;
public:
    struct Record { uint64_t offset = 0, length = 0, hash = 0; };
    static uint64_t hash_bytes(uint64_t hash, const void* data, size_t bytes) {
        const auto* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < bytes; ++i) { hash ^= p[i]; hash *= UINT64_C(1099511628211); }
        return hash;
    }
    static constexpr uint64_t hash_seed = UINT64_C(14695981039346656037);
    ~FontSpillFile() { close(); }
    void close() {
        std::lock_guard lock(mutex_);
#ifndef _WIN32
        if (fd_ >= 0) ::close(fd_);
#endif
        fd_ = -1; end_ = 0; writable_ = false;
    }
    bool open(const char* private_dir, bool enabled) {
        std::lock_guard lock(mutex_);
        // Configure once, before any page exists. Never invalidate live records.
        if (fd_ >= 0) return false;
#ifndef _WIN32
        if (!private_dir || !*private_dir) return false;
        const std::string path = std::string(private_dir) + "/rdvk-font-spill.bin";
        int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return false;
        struct stat st{};
        if (fstat(fd, &st) || !S_ISREG(st.st_mode) || flock(fd, LOCK_EX | LOCK_NB) ||
            ftruncate(fd, 0) || unlink(path.c_str())) { ::close(fd); return false; }
        // Unlink now: normal exit, _Exit, SIGKILL and renderer unload all reclaim it.
        // A stale file from an older run was truncated above, including when disabled.
        if (!enabled) { ::close(fd); return false; }
        fd_ = fd; end_ = 0; writable_ = true; return true;
#else
        (void)private_dir; (void)enabled;
        return false; // Windows codec fixtures remain memory-only; the app is POSIX.
#endif
    }
    bool read(uint64_t offset, void* data, size_t bytes) const {
#ifndef _WIN32
        auto* p = static_cast<uint8_t*>(data);
        while (bytes) {
            ssize_t n = pread(fd_, p, bytes, off_t(offset));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            p += n; offset += uint64_t(n); bytes -= size_t(n);
        }
        return true;
#else
        (void)offset; (void)data; (void)bytes; return false;
#endif
    }
    // The producer emits small row headers/payloads directly, avoiding a second
    // page-sized compressed allocation. Failed appends do not consume file offsets.
    template<class Producer> bool append(Producer produce, Record& result) {
        std::lock_guard lock(mutex_);
        if (fd_ < 0 || !writable_) return false;
        Record next{end_, 0, hash_seed};
        auto write = [&](const void* data, size_t bytes) {
#ifndef _WIN32
            const auto* p = static_cast<const uint8_t*>(data);
            while (bytes) {
                ssize_t n = pwrite(fd_, p, bytes, off_t(next.offset + next.length));
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) return false;
                next.hash = hash_bytes(next.hash, p, size_t(n));
                p += n; bytes -= size_t(n); next.length += uint64_t(n);
            }
            return true;
#else
            (void)data; (void)bytes; return false;
#endif
        };
        bool ok = produce(write);
        uint8_t buffer[64 * 1024];
        uint64_t hash = hash_seed;
        for (uint64_t at = 0; ok && at < next.length;) {
            size_t n = size_t(std::min<uint64_t>(sizeof(buffer), next.length - at));
            ok = read(next.offset + at, buffer, n);
            if (ok) hash = hash_bytes(hash, buffer, n);
            at += n;
        }
        if (!ok || hash != next.hash) {
#ifndef _WIN32
            // Only the uncommitted tail is removed; prior page records stay valid.
            if (ftruncate(fd_, off_t(end_))) writable_ = false;
#endif
            return false;
        }
        end_ += next.length; result = next;
#ifndef _WIN32
        // Do not keep hundreds of MiB of clean spill data hot in the file cache.
        (void)posix_fadvise(fd_, off_t(next.offset), off_t(next.length), POSIX_FADV_DONTNEED);
#endif
        return true;
    }
};
} // namespace rdvk
