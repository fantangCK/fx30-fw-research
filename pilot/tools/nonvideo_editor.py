"""FX30 offline editor. No camera, SD, network or display hardware access."""

import argparse
import ctypes as ct
import json
import os
from pathlib import Path
import subprocess
import tempfile

from PIL import Image, ImageDraw, ImageOps

ROOT = Path(__file__).resolve().parents[1]
LCD = ("色温", "色调", "饱和度", "对比度", "Gamma", "红", "绿", "蓝")
RATIOS = (
    "无",
    "3:2",
    "4:3",
    "1:1",
    "5:4",
    "4:5",
    "1.85:1",
    "16:9",
    "9:16",
    "2:1",
    "2.35:1",
    "2.39:1",
    "自定义",
)
GUIDES = (
    "无",
    "三分",
    "黄金分割",
    "三分 + 对角",
    "水平",
    "垂直",
    "十字",
    "自定义行列",
    "螺旋 ↖",
    "螺旋 ↗",
    "螺旋 ↙",
    "螺旋 ↘",
    "对称",
)
GRID = [
    ("参考线", GUIDES),
    ("主比例框", RATIOS),
    ("副比例框", RATIOS),
    ("安全区", ("关", "90%", "80%")),
    ("中心标记", ("关", "开")),
    ("遮幅", ("关", "25%", "50%", "75%", "100%")),
    ("线条不透明度", ("25%", "50%", "75%", "100%")),
    ("颜色", ("白", "黄", "青", "红", "黑")),
    ("线宽", (1, 4)),
    ("虚线", ("关", "开")),
    ("列数", (1, 12)),
    ("行数", (1, 12)),
    ("旋转比例", ("关", "开")),
    ("水平偏移", (-100, 100)),
    ("垂直偏移", (-100, 100)),
    ("自定义宽", (1, 255)),
    ("自定义高", (1, 255)),
]
DEFAULT = [2, 0, 0, 0, 0, 0, 3, 0, 1, 0, 3, 3, 0, 0, 0, 3, 2]


