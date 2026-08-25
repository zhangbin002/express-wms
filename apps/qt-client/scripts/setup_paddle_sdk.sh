#!/usr/bin/env bash

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ARCHIVE="${ROOT_DIR}/build/paddle_inference_m1.tgz"
THIRD_PARTY_DIR="${ROOT_DIR}/third_party"
SDK_DIR="${THIRD_PARTY_DIR}/paddle_inference_install_dir"
SDK_URL="https://paddle-inference-lib.bj.bcebos.com/3.0.0/cxx_c/MacOS/m1_clang_noavx_accelerate_blas/paddle_inference.tgz"
SDK_SHA256="465e26f6ab1e586f3860dcda3ba93ecfb406f69702326347ecc6fe0f2a020050"

mkdir -p "${ROOT_DIR}/build" "${THIRD_PARTY_DIR}"

if [[ ! -f "${ARCHIVE}" ]]; then
    echo "Downloading official Paddle Inference 3.0.0 M1 SDK..."
    curl --fail --location --retry 3 --output "${ARCHIVE}.tmp" "${SDK_URL}"
    mv "${ARCHIVE}.tmp" "${ARCHIVE}"
fi

echo "${SDK_SHA256}  ${ARCHIVE}" | shasum -a 256 --check

if [[ ! -d "${SDK_DIR}" ]]; then
    tar -xf "${ARCHIVE}" -C "${THIRD_PARTY_DIR}"
fi

echo "Paddle Inference SDK is ready in ${SDK_DIR}"
