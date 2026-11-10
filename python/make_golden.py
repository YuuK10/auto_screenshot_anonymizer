#!/usr/bin/env python3
"""Generate the golden test data for the C++ port from the Python reference implementation.

Writes JSON (and a few PNG) files into tests/golden/. The C++ tests in tests/detect/ load them
and must reproduce the same results. Re-run after any change to the Python pipeline:

    py -3.13 python/make_golden.py

Files written (all coordinates in full-resolution image pixels):
  rules.json          rules.find_matches on test strings
  find_spans.json     detect._find_spans cases (exact, case-insensitive, whitespace, fuzzy, miss)
  parse_json.json     detect._parse_json cases (ok -> data, or error)
  norm_category.json  detect._norm_category cases
  prompt.json         detect.build_prompt / build_schema (with and without OCR lines)
  merge_boxes.json    redact.merge_boxes cases (input boxes -> merged boxes)
  pixelate.json + pixelate_*.png   redact._pixelate on a fixed image
  ocr_<sample>.json   ocr.run_ocr output (lines + words) for every image in samples/
  span_to_box.json    ocr.span_to_box on spans of the OCR lines above
  detect_<sample>.json  detect.detect with OCR + rules and a FAKE model answer (canned JSON),
                      so the mapping of AI findings to boxes is tested without Ollama.
                      Contains the OCR lines used, the model answer, and the expected boxes.
"""

import json
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))

from PIL import Image  # noqa: E402

from auto_anonymizer import detect as D  # noqa: E402
from auto_anonymizer import ocr as O  # noqa: E402
from auto_anonymizer import redact as R  # noqa: E402
from auto_anonymizer import rules  # noqa: E402
from auto_anonymizer.models import Box  # noqa: E402
from auto_anonymizer.providers.base import ProviderResult, VisionProvider  # noqa: E402

OUT = ROOT / "tests" / "golden"
SAMPLES = ROOT / "samples"
SAMPLE_FILES = sorted(p for p in SAMPLES.iterdir()
                      if p.suffix.lower() in (".png", ".jpg", ".jpeg", ".webp")
                      and "_anonymized" not in p.stem)


def write(name, data):
    (OUT / name).write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")
    print(f"  {name}")


def box_dict(b: Box) -> dict:
    return {"x0": b.x0, "y0": b.y0, "x1": b.x1, "y1": b.y1, "category": b.category,
            "text": b.text, "source": b.source, "reason": b.reason, "enabled": b.enabled}


def line_dict(l) -> dict:
    return {"id": l.id, "text": l.text, "x0": l.x0, "y0": l.y0, "x1": l.x1, "y1": l.y1,
            "words": [{"text": w.text, "x0": w.x0, "y0": w.y0, "x1": w.x1, "y1": w.y1}
                      for w in l.words]}


# ---------------------------------------------------------------- rules
RULE_STRINGS = [
    "Contact: john.doe@example.com or jane_d+test@mail.co.uk",
    "Authorization: Bearer abcdef1234567890XYZ",
    "Authorization: Basic dXNlcjpwYXNzd29yZA==",
    "token eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0In0.dozjgNryP4J3jVmNHl0w5N_XgL0n3I9PlFUP0THsR8U",
    "api_key=sk-live-1234567890abcdef",
    'password: "hunter2hunter2"',
    "GITHUB_TOKEN=ghp_abcdefghijklmnopqrstuvwxyz0123456789",
    "AWS_SECRET_ACCESS_KEY=wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY",
    "export DB_PASSWORD: s3cr3t-value",
    "key AKIAIOSFODNN7EXAMPLE and AIzaSyA-1234567890abcdefghijklmnopqrstu",
    "-----BEGIN RSA PRIVATE KEY-----",
    "Cookie: SESSIONID=abc123; theme=dark; csrftoken=zzz",
    "Set-Cookie: sid=31d4d96e407aad42; Path=/; Secure; HttpOnly",
    "Rijksregisternummer: 85.07.30-033.28",
    "NN 850730 033 28 and 85073003328",
    "IBAN BE71 0961 2345 6769 and FR7630006000011234567890189",
    "Card 4111 1111 1111 1111 exp 12/29",
    "Tel: +32 470 12 34 56, fax 02/123.45.67",
    "Call 0470123456 or (02) 555 12 12",
    "short number 123 45 not a phone",
    "server 192.168.1.20 and 10.0.0.256 invalid, 8.8.8.8 ok",
    "Accès refusé pour élodie.dupré@exemple.be",  # Unicode \w
    "Nom: Zoë Ångström, token=ÄÖÜabc123xyz",       # Unicode \w in values
    "Authorization: Negotiate YIIGhgYJKoZIhvcSAQICAQBuggZ1",
    "no secrets here, just HTTP/1.1 200 OK",
    "x-api-key: 0123456789abcdef0123",
    "client_secret = 'abcd1234efgh5678'",
    "user@host:~$ ls -la",
]


