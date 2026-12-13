#!/bin/bash
#
# Builds and tests the native library for the running system, then copies it to <output folder>.
#
# Usage: scripts/build-native.sh <output folder> [extra CMake arguments...]
#
# The build folder is build/ of the repository, or the folder given by the environment variable BUILD_DIR.
# A cross build runs the C test when its toolchain file sets CMAKE_CROSSCOMPILING_EMULATOR (QEMU on Linux).
#
# Used by CI on every desktop system (on Linux inside a manylinux container, for an old glibc:
# build-linux-container.sh), and usable as is on a developer machine.

set -euo pipefail

if [ $# -lt 1 ]; then
  echo "usage: $0 <output folder> [CMake arguments...]" >&2
  exit 2
fi

OUT="$1"
shift
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-${ROOT}/build}"

cmake -S "${ROOT}" -B "${BUILD}" -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build "${BUILD}" --parallel
# ctest --test-dir needs CMake 3.20: the test runs from the build folder, for CMake 3.16.
(cd "${BUILD}" && ctest --output-on-failure)

mkdir -p "${OUT}"
for f in libadlmidi.so libadlmidi.dylib adlmidi.dll; do
  if [ -f "${BUILD}/${f}" ]; then
    cp "${BUILD}/${f}" "${OUT}/"
    echo "Built ${OUT}/${f}"
  fi
done
