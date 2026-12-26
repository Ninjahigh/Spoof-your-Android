#!/usr/bin/env bash
set -euo pipefail

MODULE_ID="personaz"
MODULE_VER="v1.0.0"
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${ROOT_DIR}/build"
DIST_DIR="${ROOT_DIR}/dist"
STAGE_DIR="${BUILD_DIR}/module_pkg"

if [ -z "${ANDROID_NDK_HOME:-}" ]; then
    echo "ERROR: ANDROID_NDK_HOME is not set. Point it to your Android NDK (r26+ / r27+)." >&2
    exit 1
fi

TOOLCHAIN="${ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake"
if [ ! -f "${TOOLCHAIN}" ]; then
    echo "ERROR: CMake toolchain not found at ${TOOLCHAIN}" >&2
    exit 1
fi

rm -rf "${BUILD_DIR}" "${DIST_DIR}"
mkdir -p "${STAGE_DIR}/zygisk" "${DIST_DIR}"

for ABI in arm64-v8a armeabi-v7a; do
    echo "==> Building ${MODULE_ID} for ${ABI}"
    cmake -S "${ROOT_DIR}/jni" -B "${BUILD_DIR}/${ABI}" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="${TOOLCHAIN}" \
        -DANDROID_ABI="${ABI}" \
        -DANDROID_PLATFORM=android-26 \
        -DANDROID_STL=c++_static \
        -DCMAKE_BUILD_TYPE=Release
    cmake --build "${BUILD_DIR}/${ABI}" --parallel
    cp "${BUILD_DIR}/${ABI}/libpersonaz.so" "${STAGE_DIR}/zygisk/${ABI}.so"
    "${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-unneeded "${STAGE_DIR}/zygisk/${ABI}.so" 2>/dev/null || true
done

echo "==> Staging flashable module archive"
cp "${ROOT_DIR}/module.prop" "${STAGE_DIR}/"
cp "${ROOT_DIR}/customize.sh" "${STAGE_DIR}/"
cp "${ROOT_DIR}/post-fs-data.sh" "${STAGE_DIR}/"
cp "${ROOT_DIR}/service.sh" "${STAGE_DIR}/"
cp "${ROOT_DIR}/action.sh" "${STAGE_DIR}/"
cp "${ROOT_DIR}/uninstall.sh" "${STAGE_DIR}/"
cp -r "${ROOT_DIR}/config" "${STAGE_DIR}/"
cp -r "${ROOT_DIR}/webroot" "${STAGE_DIR}/"

ZIP_PATH="${DIST_DIR}/${MODULE_ID}-${MODULE_VER}.zip"
(
    cd "${STAGE_DIR}"
    zip -r9 "${ZIP_PATH}" .
)

echo "==> Packaged flashable ZIP: ${ZIP_PATH}"
ls -lh "${ZIP_PATH}"
