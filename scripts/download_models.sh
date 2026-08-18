#!/usr/bin/env bash

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MODEL_DIR="${ROOT_DIR}/models"
DOWNLOAD_DIR="${ROOT_DIR}/build/model-downloads"
PADDLEOCR_COMMIT="8cce9b6fd7ccb50226d0c38f94054d81c29b8184"

mkdir -p "${MODEL_DIR}" "${DOWNLOAD_DIR}"

download_and_verify() {
    local url="$1"
    local output="$2"
    local sha256="$3"

    if [[ ! -f "${output}" ]]; then
        echo "Downloading $(basename "${output}")..."
        curl --fail --location --retry 3 --output "${output}.tmp" "${url}"
        mv "${output}.tmp" "${output}"
    fi
    echo "${sha256}  ${output}" | shasum -a 256 --check
}

download_and_verify \
    "https://paddle-model-ecology.bj.bcebos.com/paddlex/official_inference_model/paddle3.0.0/PP-OCRv4_mobile_det_infer.tar" \
    "${DOWNLOAD_DIR}/PP-OCRv4_mobile_det_infer.tar" \
    "d212d7a9684e33696f3c817ff1dd8ff23a942c5d4449e6f19c8f3e8259a266ab"

download_and_verify \
    "https://paddle-model-ecology.bj.bcebos.com/paddlex/official_inference_model/paddle3.0.0/PP-OCRv4_mobile_rec_infer.tar" \
    "${DOWNLOAD_DIR}/PP-OCRv4_mobile_rec_infer.tar" \
    "f71ee33646159e43ea5dcb9f0467259ba75e403e6f7e9a9a7d2c6208d36b92ec"

tar -xf "${DOWNLOAD_DIR}/PP-OCRv4_mobile_det_infer.tar" -C "${MODEL_DIR}"
tar -xf "${DOWNLOAD_DIR}/PP-OCRv4_mobile_rec_infer.tar" -C "${MODEL_DIR}"

curl --fail --location --retry 3 \
    --output "${MODEL_DIR}/ppocr_keys_v1.txt" \
    "https://raw.githubusercontent.com/PaddlePaddle/PaddleOCR/${PADDLEOCR_COMMIT}/ppocr/utils/ppocr_keys_v1.txt"

echo "Official Paddle inference models are ready in ${MODEL_DIR}"
