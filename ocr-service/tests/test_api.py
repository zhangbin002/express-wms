from __future__ import annotations

import io

from fastapi.testclient import TestClient
from PIL import Image

from app import main
from app.engine import OcrLine


class FakeEngine:
    def recognize(self, image):
        assert image.shape == (8, 12, 3)
        return [OcrLine("仓库 A-01", 0.987)]


def png_bytes() -> bytes:
    output = io.BytesIO()
    Image.new("RGB", (12, 8), "white").save(output, format="PNG")
    return output.getvalue()


def test_health_ready_and_ocr(monkeypatch):
    monkeypatch.setenv("OCR_API_KEY", "test-key")
    monkeypatch.setattr(main, "PaddleOcrEngine", FakeEngine)

    with TestClient(main.app) as client:
        assert client.get("/healthz").json() == {"status": "ok"}
        assert client.get("/readyz").status_code == 401
        assert (
            client.get("/readyz", headers={"X-API-Key": "test-key"}).status_code
            == 200
        )

        response = client.post(
            "/v1/ocr",
            headers={"X-API-Key": "test-key"},
            files={"image": ("sample.png", png_bytes(), "image/png")},
        )

    assert response.status_code == 200
    payload = response.json()
    assert payload["text"] == "仓库 A-01  [98.7%]"
    assert payload["lines"] == [{"text": "仓库 A-01", "confidence": 0.987}]
    assert payload["elapsedMs"] >= 0
    assert payload["requestId"]


def test_rejects_invalid_image_type(monkeypatch):
    monkeypatch.setenv("OCR_API_KEY", "test-key")
    monkeypatch.setattr(main, "PaddleOcrEngine", FakeEngine)

    with TestClient(main.app) as client:
        response = client.post(
            "/v1/ocr",
            headers={"X-API-Key": "test-key"},
            files={"image": ("sample.txt", b"not an image", "text/plain")},
        )

    assert response.status_code == 415
    assert response.json()["code"] == "unsupported_image"


def test_rejects_invalid_api_key(monkeypatch):
    monkeypatch.setenv("OCR_API_KEY", "test-key")
    monkeypatch.setattr(main, "PaddleOcrEngine", FakeEngine)

    with TestClient(main.app) as client:
        response = client.post(
            "/v1/ocr",
            headers={"X-API-Key": "wrong"},
            files={"image": ("sample.png", png_bytes(), "image/png")},
        )

    assert response.status_code == 401
    assert response.json()["code"] == "unauthorized"
