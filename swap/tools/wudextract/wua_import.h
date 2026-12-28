// Which files of a Cemu archive (.wua) the app needs, and where they go: the setup's import (android/jni/wua_jni.cpp).
// An archive holds the game and its update as folders <title id>_v<version>. The recompiled code is that of update 16.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "zarchive.h"

namespace wua_import {
struct File {
    uint32_t node;
    std::string path;  // below the app's game folder: code/, content/, meta/ and update/content/
    uint64_t size;
};
enum Result { kOk, kOtherGame, kNoUpdate, kIncomplete };
// found: the title folders of the archive
Result plan(const zarchive::Reader& r, std::vector<File>& files, std::string& found);
}  // namespace wua_import
