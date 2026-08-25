#!/usr/bin/env bash

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION="${1:-$(date +%Y%m%d-%H%M%S)}"
OUTPUT_DIR="${2:-${ROOT_DIR}/dist}"
ENV_FILE="${BACKEND_ENV_FILE:-${ROOT_DIR}/.env}"
PACKAGE_NAME="express-wms-backend-${VERSION}"
STAGING_DIR="${OUTPUT_DIR}/${PACKAGE_NAME}"
ARCHIVE_PATH="${OUTPUT_DIR}/${PACKAGE_NAME}.tar.gz"
OCR_IMAGE="express-wms-ocr:${VERSION}"
WMS_IMAGE="express-wms-wms:${VERSION}"

require_file() {
    if [[ ! -f "$1" ]]; then
        echo "缺少文件：$1" >&2
        exit 1
    fi
}

command -v docker >/dev/null 2>&1 || {
    echo "未找到 docker 命令。" >&2
    exit 1
}

require_file "${ENV_FILE}"
require_file "${ROOT_DIR}/models/PP-OCRv4_mobile_det_infer/inference.json"
require_file "${ROOT_DIR}/models/PP-OCRv4_mobile_det_infer/inference.pdiparams"
require_file "${ROOT_DIR}/models/PP-OCRv4_mobile_rec_infer/inference.json"
require_file "${ROOT_DIR}/models/PP-OCRv4_mobile_rec_infer/inference.pdiparams"

set -a
# shellcheck disable=SC1091
source "${ENV_FILE}"
set +a
if [[ -z "${OCR_API_KEY:-}" || "${OCR_API_KEY}" == replace-with-* ]]; then
    echo "请先在 .env 中设置真实 OCR_API_KEY。" >&2
    exit 1
fi

echo "[1/5] 运行 WMS C++11 测试"
cmake -S "${ROOT_DIR}/services/wms" -B "${ROOT_DIR}/build/services/wms" \
    -DCMAKE_BUILD_TYPE=Release
cmake --build "${ROOT_DIR}/build/services/wms" --parallel
ctest --test-dir "${ROOT_DIR}/build/services/wms" --output-on-failure

echo "[2/5] 构建离线 OCR 镜像 ${OCR_IMAGE}"
docker build \
    --pull=false \
    --tag "${OCR_IMAGE}" \
    --file "${ROOT_DIR}/services/ocr/Dockerfile" \
    "${ROOT_DIR}"

echo "[3/5] 构建 WMS TCP/SQLite 镜像 ${WMS_IMAGE}"
docker build \
    --pull=false \
    --tag "${WMS_IMAGE}" \
    --file "${ROOT_DIR}/services/wms/Dockerfile" \
    "${ROOT_DIR}"

echo "[4/5] 导出镜像和部署文件"
rm -rf "${STAGING_DIR}"
mkdir -p "${STAGING_DIR}/images"
docker save --output "${STAGING_DIR}/images/backend-images.tar" \
    "${OCR_IMAGE}" "${WMS_IMAGE}"
cp "${ROOT_DIR}/deploy/backend-compose.yaml" "${STAGING_DIR}/compose.yaml"
cp "${ROOT_DIR}/deploy/start_backend.sh" "${STAGING_DIR}/start.sh"
cp "${ROOT_DIR}/deploy/stop_backend.sh" "${STAGING_DIR}/stop.sh"
cp "${ROOT_DIR}/deploy/status_backend.sh" "${STAGING_DIR}/status.sh"
cp "${ROOT_DIR}/deploy/README.md" "${STAGING_DIR}/README.md"
cp "${ENV_FILE}" "${STAGING_DIR}/.env"
printf '\nOCR_IMAGE=%s\nWMS_IMAGE=%s\n' "${OCR_IMAGE}" "${WMS_IMAGE}" \
    >> "${STAGING_DIR}/.env"
chmod +x "${STAGING_DIR}/start.sh" "${STAGING_DIR}/stop.sh" \
    "${STAGING_DIR}/status.sh"

{
    echo "package=${PACKAGE_NAME}"
    echo "created_at=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "ocr_image=${OCR_IMAGE}"
    echo "wms_image=${WMS_IMAGE}"
    echo "ocr_platform=$(docker image inspect "${OCR_IMAGE}" --format '{{.Os}}/{{.Architecture}}')"
    echo "wms_platform=$(docker image inspect "${WMS_IMAGE}" --format '{{.Os}}/{{.Architecture}}')"
} > "${STAGING_DIR}/manifest.txt"

if command -v shasum >/dev/null 2>&1; then
    (
        cd "${STAGING_DIR}"
        shasum -a 256 images/backend-images.tar > SHA256SUMS
    )
else
    (
        cd "${STAGING_DIR}"
        sha256sum images/backend-images.tar > SHA256SUMS
    )
fi

echo "[5/5] 生成部署包"
mkdir -p "${OUTPUT_DIR}"
tar -C "${OUTPUT_DIR}" -czf "${ARCHIVE_PATH}" "${PACKAGE_NAME}"

echo "后端离线部署包已生成：${ARCHIVE_PATH}"
