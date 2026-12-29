#!/bin/sh
# Regenerate the digits-only subset of Noto Sans Medium used for the
# time digits. Requires fonttools: pip install fonttools
# Usage: sh scripts/subset-font.sh /path/to/NotoSans-Medium.ttf
set -eu
SRC="${1:?Usage: sh scripts/subset-font.sh /path/to/NotoSans-Medium.ttf}"
python3 -m fontTools.subset "$SRC" \
  --output-file=resources/fonts/NotoSans-Medium-digits.ttf \
  --unicodes="U+0030-0039" --layout-features=''
echo "Wrote resources/fonts/NotoSans-Medium-digits.ttf"
