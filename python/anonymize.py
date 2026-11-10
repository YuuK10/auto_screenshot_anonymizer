#!/usr/bin/env python3
"""Detect and redact sensitive information in a screenshot.

Usage examples:
  python anonymize.py screenshot.png              -> screenshot_anonymized.png (review window first)
  python anonymize.py                             -> clipboard image in, result back to clipboard
  python anonymize.py shot.png --auto --mode box --box-color "#000"
  python anonymize.py shot.png --dry-run --verbose
"""

import argparse
import sys
from pathlib import Path

# Windows consoles may default to a legacy code page
for _s in (sys.stdout, sys.stderr):
    try:
        _s.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

from PIL import ImageColor

from auto_anonymizer import config
from auto_anonymizer.detect import detect
from auto_anonymizer.image_io import (InputError, anonymized_path, load_from_clipboard,
                                      load_from_path, save_to_clipboard, save_to_file)
from auto_anonymizer.providers import available_providers, get_provider, load_provider_module
from auto_anonymizer.redact import apply_redaction, merge_boxes


def parse_args(argv=None):
    p = argparse.ArgumentParser(
        description="Detect sensitive data in a screenshot with a vision AI and blur it.",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter)
    p.add_argument("image", nargs="?", help="Image path. If omitted, the clipboard image is used.")

    g = p.add_argument_group("AI")
    g.add_argument("--provider", default=config.DEFAULT_PROVIDER, help="AI provider name")
    g.add_argument("--provider-module", action="append", default=[], metavar="FILE",
                   help="Python file registering a custom provider (repeatable)")
    g.add_argument("--model", default=config.DEFAULT_MODEL, help="Model name")
    g.add_argument("--host", default=config.DEFAULT_OLLAMA_HOST, help="Provider host / base URL")
    g.add_argument("--timeout", type=int, default=config.DEFAULT_TIMEOUT, help="AI call timeout (s)")
    g.add_argument("--no-think", action="store_true", help="Disable the model thinking mode")
    g.add_argument("--max-side", type=int, default=config.DEFAULT_MAX_SIDE,
                   help="Downscale the image sent to the AI to this longest side (px)")
    g.add_argument("--no-ai", action="store_true", help="Skip the AI (OCR + regex rules only)")

    d = p.add_argument_group("Detection")
    d.add_argument("--no-ocr", action="store_true", help="Pure AI boxes, no OCR (less precise)")
    d.add_argument("--no-rules", action="store_true", help="Disable the regex safety net")
    d.add_argument("--padding", type=int, default=config.DEFAULT_PADDING, help="Extra pixels around boxes")

    r = p.add_argument_group("Redaction")
    r.add_argument("--mode", choices=["pixelate", "box"], default=config.DEFAULT_MODE)
    r.add_argument("--pixel-size", type=int, default=config.DEFAULT_PIXEL_SIZE,
                   help="Pixel block size for pixelate mode")
    r.add_argument("--box-color", default=config.DEFAULT_BOX_COLOR,
                   help="Box color for box mode (name or #hex)")

    o = p.add_argument_group("Output")
    o.add_argument("--auto", action="store_true", help="No review window, apply directly")
    o.add_argument("-o", "--output", help="Write result to this file")
    o.add_argument("--clipboard", action="store_true", help="Copy result to the clipboard")
    o.add_argument("--dry-run", action="store_true", help="Detect and print only, write nothing")
    o.add_argument("-v", "--verbose", action="store_true", help="Show OCR lines and model thinking")
    args = p.parse_args(argv)

    try:
        ImageColor.getrgb(args.box_color)
    except ValueError:
        p.error(f"invalid --box-color: {args.box_color}")
    if args.pixel_size < 2:
        p.error("--pixel-size must be >= 2")
    if args.no_ai and args.no_ocr:
        p.error("--no-ai and --no-ocr together leave nothing to detect with")
    return args


def mask(text: str) -> str:
    text = text.replace("\n", " ")
    if len(text) <= 4:
        return "*" * len(text)
    return text[:2] + "*" * min(20, len(text) - 2)


def print_summary(boxes):
    if not boxes:
        print("No sensitive information detected.")
        return
    print(f"{len(boxes)} region(s) to redact:")
    for b in boxes:
        state = "" if b.enabled else "  [disabled]"
        print(f"  - {b.category:<22} {mask(b.text):<24} ({b.source}) "
              f"[{b.x0},{b.y0} -> {b.x1},{b.y1}]{state}")


def main(argv=None) -> int:
    args = parse_args(argv)

    # 1. input
    try:
        if args.image:
            src_path = Path(args.image)
            img = load_from_path(args.image)
            from_clipboard = False
        else:
            img, src_path = load_from_clipboard()
            from_clipboard = True
            print("Using image from clipboard"
                  + (f" (file {src_path})" if src_path else "") + ".", file=sys.stderr)
    except InputError as e:
        print(f"Error: {e}", file=sys.stderr)
        return 2

    # 2. detection
    provider = None
    if not args.no_ai:
        try:
            for mod in args.provider_module:
                load_provider_module(mod)
            provider = get_provider(args.provider, model=args.model, host=args.host,
                                    timeout=args.timeout, think=not args.no_think, verbose=args.verbose)
        except (ValueError, ImportError, OSError) as e:
            print(f"Error: {e}. Providers: {', '.join(available_providers())}", file=sys.stderr)
            return 2
    try:
        det = detect(img, provider, use_ocr=not args.no_ocr, use_rules=not args.no_rules,
                     max_side=args.max_side, verbose=args.verbose)
    except RuntimeError as e:
        print(f"Error: {e}", file=sys.stderr)
        return 3

    W, H = img.size
    boxes = merge_boxes([b.padded(args.padding, W, H) for b in det.boxes])
    print_summary(boxes)
    if args.dry_run:
        return 0

    # 3. review
    if not args.auto:
        from auto_anonymizer.preview import review

        reviewed = review(img, boxes, args.mode, args.pixel_size, args.box_color)
        if reviewed is None:
            print("Cancelled. Nothing written.", file=sys.stderr)
            return 1
        boxes = reviewed
        print(f"{sum(b.enabled for b in boxes)} region(s) applied after review.")

    # 4. redact + output
    out = apply_redaction(img, boxes, args.mode, args.pixel_size, args.box_color)
    targets_file = []
    to_clipboard = args.clipboard
    if args.output:
        targets_file.append(Path(args.output))
    if not args.output and not args.clipboard:
        if from_clipboard:
            to_clipboard = True
        else:
            targets_file.append(anonymized_path(src_path))
    for t in targets_file:
        save_to_file(out, t)
        print(f"Saved: {t}")
    if to_clipboard:
        save_to_clipboard(out)
        print("Anonymized image copied to clipboard.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
