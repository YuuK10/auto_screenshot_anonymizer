"""Load images from a path or the clipboard; save to a file or the clipboard."""

import io
from pathlib import Path

from PIL import Image, ImageGrab

IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".bmp", ".gif", ".webp", ".tif", ".tiff"}


class InputError(Exception):
    pass


def load_from_path(path: str) -> Image.Image:
    p = Path(path)
    if not p.is_file():
        raise InputError(f"File not found: {path}")
    img = Image.open(p)
    img.load()
    return img


def load_from_clipboard() -> tuple[Image.Image, Path | None]:
    """Return (image, source_path). source_path is set when the clipboard holds a copied file."""
    data = ImageGrab.grabclipboard()
    if isinstance(data, Image.Image):
        data.load()
        return data, None
    if isinstance(data, list):  # files copied in Explorer
        for item in data:
            p = Path(item)
            if p.suffix.lower() in IMAGE_EXTS and p.is_file():
                return load_from_path(str(p)), p
    raise InputError("The clipboard does not contain an image.")


def anonymized_path(src: Path) -> Path:
    return src.with_name(f"{src.stem}_anonymized{src.suffix}")


def save_to_file(img: Image.Image, path: Path) -> None:
    ext = path.suffix.lower()
    out = img
    kwargs = {}
    if ext in (".jpg", ".jpeg"):
        out = img.convert("RGB")
        kwargs["quality"] = 95
    elif ext == ".bmp" and img.mode not in ("RGB", "L", "P", "1"):
        out = img.convert("RGB")
    out.save(path, **kwargs)


def save_to_clipboard(img: Image.Image) -> None:
    import win32clipboard  # pywin32, Windows only

    buf = io.BytesIO()
    img.convert("RGB").save(buf, "BMP")
    dib = buf.getvalue()[14:]  # strip BITMAPFILEHEADER -> CF_DIB
    win32clipboard.OpenClipboard()
    try:
        win32clipboard.EmptyClipboard()
        win32clipboard.SetClipboardData(win32clipboard.CF_DIB, dib)
    finally:
        win32clipboard.CloseClipboard()
