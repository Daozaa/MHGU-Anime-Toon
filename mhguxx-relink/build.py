"""Build Windows x64 and, with --ndk, Android ARM64 from the same sources."""
import argparse
from pathlib import Path
import shutil

from build_targets import build_runtime

src = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--zig", default="zig")
parser.add_argument("--ndk", type=Path, help="Optional Android NDK root directory (r28 or later)")
parser.add_argument("--out", type=Path, default=src / "out")
args = parser.parse_args()
out = args.out.resolve() / "runtime_mods"
mod = out / "anime-toon"
build_runtime(src, mod, "anime_toon", args.zig, args.ndk)
shutil.copy2(src / "settings_groups.ini", mod)
shutil.copytree(src / "defaults", mod / "defaults", dirs_exist_ok=True)
(out / "enabled.txt").write_text("anime-toon\n", encoding="ascii")
print(mod)
