#!/usr/bin/env bash
set -euo pipefail

PREFIX="${PREFIX:-$HOME/.local}"
ROOT="$(cd "$(dirname "$0")" && pwd)"

echo "Building Slate C++20/Qt6..."
cmake -B "$ROOT/build-install" -S "$ROOT" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX"
cmake --build "$ROOT/build-install" -j"$(nproc)"
cmake --install "$ROOT/build-install"

echo "Installed Slate to $PREFIX/bin/slate"
