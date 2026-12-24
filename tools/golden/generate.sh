#!/usr/bin/env bash
# Regenerates test/test_golden/golden_vectors.h from CelebWeather's unmodified encoder.
# Pass another path as argument to write there instead, for example to compare.
set -euo pipefail

commit=970b8454b3c1ee5c5c3cec4372a40fd906afaa39
here=$(cd "$(dirname "$0")" && pwd)
output=${1:-$here/../../test/test_golden/golden_vectors.h}

mkdir -p "$here/upstream" "$here/build"
for file in src/encoder.cpp src/pocsag.cpp include/encoder.h include/pocsag.h; do
    target=$here/upstream/$(basename "$file")
    [ -f "$target" ] && continue
    curl -fsSL --max-time 30 -o "$target.part" \
        "https://raw.githubusercontent.com/obones/CelebWeather/$commit/$file"
    mv "$target.part" "$target"
done
(cd "$here/upstream" && sha256sum --check --quiet "$here/upstream.sha256")

g++ -std=c++17 -w -I"$here/shim" -I"$here/upstream" \
    "$here/main.cpp" "$here/upstream/encoder.cpp" "$here/upstream/pocsag.cpp" \
    -o "$here/build/golden"
TZ=UTC "$here/build/golden" > "$here/build/golden_vectors.h"
mv "$here/build/golden_vectors.h" "$output"
