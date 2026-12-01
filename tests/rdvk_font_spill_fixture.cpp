// Execute the production POSIX spill implementation, including short/error I/O.
#include <cassert>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <thread>
#include <vector>

static int64_t fail_after = -1;
static bool short_io = false, interrupt_write = false, interrupt_read = false;
static bool fail_read = false, corrupt_read = false, corrupt_write = false;
static ssize_t fixture_pwrite(int fd, const void* data, size_t n, off_t offset) {
    if (interrupt_write) { interrupt_write = false; errno = EINTR; return -1; }
    if (fail_after == 0) { errno = ENOSPC; return -1; }
    if (fail_after > 0) n = std::min(n, size_t(fail_after));
    if (short_io) n = std::min(n, size_t(17));
    ssize_t result = pwrite(fd, data, n, offset);
    if (result > 0 && fail_after > 0) fail_after -= result;
    if (result > 5 && corrupt_write) {
        uint8_t value = static_cast<const uint8_t*>(data)[0] ^ 1;
        assert(pwrite(fd, &value, 1, offset) == 1);
    }
    return result;
}
static ssize_t fixture_pread(int fd, void* data, size_t n, off_t offset) {
    if (interrupt_read) { interrupt_read = false; errno = EINTR; return -1; }
    if (fail_read) { errno = EIO; return -1; }
    if (short_io) n = std::min(n, size_t(13));
    ssize_t result = pread(fd, data, n, offset);
    if (result > 5 && corrupt_read) static_cast<uint8_t*>(data)[0] ^= 1;
    return result;
}
#define pwrite fixture_pwrite
#define pread fixture_pread
#include "font_page_store.h"
#undef pwrite
#undef pread