class Engine:
    def __init__(self):
        self.temp = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        dll = Path(self.temp.name) / ("preview.dll" if os.name == "nt" else "preview.so")
        subprocess.run(
            [
                "gcc",
                "-std=c11",
                "-O2",
                "-shared",
                "-fPIC",
                str(ROOT / "tools/nonvideo_preview.c"),
                "-lm",
                "-o",
                str(dll),
            ],
            check=True,
        )
        self.lib = ct.CDLL(str(dll))
        self.lib.fx_preview.argtypes = [ct.c_void_p, ct.c_int, ct.c_int, ct.c_void_p, ct.c_void_p]
        self.lib.fx_chart.argtypes = [ct.c_void_p]
        self.lib.fx_chart.restype = None
        self.lib.fx_scope.argtypes = [ct.c_void_p, ct.c_size_t, ct.c_int, ct.c_int, ct.c_void_p]
        self.lib.fx_book.argtypes = [ct.c_void_p, ct.c_int]

    def close(self):
        if self.lib is not None:
            import _ctypes

            lib, self.lib = self.lib, None
            if os.name == "nt":
                _ctypes.FreeLibrary(lib._handle)
            else:
                _ctypes.dlclose(lib._handle)
            self.temp.cleanup()

    def scope(self, sample, curve, mode):
        out = ct.create_string_buffer(336 * 180 * 4)
        if not self.lib.fx_scope(sample, len(sample), curve, mode, out):
            raise ValueError("需要完整的 44×30、44×32 或 48×26 小端 RGGB 测光样本")
        return Image.frombytes("RGBA", (336, 180), out.raw)

    def chart(self):
        colors = (ct.c_ubyte * 72)()
        self.lib.fx_chart(colors)
        img = Image.new("RGB", (640, 420), "#191919")
        draw = ImageDraw.Draw(img)
        for i in range(24):
            x, y = 15 + i % 6 * 103, 12 + i // 6 * 92
            draw.rectangle((x, y, x + 94, y + 83), tuple(colors[3 * i : 3 * i + 3]))
        for i in range(610):
            draw.line((15 + i, 382, 15 + i, 407), (i * 255 // 609,) * 3)
        return img

    def preview(self, src, params, grid=None):
        if len(params) != 8 or any(type(x) != int or not -7 <= x <= 7 for x in params):
            raise ValueError("校色参数必须是 8 个 −7 至 +7 的整数")
        if src.mode != "RGB" or not (2 <= src.width <= 640 and 2 <= src.height <= 480):
            raise ValueError("需要 2×2 至 640×480 的 RGB 图像")
        data = ct.create_string_buffer(src.tobytes())
        guides = None if grid is None else ct.create_string_buffer(pack_grid(grid))
        if not self.lib.fx_preview(data, *src.size, (ct.c_int * 8)(*params), guides):
            raise ValueError("无效比例或构图参数")
        return Image.frombytes("RGB", src.size, data.raw[:-1])

    def book(self, presets):
        raw = bytearray(b"G1")
        for name, config in presets:
            if not 1 <= len(name) <= 15 or not name.isascii() or not name.isprintable():
                raise ValueError("预设名限 1–15 个可打印 ASCII 字符")
            raw.extend(name.encode().ljust(16, b"\0") + pack_grid(config))
        buf = ct.create_string_buffer(bytes(raw))
        if len(buf) != 102 or not self.lib.fx_book(buf, 1):
            raise ValueError("无效预设")
        return buf.raw

    def load_book(self, raw):
        if len(raw) != 102 or not self.lib.fx_book(ct.create_string_buffer(raw), 0):
            raise ValueError("配置版本或校验不符")
        return [
            (
                raw[i : i + 16].split(b"\0")[0].decode("ascii"),
                [v - 256 if j in (13, 14) and v > 127 else v for j, v in enumerate(raw[i + 16 : i + 33])],
            )
            for i in (2, 35, 68)
        ]


def pack_grid(config):
    if len(config) != len(GRID):
        raise ValueError("构图字段数不符")
    for value, (label, values) in zip(config, GRID):
        lo, hi = values if isinstance(values[0], int) else (0, len(values) - 1)
        if type(value) != int or not lo <= value <= hi:
            raise ValueError(label + "超出范围")
    return bytes(x & 255 for x in config)


def reference(path):
    with Image.open(path) as img:
        img = ImageOps.exif_transpose(img)
        img.thumbnail((640, 480))
        return img.convert("RGB")


def scope_layout(x, y, scale):
    if any(type(i) is not int for i in (x, y, scale)) or not 50 <= scale <= 200:
        raise ValueError("缩放范围 50–200%")
    w, h = 170 * scale // 100, 94 * scale // 100
    return min(max(0, x), 640 - w), min(max(0, y), 480 - h), w, h


def monitor_tab(tk, ttk, dialogs, tabs, panel, engine):
    tab = ttk.Frame(tabs, padding=9)
    tabs.add(tab, text=" Monitor ")
    source = tk.StringVar(value="请载入 OPD 样本，不从照片猜测光数据")
    sample = None
    x, y = 22, 284
    anchor = None
    layer = panel.create_image(x, y, anchor="nw", state="hidden")
    mode = ttk.Combobox(tab, values=("亮度波形", "RGB 分量", "RGB 叠加", "RGB 直方图"), state="readonly")
    curve = ttk.Combobox(tab, values=("Rec.709", "S-Log3"), state="readonly")
    scale = tk.IntVar(value=100)
    visible = tk.BooleanVar(value=True)
    bank = tk.BooleanVar(value=False)

    def render(*_):
        nonlocal x, y
        if sample is None or not visible.get():
            panel.itemconfigure(layer, state="hidden")
            return
        from PIL import ImageTk

        x, y, w, h = scope_layout(x, y, scale.get())
        picture = engine.scope(sample, curve.current(), mode.current() + 1)
        panel.scope = ImageTk.PhotoImage(picture.resize((w, h), Image.Resampling.LANCZOS))
        panel.coords(layer, x, y)
        panel.itemconfigure(layer, image=panel.scope, state="normal")

    def choose_sample():
        nonlocal sample
        name = dialogs.askopenfilename(filetypes=[("OPD", "*.bin")])
        if not name:
            return
        with open(name, "rb") as f:
            data = f.read(44 * 32 * 8 + 1)
        if bank.get():
            if len(data) != 44 * 32 * 8:
                raise ValueError("完整 FX30 历史 bank 应为 11264 字节")
            data = data[: 44 * 30 * 8]
        engine.scope(data, 0, 1)
        sample = data
        source.set(f"{Path(name).name} · {len(sample)} B")
        render()

    def layout(save):
        nonlocal x, y
        ask = dialogs.asksaveasfilename if save else dialogs.askopenfilename
        name = ask(defaultextension=".json", filetypes=[("Monitor", "*.json")])
        if not name:
            return
        if save:
            with open(name, "x", encoding="utf8") as f:
                json.dump({"v": 1, "scope": [x, y, scale.get()]}, f)
        else:
            with open(name, "rb") as f:
                data = f.read(1025)
            obj = json.loads(data)
            if len(data) > 1024 or obj.get("v") != 1:
                raise ValueError("布局版本不符")
            a, b, z = obj["scope"]
            x, y, _, _ = scope_layout(a, b, z)
            scale.set(z)
            render()

    def press(e):
        nonlocal anchor
        anchor = e.time, e.x, e.y, x, y

    def drag(e):
        nonlocal x, y
        if anchor and e.time - anchor[0] >= 500:
            x, y, _, _ = scope_layout(anchor[3] + e.x - anchor[1], anchor[4] + e.y - anchor[2], scale.get())
            panel.coords(layer, x, y)

    def release(e):
        nonlocal anchor
        if anchor and 0 <= e.time - anchor[0] < 500 and (e.x - anchor[1]) ** 2 + (e.y - anchor[2]) ** 2 < 64:
            mode.current((mode.current() + 1) % 4)
            render()
        else:
            drag(e)
        anchor = None

    panel.tag_bind(layer, "<ButtonPress-1>", press)
    panel.bind("<B1-Motion>", drag)
    panel.bind("<ButtonRelease-1>", release)
    ttk.Label(tab, textvariable=source, wraplength=240).pack(pady=6)
    ttk.Checkbutton(tab, text="下次导入：FX30 44×30 带尾部 bank", variable=bank).pack()
    ttk.Button(tab, text="载入测光样本", command=choose_sample).pack(pady=6)
    for box in (mode, curve):
        box.current(0)
        box.pack(pady=6)
        box.bind("<<ComboboxSelected>>", render)
    tk.Scale(
        tab, label="缩放 %", variable=scale, from_=50, to=200, orient="horizontal", length=220, command=render
    ).pack()
    ttk.Checkbutton(tab, text="DISP · 显示示波面板", variable=visible, command=render).pack(pady=6)
    ttk.Label(
        tab, text="点按切换模式，按住半秒后拖动。\n仅回放样本，与背景照片无时间关联。", wraplength=250
    ).pack(pady=6)
    ttk.Button(tab, text="另存位置与缩放", command=lambda: layout(True)).pack(pady=4)
    ttk.Button(tab, text="载入布局", command=lambda: layout(False)).pack()


def editor(engine, source):
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk
    from PIL import ImageTk

    win = tk.Tk()
    win.title("FX30  /  后屏校色与构图 · 离线预览")
    win.resizable(False, False)
    left = ttk.Frame(win, padding=14)
    left.grid(row=0, column=0)
    panel = tk.Canvas(left, width=640, height=480, bg="#141619", highlightthickness=0)
    panel.pack()
    tile = panel.create_image(320, 240)
    ttk.Label(left, text="仅模拟显示转换，不写入相机。按住空格比较原色；滚轮调整当前参数。").pack(pady=10)
    tabs = ttk.Notebook(win)
    tabs.grid(row=0, column=1, padx=10, pady=12, sticky="ns")
    lcd, grid = (ttk.Frame(tabs, padding=9) for _ in range(2))
    tabs.add(lcd, text=" LCDCal ")
    tabs.add(grid, text=" 构图辅助 ")
    monitor_tab(tk, ttk, filedialog, tabs, panel, engine)
    sliders = []
    fields = []
    presets = [(name, DEFAULT[:]) for name in "ABC"]
    show = tk.BooleanVar(value=False)
    comparing = False
    confirmed = [0] * 8

    def params():
        return [v.get() for v in sliders]

    def guides():
        return [v() for v, _ in fields]

    def update(*_):
        try:
            img = engine.preview(
                source,
                [0] * 8 if comparing else params(),
                guides() if show.get() else None,
            )
        except (ValueError, tk.TclError):
            return
        panel.photo = ImageTk.PhotoImage(img)
        panel.itemconfig(tile, image=panel.photo)

    def compare(value):
        nonlocal comparing
        comparing = value
        update()

    def set_lcd(values):
        for v, x in zip(sliders, values):
            v.set(x)
        update()

    def choose(chart=False):
        nonlocal source
        path = None if chart else filedialog.askopenfilename()
        if not chart and not path:
            return
        source = engine.chart() if chart else reference(path)
        compare(False)

    def io(save, book):
        nonlocal confirmed
        suffix = ".bin" if book else ".json"
        ask = filedialog.asksaveasfilename if save else filedialog.askopenfilename
        path = ask(defaultextension=suffix, filetypes=[("FX30", "*" + suffix)])
        if not path:
            return
        p = Path(path)
        if save:
            if book:
                store()
            data = engine.book(presets) if book else json.dumps({"version": 1, "lcd": params()}).encode()
            with p.open("xb") as f:
                f.write(data)
            if p.read_bytes() != data:
                raise OSError("文件回读不符")
            if not book:
                confirmed = params()
        else:
            if p.stat().st_size > 1024:
                raise ValueError("文件过大")
            if book:
                presets[:] = engine.load_book(p.read_bytes())
                load()
            else:
                obj = json.loads(p.read_text(encoding="utf8"))
                if obj["version"] != 1:
                    raise ValueError("未知版本")
                engine.preview(source, obj["lcd"])
                confirmed = obj["lcd"]
                set_lcd(confirmed)

    def report(exc, val, tb):
        messagebox.showerror("未应用", str(val), parent=win)

    win.report_callback_exception = report

    def row(parent, buttons):
        bar = ttk.Frame(parent)
        bar.pack(pady=3)
        for label, fn in buttons:
            ttk.Button(bar, text=label, command=fn).pack(side="left", padx=2)

    for label in LCD:
        v = tk.IntVar()
        sliders.append(v)
        scale = tk.Scale(
            lcd, label=label, variable=v, from_=-7, to=7, orient="horizontal", length=265, command=update
        )
        scale.pack()
        scale.bind(
            "<MouseWheel>",
            lambda e, var=v: (var.set(max(-7, min(7, var.get() + (1 if e.delta > 0 else -1)))), update()),
        )
    row(
        lcd,
        [
            ("重置", lambda: set_lcd([0] * 8)),
            ("取消", lambda: set_lcd(confirmed)),
            ("确认另存", lambda: io(True, False)),
        ],
    )
    row(lcd, [("载入校色", lambda: io(False, False))])
    ttk.Checkbutton(grid, text="显示构图辅助", variable=show, command=update).pack()
    for (label, values), default in zip(GRID, DEFAULT):
        bar = ttk.Frame(grid)
        bar.pack(fill="x", pady=1)
        ttk.Label(bar, text=label, width=13).pack(side="left")
        if isinstance(values[0], int):
            v = tk.IntVar(value=default)
            w = ttk.Spinbox(bar, from_=values[0], to=values[1], textvariable=v, width=18)
            v.trace_add("write", update)
            fields.append((v.get, v.set))
        else:
            w = ttk.Combobox(bar, values=values, state="readonly", width=18)
            w.current(default)
            w.bind("<<ComboboxSelected>>", update)
            fields.append((w.current, w.current))
        w.pack(side="right")
    bar = ttk.Frame(grid)
    bar.pack(pady=4)
    slot = ttk.Combobox(bar, values=list("ABC"), width=4, state="readonly")
    slot.current(0)
    slot.pack(side="left")
    name = tk.StringVar(value="A")
    ttk.Entry(bar, textvariable=name, width=18).pack(side="left")

    def store():
        item = name.get(), guides()
        engine.book([item] * 3)
        presets[slot.current()] = item

    def load(*_, reset=False):
        label, values = presets[slot.current()]
        if reset:
            values = DEFAULT
        else:
            name.set(label)
        for (_, put), x in zip(fields, values):
            put(x)
        update()

    slot.bind("<<ComboboxSelected>>", load)
    row(
        grid,
        [("记住此组", store), ("载入三组", lambda: io(False, True)), ("另存三组", lambda: io(True, True))],
    )
    ttk.Button(grid, text="恢复默认构图", command=lambda: load(reset=True)).pack()
    row(left, [("参考色卡", lambda: choose(True)), ("打开照片", choose)])
    win.bind("<KeyPress-space>", lambda e: compare(True))
    win.bind("<KeyRelease-space>", lambda e: compare(False))
    win.bind("<FocusOut>", lambda e: compare(False) if comparing else None)
    update()
    win.mainloop()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("photo", nargs="?", type=Path)
    parser.add_argument("--preview", type=Path, help="Export a proof without opening the editor")
    args = parser.parse_args()
    engine = Engine()
    try:
        src = reference(args.photo) if args.photo else engine.chart()
        if args.preview:
            g = DEFAULT[:]
            g[1:6] = [7, 8, 1, 1, 2]
            with args.preview.open("xb") as out:
                engine.preview(src, [0] * 8, g).save(out, format="PNG")
        else:
            editor(engine, src)
    finally:
        engine.close()
