"""Embed web/index.html into src/web_page.h.

Runs automatically before every PlatformIO build (extra_scripts), and can
also be run by hand:  python tools/embed_html.py
"""
import os

try:
    Import("env")  # noqa: F821  (provided by PlatformIO/SCons)
    ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
except NameError:
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SRC = os.path.join(ROOT, "web", "index.html")
DST = os.path.join(ROOT, "src", "web_page.h")
DELIM = "SKYRADAR_HTML"

with open(SRC, encoding="utf-8") as f:
    html = f.read()

if f"){DELIM}\"" in html:
    raise SystemExit("index.html contains the raw-string delimiter")

out = (
    "// Generated from web/index.html by tools/embed_html.py - do not edit.\n"
    "#pragma once\n#include <Arduino.h>\n\n"
    f'static const char INDEX_HTML[] PROGMEM = R"{DELIM}(' + html + f'){DELIM}";\n'
)

old = None
if os.path.exists(DST):
    with open(DST, encoding="utf-8") as f:
        old = f.read()
if old != out:
    with open(DST, "w", encoding="utf-8", newline="\n") as f:
        f.write(out)
    print("embed_html: wrote src/web_page.h (%d bytes of HTML)" % len(html.encode("utf-8")))
