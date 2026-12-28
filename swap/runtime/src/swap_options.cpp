#include "swap_options.h"

#include <atomic>
#include <cstdlib>

#include "runtime.h"

namespace {
bool env(const char* name, bool def) { const char* e = getenv(name); return e ? atoi(e) != 0 : def; }
std::atomic<bool> g_sixty{false}, g_even{true}, g_stretch{false};
}  // namespace

namespace swap60 {
bool available() { return true; }
bool on() { return g_sixty.load(std::memory_order_relaxed); }
void set(bool v) {
    if (g_sixty.exchange(v) != v) LOG("[options] %d pictures a second", v ? 60 : 30);
}
const char* note() { return lang::tr("30 ist das Original. 60 l\xC3\xA4uft doppelt so fl\xC3\xBCssig, braucht aber mehr Akku.",
                                          "30 is the original. 60 is twice as smooth but uses more battery."); }
}  // namespace swap60
namespace render {
bool even_pacing() { return g_even.load(std::memory_order_relaxed); }
void set_even_pacing(bool v) { g_even = v; }
}  // namespace render
namespace gfx {
bool picture_stretched() { return g_stretch.load(std::memory_order_relaxed); }
void set_picture_stretched(bool v) { g_stretch = v; }
}  // namespace gfx

void swap_import_pending();  // hle/save_import.cpp
void swap_options_init() {  // main.cpp, after env.txt was read
    swap_import_pending();
    g_sixty = env("WWHD_SWAP60", false);
    g_even = env("WWHD_PRESENT_PACING", true);
    g_stretch = env("WWHD_STRETCH", false);
}

#ifdef __ANDROID__
#include <SDL3/SDL_system.h>
#include <jni.h>
void swap_open_transfer() {  // the app's page for exporting and importing saves (TransferActivity.java)
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    jobject activity = env ? (jobject)SDL_GetAndroidActivity() : nullptr;
    if (!activity) return;
    jclass cls = env->GetObjectClass(activity);
    if (jmethodID m = env->GetMethodID(cls, "openTransfer", "()V")) env->CallVoidMethod(activity, m);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}
#endif
