// Takes over what the app's "Sicherung" page (TransferActivity.java) has put down, before the game reads its saves:
//   <save dir>/import-ready/user/Save_Slot_<1..4>, Save_Header   saved games: ours, or those of the Wii U version in Cemu
//                           portal/<any name>           figures: 1 KiB tag images (.sky, .bin, .dump), as Cemu has them
//                           own                         there: a backup made by this app, with options and active.txt
// What was there before goes to <save dir>/backup/<time> first; the last ten are kept.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "../runtime.h"
#include "portal.h"

namespace {
namespace fs = std::filesystem;
constexpr uintmax_t kSlotSize = 1004, kHeaderSize = 380, kTagSize = 1024;

bool backup(const fs::path& save) {
    char name[32];
    const time_t t = time(nullptr);
    struct tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    strftime(name, sizeof name, "%Y%m%d-%H%M%S", &tmv);
    const fs::path root = save / "backup";
    std::error_code ec;
    fs::create_directories(root / name, ec);
    if (ec) return false;
    for (const char* d : {"user", "portal"}) {
        if (!fs::exists(save / d, ec)) continue;
        fs::copy(save / d, root / name / d, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        if (ec) return false;
    }
    std::vector<fs::path> all;
    for (auto& e : fs::directory_iterator(root, ec)) all.push_back(e.path());
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i + 10 < all.size(); i++) fs::remove_all(all[i], ec);
    return true;
}

// a new file takes the place of the old one in one step
bool put(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    fs::path part = to;
    part += ".new";
    fs::copy_file(from, part, fs::copy_options::overwrite_existing, ec);
    if (!ec) fs::rename(part, to, ec);
    if (ec) LOG("[import] %s: %s", to.filename().string().c_str(), ec.message().c_str());
    return !ec;
}

// the size a saved game file must have; 0: not one. The header lists the slots, so it comes along with them
uintmax_t save_size(const std::string& n) {
    if (n == "Save_Header") return kHeaderSize;
    return n.size() == 11 && n.rfind("Save_Slot_", 0) == 0 && n[10] >= '1' && n[10] <= '4' ? kSlotSize : 0;
}
// "" for a name that cannot be written in the system's code page (Windows): string() throws there
std::string file_name(const fs::path& p) {
    try { return p.filename().string(); } catch (const std::exception&) { return ""; }
}
}  // namespace

void swap_import_pending() {  // swap_options_init, before the game runs
    const fs::path save(config::save_dir), from = save / "import-ready";
    std::error_code ec;
    if (!fs::is_directory(from, ec)) return;
    if (!backup(save)) { LOG("[import] the old saves could not be backed up, nothing imported"); return; }
    const bool own = fs::exists(from / "own", ec);
    int saves = 0, figures = 0, skipped = 0;
    if (fs::is_directory(from / "user", ec))
        for (auto& e : fs::directory_iterator(from / "user", ec)) {
            const std::string n = file_name(e.path());
            std::error_code e2;
            const bool good = save_size(n) && fs::file_size(e.path(), e2) == save_size(n) && !e2;
            if (good && put(e.path(), save / "user" / n)) saves++;
            else skipped++;
        }
    if (fs::is_directory(from / "portal", ec))
        for (auto& e : fs::directory_iterator(from / "portal", ec)) {
            if (e.path().filename() == "active.txt") {
                if (own) put(e.path(), save / "portal" / "active.txt");
                continue;
            }
            std::error_code e2;
            uint8_t tag[kTagSize];
            FILE* f = fs::file_size(e.path(), e2) == kTagSize && !e2 && !file_name(e.path()).empty() ? fopen(e.path().string().c_str(), "rb") : nullptr;
            const bool read = f && fread(tag, 1, sizeof tag, f) == sizeof tag;
            if (f) fclose(f);
            // a figure is stored under the name the menu knows it by, whatever its file was called
            const portal::Figure* fig = read ? portal::find((uint16_t)(tag[0x10] | tag[0x11] << 8), (uint16_t)(tag[0x1C] | tag[0x1D] << 8)) : nullptr;
            if (fig && put(e.path(), portal::file_of(*fig))) figures++;
            else { skipped++; LOG("[import] not a figure of this game: %s", file_name(e.path()).c_str()); }
        }
    fs::remove_all(from, ec);
    LOG("[import] %d saved games, %d figures taken over, %d files skipped", saves, figures, skipped);
}
