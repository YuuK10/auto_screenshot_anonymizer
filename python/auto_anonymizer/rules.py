"""Deterministic regex safety net. Runs on OCR text, complements the AI."""

import re

# (category, pattern, group to redact). Group 0 = whole match.
RULES: list[tuple[str, re.Pattern, int]] = [
    ("email", re.compile(r"[\w.+-]+@[\w-]+(?:\.[\w-]+)+"), 0),
    ("auth_token", re.compile(r"\beyJ[\w-]{5,}\.[\w-]{5,}(?:\.[\w-]*)?"), 0),  # JWT
    ("auth_token", re.compile(r"(?i)\b(?:bearer|basic|token|digest)\s+([\w\-.~+/=]{8,})"), 1),
    ("auth_token", re.compile(
        r"(?i)\b(?:api[_-]?key|x-api-key|access[_-]?token|refresh[_-]?token|secret|password|passwd|pwd"
        r"|client[_-]?secret|session[_-]?id|sessionid|csrf[_-]?token|x-csrf-token|x-xsrf-token)"
        r"[\"']?\s*[:=]\s*[\"']?([^\s\"',;&]{4,})"), 1),
    # FOO_TOKEN=..., DB_PASSWORD: ..., AWS_SECRET_ACCESS_KEY=...
    ("auth_token", re.compile(
        r"(?i)\b\w*(?:token|secret|passw(?:or)?d|pwd|api_?key|private_?key|access_?key|auth)\w*"
        r"[\"']?\s*[:=]\s*[\"']?(?!(?:bearer|basic|digest|negotiate)\b)([^\s\"',;&]{6,})"), 1),
    # well-known secret formats
    ("auth_token", re.compile(
        r"\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_\w{20,}|glpat-[\w-]{20,}|sk-[\w-]{20,}"
        r"|xox[abposr]-[\w-]{10,}|AKIA[0-9A-Z]{16}|AIza[\w-]{35}|ya29\.[\w-]{20,})"), 0),
    ("auth_token", re.compile(r"-----BEGIN [A-Z ]*PRIVATE KEY-----"), 0),
    # Cookie: a=b; c=d   /  Set-Cookie: a=b; Path=/
    ("cookie", re.compile(r"(?i)\b(?:set-)?cookie\s*:\s*(.+)$"), 1),
    # Belgian national register number: YY.MM.DD-XXX.CC (separators optional)
    ("national_id", re.compile(r"\b\d{2}[.\s]?\d{2}[.\s]?\d{2}[-\s]?\d{3}[.\s]?\d{2}\b"), 0),
    ("bank_account", re.compile(r"\b[A-Z]{2}\d{2}(?:\s?[A-Z0-9]{4}){2,7}(?:\s?[A-Z0-9]{1,4})?\b"), 0),
    ("bank_account", re.compile(r"\b(?:\d{4}[\s-]?){3}\d{4}\b"), 0),  # card number
    ("phone", re.compile(r"(?<![\w.])\+?\d{1,3}?[\s./-]?\(?\d{2,4}\)?(?:[\s./-]?\d{2,4}){2,4}(?![\w.])"), 0),
    ("ip_address", re.compile(r"\b(?:(?:25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(?:25[0-5]|2[0-4]\d|1?\d?\d)\b"), 0),
]


def _plausible_phone(s: str) -> bool:
    digits = re.sub(r"\D", "", s)
    return 9 <= len(digits) <= 15


def find_matches(text: str) -> list[tuple[str, int, int]]:
    """Return (category, start, end) character spans in text."""
    hits: list[tuple[str, int, int]] = []
    for category, pattern, group in RULES:
        for m in pattern.finditer(text):
            start, end = m.span(group)
            if start < 0 or end <= start:
                continue
            value = text[start:end]
            if category == "phone" and not _plausible_phone(value):
                continue
            hits.append((category, start, end))
    return hits
