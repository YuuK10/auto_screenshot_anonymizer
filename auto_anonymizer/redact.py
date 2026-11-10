"""Apply redaction (pixelation or solid boxes) and box merging."""

from PIL import Image, ImageColor, ImageDraw

from .models import Box


def _same_spot(a: Box, b: Box) -> bool:
    """True when boxes are duplicates: one mostly inside the other, or same row and overlapping.
    Boxes on different text rows that only touch because of padding are kept separate, so the
    union rectangle never spreads over non-sensitive text."""
    ix = min(a.x1, b.x1) - max(a.x0, b.x0)
    iy = min(a.y1, b.y1) - max(a.y0, b.y0)
    if ix <= 0 or iy <= 0:
        return False
    inter = ix * iy
    if inter >= 0.8 * min(a.area(), b.area()):
        return True
    # same text row: strong vertical overlap
    return iy >= 0.7 * min(a.y1 - a.y0, b.y1 - b.y0)


def merge_boxes(boxes: list[Box]) -> list[Box]:
    """Merge duplicate / same-row overlapping boxes. Keeps combined metadata."""
    result: list[Box] = []
    for b in sorted((b.normalized() for b in boxes), key=lambda b: (b.y0, b.x0)):
        merged = True
        while merged:
            merged = False
            for i, r in enumerate(result):
                if _same_spot(r, b):
                    texts = [t for part in (r.text, b.text) for t in part.split(" | ") if t]
                    cats = [c for part in (r.category, b.category) for c in part.split("+")]
                    srcs = [s for part in (r.source, b.source) for s in part.split("+")]
                    b = Box(
                        min(r.x0, b.x0), min(r.y0, b.y0), max(r.x1, b.x1), max(r.y1, b.y1),
                        "+".join(dict.fromkeys(cats)),
                        " | ".join(dict.fromkeys(texts)),
                        "+".join(dict.fromkeys(srcs)),
                        r.reason or b.reason,
                        r.enabled or b.enabled,
                    )
                    result.pop(i)
                    merged = True
                    break
        result.append(b)
    return result


def _pixelate(img: Image.Image, box: Box, pixel_size: int) -> None:
    region = img.crop((box.x0, box.y0, box.x1, box.y1))
    w, h = region.size
    if w == 0 or h == 0:
        return
    # Always at least 2 blocks on each axis is NOT enough to hide short text; but never more
    # blocks than pixel_size allows. Small boxes become 1-2 blocks: unreadable.
    sw = max(1, w // max(1, pixel_size))
    sh = max(1, h // max(1, pixel_size))
    small = region.resize((sw, sh), Image.Resampling.BOX)
    img.paste(small.resize((w, h), Image.Resampling.NEAREST), (box.x0, box.y0))


def apply_redaction(
    img: Image.Image, boxes: list[Box], mode: str = "pixelate", pixel_size: int = 12,
    box_color: str = "black",
) -> Image.Image:
    out = img.convert("RGBA") if img.mode in ("P", "LA", "RGBA") else img.convert("RGB")
    draw = ImageDraw.Draw(out)
    fill = ImageColor.getcolor(box_color, out.mode)
    for b in boxes:
        if not b.enabled:
            continue
        b = b.normalized()
        if b.area() == 0:
            continue
        if mode == "box":
            draw.rectangle((b.x0, b.y0, b.x1 - 1, b.y1 - 1), fill=fill)
        else:
            _pixelate(out, b, pixel_size)
    return out
