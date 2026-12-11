import tkinter as tk
from tkinter import font, ttk

INK = "#173044"
MUTED = "#516877"
SURFACE = "#eff4f8"
WHITE = "#ffffff"
LINE = "#d3e1e9"
ACCENT = "#166d67"
NAV = "#142b3d"
NAV_SELECTED = "#245a63"
MINT = "#ddf0e9"
FONT = "Noto Sans CJK SC"
ROLE_NAMES = {"admin": "管理员", "teacher": "教师", "student": "学生"}
DISPLAY_SIZES = [("10", "紧凑"), ("11", "标准"), ("13", "投屏")]


def set_display_size(root, size):
    fonts = {
        "TkDefaultFont": (size, "normal"),
        "TkTextFont": (size, "normal"),
        "TkMenuFont": (size, "normal"),
        "TkHeadingFont": (size, "bold"),
        "SgmTitleFont": (size + 11, "bold"),
        "SgmValueFont": (size + 6, "bold"),
        "SgmSectionFont": (size + 3, "bold"),
        "SgmCaptionFont": (size - 1, "normal"),
    }
    existing = set(font.names(root))
    for name, (points, weight) in fonts.items():
        if name not in existing:
            root.tk.call("font", "create", name)
        font.nametofont(name, root=root).configure(family=FONT, size=points, weight=weight)
    row_height = font.nametofont("TkDefaultFont", root=root).metrics("linespace") + 14
    ttk.Style(root).configure("Treeview", rowheight=row_height)


def configure_styles(root, size=11):
    root.configure(background=SURFACE)
    style = ttk.Style(root)
    style.theme_use("clam")
    set_display_size(root, size)
    root.option_add("*TCombobox*Listbox.font", "TkDefaultFont")
    style.configure(".", font="TkDefaultFont", background=SURFACE, foreground=INK)
    style.configure("TLabel", background=SURFACE, foreground=INK)
    style.configure("TFrame", background=SURFACE)
    style.configure("Title.TLabel", font="SgmTitleFont")
    style.configure("Subtitle.TLabel", foreground=MUTED)
    style.configure("Card.TFrame", background=WHITE)
    style.configure("Card.TLabel", background=WHITE, foreground=INK)
    style.configure("CardTitle.TLabel", background=WHITE, foreground=INK, font="SgmTitleFont")
    style.configure("CardSection.TLabel", background=WHITE, foreground=INK, font="SgmSectionFont")
    style.configure("CardValue.TLabel", background=WHITE, foreground=ACCENT, font="SgmValueFont")
    style.configure("CardCompactValue.TLabel", background=WHITE, foreground=ACCENT, font="TkHeadingFont")
    style.configure("CardMuted.TLabel", background=WHITE, foreground=MUTED)
    style.configure("Mode.TLabel", background=MINT, foreground="#19584f", padding=(9, 4))
    style.configure("Status.TLabel", background=MINT, foreground="#19584f", padding=(10, 5))
    style.configure("TEntry", padding=(8, 7), fieldbackground=WHITE, bordercolor=LINE)
    style.configure("TCombobox", padding=(7, 6), fieldbackground=WHITE, bordercolor=LINE)
    style.map("TCombobox", fieldbackground=[("readonly", WHITE)], foreground=[("readonly", INK)])
    style.configure("TButton", padding=(13, 7), background=WHITE, bordercolor=LINE,
                    lightcolor=LINE, darkcolor=LINE)
    style.configure("TMenubutton", padding=(10, 7), background=WHITE, bordercolor=LINE,
                    lightcolor=LINE, darkcolor=LINE)
    style.map("TButton", background=[("active", "#e3edf3")])
    style.configure("Primary.TButton", foreground=WHITE, background=ACCENT, bordercolor=ACCENT)
    style.map("Primary.TButton", background=[("active", "#0e554b"), ("disabled", "#a9bdba")],
              foreground=[("disabled", "#ecf2f0")])
    style.configure("DemoRole.TButton", padding=(13, 13), foreground=ACCENT, background="#f3faf7",
                    bordercolor="#c5e2d8", font="TkHeadingFont")
    style.map("DemoRole.TButton", background=[("active", MINT)], foreground=[("active", "#0e554b")])
    style.configure("Workspace.TButton", padding=(13, 9), anchor="w", background="#f3f8fa",
                    foreground=INK, bordercolor="#e4edf2", lightcolor="#e4edf2", darkcolor="#e4edf2")
    style.map("Workspace.TButton", background=[("active", MINT)], foreground=[("active", "#0e554b")])
    style.configure("Nav.TButton", padding=(14, 7), anchor="w", background=NAV,
                    bordercolor=NAV, lightcolor=NAV, darkcolor=NAV, foreground="#e6eef3")
    style.map("Nav.TButton", background=[("active", NAV_SELECTED)])
    style.configure("NavActive.TButton", padding=(14, 7), anchor="w", background=NAV_SELECTED,
                    bordercolor=NAV_SELECTED, lightcolor=NAV_SELECTED, darkcolor=NAV_SELECTED, foreground=WHITE)
    style.map("NavActive.TButton", background=[("active", NAV_SELECTED)], foreground=[("active", WHITE)])
    style.configure("Treeview", fieldbackground=WHITE, background=WHITE,
                    bordercolor=LINE, foreground=INK, font="TkDefaultFont")
    style.map("Treeview", background=[("selected", MINT)], foreground=[("selected", INK)])
    style.configure("Treeview.Heading", padding=(8, 8), background="#e7eff5",
                    foreground=INK, font="TkHeadingFont")
    style.configure("TNotebook", background=SURFACE, bordercolor=LINE)
    style.configure("TNotebook.Tab", padding=(14, 7))
    style.map("TNotebook.Tab", background=[("selected", WHITE)])


