"""Local OCR (RapidOCR) giving precise text boxes, plus substring -> pixel box mapping."""

import logging

import numpy as np
from PIL import Image, ImageOps

from .models import OcrLine, Word

_engine = None


def _get_engine():
    global _engine
    if _engine is None:
        from rapidocr import RapidOCR

        logging.getLogger("RapidOCR").setLevel(logging.WARNING)
        _engine = RapidOCR(params={"Global.log_level": "warning"})
        logging.getLogger("RapidOCR").setLevel(logging.WARNING)
    return _engine


def _rect(points) -> tuple[float, float, float, float]:
    """Axis-aligned rect from a polygon, shifted back from the bordered image."""
    xs = [float(p[0]) - BORDER for p in points]
    ys = [float(p[1]) - BORDER for p in points]
    return min(xs), min(ys), max(xs), max(ys)


BORDER = 24  # text touching the image edge is badly detected; add a margin


def run_ocr(img: Image.Image) -> list[OcrLine]:
    engine = _get_engine()
    rgb = img.convert("RGB")
    rgb = ImageOps.expand(rgb, BORDER, fill=rgb.getpixel((0, 0)))
    out = engine(np.array(rgb), return_word_box=True)
    if out is None or out.txts is None:
        return []
    word_results = getattr(out, "word_results", None) or [()] * len(out.txts)
    lines: list[OcrLine] = []
    for i, (txt, box) in enumerate(zip(out.txts, out.boxes)):
        x0, y0, x1, y1 = _rect(box)
        words = []
        wr = word_results[i] if i < len(word_results) else ()
        for w in wr or ():
            try:
                wtxt, _score, wbox = w
                wx0, wy0, wx1, wy1 = _rect(wbox)
                words.append(Word(str(wtxt), wx0, wy0, wx1, wy1))
            except (ValueError, TypeError):
                continue
        lines.append(OcrLine(i, str(txt), x0, y0, x1, y1, words))
    lines.sort(key=lambda l: (round(l.y0 / 8), l.x0))
    for new_id, line in enumerate(lines):
        line.id = new_id
    return lines


def _word_spans(line: OcrLine) -> list[tuple[int, int, Word]]:
    """Locate each OCR word inside the line text -> (start, end, word)."""
    spans = []
    pos = 0
    text = line.text
    for w in line.words:
        if not w.text:
            continue
        idx = text.find(w.text, pos)
        if idx < 0:
            idx = text.find(w.text.strip(), pos)
        if idx < 0:
            continue
        spans.append((idx, idx + len(w.text), w))
        pos = idx + len(w.text)
    return spans


def span_to_box(line: OcrLine, start: int, end: int) -> tuple[float, float, float, float]:
    """Pixel rectangle covering characters [start, end) of an OCR line."""
    n = max(1, len(line.text))
    start, end = max(0, start), min(n, end)
    spans = _word_spans(line)
    covered = []
    for ws, we, w in spans:
        if we <= start or ws >= end:
            continue
        # partial word: interpolate inside the word box by character ratio
        wl = max(1, we - ws)
        cs, ce = max(start, ws), min(end, we)
        px0 = w.x0 + (w.x1 - w.x0) * (cs - ws) / wl
        px1 = w.x0 + (w.x1 - w.x0) * (ce - ws) / wl
        covered.append((px0, w.y0, px1, w.y1))
    if covered:
        return (
            min(c[0] for c in covered), min(c[1] for c in covered),
            max(c[2] for c in covered), max(c[3] for c in covered),
        )
    # fallback: interpolate along the full line
    px0 = line.x0 + (line.x1 - line.x0) * start / n
    px1 = line.x0 + (line.x1 - line.x0) * end / n
    return px0, line.y0, px1, line.y1
