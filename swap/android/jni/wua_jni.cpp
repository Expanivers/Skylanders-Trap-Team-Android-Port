// libwua.so: the setup's import of a Cemu archive (Wua.java). A library of its own, because the setup runs before the
// game, whose library must not be loaded yet.
#include <fcntl.h>
#include <jni.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <string>

#include "../../tools/wudextract/wua_import.h"

namespace fs = std::filesystem;
namespace {
struct Stopped {};
std::string sys(const std::string& what) { return "error:" + what + ": " + strerror(errno); }
}  // namespace

// "" done, "stopped", "other:<titles>", "noupdate:<titles>", "incomplete", "space:<needed>:<free>", "error:<what>"
extern "C" JNIEXPORT jstring JNICALL Java_org_wwhdrecomp_wwhd_Wua_extract(JNIEnv* env, jclass, jint fd, jstring to, jlong reserve, jobject progress) {
    const char* chars = env->GetStringUTFChars(to, nullptr);
    const fs::path game(chars);
    env->ReleaseStringUTFChars(to, chars);
    const jclass cls = env->GetObjectClass(progress);
    const jmethodID at = env->GetMethodID(cls, "at", "(JJLjava/lang/String;)V"), stopped = env->GetMethodID(cls, "stopped", "()Z");
    std::string result;
    int out = -1;
    fs::path part;
    try {
        struct stat st{};
        if (fstat(fd, &st) || st.st_size <= 0) throw sys("the file cannot be read");
        zarchive::Reader r([fd](uint64_t off, uint8_t* p, uint64_t n) {
            while (n) {
                const ssize_t k = pread64(fd, p, n, (off64_t)off);
                if (k < 0 && errno == EINTR) continue;
                if (k <= 0) return false;
                p += k, off += (uint64_t)k, n -= (uint64_t)k;
            }
            return true;
        }, (uint64_t)st.st_size);
        std::vector<wua_import::File> files;
        std::string found;
        switch (wua_import::plan(r, files, found)) {
            case wua_import::kOtherGame: throw "other:" + found;
            case wua_import::kNoUpdate: throw "noupdate:" + found;
            case wua_import::kIncomplete: throw std::string("incomplete");
            default: break;
        }
        uint64_t total = 0, need = 0;
        std::error_code ec;
        std::vector<bool> there;  // files of the same size are kept: a stopped import goes on
        for (const auto& f : files) {
            total += f.size;
            const auto size = fs::file_size(game / f.path, ec);
            there.push_back(!ec && size == f.size);
            if (!there.back()) need += f.size;
        }
        fs::create_directories(game, ec);
        struct statvfs v{};
        if (statvfs(game.c_str(), &v)) throw sys(game.string());
        const uint64_t free = (uint64_t)v.f_bavail * v.f_frsize;
        if (free < need + (uint64_t)reserve) throw "space:" + std::to_string(need + (uint64_t)reserve) + ":" + std::to_string(free);
        const fs::path mark = game / "import-unfinished";
        const int m = open(mark.c_str(), O_WRONLY | O_CREAT, 0660);
        if (m < 0) throw sys(mark.string());
        close(m);

        uint64_t done = total - need, told = 0;
        std::vector<uint8_t> buffer;
        auto flush = [&] {
            for (size_t o = 0; o < buffer.size();) {
                const ssize_t k = write(out, buffer.data() + o, buffer.size() - o);
                if (k < 0 && errno == EINTR) continue;
                if (k <= 0) throw sys(part.string());
                o += (size_t)k;
            }
            buffer.clear();
        };
        for (size_t i = 0; i < files.size(); i++) {
            if (there[i]) continue;
            const auto& f = files[i];
            const fs::path file = game / f.path;
            part = file.string() + ".part";
            fs::create_directories(file.parent_path(), ec);
            out = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0660);
            if (out < 0) throw sys(part.string());
            const jstring name = env->NewStringUTF(f.path.c_str());
            auto tell = [&] {
                env->CallVoidMethod(progress, at, (jlong)done, (jlong)total, name);
                told = done;
                if (env->CallBooleanMethod(progress, stopped)) throw Stopped{};
            };
            tell();
            r.read_file(f.node, [&](const uint8_t* p, uint64_t n) {
                buffer.insert(buffer.end(), p, p + n);
                done += n;
                if (buffer.size() >= 1u << 20) flush();
                if (done - told >= 16u << 20) tell();
            });
            flush();
            env->DeleteLocalRef(name);
            if (close(out)) { out = -1; throw sys(part.string()); }
            out = -1;
            fs::rename(part, file, ec);
            if (ec) throw "error:" + file.string() + ": " + ec.message();
        }
        env->CallVoidMethod(progress, at, (jlong)total, (jlong)total, env->NewStringUTF(""));
        fs::remove(mark, ec);
    } catch (const Stopped&) { result = "stopped";
    } catch (const std::string& s) { result = s;
    } catch (const zarchive::Error& e) { result = "error:" + e.msg;
    } catch (const std::exception& e) { result = std::string("error:") + e.what(); }
    if (out >= 0) { close(out); unlink(part.c_str()); }
    return env->NewStringUTF(result.c_str());
}
