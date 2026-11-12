#!/usr/bin/env python3
"""Parity check between the Python pipeline and the C++ port (OCR + rules, no AI).

For every image in samples/ it runs python detect.detect(provider=None) and
`AutoAnonymizer.exe --detect-json <image> --no-ai --no-tight --no-wrap`, then prints:
  - the OCR line text match rate (Python lines whose best-overlapping C++ line has the same text),
  - the max line box difference in pixels,
  - the box IoU: every Python box is matched with the C++ box of the same category and text
    with the best IoU (0 when there is none); mean and minimum per image.

The C++ CLI runs with default settings: its APPDATA environment variable points to a fresh
empty temporary directory (removed afterwards), so the user's
%APPDATA%\\AutoAnonymizer\\settings.ini (unchecked categories, padding, custom rules) is not read.

Usage:  py -3.13 python/compare_detection.py [--exe build/default/bin/AutoAnonymizer.exe]
Exit code 0 when every image has >= 95 % line text match and a minimum box IoU >= 0.9.
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))

from PIL import Image  # noqa: E402

from auto_anonymizer import detect as D  # noqa: E402

SAMPLES = ROOT / "samples"
QT_FORMATS = {".png", ".jpg", ".jpeg", ".bmp"}


def iou(a, b) -> float:
    ix = min(a["x1"], b["x1"]) - max(a["x0"], b["x0"])
    iy = min(a["y1"], b["y1"]) - max(a["y0"], b["y0"])
    if ix <= 0 or iy <= 0:
        return 0.0
    inter = ix * iy
    area = lambda r: (r["x1"] - r["x0"]) * (r["y1"] - r["y0"])  # noqa: E731
    return inter / (area(a) + area(b) - inter)


def run_cpp(exe: Path, image: Path, tmp: Path, env: dict) -> dict:
    src = image
    if image.suffix.lower() not in QT_FORMATS:  # Qt has no WebP decoder: same pixels as PNG
        src = tmp / (image.stem + ".png")
        Image.open(image).convert("RGB").save(src)
    out = subprocess.run([str(exe), "--detect-json", str(src), "--no-ai", "--no-tight", "--no-wrap"], capture_output=True, timeout=600,
                         env=env)
    if not out.stdout.strip():
        raise RuntimeError(f"no output from {exe} (exit code {out.returncode}): {out.stderr.decode(errors='replace')}")
    return json.loads(out.stdout.decode("utf-8"))


def compare(image: Path, cpp: dict) -> tuple[bool, str]:
    img = Image.open(image)
    img.load()
    det = D.detect(img, None, use_ocr=True, use_rules=True)
    py_lines = [{"text": l.text, "x0": l.x0, "y0": l.y0, "x1": l.x1, "y1": l.y1} for l in det.lines]
    py_boxes = [{"x0": b.x0, "y0": b.y0, "x1": b.x1, "y1": b.y1, "category": b.category, "text": b.text}
                for b in det.boxes]

    same_text, max_diff = 0, 0.0
    for pl in py_lines:
        best = max(cpp["lines"], key=lambda cl: iou(pl, cl), default=None)
        if best is None or iou(pl, best) < 0.5:
            continue
        same_text += best["text"] == pl["text"]
        max_diff = max(max_diff, *(abs(best[k] - pl[k]) for k in ("x0", "y0", "x1", "y1")))
    rate = same_text / len(py_lines) if py_lines else 1.0

    ious = []
    for pb in py_boxes:
        cands = [cb for cb in cpp["boxes"] if cb["category"] == pb["category"] and cb["text"] == pb["text"]]
        ious.append(max((iou(pb, cb) for cb in cands), default=0.0))
    mean_iou = sum(ious) / len(ious) if ious else 1.0
    min_iou = min(ious) if ious else 1.0
    ok = rate >= 0.95 and min_iou >= 0.9 and not cpp.get("error")
    line = (f"{image.name:40s} lines py {len(py_lines):3d} / c++ {len(cpp['lines']):3d}  "
            f"text match {rate * 100:5.1f} %  max line diff {max_diff:4.1f} px  "
            f"boxes py {len(py_boxes):3d} / c++ {len(cpp['boxes']):3d}  IoU mean {mean_iou:.3f} min {min_iou:.3f}  "
            f"{'OK' if ok else 'FAIL'}")
    if cpp.get("error"):
        line += f"  (C++ error: {cpp['error']})"
    return ok, line


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", type=Path, default=ROOT / "build" / "default" / "bin" / "AutoAnonymizer.exe")
    args = ap.parse_args()
    if not args.exe.exists():
        print(f"C++ executable not found: {args.exe} (build it with tools/build.ps1)", file=sys.stderr)
        return 2
    images = sorted(p for p in SAMPLES.iterdir()
                    if p.suffix.lower() in (".png", ".jpg", ".jpeg", ".webp") and "_anonymized" not in p.stem)
    all_ok = True
    # An empty APPDATA means no settings.ini: the C++ CLI then uses the default settings.
    with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as appdata:
        env = dict(os.environ, APPDATA=appdata)
        for image in images:
            ok, line = compare(image, run_cpp(args.exe, image, Path(tmp), env))
            all_ok &= ok
            print(line, flush=True)
    print("PARITY OK" if all_ok else "PARITY FAILED")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
