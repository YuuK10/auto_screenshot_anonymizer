"""Shared data structures."""

from dataclasses import dataclass, field


@dataclass
class Box:
    """A rectangle (full-resolution pixel coordinates) to redact."""

    x0: int
    y0: int
    x1: int
    y1: int
    category: str = "other"
    text: str = ""
    source: str = "ai"  # ai | rules | manual
    reason: str = ""
    enabled: bool = True

    def normalized(self) -> "Box":
        x0, x1 = sorted((int(round(self.x0)), int(round(self.x1))))
        y0, y1 = sorted((int(round(self.y0)), int(round(self.y1))))
        return Box(x0, y0, x1, y1, self.category, self.text, self.source, self.reason, self.enabled)

    def padded(self, pad: int, width: int, height: int) -> "Box":
        b = self.normalized()
        return Box(
            max(0, b.x0 - pad),
            max(0, b.y0 - pad),
            min(width, b.x1 + pad),
            min(height, b.y1 + pad),
            b.category, b.text, b.source, b.reason, b.enabled,
        )

    def area(self) -> int:
        return max(0, self.x1 - self.x0) * max(0, self.y1 - self.y0)

    def overlaps(self, other: "Box") -> bool:
        return not (
            self.x1 <= other.x0 or other.x1 <= self.x0 or self.y1 <= other.y0 or other.y1 <= self.y0
        )

    def contains_point(self, x: float, y: float) -> bool:
        return self.x0 <= x <= self.x1 and self.y0 <= y <= self.y1


@dataclass
class Word:
    text: str
    x0: float
    y0: float
    x1: float
    y1: float


@dataclass
class OcrLine:
    id: int
    text: str
    x0: float
    y0: float
    x1: float
    y1: float
    words: list = field(default_factory=list)  # list[Word]
