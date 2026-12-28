// Even picture times on displays that refresh faster than the game draws (included by backend.cpp only).
//
// The game shows a picture every 2nd vsync of a 60 Hz TV. A phone runs at 120 Hz and shows each picture at the
// first refresh after it is finished, so small differences in the time a picture takes make it stay for 3, 4 or
// 5 refreshes: movement stutters although 30 pictures a second arrive. VK_GOOGLE_display_timing (all Android
// drivers) lets every picture name the refresh it is for: always the same number after the previous one, with a
// little reserve that follows from how late pictures really are. The game itself never waits for this.
#pragma once

struct PresentPacer {
    static constexpr const char* kExtension = "VK_GOOGLE_display_timing";
    bool enabled = false;
    int64_t refresh = 0;     // ns per display refresh
    int64_t last = 0;        // when the previous picture is due
    int64_t slack = 0;       // smallest reserve of the last pictures
    int counted = 0;
    uint32_t id = 0;
    uint64_t late = 0, moved = 0, shown = 0;
    PFN_vkGetRefreshCycleDurationGOOGLE getDuration = nullptr;
    VkPresentTimeGOOGLE time{};
    VkPresentTimesInfoGOOGLE info{};

    static int64_t now() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void device_ready(bool extension) {
        if (extension)
            getDuration = reinterpret_cast<PFN_vkGetRefreshCycleDurationGOOGLE>(vkGetDeviceProcAddr(R.device, "vkGetRefreshCycleDurationGOOGLE"));
        enabled = getDuration != nullptr;
        LOG("[pacing] the driver takes picture times: %s", enabled ? "yes" : "no");
    }
    // the swapchain's refresh period can change with the display mode: read it now and then
    void read_refresh(VkSwapchainKHR chain) {
        VkRefreshCycleDurationGOOGLE d{};
        if (getDuration(R.device, chain, &d) != VK_SUCCESS || d.refreshDuration < 2000000) return;
        const int64_t r = (int64_t)d.refreshDuration;
        if (std::llabs(r - refresh) > 20000) {
            LOG("[pacing] display refresh %.3f ms", r / 1e6);
            last = 0;
        }
        refresh = r;
    }
    // names the picture's time in pi; interval: ns between the game's pictures
    void stamp(VkPresentInfoKHR& pi, VkSwapchainKHR chain, int64_t interval) {
        if (!enabled) return;
        if (!render::even_pacing()) { last = 0; return; }
        if (shown++ % 120 == 0) read_refresh(chain);
        if (!refresh || interval < refresh / 2) return;
        const int64_t step = std::max<int64_t>(1, (interval + refresh / 2) / refresh) * refresh;
        constexpr int64_t kGpu = 7000000;  // drawing a picture and handing it to the display
        const int64_t ready = now() + kGpu;
        int64_t want = last + step;
        if (last == 0 || ready - want > 8 * step) {  // start, or after a pause
            want = ready;
            slack = INT64_MAX;
            counted = 0;
        } else if (want < ready) {  // late: the next refresh that can be reached; later pictures keep that distance
            want += (ready - want + refresh - 1) / refresh * refresh;
            ++late;
            slack = INT64_MAX;
            counted = 0;
        } else if (want - ready > 3 * step) {
            want = ready + step;
        }
        slack = std::min(slack, want - ready);
        if (++counted >= 600) {  // 20 s without needing the reserve: one refresh less delay
            if (slack > refresh + refresh / 2) { want -= refresh; ++moved; }
            slack = INT64_MAX;
            counted = 0;
        }
        last = want;
        time.presentID = ++id;
        time.desiredPresentTime = (uint64_t)(want - refresh / 2);  // shown at the first refresh from then on
        info.sType = VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE;
        info.pNext = pi.pNext;
        info.swapchainCount = 1;
        info.pTimes = &time;
        pi.pNext = &info;
    }
};
