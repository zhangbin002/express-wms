from __future__ import annotations

import asyncio
import io
import logging
import os
import secrets
import time
import uuid
from contextlib import asynccontextmanager
from dataclasses import asdict

import numpy as np
from fastapi import Depends, FastAPI, Request, UploadFile
from fastapi.responses import JSONResponse
from fastapi.routing import APIRoute
from PIL import Image, UnidentifiedImageError
from pydantic import BaseModel
from starlette.concurrency import run_in_threadpool

from .engine import OcrLine, PaddleOcrEngine

logger = logging.getLogger("ocr-service")

MAX_UPLOAD_BYTES = int(os.getenv("OCR_MAX_UPLOAD_BYTES", str(10 * 1024 * 1024)))
MAX_IMAGE_PIXELS = int(os.getenv("OCR_MAX_IMAGE_PIXELS", "40000000"))
MAX_CONCURRENCY = max(1, int(os.getenv("OCR_MAX_CONCURRENCY", "1")))
ALLOWED_CONTENT_TYPES = {"image/jpeg", "image/png", "image/webp"}
Image.MAX_IMAGE_PIXELS = MAX_IMAGE_PIXELS


class OcrLineResponse(BaseModel):
    text: str
    confidence: float


class OcrResponse(BaseModel):
    text: str
    lines: list[OcrLineResponse]
    elapsedMs: int
    requestId: str


class ApiError(Exception):
    def __init__(self, status_code: int, code: str, message: str) -> None:
        self.status_code = status_code
        self.code = code
        self.message = message
        super().__init__(message)


@asynccontextmanager
async def lifespan(app: FastAPI):
    if not os.getenv("OCR_API_KEY"):
        raise RuntimeError("OCR_API_KEY is required to start the OCR service")

    app.state.engine = None
    app.state.ready_error = ""
    app.state.inference_slots = asyncio.Semaphore(MAX_CONCURRENCY)
    try:
        app.state.engine = await run_in_threadpool(PaddleOcrEngine)
    except Exception as exception:  # Keep health endpoint available for diagnostics.
        logger.exception("PaddleOCR initialization failed")
        app.state.ready_error = str(exception)
    yield


app = FastAPI(
    title="Express WMS OCR Service",
    version="1.0.0",
    lifespan=lifespan,
)


@app.middleware("http")
async def add_request_id(request: Request, call_next):
    request.state.request_id = request.headers.get("X-Request-ID") or str(uuid.uuid4())
    response = await call_next(request)
    response.headers["X-Request-ID"] = request.state.request_id
    return response


@app.exception_handler(ApiError)
async def api_error_handler(request: Request, exception: ApiError) -> JSONResponse:
    return JSONResponse(
        status_code=exception.status_code,
        content={
            "code": exception.code,
            "message": exception.message,
            "requestId": request.state.request_id,
        },
    )


async def require_api_key(request: Request) -> None:
    expected = os.getenv("OCR_API_KEY", "")
    if expected and not secrets.compare_digest(
        request.headers.get("X-API-Key", ""), expected
    ):
        raise ApiError(401, "unauthorized", "OCR 服务 API key 无效。")


async def read_image(upload: UploadFile) -> np.ndarray:
    if upload.content_type not in ALLOWED_CONTENT_TYPES:
        raise ApiError(415, "unsupported_image", "仅支持 JPEG、PNG 或 WebP 图片。")

    chunks: list[bytes] = []
    total = 0
    while chunk := await upload.read(1024 * 1024):
        total += len(chunk)
        if total > MAX_UPLOAD_BYTES:
            raise ApiError(413, "image_too_large", "图片超过服务端 10 MB 限制。")
        chunks.append(chunk)
    if total == 0:
        raise ApiError(400, "empty_image", "上传图片为空。")

    try:
        with Image.open(io.BytesIO(b"".join(chunks))) as source:
            source.load()
            if source.width * source.height > MAX_IMAGE_PIXELS:
                raise ApiError(413, "too_many_pixels", "图片像素数量超过限制。")
            return np.asarray(source.convert("RGB"))
    except ApiError:
        raise
    except (UnidentifiedImageError, OSError, ValueError) as exception:
        raise ApiError(400, "invalid_image", "上传内容不是有效图片。") from exception


@app.get("/healthz")
async def health() -> dict[str, str]:
    return {"status": "ok"}


@app.get("/readyz", dependencies=[Depends(require_api_key)])
async def ready(request: Request) -> dict[str, str]:
    if request.app.state.engine is None:
        message = request.app.state.ready_error or "OCR 模型尚未加载。"
        raise ApiError(503, "not_ready", message)
    return {"status": "ready"}


@app.post(
    "/v1/ocr",
    response_model=OcrResponse,
    dependencies=[Depends(require_api_key)],
)
async def recognize(request: Request, image: UploadFile) -> OcrResponse:
    decoded = await read_image(image)
    engine: PaddleOcrEngine | None = request.app.state.engine
    if engine is None:
        raise ApiError(503, "not_ready", "OCR 模型尚未加载。")

    started = time.perf_counter()
    try:
        async with request.app.state.inference_slots:
            lines: list[OcrLine] = await run_in_threadpool(engine.recognize, decoded)
    except Exception as exception:
        logger.exception("OCR inference failed, request_id=%s", request.state.request_id)
        raise ApiError(500, "inference_failed", "OCR 推理失败。") from exception

    elapsed_ms = round((time.perf_counter() - started) * 1000)
    text = "\n".join(
        f"{line.text}  [{line.confidence * 100:.1f}%]" for line in lines
    )
    return OcrResponse(
        text=text or "未识别到文字",
        lines=[OcrLineResponse(**asdict(line)) for line in lines],
        elapsedMs=elapsed_ms,
        requestId=request.state.request_id,
    )


for route in app.routes:
    if isinstance(route, APIRoute):
        route.operation_id = route.name
