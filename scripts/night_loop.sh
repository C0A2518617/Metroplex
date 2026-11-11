#!/bin/bash
# build + shoot 4 commercial specs at 22:00 + clip metrics. Usage: night_loop.sh <label>
cd "$(dirname "$0")/.."
./build.bat build > out/loop_build.log 2>&1 || { tail -5 out/loop_build.log; exit 1; }
S=assets_source/buildings/specs
python3 scripts/spec_shot.py --hour 22 --view game40-front,game40-corner \
 $S/com-high-dining-tower-07.json $S/com-high-shopping-center-04.json $S/off-high-jp-tower-ref-01.json $S/com-medium-clinic-shops-06.json > out/loop_shot.log 2>&1
mkdir -p out/loop/$1
for n in com-high-dining-tower-07 com-high-shopping-center-04 off-high-jp-tower-ref-01 com-medium-clinic-shops-06; do
  cp out/spec_shots/$n/game40-corner.png out/loop/$1/$n-corner.png; cp out/spec_shots/$n/game40-front.png out/loop/$1/$n-front.png
done
python3 -W ignore scripts/night_clip_metric.py out/loop/$1/*.png