def button(parent, label, command, primary=False):
    return ttk.Button(parent, text=label, command=command, style="Primary.TButton" if primary else "TButton")


def toolbar(parent):
    frame = ttk.Frame(parent)
    frame.pack(fill="x", pady=(0, 12))
    return frame


def field(parent, label, row, value="", *, secret=False, locked=False):
    ttk.Label(parent, text=label).grid(row=row, column=0, sticky="w", padx=(0, 14), pady=6)
    variable = tk.StringVar(parent, value=value)
    entry = ttk.Entry(parent, textvariable=variable, show="•" if secret else "")
    entry.grid(row=row, column=1, sticky="ew", pady=6)
    if locked:
        entry.state(["readonly"])
    return variable


class Choice(ttk.Combobox):
    def __init__(self, parent, options, selected="", width=20):
        super().__init__(parent, state="readonly", width=width)
        self.options = []
        self.set_options(options, selected)

    def set_options(self, options, selected=""):
        self.options = list(options)
        self.configure(values=[label for _, label in self.options])
        if not self.options:
            self.set("")
            return
        index = next((i for i, (key, _) in enumerate(self.options) if key == selected), 0)
        self.current(index)

    def value(self):
        index = self.current()
        return self.options[index][0] if index >= 0 else ""


def choose_field(parent, label, row, options, selected=""):
    ttk.Label(parent, text=label).grid(row=row, column=0, sticky="w", padx=(0, 14), pady=6)
    control = Choice(parent, options, selected)
    control.grid(row=row, column=1, sticky="ew", pady=6)
    return control


def named_choices(items):
    return [(row[0], f"{row[1]}  ·  {row[0]}") for row in items]


def number(value, decimals=2):
    return "—" if value is None else f"{value:.{decimals}f}"


class Grid(ttk.Frame):
    def __init__(self, parent, headings, widths=None, height=10, multiple=False, numeric=()):
        super().__init__(parent, style="Card.TFrame", padding=1)
        self.values = []
        cols = tuple(f"c{i}" for i in range(len(headings)))
        self.tree = ttk.Treeview(self, columns=cols, show="headings", height=height,
                                 selectmode="extended" if multiple else "browse")
        for i, (col, heading) in enumerate(zip(cols, headings)):
            anchor = "e" if i in numeric else "w"
            self.tree.heading(col, text=heading, anchor=anchor)
            self.tree.column(col, width=widths[i] if widths else 112, minwidth=64, anchor=anchor, stretch=True)
        vertical = ttk.Scrollbar(self, orient="vertical", command=self.tree.yview)
        horizontal = ttk.Scrollbar(self, orient="horizontal", command=self.tree.xview)
        self.tree.configure(yscrollcommand=vertical.set, xscrollcommand=horizontal.set)
        self.tree.tag_configure("alternate", background="#f5f8fb")
        self.tree.grid(row=0, column=0, sticky="nsew")
        vertical.grid(row=0, column=1, sticky="ns")
        horizontal.grid(row=1, column=0, sticky="ew")
        self.columnconfigure(0, weight=1)
        self.rowconfigure(0, weight=1)

    def replace(self, values):
        self.values = list(values)
        old = self.tree.get_children()
        if old:
            self.tree.delete(*old)
        for i, row in enumerate(self.values):
            self.tree.insert("", "end", iid=str(i), values=row, tags=("alternate",) if i % 2 else ())

    def selected(self):
        return [self.values[int(item)] for item in self.tree.selection()]


class Dialog(tk.Toplevel):
    def __init__(self, parent, title, width=540):
        super().__init__(parent)
        self.title(title)
        self.transient(parent.winfo_toplevel())
        self.configure(background=SURFACE)
        self.minsize(width, 190)
        self.body = ttk.Frame(self, padding=22)
        self.body.pack(fill="both", expand=True)
        self.body.columnconfigure(1, weight=1)
        self.bind("<Escape>", lambda _event: self.destroy())
        self.grab_set()

    def actions(self, row, label, handler):
        frame = ttk.Frame(self.body)
        frame.grid(row=row, column=0, columnspan=2, sticky="e", pady=(18, 0))
        button(frame, "取消", self.destroy).pack(side="left", padx=(0, 8))
        button(frame, label, handler, True).pack(side="left")
