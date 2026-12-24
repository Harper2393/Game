#!/usr/bin/env bash
set -euo pipefail

# Generates an Xcode project for iOS (arm64) sharing the C++17 Mako Realm engine core.
# Prerequisite on macOS: Xcode 15+ and SDL2 built for iOS (set SDL2_DIR to its CMake config).
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-ios"

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
  -G Xcode \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DMR_BUILD_TESTS=OFF \
  -DCMAKE_XCODE_ATTRIBUTE_INFOPLIST_FILE="${SCRIPT_DIR}/Info.plist"

echo "Xcode project generated at: ${BUILD_DIR}/MakoRealm.xcodeproj"
echo "Open it in Xcode, set your Development Team, and run on your iPhone/iPad."
