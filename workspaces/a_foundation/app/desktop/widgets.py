import tkinter as tk
from tkinter import font, ttk

INK = "#172c45"
MUTED = "#586c82"
SURFACE = "#f5f7fb"
WHITE = "#ffffff"
LINE = "#dce3ec"
ACCENT = "#235aa4"
PALE = "#e7f0fd"
NAV = "#162f50"
NAV_SELECTED = "#294e79"
GOLD = "#edc986"
ROLE_NAMES = {"admin": "管理员", "teacher": "教师", "student": "学生"}
DISPLAY_SIZES = [(10, "紧凑"), (11, "标准"), (13, "投屏")]

# 把字号和显示尺寸的设置集中应用到当前窗口。
def set_display_size(root, size):
    family = "Noto Sans CJK SC" if "Noto Sans CJK SC" in font.families(root) else "Microsoft YaHei UI"
    fonts = {
        "TkDefaultFont": (size, "normal"),
        "TkTextFont": (size, "normal"),
        "TkMenuFont": (size, "normal"),
        "TkHeadingFont": (size, "bold"),
        "SgmTitleFont": (size + 7, "bold"),
        "SgmValueFont": (size + 6, "bold"),
        "SgmSectionFont": (size + 2, "bold"),
        "SgmCaptionFont": (size - 1, "normal"),
        "SgmBrandFont": (size + 12, "bold"),
    }
    existing = set(font.names(root))
    for name, (points, weight) in fonts.items():
        if name not in existing:
            root.tk.call("font", "create", name)
        font.nametofont(name, root=root).configure(family=family, size=points, weight=weight)
    row_height = font.nametofont("TkDefaultFont", root=root).metrics("linespace") + 20
    ttk.Style(root).configure("Treeview", rowheight=row_height)


