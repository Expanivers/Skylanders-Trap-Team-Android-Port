#!/usr/bin/env python3
"""Fits a text profile of the PC's clang to the NDK's clang: profile_hashes.py IN.proftext OUT.proftext
The two versions name the same code by different hashes, and functions whose hash differs are ignored. Compiles every generated file with the
NDK (counters on, no optimization) and takes its hashes over where the number of counters is the same; other functions are left out."""
import concurrent.futures, glob, os, re, subprocess, sys
NDK = r"C:\Android\Sdk\ndk\30.0.16248370\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
def scan(path):
    ir = subprocess.run([NDK, "--target=aarch64-linux-android33", "-IC:/TrapPort/swap/runtime/include", "-IC:/TrapPort/gen", "-DNDEBUG", "-std=gnu11", "-fPIC",
        "-fsigned-char", "-O1", "-Xclang", "-disable-llvm-passes", "-ffp-contract=off", "-fno-strict-aliasing", "-w", "-fprofile-instr-generate", "-S", "-emit-llvm", "-o", "-", path],
        capture_output=True, text=True, check=True).stdout
    names = dict(re.findall(r'^@"?__profn_([^ "]+)"? = .*? c"([^"]*)"', ir, re.M))
    # call void @llvm.instrprof.increment(ptr @__profn_X, i64 HASH, i32 COUNTERS, i32 INDEX)
    return {names.get(n, n): (int(h) & (2**64 - 1), int(c)) for n, h, c in re.findall(r'instrprof\.increment\(ptr @"?__profn_([^ ",]+)"?, i64 (-?\d+), i32 (\d+)', ir)}
want = {}
with concurrent.futures.ThreadPoolExecutor(6) as pool:
    for part in pool.map(scan, sorted(glob.glob(r"C:\TrapPort\gen\code_*.c"))): want.update(part)
kept = same = lost = absent = 0
out = []
for block in open(sys.argv[1], encoding="latin1").read().split("\n\n"):
    lines = [l for l in block.split("\n") if l and l[0] != "#"]
    if not lines: continue
    head = [l for l in lines if l[0] == ":"]; lines = [l for l in lines if l[0] != ":"]
    if head: out.append("\n".join(head))
    if not lines: continue
    name, h, n = lines[0], int(lines[1]), int(lines[2]); key = name.replace(";", ":")
    w = want.get(name) or want.get(key) or want.get(name.split(";")[-1])
    if not w: absent += 1; continue
    if w[1] != n: lost += 1; continue
    same += w[0] == h; kept += 1
    lines[1] = str(w[0])
    out.append("# Func\n" + "\n".join(lines) + "\n")
open(sys.argv[2], "w", encoding="latin1", newline="\n").write("\n".join(out))
print(f"{len(want)} functions in the code; profile: {kept} kept ({same} with the same hash anyway), {lost} with other counters, {absent} unknown")
