"""Provider interface. Implement this to plug in any vision model / custom API."""

from abc import ABC, abstractmethod
from dataclasses import dataclass


@dataclass
class ProviderResult:
    text: str  # raw model answer (expected JSON)
    thinking: str = ""  # reasoning trace, if the provider exposes it


class VisionProvider(ABC):
    """A vision-capable model that answers a prompt about one image.

    Constructor receives keyword options from the CLI: model, host, timeout, think, verbose.
    Providers may ignore options they do not use.
    """

    name: str = "base"

    def __init__(self, model: str, host: str | None = None, timeout: int = 600,
                 think: bool = True, verbose: bool = False, **kwargs):
        self.model = model
        self.host = host
        self.timeout = timeout
        self.think = think
        self.verbose = verbose
        self.options = kwargs

    @abstractmethod
    def analyze(self, image_png_b64: str, prompt: str, schema: dict) -> ProviderResult:
        """Send the image + prompt. `schema` is a JSON schema the answer must follow
        (use it for structured output if the API supports it)."""