def configure_styles(root, size=11):
    root.configure(background=SURFACE)
    style = ttk.Style(root)
    style.theme_use("clam")
    set_display_size(root, size)
    root.option_add("*TCombobox*Listbox.font", "TkDefaultFont")
    root.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
    root.option_add("*TCombobox*Listbox.selectForeground", WHITE)
    style.configure(".", font="TkDefaultFont", background=SURFACE, foreground=INK, focuscolor=ACCENT)
    style.configure("TLabel", background=SURFACE, foreground=INK)
    style.configure("TFrame", background=SURFACE)
    style.configure("Subtitle.TLabel", foreground=MUTED)
    style.configure("Title.TLabel", font="SgmTitleFont")
    style.configure("Card.TFrame", background=WHITE)
    style.configure("Card.TLabel", background=WHITE, foreground=INK)
    style.configure("CardTitle.TLabel", background=WHITE, foreground=INK, font="SgmTitleFont")
    style.configure("CardSection.TLabel", background=WHITE, foreground=INK, font="SgmSectionFont")
    style.configure("CardValue.TLabel", background=WHITE, foreground=ACCENT, font="SgmValueFont")
    style.configure("CardMuted.TLabel", background=WHITE, foreground=MUTED)
    style.configure("Status.TLabel", foreground=MUTED, font="SgmCaptionFont")
    style.configure("TEntry", padding=(9, 7), fieldbackground=WHITE, bordercolor=LINE,
                    lightcolor=WHITE, darkcolor=WHITE)
    style.map("TEntry", bordercolor=[("focus", ACCENT)], fieldbackground=[("readonly", "#f1f4f8")])
    style.configure("TCombobox", padding=(8, 7), arrowsize=13, fieldbackground=WHITE, background=WHITE,
                    bordercolor=LINE, arrowcolor=MUTED, lightcolor=WHITE, darkcolor=WHITE)
    style.map("TCombobox", fieldbackground=[("readonly", WHITE)], background=[("readonly", WHITE)],
              bordercolor=[("focus", ACCENT), ("active", "#91abc6")],
              selectbackground=[("readonly", WHITE)], selectforeground=[("readonly", INK)],
              foreground=[("readonly", INK)])
    style.configure("TButton", width=-4, padding=(16, 7), background=WHITE, bordercolor=LINE, anchor="center",
                    lightcolor=WHITE, darkcolor=WHITE, relief="flat")
    style.map("TButton", background=[("pressed", "#dfeaf8"), ("active", PALE)],
              foreground=[("disabled", "#8997aa"), ("active", ACCENT)],
              bordercolor=[("active", "#b2c6de")])
    style.configure("Primary.TButton", foreground=WHITE, background=ACCENT, bordercolor=ACCENT,
                    lightcolor=ACCENT, darkcolor=ACCENT, focuscolor=WHITE)
    style.map("Primary.TButton", background=[("disabled", "#94aac6"), ("active", "#174783")],
              foreground=[("disabled", "#f2f6fa"), ("active", WHITE)], bordercolor=[("active", "#174783")])
    style.configure("Link.TButton", foreground=ACCENT, padding=(4, 6), borderwidth=0)
    style.configure("Quiet.TButton", foreground=MUTED, padding=(6, 6), borderwidth=0)
    style.configure("TMenubutton", width=0, padding=(10, 6), foreground=INK, arrowsize=8, background=WHITE,
                    arrowcolor=MUTED, borderwidth=0, relief="flat", lightcolor=WHITE, darkcolor=WHITE)
    style.map("TMenubutton", background=[("active", PALE)], foreground=[("active", ACCENT)])
    style.configure("Nav.TButton", padding=(42, 7, 8, 7), anchor="w", background=NAV, borderwidth=0,
                    foreground="#d9e4f1", focuscolor="#b6ceec")
    style.map("Nav.TButton", background=[("active", "#213f62")], foreground=[("active", WHITE)])
    style.configure("NavActive.TButton", padding=(42, 7, 8, 7), anchor="w", background=NAV_SELECTED,
                    borderwidth=0, foreground=WHITE, font="TkHeadingFont", focuscolor="#b6ceec")
    style.map("NavActive.TButton", background=[("active", NAV_SELECTED)], foreground=[("active", WHITE)])
    style.configure("Treeview", fieldbackground=WHITE, background=WHITE, borderwidth=0,
                    foreground=INK, font="TkDefaultFont")
    style.map("Treeview", background=[("selected", "#dceafa")], foreground=[("selected", "#113e74")])
    style.layout("Treeview", [("Treeview.treearea", {"sticky": "nswe"})])
    style.layout("Treeview.Heading", [
        ("Treeheading.cell", {"sticky": "nswe"}),
        ("Treeheading.padding", {"sticky": "nswe", "children": [
            ("Treeheading.text", {"sticky": "nswe"})]})])
    style.configure("Treeview.Heading", padding=(0, 11), background="#e9eff7",
                    foreground="#3e526c", font="TkHeadingFont", relief="flat", borderwidth=0)
    style.configure("TScrollbar", width=11, arrowsize=12, background="#cdd8e6", troughcolor="#f1f4f9",
                    bordercolor=WHITE, lightcolor="#cdd8e6", darkcolor="#cdd8e6")


def button(parent, label, command, primary=False):
    return ttk.Button(parent, text=label, command=command, cursor="hand2",
                      style="Primary.TButton" if primary else "TButton")


def link(parent, label, command, *, quiet=False):
    return ttk.Button(parent, text=label, command=command, cursor="hand2",
                      style="Quiet.TButton" if quiet else "Link.TButton")


def toolbar(parent):
    frame = ttk.Frame(parent)
    frame.pack(fill="x", pady=(0, 16))
    return frame


def panel(parent):
    border = tk.Frame(parent, background=LINE, padx=1, pady=1)
    content = ttk.Frame(border, style="Card.TFrame")
    content.pack(fill="both", expand=True)
    return border, content


def field(parent, label, row, value="", *, secret=False, locked=False):
    ttk.Label(parent, text=label, style="Card.TLabel" if parent.cget("style") == "Card.TFrame" else "TLabel").grid(row=row, column=0, sticky="w", padx=(0, 14), pady=6)
    variable = tk.StringVar(parent, value=value)
    entry = ttk.Entry(parent, textvariable=variable, show="•" if secret else "")
    entry.variable = variable  # 让输入框持有变量引用，避免只读字段的文字随局部变量释放而消失。
    entry.grid(row=row, column=1, sticky="ew", pady=6)
    if locked:
        entry.state(["readonly"])
    return variable

