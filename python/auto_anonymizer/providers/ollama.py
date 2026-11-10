"""Ollama provider (local models with vision, optionally thinking)."""

import json
import sys

import requests

from .base import ProviderResult, VisionProvider


class OllamaProvider(VisionProvider):
    name = "ollama"

    def _post(self, payload: dict) -> dict:
        url = self.host.rstrip("/") + "/api/chat"
        try:
            r = requests.post(url, json=payload, timeout=self.timeout, stream=self.verbose)
        except requests.ConnectionError as e:
            raise RuntimeError(f"Cannot reach Ollama at {self.host}. Is it running?") from e
        if r.status_code != 200:
            raise RuntimeError(f"Ollama error {r.status_code}: {r.text[:500]}")
        if not self.verbose:
            return r.json()
        # Streaming: show thinking live, accumulate answer.
        thinking, content = [], []
        in_thinking = False
        for raw in r.iter_lines():
            if not raw:
                continue
            chunk = json.loads(raw)
            msg = chunk.get("message", {})
            if msg.get("thinking"):
                if not in_thinking:
                    print("\n--- model thinking ---", file=sys.stderr)
                    in_thinking = True
                print(msg["thinking"], end="", file=sys.stderr, flush=True)
                thinking.append(msg["thinking"])
            if msg.get("content"):
                content.append(msg["content"])
            if chunk.get("done"):
                break
        if in_thinking:
            print("\n--- end thinking ---\n", file=sys.stderr)
        return {"message": {"content": "".join(content), "thinking": "".join(thinking)}}

    def analyze(self, image_png_b64: str, prompt: str, schema: dict) -> ProviderResult:
        payload = {
            "model": self.model,
            "messages": [{"role": "user", "content": prompt, "images": [image_png_b64]}],
            "stream": self.verbose,
            "think": self.think,
            "format": schema,
            "options": {"temperature": 0, "num_ctx": 32768},
            "keep_alive": "5m",
        }
        data = self._post(payload)
        msg = data.get("message", {})
        return ProviderResult(text=msg.get("content", ""), thinking=msg.get("thinking", "") or "")
