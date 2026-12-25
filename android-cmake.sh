#!/bin/bash
# Compila o jogo para Android: ./android-cmake.sh <coo|gos> <x86_64|arm64-v8a>
set -e
cd "$(dirname "$0")"
SDK=${ANDROID_HOME:-$HOME/Android/Sdk}
case $1 in coo) ID=UCUS98653;; gos) ID=UCUS98737;; *) echo "uso: $0 coo|gos x86_64|arm64-v8a"; exit 2;; esac
OUT=build/android_$1_$2
[ -f $OUT/build.ninja ] || cmake -S . -B $OUT -G Ninja -DCMAKE_BUILD_TYPE=Release -DGAME=${ID}_full -DGOW_LIB_NAME=main_$1 \
  -DCMAKE_TOOLCHAIN_FILE="$SDK/ndk/27.2.12479018/build/cmake/android.toolchain.cmake" -DANDROID_ABI=$2 -DANDROID_PLATFORM=android-26 \
  -DANDROID_STL=c++_static -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON
[ -n "$CONFIGURAR" ] || cmake --build $OUT --target gow_rt -j${JOBS:-10}
