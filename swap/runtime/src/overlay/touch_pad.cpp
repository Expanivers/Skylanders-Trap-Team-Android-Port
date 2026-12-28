// On-screen controls (see touch_pad.h). Positions and sizes are in units of the window's height, from the
// left or the right edge, so they keep their physical size on any aspect ratio.
#include "touch_pad.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "../input.h"
#include "../runtime.h"
#include "imgui.h"
#include "../hle/dialog_skip.h"
#include "../hle/portal.h"
#include "../hle/quick_start.h"
#include "../hle/swap_state.h"
#include "../hle/villain_cheat.h"
#include "figures.h"
#include "lang.h"
#include "overlay.h"

namespace touch_pad {
namespace {
struct Control {
    const char* label;
    uint32_t bits;     // 0: a stick, or the menu button
    float x, y, r;     // x < 0: from the right edge
    int stick;         // 1 left, 2 right, 3 settings, 4 figure menu, 0 button
};
constexpr Control kControls[] = {
    {"", 0, 0.30f, 0.70f, 0.170f, 1},
    {"", 0, -0.72f, 0.80f, 0.110f, 2},
    {"A", input::kA, -0.13f, 0.62f, 0.075f, 0},
    {"B", input::kB, -0.29f, 0.78f, 0.075f, 0},
    {"X", input::kX, -0.29f, 0.46f, 0.075f, 0},
    {"Y", input::kY, -0.45f, 0.62f, 0.075f, 0},
    {"L", input::kL, 0.13f, 0.27f, 0.065f, 0},
    {"ZL", input::kZL, 0.30f, 0.27f, 0.065f, 0},
    {"R", input::kR, -0.13f, 0.25f, 0.065f, 0},
    {"ZR", input::kZR, -0.30f, 0.25f, 0.065f, 0},
    {"-", input::kMinus, 0.72f, 0.07f, 0.045f, 0},
    {"+", input::kPlus, -0.72f, 0.07f, 0.045f, 0},
    {"^", input::kUp, 0.66f, 0.66f, 0.042f, 0},
    {"v", input::kDown, 0.66f, 0.82f, 0.042f, 0},
    {"<", input::kLeft, 0.58f, 0.74f, 0.042f, 0},
    {">", input::kRight, 0.74f, 0.74f, 0.042f, 0},
    {"Menu", 0, 0.24f, 0.07f, 0.045f, 3},
    {"", 0, 0.44f, 0.095f, 0.070f, 4},
};
constexpr int kCount = sizeof kControls / sizeof kControls[0], kFingers = 10;

struct Touch { uint64_t id = 0; int control = -1; float x = 0, y = 0; };  // x, y in heights

std::mutex g_m;
Touch g_touch[kFingers];
std::atomic<float> g_aspect{16.0f / 9.0f};
std::atomic<bool> g_shown{[] { const char* e = getenv("WWHD_TOUCH_PAD"); return e && atoi(e) == 1; }()};
const bool g_off = [] { const char* e = getenv("WWHD_TOUCH_PAD"); return e && !strcmp(e, "0"); }();

std::atomic<float> g_opacity{1.0f}, g_size{1.0f};
float radius(const Control& k) { return k.r * g_size.load(std::memory_order_relaxed); }
float control_x(const Control& k) { return k.x < 0 ? g_aspect.load() + k.x : k.x; }
int hit(float x, float y) {
    int best = -1;
    float bestD = 1.35f;  // a finger is wider than its reported point
    for (int i = 0; i < kCount; i++) {
        const float d = std::hypot(x - control_x(kControls[i]), y - kControls[i].y) / radius(kControls[i]);
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}
void stick_value(const Control& k, const Touch& t, float& sx, float& sy) {
    sx = (t.x - control_x(k)) / radius(k);
    sy = -(t.y - k.y) / radius(k);
    const float n = std::hypot(sx, sy);
    if (n > 1) { sx /= n; sy /= n; }
    if (n < 0.15f) sx = sy = 0;
}
// "skip", under the top edge in the middle: only while somebody talks or a scene plays
constexpr float kSkipY = 0.17f, kSkipW = 0.19f, kSkipH = 0.045f;  // half the size
bool on_skip(float x, float y) {
    return std::fabs(x - g_aspect.load() / 2) < kSkipW * 1.15f && std::fabs(y - kSkipY) < kSkipH * 1.4f;
}
}  // namespace

bool finger(Finger what, uint64_t id, float x, float y) {
    if (g_off) return false;
    x *= g_aspect.load();
    std::lock_guard<std::mutex> lk(g_m);
    Touch* t = nullptr;
    for (Touch& k : g_touch) if (k.control >= 0 && k.id == id) t = &k;
    if (what == Finger::Down) {
        const bool was = g_shown.exchange(true);
        if (!was) return true;  // the first touch only brings the controls up
        if (on_skip(x, y) && dialog_skip::active()) { dialog_skip::skip(); return true; }
        if (on_skip(x, y) && swap_state::film()) { quick_start::skip_film(); return true; }
        if (on_skip(x, y))
            if (const int slot = swap_state::resume_slot()) { swap_state::load(slot); return true; }
        const int c = hit(x, y);
        if (c < 0) return false;
        if (kControls[c].stick == 3) { overlay::open_settings(); return true; }
        if (kControls[c].stick == 4) { overlay::open_figures(); return true; }
        for (Touch& k : g_touch)
            if (k.control < 0) { k = {id, c, x, y}; return true; }
        return true;
    }
    if (!t) return false;
    if (what == Finger::Up) { t->control = -1; return true; }
    t->x = x;
    t->y = y;
    if (kControls[t->control].stick == 0)  // sliding from one button to another
        if (const int c = hit(x, y); c >= 0 && kControls[c].stick == 0) t->control = c;
    return true;
}

static void apply_touch(input::PadState& s) {
    if (!g_shown.load(std::memory_order_relaxed)) return;
    static const bool forced = getenv("WWHD_TOUCH_PAD") != nullptr;
    if (!forced && (s.buttons || std::hypot(s.lx, s.ly) > 0.5f)) { g_shown = false; return; }
    std::lock_guard<std::mutex> lk(g_m);
    for (const Touch& t : g_touch) {
        if (t.control < 0) continue;
        const Control& k = kControls[t.control];
        if (k.stick == 1) stick_value(k, t, s.lx, s.ly);
        else if (k.stick == 2) stick_value(k, t, s.rx, s.ry);
        else s.buttons |= k.bits;
    }
}

void apply(input::PadState& s) {
    apply_touch(s);
    const uint32_t start = quick_start::buttons(s.buttons != 0);
    s.buttons |= swap_state::buttons() | start | (villain_cheat::swap_back() ? input::kZL : 0);
}

float opacity() { return g_opacity; }
void set_opacity(float o) { g_opacity = std::clamp(o, 0.1f, 2.0f); }
float size() { return g_size; }
void set_size(float v) { g_size = std::clamp(v, 0.6f, 1.4f); }
bool visible() { return !g_off && g_shown.load(std::memory_order_relaxed); }

void draw(float w, float h) {
    const float op = g_opacity.load(std::memory_order_relaxed);
    auto tint = [op](int r, int g, int b, int a) { return IM_COL32(r, g, b, std::min(255, (int)(a * op))); };
    if (h > 0) g_aspect = w / h;
    Touch held[kFingers];
    {
        std::lock_guard<std::mutex> lk(g_m);
        std::copy(std::begin(g_touch), std::end(g_touch), held);
    }
    ImDrawList* d = ImGui::GetBackgroundDrawList();
    const int resume = swap_state::resume_slot();  // in the main menu: back into the newest save state
    if (dialog_skip::active() || resume || swap_state::film()) {
        const ImVec2 a(w / 2 - kSkipW * h, (kSkipY - kSkipH) * h), b(w / 2 + kSkipW * h, (kSkipY + kSkipH) * h);
        const char* text = resume ? lang::tr("Weiterspielen  >>", "Continue  >>") : dialog_skip::pending() ? lang::tr("Moment \xE2\x80\xA6", "One moment \xE2\x80\xA6") : lang::tr("\xC3\x9C" "berspringen  >>", "Skip  >>");
        const float size = h * 0.042f;
        const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text);
        d->AddRectFilled(a, b, IM_COL32(20, 90, 140, 190), kSkipH * h);
        d->AddRect(a, b, IM_COL32(255, 255, 255, 170), kSkipH * h, h * 0.004f);
        d->AddText(ImGui::GetFont(), size, ImVec2((a.x + b.x - ts.x) / 2, (a.y + b.y - ts.y) / 2), IM_COL32(255, 255, 255, 240), text);
    }
    for (int i = 0; i < kCount; i++) {
        const Control& k = kControls[i];
        const Touch* t = nullptr;
        for (const Touch& q : held) if (q.control == i) t = &q;
        const ImVec2 c(control_x(k) * h, k.y * h);
        const float r = radius(k) * h;
        if (k.stick == 4) {  // the picture of the figure on the portal: opens the figure menu
            int id = -1;
            uint16_t variant = 0;
            for (const portal::Placed& p : portal::placed())
                if (!portal::is_accessory(p.id) && (id < 0 || p.id >= 2000)) { id = p.id; variant = p.variant; }
            ImTextureRef tex;
            ImVec2 u, v;
            d->AddCircleFilled(c, r, tint(10, 30, 60, 150), 64);
            if (id >= 0 && portraits::get((uint16_t)id, variant, tex, u, v)) {
                const float m = 0.06f;  // without the picture's soft frame
                const ImVec2 u2(u.x + (v.x - u.x) * m, u.y + (v.y - u.y) * m), v2(v.x - (v.x - u.x) * m, v.y - (v.y - u.y) * m);
                d->AddImageRounded(tex, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), u2, v2, tint(255, 255, 255, 225), r);
            } else {
                const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(r * 1.2f, FLT_MAX, 0, "?");
                d->AddText(ImGui::GetFont(), r * 1.2f, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), tint(255, 255, 255, 220), "?");
            }
            d->AddCircle(c, r, tint(255, 206, 84, 235), 64, h * 0.005f);
            continue;
        }
        d->AddCircleFilled(c, r, t ? tint(255, 255, 255, 90) : tint(0, 0, 0, 70), 48);
        d->AddCircle(c, r, tint(255, 255, 255, 120), 48, h * 0.004f);
        if (k.stick == 1 || k.stick == 2) {
            float sx = 0, sy = 0;
            if (t) stick_value(k, *t, sx, sy);
            d->AddCircleFilled(ImVec2(c.x + sx * r, c.y - sy * r), r * 0.42f, tint(255, 255, 255, 110), 32);
        } else {
            const float size = k.stick == 3 ? r * 0.75f : r * 0.95f;
            const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, k.label);
            d->AddText(ImGui::GetFont(), size, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), tint(255, 255, 255, 200), k.label);
        }
    }
}
}  // namespace touch_pad
