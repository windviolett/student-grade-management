import argparse
from pathlib import Path
import subprocess
import sys
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[3]
sys.path.insert(0, str(HERE / "build"))
import _sgm_desktop as bridge

from demo import DemoPreset, ROLE_LABELS, ROLES, restore_initial_demo
from management import page_accounts, page_records
from reports import page_analysis, page_audit, page_backups, page_grades, page_profile, page_summary
from widgets import (ACCENT, DISPLAY_SIZES, NAV, ROLE_NAMES, WHITE, Choice, Dialog, button,
                     configure_styles, field, set_display_size)

WORKBENCH_SECTIONS = {
    "admin": (
        ("基础档案", ("教师档案", "学生档案", "班级管理", "课程管理")),
        ("成绩与报表", ("成绩录入", "成绩分析")),
        ("账号与维护", ("账号管理", "操作日志", "备份与恢复")),
    ),
    "teacher": (
        ("本班资料", ("学生档案",)),
        ("成绩与报表", ("成绩录入", "成绩分析")),
        ("操作记录", ("操作日志",)),
    ),
    "student": (
        ("个人信息", ("个人资料", "登录记录")),
        ("成绩与名次", ("我的成绩",)),
    ),
}

MESSAGES = {
    "invalid username or password": "用户名或密码有误，请重新输入。",
    "invalid credentials": "用户名或密码有误，请重新输入。",
    "incorrect current password": "当前密码有误，请填写本次登录使用的密码。",
    "choose a different password": "请选择与当前密码不同的新密码。",
    "invalid account ID, username or initial password": "账号 ID、用户名或初始密码的格式有误。",
    "duplicate account ID or username": "该账号 ID 或用户名已被使用。",
    "account teacher does not exist": "该教师档案不存在，请重新选择。",
    "account student does not exist": "该学生档案不存在，请重新选择。",
    "invalid audit time interval or filter text": "日志筛选时间或文本格式有误。",
}


def legacy_console_running(directory):
    if not sys.platform.startswith("linux"):
        return False
    for process in Path("/proc").iterdir():
        if not process.name.isdecimal():
            continue
        try:
            process_name = (process / "comm").read_text().strip()
            if process_name not in {"sgm_app", "a_foundation_cl", "a_foundation_cli"}:
                continue
            arguments = (process / "cmdline").read_bytes().rstrip(b"\0").split(b"\0")
            if len(arguments) == 3 and arguments[1] == b"--data-dir":
                used_directory = Path(arguments[2].decode())
            else:
                used_directory = Path("data/live")
            if not used_directory.is_absolute():
                used_directory = (process / "cwd").resolve(strict=True) / used_directory
            if used_directory.resolve() == directory:
                return True
        except (OSError, UnicodeError, RuntimeError):
            continue
    return False


