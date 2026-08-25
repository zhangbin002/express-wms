from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path
from threading import Lock
from typing import Any

import numpy as np


@dataclass(frozen=True)
class OcrLine:
    text: str
    confidence: float


class PaddleOcrEngine:
    """Thin, thread-safe adapter around the PaddleOCR 3.x pipeline."""

    def __init__(self) -> None:
        os.environ.setdefault("PADDLE_PDX_DISABLE_MODEL_SOURCE_CHECK", "1")
        from paddleocr import PaddleOCR

        detection_model = Path(
            os.getenv(
                "OCR_DETECTION_MODEL_DIR",
                "/models/PP-OCRv4_mobile_det_infer",
            )
        )
        recognition_model = Path(
            os.getenv(
                "OCR_RECOGNITION_MODEL_DIR",
                "/models/PP-OCRv4_mobile_rec_infer",
            )
        )
        for model_directory in (detection_model, recognition_model):
            for file_name in ("inference.json", "inference.pdiparams"):
                model_file = model_directory / file_name
                if not model_file.is_file():
                    raise RuntimeError(f"Missing offline OCR model file: {model_file}")

        self._lock = Lock()
        self._pipeline = PaddleOCR(
            text_detection_model_name="PP-OCRv4_mobile_det",
            text_detection_model_dir=str(detection_model),
            text_recognition_model_name="PP-OCRv4_mobile_rec",
            text_recognition_model_dir=str(recognition_model),
            use_doc_orientation_classify=False,
            use_doc_unwarping=False,
            use_textline_orientation=False,
            device=os.getenv("OCR_DEVICE", "cpu"),
        )

    def recognize(self, image: np.ndarray) -> list[OcrLine]:
        with self._lock:
            results = self._pipeline.predict(image)

        lines: list[OcrLine] = []
        for result in results:
            payload = self._result_payload(result)
            texts = payload.get("rec_texts", [])
            scores = payload.get("rec_scores", [])
            for index, text in enumerate(texts):
                normalized = str(text).strip()
                if not normalized:
                    continue
                confidence = float(scores[index]) if index < len(scores) else 0.0
                lines.append(OcrLine(normalized, confidence))
        return lines

    @staticmethod
    def _result_payload(result: Any) -> dict[str, Any]:
        payload = getattr(result, "json", {})
        if callable(payload):
            payload = payload()
        if not isinstance(payload, dict):
            return {}
        nested = payload.get("res")
        return nested if isinstance(nested, dict) else payload
