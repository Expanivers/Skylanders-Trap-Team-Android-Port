// wua_import_test ARCHIVE.wua GAME: every file the import would write is the same as the one in the folder GAME
#include <chrono>
#include <cstdio>
#include <cstring>

#include "wua_import.h"

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    f.seekg(0, std::ios::end);
    const uint64_t size = (uint64_t)f.tellg();
    zarchive::Reader r([&](uint64_t off, uint8_t* to, uint64_t n) {
        f.clear();
        f.seekg((std::streamoff)off);
        f.read((char*)to, (std::streamsize)n);
        return (uint64_t)f.gcount() == n;
    }, size);
    std::vector<wua_import::File> files;
    std::string found;
    const auto res = wua_import::plan(r, files, found);
    printf("titles: %s; result %d, %zu files\n", found.c_str(), (int)res, files.size());
    if (res != wua_import::kOk) return 1;
    uint64_t bytes = 0;
    int bad = 0;
    std::vector<char> have;
    const auto t = std::chrono::steady_clock::now();
    for (const auto& w : files) {
        std::ifstream g(std::filesystem::path(argv[2]) / std::filesystem::u8path(w.path), std::ios::binary);
        bool same = (bool)g;
        r.read_file(w.node, [&](const uint8_t* p, uint64_t n) {
            have.resize(n);
            g.read(have.data(), (std::streamsize)n);
            same = same && (uint64_t)g.gcount() == n && !memcmp(have.data(), p, n);
        });
        if (same) same = g.peek() == EOF;
        if (!same && bad++ < 10) printf("different: %s\n", w.path.c_str());
        bytes += w.size;
    }
    printf("%d different, %.2f GB in %.0f s\n", bad, bytes / 1e9, std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count());
    return bad ? 1 : 0;
} catch (const zarchive::Error& e) {
    printf("error: %s\n", e.msg.c_str());
    return 1;
}