class Desktop:
    def __init__(self, root, data_dir, *, demo=False):
        self.root = root
        self.project = PROJECT
        self.data_dir = Path(data_dir).expanduser().resolve()
        self.demo = DemoPreset.load(self.data_dir) if demo else None
        self.database = None
        self.active = False
        self.role = ""
        self.student_id = ""
        self.username = ""
        self.notice = tk.StringVar(root)
        self.text_size = 13 if self.demo else 11
        self.root.title("成绩管理系统 · 答辩演示" if self.demo else "成绩管理系统")
        width = min(1280, max(960, self.root.winfo_screenwidth() - 80))
        height = min(820, max(640, self.root.winfo_screenheight() - 92))
        self.root.geometry(f"{width}x{height}")
        self.root.minsize(960, 620)
        configure_styles(root, self.text_size)
        self.root.bind("<F11>", self.toggle_fullscreen)
        self.root.bind("<Escape>", self.leave_fullscreen)
        self.root.protocol("WM_DELETE_WINDOW", self.close)
        self.open_data()

    def accounts(self, action, *args):
        return bridge.call(self.database, "account", action, args)

    def records(self, action, *args):
        return bridge.call(self.database, "records", action, args)

    def reports(self, action, *args):
        return bridge.call(self.database, "reports", action, args)

    def status(self, message):
        self.notice.set(message)
        bar = getattr(self, "status_bar", None)
        if bar is not None and bar.winfo_exists():
            if message:
                bar.pack(fill="x", pady=(9, 0))
            else:
                bar.pack_forget()

    def try_run(self, operation, parent=None):
        try:
            return operation()
        except (ValueError, RuntimeError, OSError) as error:
            message = MESSAGES.get(str(error), str(error))
            owner = parent if parent and parent.winfo_exists() else self.root
            messagebox.showerror("操作失败", message, parent=owner)
            return None

    def open_data(self, note=""):
        self.database = None
        self.active = False
        error = ""
        try:
            if legacy_console_running(self.data_dir):
                raise RuntimeError("当前数据仍在终端程序中打开。关闭原窗口后，点击「重新打开数据」。")
            self.database = bridge.open_database(str(self.data_dir))
        except (RuntimeError, OSError) as exception:
            error = str(exception)
        self.login_screen(error or note)

    def pick_directory(self):
        path = filedialog.askdirectory(parent=self.root, initialdir=self.data_dir.parent)
        if path:
            self.data_dir = Path(path).resolve()
            self.demo = None
            self.open_data()

    def clear_window(self):
        for child in self.root.winfo_children():
            child.destroy()

    def login_screen(self, note="", *, manual=False):
        self.active = False
        self.role = ""
        self.student_id = ""
        self.clear_window()
        self.status("")
        shell = ttk.Frame(self.root, padding=36)
        shell.pack(fill="both", expand=True)
        card = ttk.Frame(shell, style="Card.TFrame", padding=(34, 26))
        card.place(relx=0.5, rely=0.46, anchor="center", width=580)
        tk.Frame(card, background=ACCENT, height=4).pack(fill="x", pady=(0, 15))
        content = ttk.Frame(card, style="Card.TFrame")
        content.pack(fill="both")
        content.columnconfigure(1, weight=1)
        ttk.Label(content, text="成绩管理系统", style="CardTitle.TLabel").grid(
            row=0, column=0, columnspan=2, sticky="w", pady=(0, 5))
        first_use = self.database is not None and self.accounts("needs_admin")
        caption = "首次使用 · 创建管理员" if first_use else "使用学校账号登录"
        if self.demo and not first_use and not manual:
            caption = "选择账号登录"
        if self.database is None:
            caption = "打开数据目录"
        ttk.Label(content, text=caption, style="CardMuted.TLabel").grid(
            row=1, column=0, columnspan=2, sticky="w", pady=(0, 10))
        if note:
            ttk.Label(content, text=note, style="CardMuted.TLabel", wraplength=446, justify="left").grid(
                row=2, column=0, columnspan=2, sticky="w", pady=(0, 8))

        if self.demo and self.database is not None and not first_use and not manual:
            self.demo_menu(content)
            return
        if self.database is None:
            button(content, "重新打开数据", self.open_data, True).grid(row=6, column=1, sticky="e", pady=(12, 10))
        else:
            username = field(content, "用户名", 3)
            password = field(content, "初始密码" if first_use else "密码", 4, secret=True)
            repeated = field(content, "确认初始密码", 5, secret=True) if first_use else None

            def submit():
                entered_user = username.get().strip()
                entered_password = password.get()
                if not entered_user or not entered_password:
                    raise ValueError("请填写用户名和密码。")
                if first_use:
                    if entered_password != repeated.get():
                        raise ValueError("两次输入的密码不同。")
                    self.accounts("initialize", entered_user, entered_password)
                    self.login_screen("管理员已创建。请登录并完成首次改密。")
                else:
                    account = self.accounts("login", entered_user, entered_password)
                    password.set("")
                    self.signed_in(account)

            button(content, "创建管理员" if first_use else "登录", lambda: self.try_run(submit), True).grid(
                row=6, column=1, sticky="e", pady=(12, 10))
            entries = [child for child in content.winfo_children() if isinstance(child, ttk.Entry)]
            for entry in entries:
                entry.bind("<Return>", lambda _event: self.try_run(submit))
            if entries:
                entries[0].focus_set()

        ttk.Label(content, text=f"数据目录  {self.data_dir}", style="CardMuted.TLabel", wraplength=350).grid(
            row=7, column=0, columnspan=2, sticky="w", pady=(8, 5))
        if not self.demo:
            button(content, "切换数据目录", self.pick_directory).grid(row=8, column=0, sticky="w", pady=(3, 0))
        elif manual:
            button(content, "返回快捷登录", self.login_screen).grid(row=8, column=0, sticky="w", pady=(3, 0))

    def demo_menu(self, content):
        strip = ttk.Frame(content, style="Card.TFrame")
        strip.grid(row=3, column=0, columnspan=2, sticky="ew", pady=(10, 20))
        for col, role in enumerate(ROLES):
            strip.columnconfigure(col, weight=1)
            ttk.Button(strip, text=ROLE_LABELS[role], style="DemoRole.TButton",
                command=lambda role=role: self.try_run(lambda: self.demo_sign_in(role))).grid(
                    row=0, column=col, sticky="ew", padx=(0, 7) if col < 2 else 0)
        actions = ttk.Frame(content, style="Card.TFrame")
        actions.grid(row=4, column=0, columnspan=2, sticky="ew")
        button(actions, "使用用户名登录", lambda: self.login_screen(manual=True)).pack(side="left")
        button(actions, "还原演示数据", lambda: self.try_run(self.reset_demo)).pack(side="right")

    def demo_sign_in(self, role):
        if self.active and self.role == role:
            return
        try:
            account = self.accounts("login", *self.demo.accounts[role])
        except RuntimeError:
            self.login_screen("请选择演示身份重新登录。")
            raise
        self.signed_in(account)

    def reset_demo(self):
        if self.active or not self.demo:
            return
        if not messagebox.askyesno("还原演示数据", "恢复答辩样例的初始档案、账号和成绩？", parent=self.root):
            return
        message = "演示数据已恢复，可以开始下一轮。"
        try:
            self.accounts("login", *self.demo.accounts["admin"])
        except RuntimeError as error:
            if str(error) != "invalid username or password":
                raise
            if legacy_console_running(self.data_dir):
                raise RuntimeError("请先关闭正在使用此演示库的终端程序。") from error
            self.database = None
            note = ""
            try:
                restore_initial_demo(self.data_dir)
                note = message
            finally:
                self.open_data(note)
            return
        try:
            self.reports("restore", str(self.demo.baseline))
        except RuntimeError:
            self.accounts("logout")
            raise
        self.login_screen(message)

    def signed_in(self, account):
        self.active = True
        self.account_id, self.username, self.role, _, changing, self.student_id, _ = account
        if changing:
            self.clear_window()
            frame = ttk.Frame(self.root, padding=36)
            frame.pack(expand=True)
            ttk.Label(frame, text="请完成首次改密", style="Title.TLabel").pack(anchor="w")
            ttk.Label(frame, text=f"已登录 {self.username} · {ROLE_NAMES[self.role]}",
                      style="Subtitle.TLabel").pack(anchor="w", pady=(7, 16))
            button(frame, "修改密码", self.password_dialog, True).pack(side="left")
            button(frame, "退出登录", self.logout).pack(side="left", padx=8)
            self.password_dialog()
            return
        self.workspace()

    def password_dialog(self):
        dialog = Dialog(self.root, "修改密码")
        current = field(dialog.body, "当前登录密码", 0, secret=True)
        password = field(dialog.body, "新密码（8–64 字节）", 1, secret=True)
        repeat = field(dialog.body, "确认新密码", 2, secret=True)

        def save():
            if password.get() != repeat.get():
                raise ValueError("两次输入的新密码不同。")
            self.accounts("change_password", current.get(), password.get())
            dialog.destroy()
            self.login_screen("密码已更新，请使用新密码登录。", manual=bool(self.demo))

        dialog.actions(3, "保存新密码", lambda: self.try_run(save, dialog))

    def workspace(self):
        self.clear_window()
        sidebar = tk.Frame(self.root, width=198, bg=NAV, padx=13, pady=19)
        sidebar.pack(side="left", fill="y")
        sidebar.pack_propagate(False)
        tk.Label(sidebar, text="成绩管理", font="SgmValueFont", bg=NAV, fg=WHITE, anchor="w").pack(fill="x", padx=10)
        tk.Label(sidebar, text=ROLE_NAMES[self.role], font="TkDefaultFont", bg=NAV, fg="#b1cbdb", anchor="w").pack(
            fill="x", padx=10, pady=(4, 19))
        main = ttk.Frame(self.root, padding=(23, 15, 23, 10))
        main.pack(side="left", fill="both", expand=True)
        top = ttk.Frame(main, style="Card.TFrame", padding=(13, 9))
        top.pack(fill="x", pady=(0, 13))
        ttk.Label(top, text=f"{self.username}  ·  {self.account_id}", style="CardMuted.TLabel").pack(side="left")
        ttk.Button(top, text="退出登录", width=0, command=self.logout).pack(side="right")
        ttk.Button(top, text="修改密码", width=0, command=self.password_dialog).pack(side="right", padx=6)
        if self.demo:
            switch = ttk.Menubutton(top, text="切换身份", direction="below", width=0)
            switch.pack(side="right", padx=(6, 0))
            choices = tk.Menu(switch, tearoff=False, font="TkMenuFont")
            for role in ROLES:
                choices.add_command(label=ROLE_LABELS[role],
                                    command=lambda role=role: self.try_run(lambda: self.demo_sign_in(role)),
                                    state="disabled" if self.role == role else "normal")
            choices.add_separator()
            choices.add_command(label="使用用户名登录", command=lambda: self.logout(manual=True))
            switch.configure(menu=choices)
        label = "退出全屏" if self.root.attributes("-fullscreen") else "全屏"
        self.fullscreen_button = ttk.Button(top, text=label, width=0, command=self.toggle_fullscreen)
        self.fullscreen_button.pack(side="right", padx=(7, 0))
        size = Choice(top, DISPLAY_SIZES, str(self.text_size), width=5)
        size.pack(side="right")
        ttk.Label(top, text="字号", style="CardMuted.TLabel").pack(side="right", padx=(9, 6))
        size.bind("<<ComboboxSelected>>", lambda _event: self.change_font_size(size.value()))
        self.content = ttk.Frame(main)
        self.content.pack(fill="both", expand=True, pady=(15, 0))
        self.status_bar = ttk.Label(main, textvariable=self.notice, style="Status.TLabel")
        if self.role == "admin":
            pages = [
                ("教师档案", lambda: page_records(self, "teachers")),
                ("班级管理", lambda: page_records(self, "classes")),
                ("课程管理", lambda: page_records(self, "courses")),
                ("学生档案", lambda: page_records(self, "students")),
                ("账号管理", lambda: page_accounts(self)),
                ("成绩录入", lambda: page_grades(self)),
                ("成绩分析", lambda: page_analysis(self)),
                ("操作日志", lambda: page_audit(self)),
                ("备份与恢复", lambda: page_backups(self)),
            ]
        elif self.role == "teacher":
            pages = [("成绩录入", lambda: page_grades(self)), ("学生档案", lambda: page_records(self, "students")),
                     ("成绩分析", lambda: page_analysis(self)), ("操作日志", lambda: page_audit(self))]
        else:
            pages = [("我的成绩", lambda: page_summary(self)), ("个人资料", lambda: page_profile(self)),
                     ("登录记录", lambda: page_audit(self))]
        navigation = {}

        def select(label, page):
            for name, item in navigation.items():
                item.configure(style="NavActive.TButton" if name == label else "Nav.TButton")
            self.status("")
            self.try_run(page)

        actions = dict(pages)
        pages.insert(0, ("工作台", lambda: self.workbench(actions, select)))
        for label, page in pages:
            item = ttk.Button(sidebar, text=label, style="Nav.TButton",
                              command=lambda label=label, page=page: select(label, page))
            item.pack(fill="x", pady=2)
            navigation[label] = item
        select(*pages[0])

    def workbench(self, actions, select):
        body = self.page("工作台")
        for column, (group, labels) in enumerate(WORKBENCH_SECTIONS[self.role]):
            panel = ttk.Frame(body, style="Card.TFrame", padding=(16, 14))
            panel.grid(row=0, column=column, sticky="nsew", padx=(0, 10))
            body.columnconfigure(column, weight=1, uniform="workbench")
            ttk.Label(panel, text=group, style="CardSection.TLabel").pack(anchor="w", pady=(1, 12))
            for label in labels:
                ttk.Button(panel, text=label, style="Workspace.TButton",
                           command=lambda label=label: select(label, actions[label])).pack(fill="x", pady=(0, 7))

    def change_font_size(self, size):
        self.text_size = int(size)
        set_display_size(self.root, self.text_size)

    def set_fullscreen(self, enabled):
        self.root.attributes("-fullscreen", enabled)
        button_widget = getattr(self, "fullscreen_button", None)
        if button_widget is not None and button_widget.winfo_exists():
            button_widget.configure(text="退出全屏" if enabled else "全屏")

    def toggle_fullscreen(self, _event=None):
        self.set_fullscreen(not self.root.attributes("-fullscreen"))
        return "break"

    def leave_fullscreen(self, _event=None):
        if self.root.attributes("-fullscreen"):
            self.set_fullscreen(False)

    def page(self, title, summary=""):
        for child in self.content.winfo_children():
            child.destroy()
        heading = ttk.Frame(self.content)
        heading.pack(fill="x", pady=(0, 4))
        tk.Frame(heading, background=ACCENT, width=4).pack(side="left", fill="y", padx=(0, 11), pady=3)
        ttk.Label(heading, text=title, style="Title.TLabel").pack(side="left")
        if summary:
            ttk.Label(self.content, text=summary, style="Subtitle.TLabel").pack(anchor="w", pady=(0, 7))
        body = ttk.Frame(self.content)
        body.pack(fill="both", expand=True, pady=(8, 0))
        return body

    def files_saved(self, paths, parent=None):
        if not paths:
            self.status("没有生成文件")
            return
        self.status(f"已保存 {len(paths)} 个文件")
        message = "\n".join(str(path) for path in paths)
        owner = parent or self.root
        directory = str(Path(paths[0]).parent)
        if messagebox.askyesno("保存完成", message + "\n\n打开所在目录？", parent=owner):
            if sys.platform.startswith("linux") and Path("/mnt/wslg").exists():
                windows_path = subprocess.check_output(["wslpath", "-w", directory], text=True).strip()
                subprocess.Popen(["explorer.exe", windows_path])
            else:
                subprocess.Popen(["xdg-open", directory])

    def logout(self, *, manual=False):
        try:
            if self.active:
                self.accounts("logout")
        except RuntimeError as error:
            messagebox.showerror("退出登录", str(error), parent=self.root)
        self.login_screen(manual=manual)

    def close(self):
        if self.active:
            try:
                self.accounts("logout")
            except RuntimeError:
                pass
        self.database = None
        self.root.destroy()


def main():
    parser = argparse.ArgumentParser(description="成绩管理桌面程序")
    parser.add_argument("--data-dir", type=Path, default=PROJECT / "data/live")
    parser.add_argument("--demo", action="store_true", help="打开预先准备的答辩演示数据")
    options = parser.parse_args()
    root = tk.Tk()
    Desktop(root, options.data_dir, demo=options.demo)
    root.mainloop()


if __name__ == "__main__":
    main()
