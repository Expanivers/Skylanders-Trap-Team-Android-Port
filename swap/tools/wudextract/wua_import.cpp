#include "wua_import.h"

#include <algorithm>
#include <cstdlib>

namespace wua_import {
namespace {
constexpr const char *kGame = "0005000010181f00_v", *kUpdate = "0005000e10181f00_v";
constexpr int kVersion = 16;

std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    return s;
}
int child(const zarchive::Reader& r, uint32_t dir, const char* name) {
    for (uint32_t i : r.children(dir)) if (lower(r.node(i).name) == name) return (int)i;
    return -1;
}
// names come from a file: none may lead out of the game folder
bool safe(const std::string& n) { return !n.empty() && n != "." && n != ".." && n.find_first_of("/\\:") == std::string::npos && n.find('\0') == std::string::npos; }
void collect(const zarchive::Reader& r, uint32_t dir, const std::string& path, std::vector<File>& files, int depth) {
    for (uint32_t i : r.children(dir)) {
        const auto& n = r.node(i);
        if (!safe(n.name) || depth > 30) throw zarchive::Error{true, "bad file name in the archive"};
        if (n.is_file) files.push_back({i, path + "/" + n.name, n.size});
        else collect(r, i, path + "/" + n.name, files, depth + 1);
    }
}
}  // namespace

Result plan(const zarchive::Reader& r, std::vector<File>& files, std::string& found) {
    int game = -1, update = -1;
    for (uint32_t i : r.children(r.root())) {
        const auto& n = r.node(i);
        if (n.is_file) continue;
        found += (found.empty() ? "" : ", ") + n.name;
        const std::string name = lower(n.name);
        if (name.rfind(kGame, 0) == 0) game = (int)i;
        if (name.rfind(kUpdate, 0) == 0 && atoi(name.c_str() + 18) == kVersion) update = (int)i;
    }
    if (game < 0) return kOtherGame;
    if (update < 0) return kNoUpdate;
    const struct { int title; const char *from, *to; } parts[] = {
        {update, "code", "code"}, {game, "content", "content"}, {update, "meta", "meta"}, {update, "content", "update/content"}};
    for (auto& p : parts) {
        const int dir = child(r, (uint32_t)p.title, p.from);
        if (dir < 0 || r.node((uint32_t)dir).is_file) return kIncomplete;
        collect(r, (uint32_t)dir, p.to, files, 0);
    }
    // in the archive's order, so that it is read from front to back
    std::sort(files.begin(), files.end(), [&](const File& a, const File& b) { return r.node(a.node).offset < r.node(b.node).offset; });
    return kOk;
}
}  // namespace wua_import
