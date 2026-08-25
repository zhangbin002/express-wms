#!/usr/bin/env bash

set -euo pipefail

DEPLOY_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${DEPLOY_DIR}"

for file in .env compose.yaml images/backend-images.tar SHA256SUMS; do
    if [[ ! -f "${file}" ]]; then
        echo "部署包不完整，缺少 ${file}" >&2
        exit 1
    fi
done

if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 -c SHA256SUMS
else
    sha256sum -c SHA256SUMS
fi

echo "导入 OCR 和 WMS 镜像..."
docker load --input images/backend-images.tar

echo "启动后端服务..."
docker compose --env-file .env -f compose.yaml up -d --no-build
docker compose --env-file .env -f compose.yaml ps
