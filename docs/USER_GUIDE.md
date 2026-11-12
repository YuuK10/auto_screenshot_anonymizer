# AutoAnonymizer — User guide

AutoAnonymizer is a Windows screenshot tool. It captures a region, a window or a screen, opens
the image in an editor with annotation tools, and can find and redact sensitive data (names,
national numbers, addresses, phone numbers, e-mails, tokens, cookies, IP addresses...) with local
OCR, regex rules and an optional local AI model (Ollama). Nothing leaves your computer.

## Start and stop

- Run `AutoAnonymizer.exe` (a single portable file, no installation). An icon appears in the
  notification area (tray). Only one copy runs at a time.
- On the first start a balloon explains that the app takes over the **PrintScreen** key.
- **Exit** from the tray menu stops the app; PrintScreen goes back to Windows.
- Settings → General → *Start with Windows* starts the app at logon.

## Capture

| Action | Default hotkey | Tray menu |
|---|---|---|
| Region or window | `PrtSc` | Capture region (or click the tray icon) |
| Full screen (monitor under the mouse) | `Ctrl+PrtSc` | Capture full screen |
| All monitors | `Shift+PrtSc` | Capture all monitors |

Region mode freezes the screen and dims it:

- **Drag** to select a rectangle (limited to the monitor where the drag starts).
- **Hover** highlights the window or control under the mouse; **click** without dragging
  captures it.
- The **magnifier** near the cursor shows the pixels, a crosshair, the cursor position and the
  selection size (turn it off in Settings → General).
- **Esc** or **right-click** cancels.

Other ways to open an image: tray → *Open image...* (also `.webp`), tray → *Edit image from
clipboard*, or drop an image file onto an editor window. Every capture opens a new editor
window; several can be open at once.

## Editor

Tools (toolbar): **Select**, **Frame** (outline rectangle), **Rectangle** (filled), **Ellipse**,
**Line**, **Arrow**, **Pen** (freehand), **Text**, **Redact**, **Crop**.

- Every drawn object stays editable: select it to move it, resize it with its handles, change
  its colors, width, font or redaction style in the properties bar, or delete it.
- **Redact** covers an area with **pixelation** (block size = pixel size) or a **solid box**
  (color of your choice). There is no blur on purpose: weak blur can be reversed. With small
  pixel sizes large text can stay readable; the solid box is the safest choice.
- **Crop**: draw the area, **Enter** applies, **Esc** cancels. **Scale...** resizes the image
  (percent or pixels, aspect ratio lock). **Expand canvas...** adds margins with a color.
  Objects follow these changes.
- Zoom: `Ctrl` + mouse wheel, **Fit** (`Ctrl+0`), **100 %** (`Ctrl+1`).

| Shortcut | Action |
|---|---|
| `Ctrl+Z` / `Ctrl+Y` (or `Ctrl+Shift+Z`) | Undo / redo (everything, including crop, scale, expand and analysis results) |
| `Delete` | Delete the selected objects |
| `Ctrl+]` / `Ctrl+[` | Bring forward / send backward |
| `Ctrl+A` | Select all objects |
| `Ctrl+C` | Copy the selected objects, or the whole image when nothing is selected |
| `Ctrl+V` | Paste objects |
| `Ctrl+Shift+C` | Copy the image to the clipboard |
| `Ctrl+S` | Quick save to the save folder with the file-name pattern (no dialog) |
| `Ctrl+Shift+S` | Save as (PNG, JPG or lossless WebP) |

The exported image never contains selection handles or the editor-only markers of detected
regions. The editor stays open after copy/save unless Settings → General → *Close editor after
copy/save* is on.

## Automatic redaction (Analyze)

Press **Analyze** in the editor (or turn on Settings → General → *Auto-analyze after capture*).
The analysis runs in the background with a progress bar; you can keep editing or press
**Cancel**.

1. **OCR** reads every text line with word positions.
2. **Regex rules** find obvious items (e-mails, JWT/Bearer tokens, cookies, `*_TOKEN=` values,
   API key formats, private keys, Belgian national numbers, IBAN, card numbers, phone numbers,
   IP addresses) plus your custom rules.
3. **AI** (only in *Ollama* mode): the local vision model sees the image and the OCR text and
   points out the other sensitive values, plus non-text items such as faces, signatures and QR
   codes.

Every result becomes a normal redaction object (dashed tinted outline in the editor, tooltip with
category, masked text and reason). You can delete, move or resize them one by one.

In *Ollama* mode the OCR + rules results appear on the image **as soon as the rules have run**,
while the AI is still thinking (the status bar says "N regions found by OCR + rules. Waiting for
the AI..."). You can already copy or save the image. When the AI answers, only the regions it
found on top of those are added. Undo removes them in two steps: first the AI regions, then the
OCR + rules regions.

- If you crop, scale or expand the image during the analysis, the results are discarded and the
  app offers to run it again (OCR + rules regions already shown stay, and move with the image).
- **Cancel** stops the AI; OCR + rules regions already shown stay (Ctrl+Z removes them).
- If Ollama is not running or the model is missing, a message shows the error; the OCR + rules
  regions already on the image stay. (If the OCR + rules results could not be shown first, the
  message offers **Use OCR + rules results** or **Cancel**.)
- Always check the result: OCR or the AI can miss data.

The first analysis after start can take a few seconds longer while the OCR models load; they are
loaded in the background when the app starts.

## Settings (tray → Settings...)

| Tab | Options |
|---|---|
| General | Start with Windows, close editor after copy/save, auto-analyze after capture, magnifier |
| Hotkeys | Region / full screen / all monitors. Click a field and press the keys (PrintScreen works), *Clear* removes a hotkey. A single key without modifier is only allowed for PrintScreen and F1–F24 |
| Output | Save folder (default `Pictures\AutoAnonymizer`), file-name pattern with preview (`{yyyy} {MM} {dd} {HH} {mm} {ss}`, default `{yyyy}-{MM}-{dd}_{HH}-{mm}-{ss}`), default format for quick save (PNG or JPG), JPG quality |
| Editor | Default stroke and fill colors, line width, font, redaction style |
| Detection | Mode (*Ollama* or *OCR + rules only*), Ollama host and model (list loaded from Ollama, *Refresh*), thinking, timeout, max image side sent to the AI, categories to detect, padding around boxes, *Fit boxes tightly to the text*, *Detect values wrapped over several lines* (a long token cut by the window width is found across lines and covered by one box on its first line and one box for the other lines), pixel size, box color, custom regex rules (pattern, category, capture group) with a live test field |

Settings are stored in `%APPDATA%\AutoAnonymizer\settings.ini`.

## AI setup (optional)

Install [Ollama](https://ollama.com), then `ollama pull gemma4:e4b` (the default model). Any
vision model listed by Ollama can be chosen in Settings → Detection. Without Ollama, choose the
*OCR + rules only* mode: it is faster but misses names and addresses.

## Files the app creates

- `%APPDATA%\AutoAnonymizer\settings.ini` — settings.
- `%LOCALAPPDATA%\AutoAnonymizer\runtime\` — the OCR runtime (`onnxruntime.dll`) extracted on
  first use.
- With *Start with Windows*: the value `AutoAnonymizer` under
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`.

To remove the app: turn off *Start with Windows* (or delete that registry value), exit it, and
delete the exe and the two folders above.
