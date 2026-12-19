#!/bin/sh
# Build APJSKIN + PSGAMES's drawing and game library on the host and check
# every blit, every text extent, the stage fill, the cost of one step of
# the wheel, and the scan / title / art / picture code.
#   ./run.sh                      one sheet (FLTD175)
#   ./run.sh ../../skins/out/FUJI100.SKN
#   ./run.sh all                  every sheet in skins/out
set -e
cd "$(dirname "$0")"
cc -std=c99 -Wall -Wextra -Wno-unused-parameter -g -O1 \
   -DAPJSKIN_HOST -I ../skin/stub -I ../../apjgui -I ../../psgames \
   -o harness harness.c ../../apjgui/apjskin.c ../../psgames/gameui.c \
   ../../psgames/gamelib.c -lm
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
# a PNG and a JPEG to decode, if python3 has PIL (skipped otherwise)
python3 - "$scratch" <<'PY' 2>/dev/null || true
import sys
from PIL import Image
im = Image.new("RGB", (120, 160), (0, 0, 200))
im.paste((255, 0, 0), (0, 0, 60, 80))
im.save(sys.argv[1] + "/t.png"); im.save(sys.argv[1] + "/t.jpg", quality=95)
PY
if [ "$1" = all ]; then
	for s in ../../skins/out/*.SKN; do
		echo "== $s"; ./harness "$s" out.ppm "$scratch"
	done
else
	./harness "${1:-../../skins/out/FLTD175.SKN}" out.ppm "$scratch"
fi
