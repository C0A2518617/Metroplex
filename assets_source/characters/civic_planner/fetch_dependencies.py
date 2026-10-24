"""Fetch pinned CC0 assets and MPFB source for the reproducible adviser build.

Run: python3 assets_source/characters/civic_planner/fetch_dependencies.py
No Blender preferences or installed extensions are changed.
"""
from pathlib import Path
import hashlib, urllib.request, zipfile, concurrent.futures

ROOT=Path(__file__).resolve().parents[3]
DEST=ROOT/'out/adviser-production/deps'
PACKS=[
 ('mpfb','mpfb.zip','https://github.com/makehumancommunity/mpfb2/archive/refs/tags/v2.0.18.zip','ada7c4ff11e79cf6ed9b441bccabc52c9359f2848b988f66e89c14c30b21fed7'),
 ('makehuman_system_assets','makehuman_system_assets-mirror.zip','https://files.makehumancommunity.org/asset_packs/makehuman_system_assets/makehuman_system_assets_cc0.zip','b542127a8e25547c7c29c19f2d1d2adb9a664c80396ecd694095dbc8028a0107'),
 ('suits01','suits01-mirror.zip','https://files.makehumancommunity.org/asset_packs/suits01/suits01_cc0.zip','2b1d8676f3863b188e9eea98c1d8f234543d54c440e791d92b819f8ee1861f19'),
 ('faceunits01','faceunits01.zip','https://files.makehumancommunity.org/functional/faceunits01.zip','d113107bd7eb59f3af4df6fc0ec29bfcc593f496d0b336aec14f086a80ce7146'),
]
def fetch(pack):
    name,filename,url,expected=pack
    path=DEST/filename
    if not path.exists() or hashlib.sha256(path.read_bytes()).hexdigest()!=expected:
        temporary=path.with_suffix('.part')
        with urllib.request.urlopen(url,timeout=60) as response,temporary.open('wb') as stream:
            while chunk:=response.read(1024*1024):stream.write(chunk)
        if hashlib.sha256(temporary.read_bytes()).hexdigest()!=expected:
            raise ValueError('Source changed; verify it before updating the pinned hash: '+url)
        temporary.replace(path)
    folder=DEST/name
    with zipfile.ZipFile(path) as archive:
        for member in archive.infolist():
            target=(folder/member.filename).resolve()
            if not target.is_relative_to(folder.resolve()):raise ValueError('Unsafe archive member')
        archive.extractall(folder)
    print(name,'verified and extracted',flush=True)
if __name__=='__main__':
    DEST.mkdir(parents=True,exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as executor:list(executor.map(fetch,PACKS))
