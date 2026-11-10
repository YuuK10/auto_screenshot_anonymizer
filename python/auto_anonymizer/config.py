"""Default settings. Most can be overridden by CLI flags or environment variables."""

import os

DEFAULT_PROVIDER = os.environ.get("ANONYMIZER_PROVIDER", "ollama")
DEFAULT_MODEL = os.environ.get("ANONYMIZER_MODEL", "gemma4:e4b")
DEFAULT_OLLAMA_HOST = os.environ.get("OLLAMA_HOST", "http://localhost:11434")
if not DEFAULT_OLLAMA_HOST.startswith("http"):
    DEFAULT_OLLAMA_HOST = "http://" + DEFAULT_OLLAMA_HOST

DEFAULT_MODE = "pixelate"  # pixelate | box
DEFAULT_PIXEL_SIZE = 12
DEFAULT_BOX_COLOR = "black"
DEFAULT_PADDING = 4
DEFAULT_MAX_SIDE = 1600  # longest side of the image sent to the AI
DEFAULT_TIMEOUT = 600  # seconds for one AI call

SENSITIVE_CATEGORIES = [
    "person_name",
    "national_id",  # national registry number, SSN, passport, ID card number
    "address",
    "phone",
    "email",
    "date_of_birth",
    "bank_account",  # IBAN, card number
    "cookie",
    "auth_token",  # bearer tokens, JWT, session ids, API keys, passwords, secrets
    "ip_address",
    "username",
    "hostname",  # internal hostnames / URLs that identify a person or organisation
    "face",
    "signature",
    "qr_code",
    "other",
]
