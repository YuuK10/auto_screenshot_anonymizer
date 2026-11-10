"""Tkinter review window: toggle detected boxes, draw missing ones, then apply or cancel.

Controls:
  Left click on a box      toggle it on/off
  Left drag                draw a new box
  Right click on a box     delete it (any box)
  Space                    toggle redacted preview
  Enter                    apply and save
  Esc / close window       cancel (nothing written)
"""

import tkinter as tk

from PIL import Image, ImageTk

from .models import Box
from .redact import apply_redaction

ON_COLOR = "#ff2d2d"
OFF_COLOR = "#9a9a9a"
MANUAL_COLOR = "#ff9900"


class PreviewWindow:
    def __init__(self, img: Image.Image, boxes: list[Box], mode: str, pixel_size: int, box_color: str):
        self.img = img
        self.boxes = [Box(**vars(b)) for b in boxes]
        self.mode, self.pixel_size, self.box_color = mode, pixel_size, box_color
        self.result: list[Box] | None = None
        self.show_redacted = False
        self.drag_start = None
        self.drag_rect = None

        try:  # crisp rendering on high-DPI Windows screens
            import ctypes
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except Exception:
            pass

        self.root = tk.Tk()
        self.root.title("Auto Anonymizer - review")
        sw, sh = self.root.winfo_screenwidth() - 80, self.root.winfo_screenheight() - 200
        W, H = img.size
        self.scale = min(1.0, sw / W, sh / H)
        self.dw, self.dh = max(1, int(W * self.scale)), max(1, int(H * self.scale))

        help_txt = ("Click box: toggle  |  Drag: add box  |  Right-click: delete  |  "
                    "Space: preview  |  Enter: apply  |  Esc: cancel")
        tk.Label(self.root, text=help_txt, anchor="w", padx=8, pady=4).pack(fill="x")
        self.status = tk.Label(self.root, anchor="w", padx=8)
        self.status.pack(fill="x")
        self.canvas = tk.Canvas(self.root, width=self.dw, height=self.dh, highlightthickness=0,
                                cursor="crosshair")
        self.canvas.pack()
        btns = tk.Frame(self.root, pady=6)
        btns.pack()
        tk.Button(btns, text="Apply (Enter)", width=16, command=self.apply).pack(side="left", padx=6)
        tk.Button(btns, text="Preview (Space)", width=16, command=self.toggle_preview).pack(side="left", padx=6)
        tk.Button(btns, text="Cancel (Esc)", width=16, command=self.cancel).pack(side="left", padx=6)

        self.canvas.bind("<ButtonPress-1>", self.on_press)
        self.canvas.bind("<B1-Motion>", self.on_drag)
        self.canvas.bind("<ButtonRelease-1>", self.on_release)
        self.canvas.bind("<Button-3>", self.on_right_click)
        self.root.bind("<Return>", lambda e: self.apply())
        self.root.bind("<KP_Enter>", lambda e: self.apply())
        self.root.bind("<Escape>", lambda e: self.cancel())
        self.root.bind("<space>", lambda e: self.toggle_preview())
        self.root.protocol("WM_DELETE_WINDOW", self.cancel)
        self.redraw()
        self.root.lift()
        self.root.attributes("-topmost", True)
        self.root.after(300, lambda: self.root.attributes("-topmost", False))
        self.root.focus_force()

    # --- coordinates
    def to_img(self, x, y):
        return x / self.scale, y / self.scale

    def to_disp(self, b: Box):
        return b.x0 * self.scale, b.y0 * self.scale, b.x1 * self.scale, b.y1 * self.scale

    def box_at(self, x, y) -> int | None:
        ix, iy = self.to_img(x, y)
        hits = [(b.area(), i) for i, b in enumerate(self.boxes) if b.contains_point(ix, iy)]
        return min(hits)[1] if hits else None

    # --- drawing
    def redraw(self):
        if self.show_redacted:
            base = apply_redaction(self.img, self.boxes, self.mode, self.pixel_size, self.box_color)
        else:
            base = self.img
        disp = base.convert("RGB").resize((self.dw, self.dh), Image.Resampling.LANCZOS)
        self.photo = ImageTk.PhotoImage(disp)
        self.canvas.delete("all")
        self.canvas.create_image(0, 0, image=self.photo, anchor="nw")
        if not self.show_redacted:
            for b in self.boxes:
                color = (MANUAL_COLOR if b.source == "manual" else ON_COLOR) if b.enabled else OFF_COLOR
                self.canvas.create_rectangle(*self.to_disp(b), outline=color, width=2,
                                             dash=() if b.enabled else (4, 3))
                x0, y0, _, _ = self.to_disp(b)
                self.canvas.create_text(x0 + 2, y0 - 1, text=b.category, anchor="sw", fill=color,
                                        font=("Segoe UI", 8, "bold"))
        n_on = sum(b.enabled for b in self.boxes)
        mode = "REDACTED PREVIEW" if self.show_redacted else "boxes"
        self.status.config(text=f"{n_on}/{len(self.boxes)} boxes active  -  view: {mode}")

    # --- events
    def on_press(self, e):
        self.drag_start = (e.x, e.y)
        self.drag_rect = None

    def on_drag(self, e):
        if self.drag_start is None:
            return
        x0, y0 = self.drag_start
        if abs(e.x - x0) < 4 and abs(e.y - y0) < 4:
            return
        if self.drag_rect is None:
            self.drag_rect = self.canvas.create_rectangle(x0, y0, e.x, e.y, outline=MANUAL_COLOR, width=2)
        else:
            self.canvas.coords(self.drag_rect, x0, y0, e.x, e.y)

    def on_release(self, e):
        if self.drag_start is None:
            return
        x0, y0 = self.drag_start
        self.drag_start = None
        if self.drag_rect is not None:
            ax, ay = self.to_img(x0, y0)
            bx, by = self.to_img(e.x, e.y)
            W, H = self.img.size
            b = Box(max(0, min(ax, bx)), max(0, min(ay, by)), min(W, max(ax, bx)), min(H, max(ay, by)),
                    "manual", "", "manual", "drawn by user").normalized()
            if b.area() > 0:
                self.boxes.append(b)
            self.drag_rect = None
        else:
            i = self.box_at(e.x, e.y)
            if i is not None:
                self.boxes[i].enabled = not self.boxes[i].enabled
        self.redraw()

    def on_right_click(self, e):
        i = self.box_at(e.x, e.y)
        if i is not None:
            self.boxes.pop(i)
            self.redraw()

    def toggle_preview(self):
        self.show_redacted = not self.show_redacted
        self.redraw()

    def apply(self):
        self.result = self.boxes
        self.root.destroy()

    def cancel(self):
        self.result = None
        self.root.destroy()

    def run(self) -> list[Box] | None:
        self.root.mainloop()
        return self.result


def review(img, boxes, mode, pixel_size, box_color) -> list[Box] | None:
    """Show the review window. Returns the final box list, or None if cancelled."""
    return PreviewWindow(img, boxes, mode, pixel_size, box_color).run()
