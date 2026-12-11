#!/usr/bin/env bash
# YmirStation: pictures of the 3D case on a PC (tools/case-preview/case_preview.c draws src/ui/case3d.c), to check the
# case's textures in assets/ and its two sizes without a console. Each cover given (any PNG or JPEG; by default a square
# and a tall test card) is drawn facing, turned, opening and open, by its shape and in both sizes.
#
#   tools/case-preview/run.sh [cover.png ...]        -> build/case-preview/<cover>-*.png
set -euo pipefail
cd "$(dirname "$0")/../.."
out=build/case-preview
mkdir -p "$out"
cc=$(command -v clang-18 || command -v clang || command -v cc)
"$cc" -std=gnu11 -O2 -w -DSwanStationPS5_DESKTOP -Isrc -Ithird_party/stb \
    tools/case-preview/case_preview.c src/ui/case3d.c -lm -o "$out/case-preview"
covers=("$@")
if ((${#covers[@]} == 0)); then # two test cards: the shapes of a Japanese and a North American cover
    python3 - "$out" <<'PY'
import sys
from PIL import Image, ImageDraw
for name, (w, h), colour in (("square", (512, 512), (40, 70, 160)), ("tall", (512, 730), (160, 60, 40))):
    img = Image.new("RGB", (w, h), colour)
    d = ImageDraw.Draw(img)
    for x in range(0, w, 64):
        d.line((x, 0, x, h), fill=(220, 220, 220))
    for y in range(0, h, 64):
        d.line((0, y, w, y), fill=(220, 220, 220))
    d.rectangle((0, 0, w - 1, 40), fill=(240, 220, 0))
    d.text((w // 2 - 12, 14), "TOP", fill=(0, 0, 0))
    img.save(f"{sys.argv[1]}/{name}.png")
PY
    covers=("$out/square.png" "$out/tall.png")
fi
#      name      yaw    pitch open size
views=("front    0      0     0    0"
       "turned   0.45   0.12  0    0"
       "side    -0.75   0.05  0    0"
       "opening  0.2    0.1   0.35 0"
       "open     0.3    0.1   0.8  0"
       "square   0.45   0.12  0    1"
       "tall     0.45   0.12  0    2")
for cover in "${covers[@]}"; do
    base=$(basename "${cover%.*}")
    for v in "${views[@]}"; do
        read -r name yaw pitch open size <<<"$v"
        "$out/case-preview" assets "$cover" "$out/$base-$name.ppm" "$yaw" "$pitch" "$open" "$size" 2>/dev/null
        python3 -c "import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])" \
            "$out/$base-$name.ppm" "$out/$base-$name.png"
        rm "$out/$base-$name.ppm"
    done
    echo "$out/$base-*.png"
done
