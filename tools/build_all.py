#!/usr/bin/env python3
"""Spacez: test, build and check everything with Akai's MPC Plugin SDK.

    python tools/build_all.py          DSP tests, native build, skin + previews, arm32 + arm64, host_sim, preset report, zip
    python tools/build_all.py test     DSP tests only

Run it with a Python that has Pillow and numpy (the skin is drawn from code; the 3D plate in tools/chassis/ is
checked in, Blender is not needed). The project lives in <sdk>/plugins/Spacez; set
MPC_SDK=/path/to/mpc-plugin-builder-sdk to build it from anywhere else. Works on Windows, macOS and Linux.
On Linux / WSL, tools/check_linux.sh adds the sanitizer and end-to-end checks.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
NAME = "Spacez"
SLUG = "spacez"


def step(title, cmd, cwd=None):
    print("== " + title, flush=True)
    r = subprocess.call(cmd, cwd=cwd)
    if r != 0:
        sys.exit("FAILED: " + title)


def main():
    if not os.path.isfile(os.path.join(SDK, "tools", "build.py")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)
    step("DSP tests", [sys.executable, os.path.join(HERE, "run_tests.py")])
    if len(sys.argv) > 1 and sys.argv[1] == "test":
        return
    build = [sys.executable, os.path.join(SDK, "tools", "build.py"), PROJ]
    shutil.rmtree(os.path.join(PROJ, "skins"), ignore_errors=True)
    step("native build (parameter list for the skin)", build + ["--target", "native"])
    step("skin: the 3D pedal plate, the control deck, the algorithm keys",
         [sys.executable, os.path.join(HERE, "make_skin.py"), os.path.join(PROJ, "build", "params.json"),
          os.path.join(PROJ, "skins"), "--preview", os.path.join(PROJ, "docs", "skin-preview")])
    logo = os.path.join(PROJ, "..", "GreasyCratez-Handbook", "tools", "logo_check.py")
    if os.path.isfile(logo):   # the family logo is the Greasy.wtf mark, never typed text (user, 2026-12-18)
        step("logo: the Greasy.wtf mark, no text logo (handbook tools/logo_check.py)", [sys.executable, logo, PROJ])
    step("LED glow: status LEDs read at a glance (led_glow.py)",
         [sys.executable, os.path.join(HERE, "led_glow.py"), os.path.join(PROJ, "skins"),
          "--preview", os.path.join(PROJ, "docs", "skin-preview"),
          "--stamp", os.path.join(PROJ, "build", "led_glow.stamp")])
    step("native + arm32 + arm64, validate", build)
    ext = ".dll" if os.name == "nt" else (".dylib" if sys.platform == "darwin" else ".so")
    host = os.path.join(SDK, ".sdk-tools", "host_sim" + (".exe" if os.name == "nt" else ""))
    step("host_sim (the MPC host's load sequence and quirks)",
         [host, os.path.join(PROJ, "build", "native", SLUG + ext), "test", "--wav", os.path.join(PROJ, "build", "test.wav")])
    chk = os.path.join(SDK, ".sdk-tools", "preset_report_check" + (".exe" if os.name == "nt" else ""))
    if os.path.isfile(chk):
        step("preset report (the knobs follow a preset pick)", [chk, os.path.join(PROJ, "build", "native", SLUG + ext)])
    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    step("package (dist/)", [sys.executable, os.path.join(SDK, "tools", "package.py"), PROJ,
                             "--out", os.path.join(PROJ, "dist")])
    print("\nOutput: " + os.path.join(PROJ, "build", "GreasyCratez - VST - " + NAME))


if __name__ == "__main__":
    main()
