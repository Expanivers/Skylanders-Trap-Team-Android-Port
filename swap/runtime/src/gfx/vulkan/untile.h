// Guest texture levels -> rows of texels, quickly: a new part of a level brings 10 MB and more of textures into one
// picture. Upstream computed the address of every single block; here only one address per 256-byte group is
// computed (the hardware scatters groups over banks and pipes, but a group itself always looks the same), and
// big levels are shared among a few threads. WWHD_CHECK_UNTILE=1 compares every level with the slow way.
// Included by surfaces.cpp, inside namespace gfxvk.
namespace untile {
class Pool {
public:
    static Pool& get() { static Pool* p = new Pool; return *p; }  // never destroyed: its threads run until the end
    // fn(i) for every i < n, on this thread and the helpers; one caller at a time (the render thread)
    void run(uint32_t n, const std::function<void(uint32_t)>& fn) {
        {
            std::lock_guard<std::mutex> l(m);
            job = &fn; count = n; next = 0; left = n; ++round;
        }
        wake.notify_all();
        work(fn, n);
        std::unique_lock<std::mutex> l(m);
        done.wait(l, [&] { return left == 0 && inside == 0; });
        job = nullptr;
    }

private:
    Pool() {
        const uint32_t n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u) - 1;
        for (uint32_t i = 0; i < n; i++)
            std::thread([this] {
                uint64_t seen = 0;
                std::unique_lock<std::mutex> l(m);
                for (;;) {
                    wake.wait(l, [&] { return job && round != seen; });
                    seen = round;
                    const auto* fn = job;
                    const uint32_t c = count;
                    ++inside;
                    l.unlock();
                    work(*fn, c);
                    l.lock();
                    if (--inside == 0 && left == 0) done.notify_all();
                }
            }).detach();
    }
    void work(const std::function<void(uint32_t)>& fn, uint32_t n) {
        uint32_t mine = 0;
        for (uint32_t i; (i = next.fetch_add(1)) < n; ++mine) fn(i);
        if (mine && left.fetch_sub(mine) == mine) {
            std::lock_guard<std::mutex> l(m);
            done.notify_all();
        }
    }
    std::mutex m;
    std::condition_variable wake, done;
    const std::function<void(uint32_t)>* job = nullptr;
    uint32_t count = 0, inside = 0;
    uint64_t round = 0;
    std::atomic<uint32_t> next{0}, left{0};
};

// how the 64 blocks of an 8x8 tile lie in memory, relative to the first block of their 256-byte group
struct Tile {
    uint8_t groups = 0, group[64];
    uint8_t first[64];  // of each group: its block (y * 8 + x)
    int32_t delta[64];
    template <class Offset> explicit Tile(const Offset& offset) {
        uint32_t key[64];
        for (uint32_t e = 0; e < 64; e++) {
            const uint32_t at = offset(e & 7, e >> 3);
            uint32_t g = 0;
            while (g < groups && key[g] != at >> 8) g++;
            if (g == groups) { key[g] = at >> 8; first[g] = (uint8_t)e; groups++; }
            group[e] = (uint8_t)g;
            delta[e] = int32_t(at - offset(first[g] & 7, first[g] >> 3));
        }
    }
};

// one row of tiles, eight lines: out gets the lines from y0 on
template <uint32_t N, class Offset>
void tile_row(const Tile& t, const Offset& offset, const uint8_t* src, uint32_t y0, uint32_t w, uint32_t lines, uint8_t* out, size_t stride) {
    for (uint32_t x0 = 0; x0 < w; x0 += 8) {
        const uint8_t* base[64];
        for (uint32_t g = 0; g < t.groups; g++) base[g] = src + offset(x0 + (t.first[g] & 7), y0 + (t.first[g] >> 3));
        const uint32_t cols = std::min(w - x0, 8u);
        for (uint32_t y = 0; y < lines; y++) {
            uint8_t* d = out + y * stride + size_t(x0) * N;
            for (uint32_t x = 0; x < cols; x++) { const uint32_t e = y * 8 + x; memcpy(d + x * N, base[t.group[e]] + t.delta[e], N); }
        }
    }
}
template <class Offset>
void tile_row(uint32_t bytes, const Tile& t, const Offset& offset, const uint8_t* src, uint32_t y0, uint32_t w, uint32_t lines, uint8_t* out, size_t stride) {
    switch (bytes) {
    case 1: return tile_row<1>(t, offset, src, y0, w, lines, out, stride);
    case 2: return tile_row<2>(t, offset, src, y0, w, lines, out, stride);
    case 4: return tile_row<4>(t, offset, src, y0, w, lines, out, stride);
    case 8: return tile_row<8>(t, offset, src, y0, w, lines, out, stride);
    case 16: return tile_row<16>(t, offset, src, y0, w, lines, out, stride);
    default: throw std::runtime_error("unexpected texture block size");
    }
}

// convert(line, dst, blocks): null if the blocks stay as they are
inline void level(const uint8_t* src, Latte::E_HWTILEMODE tm, uint32_t bytes, uint32_t hostBytes, uint32_t bw, uint32_t bh, uint32_t slices,
                  uint32_t pitch, uint32_t height, bool depthData, uint32_t pipeSwizzle, uint32_t bankSwizzle, uint8_t* out,
                  void (*convert)(int, const uint8_t*, uint8_t*, uint32_t), int kind) {
    const uint32_t bpp = bytes * 8, rows = (bh + 7) / 8;
    const bool linear = tm == Latte::E_HWTILEMODE::TM_LINEAR_GENERAL || tm == Latte::E_HWTILEMODE::TM_LINEAR_ALIGNED, macro = Latte::TM_IsMacroTiled(tm);
    auto part = [&](uint32_t i) {
        const uint32_t z = i / rows, y0 = (i % rows) * 8, lines = std::min(bh - y0, 8u);
        const size_t stride = size_t(bw) * bytes, hostStride = size_t(bw) * hostBytes;
        uint8_t* dst = out + (size_t(z) * bh + y0) * hostStride;
        thread_local std::vector<uint8_t> temp;
        uint8_t* to = dst;
        if (convert) { temp.resize(stride * 8); to = temp.data(); }
        if (linear) {
            for (uint32_t y = 0; y < lines; y++)
                memcpy(to + y * stride, src + LatteAddrLib::ComputeSurfaceAddrFromCoordLinear(0, y0 + y, z, 0, bpp, pitch, height, slices), stride);
        } else if (macro) {
            LatteAddrLib::CachedSurfaceAddrInfo ci;
            LatteAddrLib::SetupCachedSurfaceAddrInfo(&ci, z, 0, bpp, pitch, height, slices, 1, tm, depthData, pipeSwizzle, bankSwizzle);
            auto offset = [&](uint32_t x, uint32_t y) { return (uint32_t)LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiledCached(x, y, &ci); };
            tile_row(bytes, Tile(offset), offset, src, y0, bw, lines, to, stride);
        } else {
            auto offset = [&](uint32_t x, uint32_t y) { return (uint32_t)LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(x, y, z, bpp, pitch, height, tm, depthData); };
            tile_row(bytes, Tile(offset), offset, src, y0, bw, lines, to, stride);
        }
        if (convert)
            for (uint32_t y = 0; y < lines; y++) convert(kind, to + y * stride, dst + y * hostStride, bw);
    };
    const uint32_t n = rows * slices;
    if (n >= 4 && size_t(bw) * bh * slices * bytes >= 48 * 1024) Pool::get().run(n, part);
    else for (uint32_t i = 0; i < n; i++) part(i);
}
}  // namespace untile