static std::vector<uint32_t> pattern(unsigned w, unsigned h) {
    std::vector<uint32_t> pixels(size_t(w) * h);
    uint32_t rng = 0x12345678;
    for (auto& pixel : pixels) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; pixel = rng; }
    // Mixed empty/repeated/raw/plane-packet rows and arbitrary alpha/RGB.
    if (h > 8) for (unsigned y : {0u, 3u, 7u})
        std::fill(pixels.begin() + size_t(y) * w, pixels.begin() + size_t(y + 1) * w, y ? 0x01abcdefu : 0u);
    return pixels;
}
static std::atomic<unsigned> successes{0}, failures{0};
static void trace(uint32_t, size_t bytes, double ms, bool ok) {
    assert(bytes && ms >= 0); ++(ok ? successes : failures);
}
int main(int argc, char** argv) {
    assert(argc == 3);
    using rdvk::FontPageStore;
    std::string mode = argv[1], dir = argv[2];
    const std::string path = dir + "/rdvk-font-spill.bin";
    if (mode == "openfail") {
        assert(!FontPageStore::configure_spill((dir + "/absent/subdir").c_str(), true, trace));
        FontPageStore page(23, 11); auto pixels = pattern(23, 11);
        assert(page.update(0, 0, 23, 11, pixels.data(), 23 * 4));
        assert(!page.spilled() && page.bytes() && page.pixels() == pixels);
        puts("PASS unavailable private cache retains exact RAM backing"); return 0;
    }
    // Keep the old inode open to prove startup truncated it before unlinking it.
    int stale = open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0600);
    assert(stale >= 0 && write(stale, "stale backing from an older run", 30) == 30);
    bool enabled = mode != "off";
    assert(FontPageStore::configure_spill(dir.c_str(), enabled, trace) == enabled);
    struct stat st{}; assert(!fstat(stale, &st) && st.st_size == 0 && st.st_nlink == 0);
    close(stale); assert(access(path.c_str(), F_OK) == -1 && errno == ENOENT);

    const unsigned w = 257, h = 97; auto expected = pattern(w, h);
    FontPageStore page(w, h, 12);
    short_io = true; interrupt_write = interrupt_read = true;
    assert(page.update(0, 0, w, h, expected.data(), w * 4));
    assert(page.spilled() == enabled && page.pixels() == expected);
    short_io = false;
    if (!enabled) {
        FontPageStore::spill_checkpoint();
        assert(!page.spilled() && page.bytes() && page.pixels() == expected && !successes && !failures);
        puts("PASS spill off keeps RAM; startup cleanup still runs"); return 0;
    }
    assert(page.bytes() == 0 && page.spill_bytes() > 0 && successes == 1);
    // Future partial uploads reload and validate the old backing before changing it.
    uint32_t patch = 0x01765432;
    assert(page.update(w - 1, h - 1, 1, 1, &patch, 4)); expected.back() = patch;
    assert(!page.spilled() && page.bytes() && page.pixels() == expected);
    FontPageStore::spill_checkpoint();
    assert(page.spilled() && page.bytes() == 0 && page.pixels() == expected);

    // A partial ENOSPC write and rollback must leave prior committed records intact.
    FontPageStore failed(w, h, 13); auto other = pattern(w, h); other[10] ^= 0x1234;
    fail_after = 13;
    assert(failed.update(0, 0, w, h, other.data(), w * 4));
    assert(!failed.spilled() && failed.bytes() && failed.pixels() == other);
    fail_after = -1; assert(page.pixels() == expected);
    // Checked write readback catches both I/O errors and silently wrong bytes.
    fail_read = true; assert(!failed.spill()); fail_read = false;
    assert(!failed.spilled() && failed.pixels() == other);
    corrupt_write = true; assert(!failed.spill()); corrupt_write = false;
    assert(!failed.spilled() && failed.pixels() == other && failures == 3);
    assert(failed.spill() && failed.bytes() == 0 && failed.pixels() == other);
    assert(page.pixels() == expected);
    // A later read/hash failure never publishes zero/corrupt pixels or loses the record.
    fail_read = true; assert(failed.pixels().empty() && failed.spilled()); fail_read = false;
    corrupt_read = true; assert(failed.pixels().empty() && failed.spilled()); corrupt_read = false;
    assert(failed.pixels() == other);

    // Per-page pressure spills fragmented uploads before the checkpoint.
    const unsigned large_w = 4096, large_h = 2200;
    auto large_pixels = pattern(large_w, large_h);
    FontPageStore large(large_w, large_h, 14);
    assert(large.update(0, 0, large_w, large_h - 1, large_pixels.data(), large_w * 4));
    std::fill(large_pixels.end() - large_w, large_pixels.end(), 0);
    assert(large.spilled() && large.bytes() == 0 && large.pixels() == large_pixels);

    // Aggregate pressure also bounds several individually smaller partial pages.
    {
        const unsigned small_h = 1200;
        FontPageStore first(large_w, small_h), second(large_w, small_h);
        assert(first.update(0, 0, large_w, small_h - 1, large_pixels.data(), large_w * 4));
        assert(!first.spilled() && first.bytes() < (32u << 20));
        assert(second.update(0, 0, large_w, small_h - 1, large_pixels.data(), large_w * 4));
        assert(first.spilled() && second.spilled() && first.bytes() + second.bytes() == 0);
        auto pixels = std::vector<uint32_t>(large_pixels.begin(), large_pixels.begin() + size_t(large_w) * small_h);
        std::fill(pixels.end() - large_w, pixels.end(), 0);
        assert(first.pixels() == pixels && second.pixels() == pixels);
    }

    // Registry lifetime, checkpoint and loader uploads may run on different threads.
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < 4; ++i) threads.emplace_back([] {
        for (unsigned n = 0; n < 12; ++n) {
            FontPageStore local(23, 11); auto bytes = pattern(23, 11);
            assert(local.update(0, 0, 23, 10, bytes.data(), 23 * 4));
            std::fill(bytes.end() - 23, bytes.end(), 0);
            FontPageStore::spill_checkpoint(); assert(local.pixels() == bytes);
        }
    });
    for (auto& thread : threads) thread.join();
    assert(access(path.c_str(), F_OK) == -1);
    puts("PASS production spill: byte equality, short I/O/EINTR, partial update, checkpoint, 32 MiB pressure, ENOSPC keeps RAM, readback/hash errors, registry concurrency, startup/anonymous-file cleanup");
}
