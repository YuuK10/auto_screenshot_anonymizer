"""Detection pipeline: OCR + regex rules + vision AI -> list of pixel boxes."""

import base64
import difflib
import io
import json
import re
import sys
from dataclasses import dataclass

from PIL import Image

from . import rules
from .config import SENSITIVE_CATEGORIES
from .models import Box, OcrLine
from .ocr import run_ocr, span_to_box
from .providers.base import VisionProvider

_REGION_SCHEMA = {
    "type": "object",
    "properties": {
        "box_2d": {"type": "array", "items": {"type": "integer"}, "minItems": 4, "maxItems": 4},
        "category": {"type": "string"},
        "reason": {"type": "string"},
    },
    "required": ["box_2d", "category"],
}

_FINDING_SCHEMA = {
    "type": "object",
    "properties": {
        "line_id": {"type": "integer"},
        "text": {"type": "string"},
        "category": {"type": "string"},
        "reason": {"type": "string"},
    },
    "required": ["line_id", "text", "category"],
}


def build_schema(with_ocr: bool) -> dict:
    props = {"regions": {"type": "array", "items": _REGION_SCHEMA}}
    required = ["regions"]
    if with_ocr:
        props = {"findings": {"type": "array", "items": _FINDING_SCHEMA}, **props}
        required = ["findings", "regions"]
    return {"type": "object", "properties": props, "required": required}


_GUIDE = f"""You are a privacy and security auditor. The image is a screenshot (application, web page,
HTTP request/response, terminal, document, chat, ...). Find EVERY piece of information that is
personal or secret and must be hidden before the screenshot is shared.

Sensitive information includes (category names to use):
- person_name: first names, last names, full names of real people (also in JSON fields, headers, signatures, chat names).
- national_id: national registry numbers (e.g. Belgian 85.07.30-033.28), SSN, passport / ID card / driver licence numbers.
- address: postal addresses (street, number, postcode, city).
- phone: phone and fax numbers.
- email: email addresses.
- date_of_birth: birth dates.
- bank_account: IBAN, account numbers, credit card numbers.
- cookie: cookie VALUES in Cookie / Set-Cookie headers or browser dev tools.
- auth_token: Authorization header values, bearer tokens, JWTs, API keys, session ids, CSRF tokens,
  passwords, secrets, private keys, signed URL signatures, OTP codes.
- ip_address: public or private IP addresses.
- username: login names, account handles, user ids that identify a person (e.g. in a shell prompt user@host).
- hostname: internal host names / domains that identify a person or a private organisation.
- face, signature, qr_code: pictures of faces, handwritten signatures, QR codes / barcodes.
- other: anything else that identifies a person or grants access.

Do NOT flag: generic labels and field names (e.g. "Name:", "Authorization:", "Cookie:"), HTTP methods,
status codes, public generic domains, "localhost", "root", timestamps of logs, product names, UI text.
Be thorough: when in doubt, flag it. It is much worse to miss a secret than to hide too much."""


def build_prompt(lines: list[OcrLine] | None) -> str:
    if lines is None:
        return _GUIDE + """

Answer ONLY with JSON: {"regions": [...]}. For each sensitive item give
"box_2d": [y_min, x_min, y_max, x_max] with coordinates normalized to 0-1000 relative to the image
height (y) and width (x), tight around the sensitive text only, plus "category" and a short "reason"."""

    listing = "\n".join(f"[{l.id}] {l.text}" for l in lines)
    return _GUIDE + f"""

An OCR engine already read the text of the image. Each line has an id:
<ocr_lines>
{listing}
</ocr_lines>

Answer ONLY with JSON: {{"findings": [...], "regions": [...]}}.
- "findings": one entry per sensitive value found in an OCR line: "line_id" (the [id]),
  "text" = the EXACT sensitive substring copied character by character from that OCR line
  (only the value, NOT the label: for "Cookie: SESSIONID=abc; x=y" give "SESSIONID=abc; x=y";
  for "Name: John Smith" give "John Smith"), "category", short "reason".
  Use the image to fix context, but always copy text from the OCR line. If a value appears on
  several lines, report each occurrence.
- "regions": ONLY for sensitive things NOT covered by OCR lines (faces, signatures, QR codes,
  text the OCR missed). "box_2d": [y_min, x_min, y_max, x_max] normalized 0-1000. Usually empty."""


def _image_b64(img: Image.Image, max_side: int) -> str:
    im = img.convert("RGB")
    if max(im.size) > max_side:
        im.thumbnail((max_side, max_side), Image.Resampling.LANCZOS)
    buf = io.BytesIO()
    im.save(buf, "PNG")
    return base64.b64encode(buf.getvalue()).decode("ascii")


def _parse_json(text: str) -> dict:
    t = text.strip()
    t = re.sub(r"^```(?:json)?\s*|\s*```$", "", t)
    try:
        data = json.loads(t)
    except json.JSONDecodeError:
        m = re.search(r"\{.*\}", t, re.S)
        if not m:
            raise
        data = json.loads(m.group(0))
    if not isinstance(data, dict):
        raise ValueError("JSON root is not an object")
    return data


def _norm_category(c: str) -> str:
    c = (c or "other").strip().lower().replace(" ", "_").replace("-", "_")
    return c if c in SENSITIVE_CATEGORIES else c or "other"


