FROM ubuntu:22.04

ARG UBUNTU_MIRROR=http://mirrors.aliyun.com/ubuntu-ports

ENV DEBIAN_FRONTEND=noninteractive \
    PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    PADDLE_PDX_DISABLE_MODEL_SOURCE_CHECK=1 \
    OCR_DETECTION_MODEL_DIR=/models/PP-OCRv4_mobile_det_infer \
    OCR_RECOGNITION_MODEL_DIR=/models/PP-OCRv4_mobile_rec_infer

RUN sed -i "s|http://ports.ubuntu.com/ubuntu-ports|${UBUNTU_MIRROR}|g" /etc/apt/sources.list \
    && apt-get update \
    && apt-get install --no-install-recommends -y \
        ca-certificates \
        libgl1 \
        libglib2.0-0 \
        libgomp1 \
        python3 \
        python3-pip \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /service
COPY services/ocr/requirements.txt .
RUN python3 -m pip install --no-cache-dir --upgrade pip \
    && python3 -m pip install --no-cache-dir -r requirements.txt

RUN useradd --create-home --uid 10001 ocr \
    && mkdir -p /models \
    && chown -R ocr:ocr /service /models

COPY --chown=ocr:ocr models/PP-OCRv4_mobile_det_infer /models/PP-OCRv4_mobile_det_infer
COPY --chown=ocr:ocr models/PP-OCRv4_mobile_rec_infer /models/PP-OCRv4_mobile_rec_infer
COPY --chown=ocr:ocr models/ppocr_keys_v1.txt /models/ppocr_keys_v1.txt
COPY --chown=ocr:ocr services/ocr/app ./app
USER ocr

EXPOSE 8080
CMD ["uvicorn", "app.main:app", "--host", "0.0.0.0", "--port", "8080", "--workers", "1"]
