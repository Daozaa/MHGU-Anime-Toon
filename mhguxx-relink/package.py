"""Package only the public files. Exclude local configuration, enabled lists and QA assets."""
from pathlib import Path
from zipfile import ZipFile,ZIP_DEFLATED
import argparse,hashlib
import configparser
import struct
src=Path(__file__).resolve().parent
p=argparse.ArgumentParser()
p.add_argument("--build",type=Path,default=src/"out")
p.add_argument("--dist",type=Path,default=src/"dist")
args=p.parse_args()
args.dist.mkdir(parents=True,exist_ok=True)
plugin=Path("runtime_mods/anime-toon")
common=['README.md','LICENSE','CHARACTER-RENDER-FIX-LICENSE.txt']
defaults=[f.relative_to(src) for f in (src/'defaults').iterdir() if f.suffix in ('.txt','.bin')]
dll=args.build/plugin/'anime_toon.dll'
assert dll.read_bytes()[:2]==b'MZ'
assert len(defaults)==7
manifest = configparser.ConfigParser()
built = configparser.ConfigParser()
manifest.read(src / "mod.ini", encoding="utf-8")
built.read(args.build / plugin / "mod.ini", encoding="utf-8")
entry = manifest["mod"]
files = ["mod.ini", "settings_groups.ini", "anime_toon.dll"]
platform = "Win64"
android = built["mod"].get("native_android_aarch64")
if android:
    assert android == entry["native_android_aarch64"]
    blob = (args.build / plugin / android).read_bytes()
    assert blob[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<HH", blob, 16) == (3, 183)
    files.append(android)
    platform += "_Android_ARM64"
else:
    entry.pop("native_android_aarch64")
assert dict(entry) == dict(built["mod"])
release = f"MHGUXX_Anime_Toon_v{entry['version']}_Relink_{platform}"
for suffix in ['', '_source']:
    path=args.dist/(release+suffix+'.zip')
    with ZipFile(path,'w',ZIP_DEFLATED,compresslevel=9) as z:
        if suffix:
            for f in common:z.write(src/f,f)
            for f in ['build.py','build_targets.py','package.py','mod.ini','settings_groups.ini','anime_toon.c','host/LICENSE','sdk/README.md','sdk/mod.ini','sdk/observer.c','sdk/anime_toon_ext.h',*defaults]:
                z.write(src/f,f)
            for pat in ['*.inc','*.h','host/*.h']:
                for f in sorted(src.glob(pat)):z.write(f,f.relative_to(src))
        else:
            folder = plugin.name
            for f in common:z.write(src/f,f'{folder}/{f}')
            z.write(src/'host/LICENSE',f'{folder}/licenses/Relink-MulanPSL-2.0.txt')
            for f in [*files,*defaults]:z.write(args.build/plugin/f,Path(folder)/f)
    with ZipFile(path) as z:
        assert z.testzip() is None
        assert len(z.namelist())==len(set(z.namelist()))
        assert not any('/data/' in f or f.endswith(('.nro','enabled.txt')) for f in z.namelist())
    print(path,path.stat().st_size,hashlib.sha256(path.read_bytes()).hexdigest())

