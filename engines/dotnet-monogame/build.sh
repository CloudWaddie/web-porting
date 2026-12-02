#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT_DIR="${1:-$SCRIPT_DIR/dist}"

dotnet publish "$SCRIPT_DIR/DotnetMonoGameHost.csproj" \
  -c Release \
  -o "$OUT_DIR"

echo "Built .NET Wasm + MonoGame runtime into $OUT_DIR/wwwroot"