def gen_rules():
    cases = []
    for s in RULE_STRINGS:
        cases.append({"text": s, "matches": [
            {"category": c, "start": a, "end": b, "value": s[a:b]} for c, a, b in rules.find_matches(s)]})
    write("rules.json", {"note": "start/end are Python str indices (Unicode code points)",
                         "cases": cases})


# ---------------------------------------------------------------- detect helpers
FIND_SPANS = [
    ("Name: John Smith", "John Smith"),
    ("Name: John Smith", "john smith"),
    ("ID john and JOHN and John", "john"),
    ("Token: ab cd ef 12", "abcdef12"),
    ("Token: abcdef12", "ab cd ef 12"),
    ("Email: jon.smiht@example.com", "jon.smith@example.com"),
    ("Address: Rue de la Loi 16, 1000 Bruxelles", "Rue de la Loi 16 1000 Bruxelles"),
    ("Completely different text", "zzzz qqqq"),
    ("abc", ""),
    ("Cookie: SESSIONID=abc; x=y", "SESSIONID=abc; x=y"),
    ("Phone +32 470 12 34 56", "+32470123456"),
    ("Élodie Dupré, née le 01/02/1990", "élodie dupré"),
]


def gen_detect_helpers():
    write("find_spans.json", {"note": "spans are Python str indices",
                              "cases": [{"line": l, "needle": n, "spans": D._find_spans(l, n)}
                                        for l, n in FIND_SPANS]})

    parse_cases = [
        '{"findings": [], "regions": []}',
        '```json\n{"findings": [{"line_id": 1, "text": "x", "category": "email"}]}\n```',
        'Here is the answer: {"regions": [{"box_2d": [1, 2, 3, 4], "category": "face"}]} done',
        'not json at all',
        '[1, 2, 3]',
        '  {"a": {"b": [1, {"c": "}"}]}}  ',
    ]
    out = []
    for t in parse_cases:
        try:
            out.append({"input": t, "ok": True, "data": D._parse_json(t)})
        except (ValueError, json.JSONDecodeError):
            out.append({"input": t, "ok": False})
    write("parse_json.json", {"cases": out})

    cats = ["Email", "person name", "auth-token", "", "  IP_Address ", "weird category", "QR-Code"]
    write("norm_category.json", {"cases": [{"input": c, "output": D._norm_category(c)} for c in cats]})


def gen_prompt(sample_lines):
    write("prompt.json", {
        "note": "All categories enabled. C++ must produce byte-identical text.",
        "lines": [line_dict(l) for l in sample_lines],
        "prompt_with_ocr": D.build_prompt(sample_lines),
        "prompt_without_ocr": D.build_prompt(None),
        "schema_with_ocr": D.build_schema(True),
        "schema_without_ocr": D.build_schema(False),
    })


# ---------------------------------------------------------------- redact
def gen_merge():
    cases = [
        [Box(10, 10, 50, 30, "email", "a@b.c", "rules"), Box(12, 11, 48, 29, "email", "a@b.c", "ai")],
        [Box(10, 10, 50, 30, "person_name", "John", "ai"), Box(45, 12, 90, 31, "person_name", "Smith", "ai")],
        [Box(10, 10, 50, 30, "phone", "1"), Box(10, 28, 50, 48, "phone", "2")],
        [Box(0, 0, 10, 10), Box(20, 20, 30, 30)],
        [Box(100, 5, 200, 25, "cookie", "a=b", "rules"), Box(0, 0, 400, 30, "cookie", "Cookie: a=b", "ai"),
         Box(150, 6, 250, 24, "auth_token", "tok", "ai", enabled=False)],
        [Box(5.4, 5.5, 20.5, 15.5, "other"), Box(6, 6, 19, 15, "other")],
    ]
    write("merge_boxes.json", {"cases": [{"input": [box_dict(b) for b in c],
                                          "output": [box_dict(b) for b in R.merge_boxes(c)]}
                                         for c in cases]})


