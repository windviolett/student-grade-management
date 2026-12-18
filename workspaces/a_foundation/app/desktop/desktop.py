import argparse
import os
from pathlib import Path
import subprocess
import sys
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[3]
if sys.platform == "win32":
    import windows_bridge as bridge
    from windows_bridge import restore_initial_demo
else:
    sys.path.insert(0, str(HERE / "build"))
    import _sgm_desktop as bridge
    from demo import restore_initial_demo

from demo import DemoPreset, ROLE_LABELS, ROLES
from campus import NavigationButton, RoleButton, book, campus
from management import page_accounts, page_records
from reports import page_analysis, page_audit, page_backups, page_grades, page_profile, page_summary
from widgets import (ACCENT, DISPLAY_SIZES, INK, LINE, NAV, ROLE_NAMES, WHITE,
                     Dialog, button, configure_styles, field, link, set_display_size)

MESSAGES = {
    "operation is outside this account's permissions": "当前账号没有此项操作权限。",
    "change the initial password first": "请先修改初始密码。",
    "cannot disable the current account": "当前登录的账号不能被禁用。",
    "cannot delete the current account": "当前登录的账号不能被删除。",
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

# 兼容旧版终端程序，结合进程工作目录判断它是否正在使用同一个数据目录。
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

# 主窗口持有一个数据库连接，页面切换时复用当前登录身份。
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
        self.page_title = tk.StringVar(root)
        self.text_size = 13 if self.demo else 11
        self.size_option = tk.IntVar(root, value=self.text_size)
        self.root.title("学生成绩管理系统 · 演示" if self.demo else "学生成绩管理系统")
        width = min(1280, max(960, self.root.winfo_screenwidth() - 80))
        height = min(820, max(640, self.root.winfo_screenheight() - 92))
        self.root.geometry(f"{width}x{height}")
        self.root.minsize(960, 620)
        configure_styles(root, self.text_size)
        self.root.bind("<F11>", self.toggle_fullscreen)
        self.root.bind("<Escape>", self.leave_fullscreen)
        self.root.protocol("WM_DELETE_WINDOW", self.close)
        self.open_data()
    # 按业务模块转发请求，界面只传动作和表单值。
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
                bar.pack(fill="x", side="bottom", before=self.content, pady=(10, 0))
            else:
                bar.pack_forget()
    # 统一处理按钮回调中的业务错误，在当前窗口显示原因。
    def try_run(self, operation, parent=None):
        try:
            return operation()
        except (ValueError, RuntimeError, OSError) as error:
            message = MESSAGES.get(str(error), str(error))
            owner = parent if parent and parent.winfo_exists() else self.root
            messagebox.showerror("操作失败", message, parent=owner)
            return None

    def close_data(self):
        if self.database is not None and sys.platform == "win32":
            self.database.close()
        self.database = None
    # 切换目录前先关闭旧连接，打开失败时回到登录页显示错误。
    def open_data(self, note=""):
        self.close_data()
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
    # 普通登录和演示快捷登录共用窗口，手动模式仍可输入其他账号。
    def login_screen(self, note="", *, manual=False):
        self.active = False
        self.role = self.student_id = self.username = ""
        self.clear_window()
        self.status("")
        campus(self.root).place(x=0, y=0, relwidth=.46, relheight=1)
        sheet = ttk.Frame(self.root, style="Card.TFrame")
        sheet.place(relx=.46, y=0, relwidth=.54, relheight=1)
        content = ttk.Frame(sheet, style="Card.TFrame")
        content.place(relx=.5, rely=.49, anchor="center", relwidth=.74)
        content.columnconfigure(1, weight=1)
        first_use = self.database is not None and self.accounts("needs_admin")
        quick = self.demo and self.database is not None and not first_use and not manual
        if self.database is None:
            heading = "打开数据目录"
        elif first_use:
            heading = "创建管理员账号"
        else:
            heading = "选择登录身份" if quick else "账号登录"
        ttk.Label(content, text=heading, style="CardTitle.TLabel").grid(
            row=0, column=0, columnspan=2, sticky="w", pady=(0, 20))
        if note:
            ttk.Label(content, text=note, style="CardMuted.TLabel", wraplength=350, justify="left").grid(
                row=1, column=0, columnspan=2, sticky="w", pady=(0, 14))
        if quick:
            self.demo_menu(content)
            return
        if self.database is None:
            button(content, "重新打开数据", self.open_data, True).grid(row=6, column=0, columnspan=2, sticky="ew")
        else:
            username = field(content, "用户名", 3)
            password = field(content, "初始密码" if first_use else "密码", 4, secret=True)
            repeated = field(content, "确认密码", 5, secret=True) if first_use else None

            def submit():
                entered_user = username.get().strip()
                entered_password = password.get()
                if not entered_user or not entered_password:
                    raise ValueError("请填写用户名和密码。")
                if first_use:
                    if entered_password != repeated.get():
                        raise ValueError("两次输入的密码不同。")
                    if not 8 <= len(entered_password.encode("utf-8")) <= 64:
                        raise ValueError("初始密码需要 8 至 64 字节。")
                    self.accounts("initialize", entered_user, entered_password)
                    self.login_screen("管理员已创建。请登录并完成首次改密。")
                else:
                    account = self.accounts("login", entered_user, entered_password)
                    password.set("")
                    self.signed_in(account)

            button(content, "创建管理员" if first_use else "登录", lambda: self.try_run(submit), True).grid(
                row=6, column=0, columnspan=2, sticky="ew", pady=(18, 12))
            entries = [child for child in content.winfo_children() if isinstance(child, ttk.Entry)]
            for entry in entries:
                entry.bind("<Return>", lambda _event: self.try_run(submit))
            entries[0].focus_set()
        if not self.demo:
            ttk.Label(content, text=str(self.data_dir), style="CardMuted.TLabel", wraplength=340).grid(
                row=7, column=0, columnspan=2, sticky="w", pady=(8, 5))
            link(content, "切换数据目录", self.pick_directory).grid(row=8, column=0, columnspan=2, sticky="w")
        elif manual:
            link(content, "返回快捷登录", self.login_screen).grid(row=8, column=0, columnspan=2, sticky="w")

    def demo_menu(self, content):
        for i, role in enumerate(ROLES):
            command = lambda role=role: self.try_run(lambda: self.demo_sign_in(role))
            RoleButton(content, role, ROLE_NAMES[role], self.demo.accounts[role][0], command).grid(
                row=i + 2, column=0, columnspan=2, sticky="ew", pady=(0, 12))
        actions = ttk.Frame(content, style="Card.TFrame")
        actions.grid(row=5, column=0, columnspan=2, sticky="ew", pady=(12, 0))
        link(actions, "使用用户名登录", lambda: self.login_screen(manual=True)).pack(side="left")
        link(actions, "还原演示数据", lambda: self.try_run(self.reset_demo), quiet=True).pack(side="right")

    def demo_sign_in(self, role):
        if self.active and self.role == role:
            return
        try:
            account = self.accounts("login", *self.demo.accounts[role])
        except RuntimeError:
            self.login_screen("请选择演示身份重新登录。")
            raise
        self.signed_in(account)
    # 只允许在退出登录后重置演示库，操作前需用户确认。
    def reset_demo(self):
        if self.active or not self.demo:
            return
        if not messagebox.askyesno("还原演示数据", "恢复答辩样例的初始档案、账号和成绩？", parent=self.root):
            return
        message = "已恢复初始账号和成绩。"
        try:
            self.accounts("login", *self.demo.accounts["admin"])
        except RuntimeError as error:
            if str(error) != "invalid username or password":
                raise
            if legacy_console_running(self.data_dir):
                raise RuntimeError("请先关闭正在使用此演示库的终端程序。") from error
            self.close_data()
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
    # 初始密码和重置密码只能用于进入改密界面，改密后要重新登录。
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
            if not 8 <= len(password.get().encode("utf-8")) <= 64:
                raise ValueError("新密码需要 8 至 64 字节。")
            self.accounts("change_password", current.get(), password.get())
            dialog.destroy()
            self.login_screen("密码已更新，请使用新密码登录。", manual=bool(self.demo))

        dialog.actions(3, "保存新密码", lambda: self.try_run(save, dialog))
    # 按角色组成导航菜单，菜单可见性与后台权限检查分别处理。
    def workspace(self):
        self.clear_window()
        sidebar = tk.Frame(self.root, width=186, bg=NAV)
        sidebar.pack(side="left", fill="y")
        sidebar.pack_propagate(False)
        brand = tk.Frame(sidebar, bg=NAV, height=80)
        brand.pack(fill="x")
        logo = tk.Canvas(brand, width=35, height=32, bg=NAV, highlightthickness=0)
        logo.place(x=24, rely=.5, anchor="w")
        book(logo, 1, 1, .92)
        tk.Label(brand, text="成绩管理", font="SgmSectionFont", bg=NAV, fg=WHITE).place(
            x=66, rely=.5, anchor="w")

        account = tk.Frame(sidebar, bg=NAV)
        account.pack(side="bottom", fill="x", padx=22, pady=(8, 18))
        tk.Frame(account, bg="#35516f", height=1).pack(fill="x", pady=(0, 13))
        tk.Label(account, text=ROLE_NAMES[self.role], bg=NAV, fg=WHITE, font="TkHeadingFont").pack(anchor="w")
        tk.Label(account, text=self.username, bg=NAV, fg="#b9cce1", font="SgmCaptionFont").pack(anchor="w")

        main = ttk.Frame(self.root)
        main.pack(side="left", fill="both", expand=True)
        header = ttk.Frame(main, style="Card.TFrame", padding=(28, 16, 22, 16))
        header.pack(fill="x")
        ttk.Label(header, textvariable=self.page_title, style="CardTitle.TLabel").pack(side="left")
        tk.Frame(main, bg=LINE, height=1).pack(fill="x")
        self.header_menus(header)
        body = ttk.Frame(main, padding=(26, 24, 26, 14))
        body.pack(fill="both", expand=True)
        self.content = ttk.Frame(body)
        self.content.pack(fill="both", expand=True)
        self.status_bar = ttk.Label(body, textvariable=self.notice, style="Status.TLabel")

        if self.role == "admin":
            sections = [
                [("学生档案", lambda: page_records(self, "students")),
                 ("教师档案", lambda: page_records(self, "teachers")),
                 ("班级管理", lambda: page_records(self, "classes")),
                 ("课程管理", lambda: page_records(self, "courses"))],
                [("成绩录入", lambda: page_grades(self)), ("成绩分析", lambda: page_analysis(self))],
                [("账号管理", lambda: page_accounts(self)), ("操作日志", lambda: page_audit(self)),
                 ("备份与恢复", lambda: page_backups(self))],
            ]
        elif self.role == "teacher":
            sections = [
                [("成绩录入", lambda: page_grades(self)), ("成绩分析", lambda: page_analysis(self)),
                 ("学生档案", lambda: page_records(self, "students"))],
                [("操作日志", lambda: page_audit(self))],
            ]
        else:
            sections = [[("我的成绩", lambda: page_summary(self)), ("个人资料", lambda: page_profile(self)),
                         ("登录记录", lambda: page_audit(self))]]

        navigation = {}

        def select(label, page):
            for name, item in navigation.items():
                item.activate(name == label)
            self.status("")
            self.try_run(page)

        for index, group in enumerate(sections):
            if index:
                tk.Frame(sidebar, bg="#35516f", height=1).pack(fill="x", padx=23, pady=10)
            for label, page in group:
                item = NavigationButton(sidebar, label, lambda label=label, page=page: select(label, page))
                item.pack(fill="x", padx=10, pady=1)
                navigation[label] = item
        select(*sections[0][0])

    def header_menus(self, header):
        def dropdown(label):
            control = ttk.Menubutton(header, text=label, direction="below", cursor="hand2")
            menu = tk.Menu(control, tearoff=False, font="TkMenuFont", background=WHITE, foreground=INK,
                           activebackground=ACCENT, activeforeground=WHITE, borderwidth=1, relief="solid")
            control.configure(menu=menu)
            control.pack(side="right", padx=(6, 0))
            return menu

        link(header, "退出登录", self.logout, quiet=True).pack(side="right", padx=(8, 0))
        if self.demo:
            choices = dropdown("切换身份")
            for role in ROLES:
                choices.add_command(label=ROLE_LABELS[role],
                                    command=lambda role=role: self.try_run(lambda: self.demo_sign_in(role)),
                                    state="disabled" if self.role == role else "normal")
            choices.add_separator()
            choices.add_command(label="使用用户名登录", command=lambda: self.logout(manual=True))

        self.display_menu = dropdown("显示")
        self.display_menu.add_command(label="全屏", command=self.toggle_fullscreen, accelerator="F11")
        if self.root.attributes("-fullscreen"):
            self.display_menu.entryconfigure(0, label="退出全屏")
        self.display_menu.add_separator()
        for size, label in DISPLAY_SIZES:
            self.display_menu.add_radiobutton(label=label, value=size, variable=self.size_option,
                                              command=lambda value=size: self.change_font_size(value))
        link(header, "修改密码", self.password_dialog, quiet=True).pack(side="right", padx=(0, 4))

    def change_font_size(self, size):
        self.text_size = int(size)
        set_display_size(self.root, self.text_size)

    def set_fullscreen(self, enabled):
        self.root.attributes("-fullscreen", enabled)
        menu = getattr(self, "display_menu", None)
        if menu is not None and menu.winfo_exists():
            menu.entryconfigure(0, label="退出全屏" if enabled else "全屏")

    def toggle_fullscreen(self, _event=None):
        self.set_fullscreen(not self.root.attributes("-fullscreen"))
        return "break"

    def leave_fullscreen(self, _event=None):
        if self.root.attributes("-fullscreen"):
            self.set_fullscreen(False)

    def page(self, title):
        for child in self.content.winfo_children():
            child.destroy()
        self.page_title.set(title)
        return self.content

    def files_saved(self, paths, parent=None):
        if not paths:
            self.status("没有生成文件")
            return
        self.status(f"已保存 {len(paths)} 个文件")
        message = "\n".join(str(path) for path in paths)
        owner = parent or self.root
        directory = str(Path(paths[0]).parent)
        if messagebox.askyesno("保存完成", message + "\n\n打开所在目录？", parent=owner):
            if sys.platform == "win32":
                os.startfile(directory)
            elif sys.platform.startswith("linux") and Path("/mnt/wslg").exists():
                windows_path = subprocess.check_output(["wslpath", "-w", directory], text=True).strip()
                subprocess.Popen(["explorer.exe", windows_path])
            else:
                subprocess.Popen(["xdg-open", directory])
    # 退出时同步结束后台会话，切换身份后重新建立页面。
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
        self.close_data()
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
