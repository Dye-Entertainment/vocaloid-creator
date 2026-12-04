#!/usr/bin/env bash
# Packages the emscripten build into a static site for GitHub Pages:
#   tools/package_site.sh <build-dir> <site-dir>
set -euo pipefail

BUILD_DIR="${1:-build-web}"
SITE_DIR="${2:-site}"
CONFIGURATION="${CONFIGURATION:-Release}"

OUT=""
for candidate in "$BUILD_DIR/$CONFIGURATION" "$BUILD_DIR"; do
  if [[ -f "$candidate/myvoice.html" ]]; then
    OUT="$candidate"
    break
  fi
done
if [[ -z "$OUT" ]]; then
  echo "error: myvoice.html not found in $BUILD_DIR (run 'make web' first)" >&2
  exit 1
fi

rm -rf "$SITE_DIR"
mkdir -p "$SITE_DIR"
cp "$OUT/myvoice.html" "$SITE_DIR/index.html"
for ext in js wasm data; do
  if [[ -f "$OUT/myvoice.$ext" ]]; then
    cp "$OUT/myvoice.$ext" "$SITE_DIR/"
  fi
done
touch "$SITE_DIR/.nojekyll"

for required in index.html myvoice.js myvoice.wasm myvoice.data; do
  if [[ ! -s "$SITE_DIR/$required" ]]; then
    echo "error: $SITE_DIR/$required is missing or empty" >&2
    exit 1
  fi
done
if ! grep -q 'myvoice.js' "$SITE_DIR/index.html"; then
  echo "error: index.html does not load myvoice.js" >&2
  exit 1
fi
if grep -Eq '(src|href)="/' "$SITE_DIR/index.html"; then
  echo "error: index.html uses absolute paths; GitHub Pages serves the site from a sub-path" >&2
  exit 1
fi

echo "Site ready in $SITE_DIR:"
ls -la "$SITE_DIR"
