#!/bin/sh
# Build and run the PC tests of the core logic (test/host).
set -e
cd "$(dirname "$0")/.."
cmake -S test/host -B build-host -DCMAKE_BUILD_TYPE=Debug >/dev/null
cmake --build build-host -- -s
./build-host/pdmx_core_tests
