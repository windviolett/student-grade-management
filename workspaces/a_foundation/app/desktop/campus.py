"""Small, resolution-independent drawings for the Tk login and navigation views."""

import tkinter as tk
from tkinter import ttk

from widgets import ACCENT, GOLD, INK, LINE, MUTED, NAV, NAV_SELECTED, WHITE


def book(canvas, x, y, scale=1):
    def page(*points, color):
        vertices = [origin + n * scale for n, origin in zip(points, (x, y) * (len(points) // 2))]
        canvas.create_polygon(*vertices, fill=color)

    page(0, 6, 12, 9, 16, 13, 20, 9, 32, 6, 32, 25, 21, 27, 16, 30, 11, 27, 0, 25, color=GOLD)
    page(2, 3, 14, 6, 16, 10, 20, 6, 30, 3, 30, 23, 19, 25, 16, 28, 13, 25, 2, 23, color=NAV)
    page(4, 1, 12, 3, 15, 6, 15, 24, 11, 21, 4, 20, color=WHITE)
    page(17, 6, 20, 3, 28, 1, 28, 20, 21, 21, 17, 24, color=WHITE)


def campus(parent):
    canvas = tk.Canvas(parent, background=NAV, highlightthickness=0)
    canvas.bind("<Configure>", lambda event: draw_campus(canvas, event.width, event.height))
    return canvas


def draw_campus(canvas, width, height):
    canvas.delete("all")
    if width < 180 or height < 240:
        return
    scale = min(width / 600, height / 675)
    center = width / 2
    ground = height - 64 * scale
    blue, light, shade = "#50769b", "#83a7c7", "#385b80"
    brick = "#203e61"

    def coords(*points):
        return [center + value * scale if i % 2 == 0 else ground - value * scale
                for i, value in enumerate(points)]

    def line(*points, color=blue, weight=1):
        canvas.create_line(*coords(*points), fill=color, width=max(1, weight * scale), joinstyle="round")

    def block(left, bottom, right, top, fill=brick, edge=blue):
        canvas.create_rectangle(*coords(left, top, right, bottom), fill=fill, outline=edge)

    def roof(*points, fill=shade):
        canvas.create_polygon(*coords(*points), fill=fill, outline=light)

    def window(x, y, w, h, lit=False):
        block(x - w, y, x + w, y + h, "#c5af83" if lit else NAV, blue)
        line(x, y, x, y + h, color=shade)
        line(x - w, y + h * .62, x + w, y + h * .62, color=shade)
        line(x - w - 2, y - 2, x + w + 2, y - 2, color=light)

    # The long wings meet a clock tower above the central entrance.
    for side in (-1, 1):
        roof(side * 68, 130, side * 87, 157, side * 303, 157, side * 337, 130)
        block(side * 70, 0, side * 336, 130)
        for y in (8, 13, 61, 65, 123, 129, 134):
            line(side * 70, y, side * 336, y, color=light if y in (13, 134) else blue)
        for bay in range(8):
            x = side * (100 + bay * 32)
            window(x, 23, 7, 29, bay in ((1, 5) if side == 1 else (2, 4)))
            window(x, 76, 7, 34, bay in ((2, 3) if side == 1 else (0, 6)))
            line(x + side * 16, 14, x + side * 16, 122, color=shade)
        block(side * 184, 0, side * 244, 153)
        roof(side * 177, 152, side * 214, 180, side * 251, 152)
        for y in (144, 150, 9, 66):
            line(side * 182, y, side * 246, y, color=light)
        for bay in (199, 214, 229):
            window(side * bay, 78, 4, 47, bay == 214)
            window(side * bay, 20, 4, 33)
        for y in (179, 194, 267):
            line(side * 109, y, side * 185, y, color=shade)
        line(side * 135, 267, side * 193, 292, side * 236, 267, color=shade)
        line(side * 193, 292, side * 254, 314, side * 324, 262, color=shade)
        line(side * 75, 238, side * 122, 258, side * 192, 230, side * 290, 258, side * 340, 235, color=shade)
    block(-42, 128, 42, 251)
    for y in (187, 191, 243, 249, 254):
        line(-47, y, 47, y, color=light)
    for x in (-34, -30, 30, 34):
        line(x, 163, x, 242)
    canvas.create_oval(*coords(-20, 237, 20, 197), outline=light, fill=NAV, width=2)
    canvas.create_oval(*coords(-16, 233, 16, 201), outline=GOLD)
    line(-9, 223, 0, 217, 8, 227, color=GOLD, weight=2)
    block(-30, 255, 30, 285)
    for x in (-18, -6, 6, 18):
        window(x, 259, 3, 21)
    roof(-40, 285, -24, 297, 0, 332, 24, 297, 40, 285)
    line(-11, 286, 0, 332, 11, 286, color=light)
    line(0, 332, 0, 356, color=GOLD)
    canvas.create_oval(*coords(-2, 358, 2, 354), fill=GOLD, outline=GOLD)
    block(-82, 0, 82, 144)
    roof(-94, 144, 0, 192, 94, 144, fill=brick)
    line(-72, 148, 0, 184, 72, 148, -72, 148, color=light)
    for y in (6, 12, 129, 135, 141):
        line(-85, y, 85, y, color=light)
    for x in (-67, -40, -13, 13, 40, 67):
        block(x - 4, 18, x + 4, 123, shade, light)
        block(x - 7, 122, x + 7, 128, blue, light)
        block(x - 7, 13, x + 7, 20, blue, light)
    for x in (-54, -27, 0, 27, 54):
        window(x, 24, 6, 48)
        window(x, 82, 6, 31, x in (-27, 27))
    for step in range(4):
        half = 86 + 4 * step
        line(-half, 10 - step * 4, half, 10 - step * 4, color=light)
    line(-640, 0, -99, 0, color=light)
    line(99, 0, 640, 0, color=light)
    for x, length, y in ((-235, 80, -11), (-80, 130, -18), (98, 66, -11), (160, 126, -22)):
        line(x, y, x + length, y, color=shade)
    top = max(52, (ground - 356 * scale) * .45)
    book(canvas, center - 16 * 1.45, top - 55, 1.45)
    canvas.create_text(center, top + 36, text="学生成绩管理系统", font="SgmBrandFont", fill=WHITE)


def glyph(canvas, name, x, y, ink):
    def line(*points):
        canvas.create_line(*(n + (x if i % 2 == 0 else y) for i, n in enumerate(points)),
                           fill=ink, width=1.7, capstyle="round", joinstyle="round")

    def box(left, top, right, bottom):
        canvas.create_rectangle(x + left, y + top, x + right, y + bottom, outline=ink, width=1.5)

    if name in ("学生档案", "student", "我的成绩"):
        line(1, 7, 10, 3, 19, 7, 10, 11, 1, 7)
        line(5, 9, 5, 14, 10, 16, 15, 14, 15, 9)
        line(19, 7, 19, 13)
    elif name == "课程管理":
        box(4, 3, 17, 17)
        line(7, 3, 7, 17)
        line(10, 7, 14, 7)
    elif name in ("教师档案", "teacher"):
        line(10, 5, 6, 3, 2, 3, 2, 15, 6, 15, 10, 17, 14, 15, 18, 15, 18, 3, 14, 3, 10, 5, 10, 17)
    elif name in ("admin", "账号管理"):
        line(10, 2, 18, 5, 17, 12, 14, 16, 10, 19, 6, 16, 3, 12, 2, 5, 10, 2)
        line(7, 10, 9, 12, 13, 8)
    elif name == "班级管理":
        for i in (3, 12):
            for j in (3, 12):
                box(i, j, i + 5, j + 5)
    elif name == "成绩录入":
        line(11, 4, 3, 4, 3, 17, 16, 17, 16, 11)
        line(8, 13, 9, 10, 16, 3, 18, 5, 11, 12, 8, 13)
    elif name == "成绩分析":
        line(3, 3, 3, 17, 18, 17)
        for dx, top in ((7, 11), (11, 6), (15, 9)):
            line(dx, top, dx, 14)
    elif name in ("操作日志", "登录记录"):
        canvas.create_oval(x + 2, y + 2, x + 18, y + 18, outline=ink, width=1.6)
        line(10, 5, 10, 10, 14, 12)
    elif name == "备份与恢复":
        box(2, 4, 18, 9)
        box(2, 12, 18, 17)
        line(5, 6, 6, 6)
        line(5, 14, 6, 14)
    elif name == "个人资料":
        canvas.create_oval(x + 6, y + 2, x + 14, y + 10, outline=ink, width=1.6)
        line(3, 18, 4, 15, 7, 13, 13, 13, 16, 15, 17, 18)


class NavigationButton(ttk.Button):
    def __init__(self, parent, label, command):
        super().__init__(parent, text=label, style="Nav.TButton", cursor="hand2", command=command)
        self.icon = tk.Canvas(self, width=22, height=22, bg=NAV, highlightthickness=0)
        self.icon.place(x=12, rely=.5, anchor="w")
        glyph(self.icon, label, 1, 1, "#d2e0f1")
        self.icon.bind("<Button-1>", lambda _: self.invoke())
        self.bind("<Enter>", lambda _: self.icon.configure(bg="#213f62" if not self.selected else NAV_SELECTED))
        self.bind("<Leave>", lambda _: self.icon.configure(bg=NAV_SELECTED if self.selected else NAV))
        self.selected = False

    def activate(self, active):
        self.selected = active
        self.configure(style="NavActive.TButton" if active else "Nav.TButton")
        self.icon.configure(bg=NAV_SELECTED if active else NAV)


class RoleButton(tk.Canvas):
    def __init__(self, parent, role, label, username, command):
        super().__init__(parent, width=1, height=70, background=WHITE, takefocus=True,
                         highlightthickness=1, highlightbackground=LINE, highlightcolor=ACCENT, cursor="hand2")
        self.command = command
        glyph(self, role, 22, 25, ACCENT)
        self.create_text(60, 35, text=label, anchor="w", fill=INK, font="SgmSectionFont")
        self.login = self.create_text(0, 35, text=username, anchor="e", fill=MUTED, font="TkDefaultFont")
        self.arrow = self.create_line(0, 0, 0, 0, fill=ACCENT, width=2)
        self.bind("<Configure>", self.arrange)
        self.bind("<Enter>", lambda _: self.configure(bg="#f4f8fd", highlightbackground="#9eb8d9"))
        self.bind("<Leave>", lambda _: self.configure(bg=WHITE, highlightbackground=LINE))
        self.bind("<ButtonRelease-1>", self.select)
        self.bind("<Return>", self.select)
        self.bind("<space>", self.select)

    def arrange(self, event):
        x = event.width - 29
        self.coords(self.login, x - 18, 35)
        self.coords(self.arrow, x, 29, x + 6, 35, x, 41)

    def select(self, event):
        if event.type == tk.EventType.ButtonRelease and not (0 <= event.x < self.winfo_width()
                                                             and 0 <= event.y < self.winfo_height()):
            return
        self.command()
