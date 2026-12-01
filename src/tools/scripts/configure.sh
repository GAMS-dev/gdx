#!/bin/bash

set -e

# Release by default, like the CI builds; override with BUILD_TYPE=Debug, for example
BUILD_TYPE="${BUILD_TYPE:-Release}"

if [[ "$(uname)" == 'Darwin' ]]; then
  cmake -B ./build \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
    -DCMAKE_OSX_SYSROOT="$(xcrun --show-sdk-path)" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
else
  cmake -B ./build -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
fi
