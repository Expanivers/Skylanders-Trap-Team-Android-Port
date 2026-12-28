#!/usr/bin/env python3
"""Copies what may be published (own sources and tools, nothing made from the game) into the git checkout.

usage: export_repo.py ROOT REPO     ROOT: the folder with swap, tools and wwhd; REPO: a git checkout"""
import os
import re
import shutil
import sys

ROOT, REPO = map(os.path.abspath, sys.argv[1:3])
SKIP_DIRS = {"build", ".gradle", "local-res", "__pycache__", ".git", "captures", ".cxx"}
SKIP_FILES = {"local.properties", ".DS_Store"}
SKIP_PATHS = {"swap/android/app/libs", "swap/android/app/libs-test",
              "swap/README.md", "swap/CHANGELOG.md", "swap/docs",  # about the original project's game
              "wwhd/README.md", "wwhd/CHANGELOG.md", "wwhd/docs", "wwhd/android", "wwhd/examples"}
# made from the game, or keys and packages: never
FORBIDDEN = re.compile(r"\.(rpx|rpl|apk|aab|so|dll|exe|wux|wud|key|keystore|jks|bik|igz|bld|arc|sav|bin|log|wav)$|(^|/)(gen|game|save|savetest|run)/", re.I)
PRIVATE = [(re.compile(r"192\.168\.178\.\d+"), "PHONE-IP")]

for name in ("swap", "tools", "wwhd"):
    shutil.rmtree(os.path.join(REPO, name), ignore_errors=True)
count = size = 0
for top in ("swap", "tools", "wwhd"):  # wwhd: the unchanged original, which the tools read
    for folder, dirs, files in os.walk(os.path.join(ROOT, top)):
        rel = os.path.relpath(folder, ROOT).replace("\\", "/")
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS and f"{rel}/{d}" not in SKIP_PATHS]
        for f in files:
            path = f"{rel}/{f}"
            if f in SKIP_FILES or path in SKIP_PATHS:
                continue
            if FORBIDDEN.search(path):
                print("left out:", path)
                continue
            data = open(os.path.join(ROOT, path), "rb").read()
            if b"\0" not in data[:8000]:
                text = data.decode("utf-8", "surrogateescape")
                for old, new in PRIVATE:
                    text = old.sub(new, text)
                data = text.encode("utf-8", "surrogateescape")
            to = os.path.join(REPO, path)
            os.makedirs(os.path.dirname(to), exist_ok=True)
            with open(to, "wb") as out:
                out.write(data)
            count += 1
            size += len(data)
print(count, "files,", round(size / 1e6, 1), "MB")