def _find_spans(line_text: str, needle: str) -> list[tuple[int, int]]:
    """All occurrences of needle in line_text (case-insensitive), fuzzy fallback."""
    if not needle:
        return []
    hay, ndl = line_text.lower(), needle.lower().strip()
    spans, pos = [], 0
    while ndl:
        i = hay.find(ndl, pos)
        if i < 0:
            break
        spans.append((i, i + len(ndl)))
        pos = i + len(ndl)
    if spans:
        return spans
    # whitespace-insensitive: compare with spaces removed, map back to indices
    idx_map = [i for i, ch in enumerate(hay) if not ch.isspace()]
    compact_h = "".join(hay[i] for i in idx_map)
    compact_n = "".join(ch for ch in ndl if not ch.isspace())
    if compact_n:
        i = compact_h.find(compact_n)
        if i >= 0:
            return [(idx_map[i], idx_map[i + len(compact_n) - 1] + 1)]
    # fuzzy: longest matching block, accepted when it covers most of the needle
    sm = difflib.SequenceMatcher(None, hay, ndl, autojunk=False)
    blocks = [b for b in sm.get_matching_blocks() if b.size > 0]
    if blocks:
        first, last = blocks[0], blocks[-1]
        matched = sum(b.size for b in blocks)
        start = first.a - first.b
        end = last.a + (len(ndl) - last.b)
        if matched / len(ndl) >= 0.7:
            return [(max(0, start), min(len(hay), end))]
    return []


@dataclass
class Detection:
    boxes: list[Box]
    lines: list[OcrLine]
    thinking: str = ""
    raw: str = ""


def detect(img: Image.Image, provider: VisionProvider | None, *, use_ocr: bool = True,
           use_rules: bool = True, max_side: int = 1600, verbose: bool = False) -> Detection:
    W, H = img.size
    boxes: list[Box] = []
    lines: list[OcrLine] = []

    def log(msg):
        print(msg, file=sys.stderr)

    if use_ocr:
        log("Running OCR...")
        lines = run_ocr(img)
        log(f"  {len(lines)} text lines found.")
        if verbose:
            for l in lines:
                log(f"  [{l.id}] {l.text}")

    if use_rules and lines:
        for l in lines:
            for cat, s, e in rules.find_matches(l.text):
                x0, y0, x1, y1 = span_to_box(l, s, e)
                boxes.append(Box(x0, y0, x1, y1, cat, l.text[s:e], "rules", "regex match"))
        log(f"  {len(boxes)} items matched by rules.")

    thinking = raw = ""
    if provider is not None:
        prompt = build_prompt(lines if use_ocr else None)
        schema = build_schema(use_ocr)
        img_b64 = _image_b64(img, max_side)
        log(f"Asking {provider.name}:{provider.model} (thinking={'on' if provider.think else 'off'})... "
            "this can take a while.")
        data = None
        for attempt in range(2):
            res = provider.analyze(img_b64, prompt, schema)
            thinking, raw = res.thinking, res.text
            try:
                data = _parse_json(res.text)
                break
            except (ValueError, json.JSONDecodeError) as e:
                log(f"  Invalid JSON from model (attempt {attempt + 1}): {e}")
        if data is None:
            log("  AI answer unusable; continuing with OCR rules only.")
            data = {}

        by_id = {l.id: l for l in lines}
        ai_count = 0
        values_seen: set[tuple[str, str]] = set()
        for f in data.get("findings", []) or []:
            if not isinstance(f, dict):
                continue
            text = str(f.get("text", "")).strip()
            cat = _norm_category(str(f.get("category", "")))
            reason = str(f.get("reason", ""))
            if not text:
                continue
            line = by_id.get(f.get("line_id")) if isinstance(f.get("line_id"), int) else None
            hit = False
            if line is not None:
                for s, e in _find_spans(line.text, text):
                    boxes.append(Box(*span_to_box(line, s, e), cat, line.text[s:e], "ai", reason))
                    hit = True
            values_seen.add((text.lower(), cat))
            if not hit:
                # wrong line id or OCR mismatch: search every line
                for l in lines:
                    for s, e in _find_spans(l.text, text):
                        boxes.append(Box(*span_to_box(l, s, e), cat, l.text[s:e], "ai", reason))
                        hit = True
            if not hit and line is not None:
                boxes.append(Box(line.x0, line.y0, line.x1, line.y1, cat, line.text, "ai",
                                 reason + " (whole line: exact text not found)"))
                hit = True
            ai_count += hit

        # propagate: same value elsewhere in the image (exact match only, >= 4 chars)
        for value, cat in values_seen:
            if len(value) < 4:
                continue
            for l in lines:
                low = l.text.lower()
                start = 0
                while (i := low.find(value, start)) >= 0:
                    boxes.append(Box(*span_to_box(l, i, i + len(value)), cat, l.text[i:i + len(value)],
                                     "ai", "repeated value"))
                    start = i + len(value)

        for r in data.get("regions", []) or []:
            if not isinstance(r, dict):
                continue
            b = r.get("box_2d")
            if not (isinstance(b, list) and len(b) == 4 and all(isinstance(v, (int, float)) for v in b)):
                continue
            y0, x0, y1, x1 = (max(0.0, min(1000.0, float(v))) for v in b)
            box = Box(x0 * W / 1000, y0 * H / 1000, x1 * W / 1000, y1 * H / 1000,
                      _norm_category(str(r.get("category", ""))), "", "ai", str(r.get("reason", "")))
            if box.normalized().area() > 0:
                boxes.append(box)
                ai_count += 1
        log(f"  AI flagged {ai_count} items.")

    boxes = [b.normalized() for b in boxes if b.normalized().area() > 0]
    return Detection(boxes=boxes, lines=lines, thinking=thinking, raw=raw)
