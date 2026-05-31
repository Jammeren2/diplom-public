"""
extra_script.py — exposes ALL ESP32 framework library headers to lib_deps
(e.g. WebSockets, SD_MMC) so that cross-library includes like WiFi.h / FS.h
are found during lib_dep compilation.
"""
Import("env")  # noqa: F821
import os

pkg_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
if not pkg_dir:
    print("WARNING: framework-arduinoespressif32 package not found, skipping path injection")
else:
    libs_root = os.path.join(pkg_dir, "libraries")
    extra = []
    if os.path.isdir(libs_root):
        for name in os.listdir(libs_root):
            src = os.path.join(libs_root, name, "src")
            if os.path.isdir(src):
                extra.append(src)
            # some old-style libs have headers directly in the lib folder
            elif os.path.isdir(os.path.join(libs_root, name)):
                extra.append(os.path.join(libs_root, name))

    # Main build env
    env.Append(CPPPATH=extra)
    # Each lib_dep builder
    for lb in env.GetLibBuilders():
        lb.env.Append(CPPPATH=extra)
