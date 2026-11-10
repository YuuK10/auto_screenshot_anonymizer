"""Provider registry.

Add a custom provider without touching this package: write a Python file such as

    from auto_anonymizer.providers import register_provider
    from auto_anonymizer.providers.base import VisionProvider, ProviderResult

    class MyProvider(VisionProvider):
        name = "myapi"
        def analyze(self, image_png_b64, prompt, schema):
            ...  # call your API
            return ProviderResult(text=answer_json, thinking=reasoning)

    register_provider("myapi", MyProvider)

then run: anonymize.py --provider-module my_provider.py --provider myapi ...
"""

import importlib.util
from pathlib import Path

from .base import ProviderResult, VisionProvider
from .ollama import OllamaProvider

_REGISTRY: dict[str, type[VisionProvider]] = {"ollama": OllamaProvider}


def register_provider(name: str, cls: type[VisionProvider]) -> None:
    _REGISTRY[name.lower()] = cls


def load_provider_module(path: str) -> None:
    p = Path(path).resolve()
    spec = importlib.util.spec_from_file_location(f"custom_provider_{p.stem}", p)
    if spec is None or spec.loader is None:
        raise ImportError(f"Cannot load provider module {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)


def get_provider(name: str, **kwargs) -> VisionProvider:
    cls = _REGISTRY.get(name.lower())
    if cls is None:
        raise ValueError(f"Unknown provider '{name}'. Available: {', '.join(sorted(_REGISTRY))}")
    return cls(**kwargs)


def available_providers() -> list[str]:
    return sorted(_REGISTRY)


__all__ = ["VisionProvider", "ProviderResult", "register_provider", "load_provider_module",
           "get_provider", "available_providers"]
