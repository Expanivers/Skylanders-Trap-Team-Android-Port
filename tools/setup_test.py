#!/usr/bin/env python3
"""Drives the app's setup in the emulator (port 5580 only). usage: setup_test.py STEP...
STEP: tap=TEXT | wait=SECONDS | shot=NAME | cat (the settings) | sh=COMMAND | start"""
import re, subprocess, sys, time
import xml.etree.ElementTree as ET
ADB = [r"C:\Android\Sdk\platform-tools\adb.exe", "-s", "emulator-5580"]
sys.stdout.reconfigure(encoding="utf-8")
FILES = "/sdcard/Android/data/org.trapport.trapteam/files"
def adb(*a): return subprocess.run(ADB + list(a), capture_output=True).stdout.decode("utf-8", "replace")
def nodes():
    adb("shell", "uiautomator dump /data/local/tmp/u.xml")
    x = adb("shell", "cat /data/local/tmp/u.xml")
    return [(n.get("text") or n.get("content-desc") or "", [int(v) for v in re.findall(r"\d+", n.get("bounds"))], n.get("enabled")) for n in ET.fromstring(x).iter("node")] if x.startswith("<") else []
for step in sys.argv[1:]:
    k, _, v = step.partition("=")
    if k == "tap":
        v, _, at = v.partition("#")
        for _ in range(8):
            hit = [n for n in nodes() if n[0].lower() == v.lower()] or []
            if hit: break
            time.sleep(0.5)
        if not hit: print("NOT FOUND", v, "|", [n[0][:40] for n in nodes() if n[0]]); break
        b = hit[int(at or -1)][1]
        adb("shell", f"input tap {(b[0]+b[2])//2} {(b[1]+b[3])//2}")
        print("tap", v, "enabled", hit[-1][2]); time.sleep(0.4)
    elif k == "xy": adb("shell", "input tap " + v)
    elif k == "wait": time.sleep(float(v))
    elif k == "text": print([n[0] for n in nodes() if n[0]])
    elif k == "shot":
        adb("shell", "screencap -p /data/local/tmp/s.png"); adb("pull", "/data/local/tmp/s.png", rf"C:\TrapPort\run\{v}.png")
    elif k == "cat": print(adb("shell", f"cat {FILES}/config/wwhd/settings.ini"))
    elif k == "sh": print(adb("shell", v))
    elif k == "start": adb("shell", "am start -W -n org.trapport.trapteam/org.wwhdrecomp.wwhd.StartActivity")
