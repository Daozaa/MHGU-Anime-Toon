"""Package only the public files. Exclude local configuration, enabled lists and QA assets."""
from pathlib import Path
from zipfile import ZipFile,ZIP_DEFLATED
import argparse,hashlib
src=Path(__file__).resolve().parent
p=argparse.ArgumentParser()
p.add_argument("--build",type=Path,default=src/"out")
p.add_argument("--dist",type=Path,default=src/"dist")
args=p.parse_args()
args.dist.mkdir(parents=True,exist_ok=True)
release="MHGUXX_Anime_Toon_v10.0.0-beta.5_Relink_Win64"
plugin=Path("runtime_mods/anime-toon")
common=['README.md','LICENSE','CHARACTER-RENDER-FIX-LICENSE.txt','Install.ps1','Install.cmd']
defaults=[f.relative_to(src) for f in (src/'defaults').iterdir() if f.suffix in ('.txt','.bin')]
dll=args.build/plugin/'anime_toon.dll'
assert dll.read_bytes()[:2]==b'MZ'
assert len(defaults)==7 and (args.build/plugin/'mod.ini').read_bytes()==(src/'mod.ini').read_bytes()
for suffix in ['', '_source']:
    path=args.dist/(release+suffix+'.zip')
    with ZipFile(path,'w',ZIP_DEFLATED,compresslevel=9) as z:
        for f in common:z.write(src/f,f)
        if suffix:
            for f in ['build.py','package.py','mod.ini','anime_toon.c','host/LICENSE','sdk/README.md','sdk/mod.ini','sdk/observer.c','sdk/anime_toon_ext.h',*defaults]:
                z.write(src/f,f)
            for pat in ['*.inc','*.h','host/*.h']:
                for f in sorted(src.glob(pat)):z.write(f,f.relative_to(src))
        else:
            z.write(src/'host/LICENSE','licenses/Relink-MulanPSL-2.0.txt')
            for f in ['mod.ini','anime_toon.dll',*defaults]:z.write(args.build/plugin/f,plugin/f)
    with ZipFile(path) as z:
        assert z.testzip() is None
        assert len(z.namelist())==len(set(z.namelist()))
        assert not any('/data/' in f or f.endswith(('.nro','enabled.txt')) for f in z.namelist())
    print(path,path.stat().st_size,hashlib.sha256(path.read_bytes()).hexdigest())

