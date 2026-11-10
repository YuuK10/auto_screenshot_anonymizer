# Auto Anonymizer

Redacts sensitive information (names, national registry numbers, addresses, phones, emails,
cookies, auth tokens, IPs, ...) in screenshots of apps, HTTP requests/responses, terminals, etc.

This repository holds two implementations of the same pipeline:

- **AutoAnonymizer.exe** — native Windows screenshot app in C++ / Qt 6 (single portable exe):
  PrintScreen → region / window / screen capture → editor with annotation tools and
  one-click OCR + AI redaction → copy or save; lives in the tray.
  - Using it: [docs/USER_GUIDE.md](docs/USER_GUIDE.md)
  - Building it: [docs/BUILD.md](docs/BUILD.md) (release exe: `scripts/build-release.ps1` →
    `dist/AutoAnonymizer.exe`)
  - Design, decisions and progress: [docs/PLAN.md](docs/PLAN.md), [CLAUDE.md](CLAUDE.md)
- **Python CLI** (`python/`) — the reference implementation and test oracle of the app,
  documented below.

The rest of this README describes the Python CLI.

## How it works

1. **OCR** (RapidOCR, local) reads every text line with exact word boxes.
2. **Regex rules** catch obvious items (emails, JWT/Bearer tokens, cookies, `*_TOKEN=`, API key
   formats, Belgian national numbers, IBAN, card numbers, phones, IPs).
3. **Vision AI** (Ollama, `gemma4:e4b` by default, thinking on) sees the image plus the OCR lines and
   returns which substrings are sensitive, plus boxes for non-text items (faces, signatures, QR codes).
4. Substrings are mapped back to pixel boxes, padded and merged.
5. **Review window** (default): toggle boxes, draw missed ones, preview the result.
6. Regions are **pixelated** or covered by a **solid box**.

Output mirrors input: a file `shot.png` gives `shot_anonymized.png` next to it; a clipboard image
goes back to the clipboard.

## Install

Requires Python 3.10+ (tested with 3.13) and [Ollama](https://ollama.com) running locally.

```bash
py -3.13 -m pip install -r python/requirements.txt
ollama pull gemma4:e4b
```

The OCR models download automatically on first run.

## Usage

```bash
py -3.13 python/anonymize.py screenshot.png                 # review window, then screenshot_anonymized.png
py -3.13 python/anonymize.py                                # clipboard in -> clipboard out
py -3.13 python/anonymize.py shot.png --auto                # no review window
py -3.13 python/anonymize.py shot.png --mode box --box-color "#202020"
py -3.13 python/anonymize.py shot.png --pixel-size 20 --padding 6
py -3.13 python/anonymize.py shot.png --dry-run --verbose   # list detections, show OCR + model thinking
py -3.13 python/anonymize.py shot.png -o out.png --clipboard
```

Main options (`--help` for all):

| Option | Default | Meaning |
|---|---|---|
| `--mode pixelate\|box` | `pixelate` | Redaction style |
| `--pixel-size N` | 12 | Block size for pixelation |
| `--box-color C` | `black` | Box color (name or `#hex`) |
| `--padding N` | 4 | Extra pixels around each region |
| `--auto` | off | Skip the review window |
| `-o FILE` / `--clipboard` | mirror input | Force output target(s) |
| `--model`, `--host` | `gemma4:e4b`, `http://localhost:11434` | Ollama model / server |
| `--no-think` | off | Disable thinking (faster, less thorough) |
| `--no-ai` | off | OCR + regex rules only (fast, misses names/addresses) |
| `--no-ocr` | off | Pure AI boxes (less precise) |
| `--no-rules` | off | Disable regex safety net |
| `--max-side N` | 1600 | Downscale image sent to the AI |

Env vars: `ANONYMIZER_MODEL`, `ANONYMIZER_PROVIDER`, `OLLAMA_HOST`.

### Review window

- Left click a box: toggle on/off (grey dashed = off)
- Left drag: draw a new box
- Right click a box: delete it
- Space: toggle redacted preview
- Enter: apply and save. Esc / close: cancel (nothing written, exit code 1)

## Custom providers

Write a file that registers a `VisionProvider`, then load it with `--provider-module`:

```python
# my_provider.py
import requests
from auto_anonymizer.providers import register_provider
from auto_anonymizer.providers.base import VisionProvider, ProviderResult

class MyProvider(VisionProvider):
    name = "myapi"

    def analyze(self, image_png_b64, prompt, schema):
        r = requests.post(self.host, json={"image": image_png_b64, "prompt": prompt,
                                           "schema": schema}, timeout=self.timeout)
        return ProviderResult(text=r.json()["answer"], thinking="")

register_provider("myapi", MyProvider)
```

```bash
py -3.13 python/anonymize.py shot.png --provider-module my_provider.py --provider myapi --host https://...
```

The answer must be JSON following `schema` (`findings` with `line_id`/`text`/`category`, and
`regions` with `box_2d` = `[y0, x0, y1, x1]` normalized 0-1000).

## Notes

- Always check the result before sharing: AI and OCR can miss things. The review window exists for that.
- Pixelation with small `--pixel-size` on large text can stay partly readable; use `box` mode for
  maximum safety.
- `python/make_samples.py` generates synthetic test screenshots (fake data).
