"""Platform build rules for the Relink native library."""
import os
from pathlib import Path
import subprocess


def build_runtime(src, mod, library, zig, ndk, windows_libraries=()):
    mod.mkdir(parents=True, exist_ok=True)
    flags = ["-std=gnu11", "-O2", "-fno-strict-aliasing", "-Wall",
             "-Werror=implicit-function-declaration", "-shared"]
    source = src / (library + ".c")
    dll = mod / (library + ".dll")
    ini = (src / "mod.ini").read_text(encoding="utf-8")
    clang = None
    if ndk:
        name = "clang.exe" if os.name == "nt" else "clang"
        clang = next((p for p in sorted(ndk.resolve().glob(f"toolchains/llvm/prebuilt/*/bin/{name}"))
                      if p.is_file()), None)
        if clang is None:
            raise SystemExit(f"Android NDK clang not found under {ndk}")
    subprocess.run([zig, "cc", "-target", "x86_64-windows-gnu", *flags, "-s",
                    source, *windows_libraries, "-o", dll], check=True)
    dll.with_suffix(".lib").unlink(missing_ok=True)
    if clang:
        so = mod / ("lib" + library + ".so")
        subprocess.run([clang, "--target=aarch64-linux-android29", *flags,
                        "-fPIC", "-fvisibility=hidden", "-Wl,-z,defs,-z,max-page-size=16384",
                        f"-Wl,-soname,{so.name}", "-s", source, "-ldl", "-lm", "-o", so], check=True)
    else:
        ini = "".join(line for line in ini.splitlines(keepends=True)
                      if not line.startswith("native_android_aarch64"))
    (mod / "mod.ini").write_text(ini, encoding="utf-8", newline="\n")
