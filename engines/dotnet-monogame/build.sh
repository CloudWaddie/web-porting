#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT_DIR="${1:-$SCRIPT_DIR/dist}"

# global.json pins the .NET 8 SDK; it is resolved from the working directory.
cd "$SCRIPT_DIR"
dotnet publish DotnetMonoGameHost.csproj \
  -c Release \
  -o "$OUT_DIR"

# Remove precompressed duplicates and debug symbols not served by static hosts like GitHub Pages
find "$OUT_DIR/wwwroot/_framework" -type f \( -name '*.br' -o -name '*.gz' -o -name '*.pdb' \) -delete

echo "Built .NET Wasm + MonoGame runtime into $OUT_DIR/wwwroot"