# 下拉框显示名称，取值时返回对应编号，避免同名记录混淆。
class Choice(ttk.Combobox):
    def __init__(self, parent, options, selected="", width=20):
        super().__init__(parent, state="readonly", width=width, cursor="hand2", exportselection=False)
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


class AutoScrollbar(ttk.Scrollbar):
    def set(self, first, last):
        if float(first) <= 0 and float(last) >= 1:
            self.grid_remove()
        else:
            self.grid()
        super().set(first, last)

# 表格分别保存原始数据和排版后的内容，后续编辑使用原值。
class Grid(tk.Frame):
    def __init__(self, parent, headings, widths=None, height=10, multiple=False, numeric=()):
        super().__init__(parent, bg=LINE, padx=1, pady=1)
        self.values = []
        self.numeric = numeric
        self.columns = tuple(f"c{i}" for i in range(len(headings)))
        self.tree = ttk.Treeview(self, columns=self.columns, show="headings", height=height,
                                 selectmode="extended" if multiple else "browse")
        for i, (col, heading) in enumerate(zip(self.columns, headings)):
            anchor = "e" if i in numeric else "w"
            self.tree.heading(col, text=self.padded(i, heading), anchor=anchor)
            self.tree.column(col, width=widths[i] if widths else 105, minwidth=64, anchor=anchor)
        vertical = AutoScrollbar(self, orient="vertical", command=self.tree.yview)
        horizontal = AutoScrollbar(self, orient="horizontal", command=self.tree.xview)
        self.tree.configure(yscrollcommand=vertical.set, xscrollcommand=horizontal.set)
        self.tree.tag_configure("alternate", background="#f6f9fc")
        self.tree.grid(row=0, column=0, sticky="nsew")
        vertical.grid(row=0, column=1, sticky="ns")
        horizontal.grid(row=1, column=0, sticky="ew")
        self.columnconfigure(0, weight=1)
        self.rowconfigure(0, weight=1)

    def padded(self, index, value):
        return f"{value}　" if index in self.numeric else f"　{value}"
    # 用行下标关联界面和数据，刷新时两边一起重建。
    def replace(self, values):
        self.values = list(values)
        old = self.tree.get_children()
        if old:
            self.tree.delete(*old)
        for i, row in enumerate(self.values):
            cells = [self.padded(col, value) for col, value in enumerate(row)]
            self.tree.insert("", "end", iid=str(i), values=cells, tags=("alternate",) if i % 2 else ())

    def selected(self):
        return [self.values[int(item)] for item in self.tree.selection()]

    def on_open(self, command):
        def activate(event):
            if event.type == tk.EventType.ButtonPress:
                item = self.tree.identify_row(event.y)
                if not item:
                    return
                self.tree.selection_set(item)
            if self.tree.selection():
                command()
            return "break"

        self.tree.bind("<Double-1>", activate)
        self.tree.bind("<Return>", activate)

# 统一弹窗的父窗口、正文布局和操作按钮。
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
        self.after_idle(self.center)

    def center(self):
        self.update_idletasks()
        if not self.winfo_exists():
            return
        parent = self.master.winfo_toplevel()
        width = max(self.minsize()[0], self.winfo_reqwidth())
        height = max(self.minsize()[1], self.winfo_reqheight())
        x = parent.winfo_rootx() + (parent.winfo_width() - width) // 2
        y = parent.winfo_rooty() + (parent.winfo_height() - height) // 2
        self.geometry(f"+{max(0, x)}+{max(0, y)}")

    def actions(self, row, label, handler):
        frame = ttk.Frame(self.body)
        frame.grid(row=row, column=0, columnspan=2, sticky="e", pady=(18, 0))
        button(frame, "取消", self.destroy).pack(side="left", padx=(0, 8))
        button(frame, label, handler, True).pack(side="left")
