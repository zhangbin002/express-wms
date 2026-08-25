from __future__ import annotations

import sys
from types import SimpleNamespace

from app.engine import PaddleOcrEngine


def test_uses_bundled_model_directories(monkeypatch, tmp_path):
    detection_model = tmp_path / "det"
    recognition_model = tmp_path / "rec"
    for directory in (detection_model, recognition_model):
        directory.mkdir()
        (directory / "inference.json").write_text("{}", encoding="utf-8")
        (directory / "inference.pdiparams").write_bytes(b"model")

    captured = {}

    class FakePaddleOCR:
        def __init__(self, **kwargs):
            captured.update(kwargs)

    monkeypatch.setitem(
        sys.modules,
        "paddleocr",
        SimpleNamespace(PaddleOCR=FakePaddleOCR),
    )
    monkeypatch.setenv("OCR_DETECTION_MODEL_DIR", str(detection_model))
    monkeypatch.setenv("OCR_RECOGNITION_MODEL_DIR", str(recognition_model))

    PaddleOcrEngine()

    assert captured["text_detection_model_name"] == "PP-OCRv4_mobile_det"
    assert captured["text_detection_model_dir"] == str(detection_model)
    assert captured["text_recognition_model_name"] == "PP-OCRv4_mobile_rec"
    assert captured["text_recognition_model_dir"] == str(recognition_model)
    assert captured["use_doc_orientation_classify"] is False
    assert captured["use_doc_unwarping"] is False
    assert captured["use_textline_orientation"] is False