def gen_pixelate():
    src = Image.open(SAMPLES / "contact_card.png").convert("RGB")
    src.save(OUT / "pixelate_input.png")
    cases = []
    for i, (box, ps) in enumerate([((10, 10, 210, 60), 12), ((0, 0, 37, 23), 8), ((50, 40, 53, 300), 12),
                                   ((100, 100, 101, 101), 4)]):
        img = src.copy()
        R._pixelate(img, Box(*box), ps)
        name = f"pixelate_{i}.png"
        img.save(OUT / name)
        cases.append({"box": list(box), "pixel_size": ps, "output": name})
    write("pixelate.json", {"input": "pixelate_input.png", "cases": cases})


# ---------------------------------------------------------------- OCR + detect
class FakeProvider(VisionProvider):
    name = "fake"

    def __init__(self, answer: str):
        super().__init__(model="fake", think=False)
        self.answer = answer

    def analyze(self, image_png_b64, prompt, schema):
        return ProviderResult(text=self.answer)


def fake_answer(lines, rng):
    """Deterministic model answer exercising every mapping path of detect()."""
    findings, regions = [], []
    usable = [l for l in lines if len(l.text) >= 8]
    for k, l in enumerate(usable[:8]):
        words = l.text.split()
        val = " ".join(words[-2:]) if len(words) >= 2 else l.text
        mode = k % 5
        if mode == 0:      # exact substring, right line
            findings.append({"line_id": l.id, "text": val, "category": "person_name", "reason": "exact"})
        elif mode == 1:    # different case, right line
            findings.append({"line_id": l.id, "text": val.upper(), "category": "Email", "reason": "case"})
        elif mode == 2:    # wrong line id -> search every line
            findings.append({"line_id": (l.id + 1) % max(1, len(lines)), "text": val,
                             "category": "auth-token", "reason": "wrong line"})
        elif mode == 3:    # spaces removed -> whitespace-insensitive match
            findings.append({"line_id": l.id, "text": val.replace(" ", ""), "category": "address",
                             "reason": "no spaces"})
        else:              # not found anywhere -> whole line fallback
            findings.append({"line_id": l.id, "text": "zz" + val[::-1] + "qq", "category": "other",
                             "reason": "garbled"})
    regions.append({"box_2d": [100, 200, 300, 400], "category": "face", "reason": "region"})
    regions.append({"box_2d": [900, 950, 1200, -5], "category": "qr_code", "reason": "clamped"})
    regions.append({"box_2d": [1, 2, 3], "category": "signature"})  # invalid, ignored
    return json.dumps({"findings": findings, "regions": regions}, ensure_ascii=False)


def gen_ocr_and_detect():
    rng = random.Random(42)
    first_lines = None
    span_cases = []
    for p in SAMPLE_FILES:
        img = Image.open(p)
        img.load()
        lines = O.run_ocr(img)
        if first_lines is None and lines:
            first_lines = lines
        write(f"ocr_{p.stem}.json", {"image": p.name, "width": img.width, "height": img.height,
                                     "border": O.BORDER, "lines": [line_dict(l) for l in lines]})
        for l in lines[:12]:
            n = len(l.text)
            for s, e in [(0, n), (0, max(1, n // 3)), (n // 2, n), (max(0, n // 4), max(1, 3 * n // 4))]:
                span_cases.append({"image": p.name, "line_id": l.id, "start": s, "end": e,
                                   "box": list(O.span_to_box(l, s, e))})

        answer = fake_answer(lines, rng)
        det = D.detect(img, FakeProvider(answer), use_ocr=True, use_rules=True)
        W, H = img.size
        write(f"detect_{p.stem}.json", {
            "image": p.name, "width": W, "height": H,
            "note": "Feed `lines` (not a fresh OCR) and `model_answer` to the C++ mapping code.",
            "lines": [line_dict(l) for l in det.lines],
            "model_answer": answer,
            "boxes": [box_dict(b) for b in det.boxes],
            "final_boxes_padding4": [box_dict(b) for b in
                                     R.merge_boxes([b.padded(4, W, H) for b in det.boxes])],
        })
    write("span_to_box.json", {"note": "lines come from ocr_<image stem>.json", "cases": span_cases})
    return first_lines or []


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    print(f"Writing golden files to {OUT}")
    gen_rules()
    gen_detect_helpers()
    gen_merge()
    gen_pixelate()
    lines = gen_ocr_and_detect()
    gen_prompt(lines)


if __name__ == "__main__":
    main()
