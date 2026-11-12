"""Fetch OFL fonts for sign typesetting from the official google/fonts repository.

Fonts are NOT committed (size); this script + fonts_manifest.json reproduce them.
Output: assets_source/fonts/signs/<dir>/<file>.ttf + OFL.txt, and fonts_manifest.json.
Only the ofl/ tree is used, so every font is SIL Open Font License.
Needs `gh` (authenticated) for the directory listing.
"""
import json
import re
import subprocess
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "assets_source/fonts/signs"

JP = ["Dela Gothic One", "RocknRoll One", "Reggae One", "Mochiy Pop One", "Mochiy Pop P One", "Rampart One",
      "Zen Maru Gothic", "Hachi Maru Pop", "Kiwi Maru", "Shippori Mincho", "Shippori Mincho B1", "Zen Antique",
      "Zen Antique Soft", "Yuji Syuku", "Yuji Boku", "Yuji Mai", "Klee One", "DotGothic16", "Train One", "Stick",
      "Potta One", "Yusei Magic", "New Tegomin", "Kaisei Decol", "Kaisei Tokumin", "Zen Kurenaido", "Zen Old Mincho",
      "M PLUS Rounded 1c", "M PLUS 1p", "Murecho", "Kosugi Maru", "Sawarabi Gothic", "BIZ UDPGothic", "Zen Kaku Gothic New"]  # Kosugi Maru is under apache/, not ofl/ -> skipped
EN = ["Bebas Neue", "Anton", "Oswald", "Archivo Black", "Black Ops One", "Bungee", "Monoton", "Righteous", "Lobster",
      "Pacifico", "Permanent Marker", "Russo One", "Orbitron", "Audiowide", "Teko", "Fredoka", "Baloo 2", "Rubik",
      "Playfair Display", "Abril Fatface", "Alfa Slab One", "Press Start 2P", "Sigmar One", "Staatliches",
      "Paytone One", "Titan One", "Passion One", "Bangers"]


def gh_list(path):
    r = subprocess.run(["gh", "api", f"repos/google/fonts/contents/{path}"], capture_output=True, text=True)
    return json.loads(r.stdout) if r.returncode == 0 else None


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    manifest = []
    for group, names in (("jp", JP), ("en", EN)):
        for fam in names:
            d = re.sub(r"[^a-z0-9]", "", fam.lower())
            items = gh_list(f"ofl/{d}")
            if not items:
                print("MISSING", fam, d); continue
            files = [i for i in items if i["name"].lower().endswith(".ttf")]
            # prefer one regular/variable file (smallest set that still gives weight)
            pick = [i for i in files if "[" in i["name"] and "Italic" not in i["name"]] or \
                   [i for i in files if "Regular" in i["name"]] or files[:1]
            pick = pick[:1]
            lic = [i for i in items if i["name"] in ("OFL.txt", "LICENSE.txt")]
            dest = OUT / d; dest.mkdir(exist_ok=True)
            for i in pick + lic:
                target = dest / i["name"].replace("[", "_").replace("]", "_").replace(",", "_")
                if not target.exists():
                    req = urllib.request.Request(i["download_url"], headers={"User-Agent": "Mozilla/5.0"})
                    target.write_bytes(urllib.request.urlopen(req, timeout=60).read())
            manifest.append({"family": fam, "group": group, "dir": d, "license": "OFL-1.1 (google/fonts ofl/)",
                             "source": f"https://github.com/google/fonts/tree/main/ofl/{d}",
                             "files": [p["name"] for p in pick]})
            print("OK", fam, [p["name"] for p in pick])
    (OUT / "fonts_manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=1), encoding="utf-8")
    print(len(manifest), "families")


if __name__ == "__main__":
    sys.exit(main())
