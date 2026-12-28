// Figure pictures: one texture made from gen/portraits.bin (tools/portraits.py, from the user's own game).
#include <zlib.h>

#include <cstring>
#include <unordered_map>
#include <vector>

#include "../runtime.h"
#include "figures.h"
#include "imgui_internal.h"

extern "C" {
extern const unsigned char swap_portraits[];
extern const unsigned swap_portraits_size;
extern const unsigned short swap_portrait_ids[], swap_portrait_variants[];  // variant 0xFFFF: the plain figure
extern const unsigned swap_portrait_count, swap_portrait_px;
extern const unsigned char swap_hats[];  // gen/hats.bin (tools/hat_pictures.py)
extern const unsigned swap_hats_size;
extern const unsigned short swap_hat_ids[];
extern const unsigned swap_hat_count, swap_hat_px;
}

namespace portraits {
namespace {
constexpr int kCols = 14;
constexpr uint16_t kHats = 10000;  // the picture ids of the hats: this + the game's hat id
constexpr uint16_t kVillains = 11000;  // villains 1001..1046 have the picture ids 11001..11046, among the figures
struct Atlas {
    const unsigned char* data;
    unsigned data_size;
    const unsigned short *ids, *variants;
    int count, px;
    bool tried = false;
    ImTextureData* tex = nullptr;
    std::unordered_map<uint32_t, int> index;  // id << 16 | variant
};

void load(Atlas& s) {
    if (s.tried) return;
    s.tried = true;
    const int n = s.count, px = s.px, rows = (n + kCols - 1) / kCols;
    std::vector<uint8_t> raw((size_t)n * px * px * 4);
    uLongf size = (uLongf)raw.size();
    if (uncompress(raw.data(), &size, s.data, s.data_size) != Z_OK || size != raw.size()) {
        LOG("[overlay] the figure pictures cannot be read");
        return;
    }
    auto* t = IM_NEW(ImTextureData)();
    t->Create(ImTextureFormat_RGBA32, kCols * px, rows * px);
    memset(t->GetPixels(), 0, (size_t)t->GetPitch() * t->Height);
    for (int i = 0; i < n; i++) {
        const int x = i % kCols * px, y = i / kCols * px;
        for (int l = 0; l < px; l++) memcpy(t->GetPixelsAt(x, y + l), &raw[((size_t)i * px + l) * px * 4], (size_t)px * 4);
        s.index[(uint32_t)s.ids[i] << 16 | (s.variants ? s.variants[i] : 0xFFFF)] = i;
    }
    t->UseColors = true;
    ImGui::RegisterUserTexture(t);
    s.tex = t;
}
}  // namespace

bool get(uint16_t id, uint16_t variant, ImTextureRef& tex, ImVec2& uv0, ImVec2& uv1) {
    static Atlas figures{swap_portraits, swap_portraits_size, swap_portrait_ids, swap_portrait_variants, (int)swap_portrait_count, (int)swap_portrait_px};
    static Atlas hats{swap_hats, swap_hats_size, swap_hat_ids, nullptr, (int)swap_hat_count, (int)swap_hat_px};
    const bool hat = id >= kHats && id < kVillains;
    Atlas& s = hat ? hats : figures;
    load(s);
    if (hat) id -= kHats;
    else if (id >= 1000 && id < 1016) id += 1000;  // the picture belongs to the top half's id
    auto it = s.index.find((uint32_t)id << 16 | variant);
    if (it == s.index.end()) it = s.index.find((uint32_t)id << 16 | 0xFFFF);
    if (!s.tex || it == s.index.end()) return false;
    const float px = (float)s.px, w = (float)s.tex->Width, h = (float)s.tex->Height;
    const float x = it->second % kCols * px, y = it->second / kCols * px;
    uv0 = ImVec2((x + 0.5f) / w, (y + 0.5f) / h);
    uv1 = ImVec2((x + px - 0.5f) / w, (y + px - 0.5f) / h);
    tex = s.tex->GetTexRef();
    return true;
}
}  // namespace portraits
