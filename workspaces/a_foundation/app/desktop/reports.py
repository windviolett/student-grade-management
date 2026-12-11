import tkinter as tk
from tkinter import filedialog, font, messagebox, ttk

from widgets import (ACCENT, INK, LINE, MUTED, ROLE_NAMES, WHITE, Choice, Dialog, Grid,
                     button, choose_field, field, named_choices, number, toolbar)

METRICS = [("total", "总分"), ("average", "平均分"), ("subject", "单科")]
ORDERS = [("desc", "降序"), ("asc", "升序")]
ERROR_NAMES = (
    "成功", "功能尚未实现", "输入参数无效", "身份验证失败", "权限不足", "请先修改密码",
    "找不到目标", "目标已存在", "数据发生冲突", "目标正在被引用", "读写失败", "数据格式错误", "审计日志不可用",
)
AUDIT_FIELDS = ("操作者账号 ID", "动作代码", "起始时间（含）", "结束时间（不含）", "关键词")


def page_grades(app):
    body = app.page("成绩录入", "选中学生后，可以录入单科成绩，也可以导入标准 TXT 文件。")
    controls = toolbar(body)
    class_choice = Choice(controls, [("", "全部班级"), *named_choices(app.records("classes"))], width=15)
    class_choice.pack(side="left", padx=(0, 8))
    student_choice = Choice(controls, [], width=22)
    student_choice.pack(side="left", padx=(0, 8))
    grid = Grid(body, ("学号", "课程编号", "成绩", "更新时间", "操作账号"),
                widths=(130, 145, 90, 245, 135), numeric=(2,))
    grid.pack(fill="both", expand=True)
    students = []

    def refresh():
        student_id = student_choice.value()
        grades = app.records("grades", student_id) if student_id else []
        grid.replace((student, course, number(score), updated, operator)
                     for student, course, score, updated, operator in grades)
        app.status(f"{len(grades)} 条成绩" if student_id else "请选择学生")

    def select_class():
        previous = student_choice.value()
        students[:] = app.records("students", class_choice.value(), "")
        student_choice.set_options(named_choices(students), previous)
        refresh()

    def selected_student():
        selected = student_choice.value()
        if not selected:
            raise ValueError("请先选择学生。")
        return next(row for row in students if row[0] == selected)

    def record_grade():
        student = selected_student()
        courses = named_choices(app.records("courses", student[4]))
        if not courses:
            raise ValueError("该班级还没有应修课程。请先在班级管理中选择课程。")
        selection = grid.selected()
        row = selection[0] if selection else None
        dialog = Dialog(app.root, "录入 / 修改成绩")
        field(dialog.body, "学生", 0, f"{student[1]}  ·  {student[0]}", locked=True)
        course = choose_field(dialog.body, "课程", 1, courses, row[1] if row else "")
        score = field(dialog.body, "成绩（0–100）", 2, row[2] if row else "")

        def save():
            app.records("save_grade", student[0], course.value(), float(score.get()))
            dialog.destroy()
            refresh()
            app.status("成绩已保存")

        dialog.actions(3, "保存成绩", lambda: app.try_run(save, dialog))

    def delete():
        row = grid.selected()
        if not row:
            raise ValueError("请先选中要删除的成绩。")
        if messagebox.askyesno("删除成绩", f"删除学号 {row[0][0]} 的 {row[0][1]} 成绩？", parent=app.root):
            app.records("delete_grade", *row[0][:2])
            refresh()
            app.status("成绩已删除")

    actions = toolbar(body)
    actions.pack_configure(before=grid)
    button(actions, "录入 / 修改", lambda: app.try_run(record_grade), True).pack(side="left")
    button(actions, "TXT 批量导入", lambda: app.try_run(lambda: import_grades(app, refresh))).pack(side="left", padx=8)
    button(actions, "删除选中", lambda: app.try_run(delete)).pack(side="right")
    button(actions, "个人汇总", lambda: app.try_run(
        lambda: summary_window(app, selected_student()[0]))).pack(side="right", padx=(0, 8))
    grid.tree.bind("<Double-1>", lambda _event: app.try_run(record_grade))
    class_choice.bind("<<ComboboxSelected>>", lambda _event: app.try_run(select_class))
    student_choice.bind("<<ComboboxSelected>>", lambda _event: app.try_run(refresh))
    select_class()


def import_grades(app, refresh):
    dialog = Dialog(app.root, "TXT 成绩导入", width=610)
    frame = dialog.body
    path = field(frame, "成绩文件", 0)
    mode = choose_field(frame, "导入模式", 2, [("insert", "仅新增"), ("upsert", "新增或更新")])

    def browse():
        selected = filedialog.askopenfilename(parent=dialog, initialdir=app.project / "data/examples",
                                               filetypes=[("TXT 成绩文件", "*.txt"), ("所有文件", "*")])
        if selected:
            path.set(selected)

    files = ttk.Frame(frame)
    files.grid(row=1, column=1, sticky="w", pady=(0, 8))
    button(files, "选择文件", browse).pack(side="left")
    if app.demo:
        def select_example():
            path.set(str(app.demo.update_file))
            mode.set_options(mode.options, "upsert")

        button(files, "使用样例文件", select_example).pack(side="left", padx=(8, 0))

    def run():
        if not path.get().strip():
            raise ValueError("请先选择要导入的 TXT 文件。")
        committed, inserted, updated, issues = app.records("import_grades", path.get().strip(), mode.value() == "upsert")
        if not committed:
            issues_dialog(app, issues)
            return
        dialog.destroy()
        refresh()
        app.status(f"成绩导入成功 · 新增 {inserted} 条 · 更新 {updated} 条")

    dialog.actions(3, "导入", lambda: app.try_run(run, dialog))

    def issues_dialog(app, issues):
        report = Dialog(dialog, "导入校验失败", width=680)
        ttk.Label(report.body, text="本批成绩未写入。请根据下表修正源文件。").grid(
            row=0, column=0, columnspan=2, sticky="w", pady=(0, 8))
        grid = Grid(report.body, ("文件行号", "问题说明"), widths=(95, 490), height=7)
        grid.grid(row=1, column=0, columnspan=2, sticky="nsew")
        report.body.rowconfigure(1, weight=1)
        grid.replace(issues)

        def close_report():
            report.destroy()
            dialog.grab_set()

        report.protocol("WM_DELETE_WINDOW", close_report)
        report.bind("<Escape>", lambda _event: close_report())
        button(report.body, "关闭", close_report).grid(row=2, column=1, sticky="e", pady=(12, 0))


def summary_window(app, student_id):
    window = tk.Toplevel(app.root)
    window.title("个人成绩汇总")
    window.transient(app.root)
    window.minsize(710, 540)
    frame = ttk.Frame(window, padding=22)
    frame.pack(fill="both", expand=True)
    try:
        render_summary(app, frame, student_id, window)
    except Exception:
        window.destroy()
        raise


def page_summary(app):
    frame = app.page("我的成绩")
    render_summary(app, frame, app.student_id, app.root)


def render_summary(app, frame, student_id, parent):
    sid, total_courses, recorded, total, average, gpa, scores = app.reports("summary", student_id)
    cards(frame, [("学号", sid), ("已录课程", f"{recorded} / {total_courses}"),
                  ("总分", number(total)), ("平均分", number(average)), ("绩点", number(gpa))])
    tabs = ttk.Notebook(frame)
    tabs.pack(fill="both", expand=True)
    courses = ttk.Frame(tabs, padding=8)
    ranks_frame = ttk.Frame(tabs, padding=8)
    tabs.add(courses, text="课程成绩")
    tabs.add(ranks_frame, text="个人名次")
    grid = Grid(courses, ("课程编号", "课程名称", "成绩"), widths=(135, 300, 110), height=7, numeric=(2,))
    grid.pack(fill="both", expand=True)
    grid.replace((course, name, number(score) if score is not None else "未录入") for course, name, score in scores)
    ranks = Grid(ranks_frame, ("项目", "课程编号", "名次", "参与人数"), height=7, numeric=(2, 3))
    ranks.pack(fill="both", expand=True)
    ranks.replace((metric, course or "—", rank if rank is not None else "—", participants)
                  for metric, course, rank, participants in app.reports("own_ranks", student_id))

    def export():
        dialog = Dialog(parent, "导出个人成绩")
        scope = choose_field(dialog.body, "科目范围", 0,
                             [("", "全部科目"), *named_choices(scores)])

        def save():
            folder = filedialog.askdirectory(parent=dialog, initialdir=app.data_dir)
            if folder:
                paths = app.reports("export_text", "student_grades", student_id, "", scope.value(),
                                    "total", False, folder, ())
                dialog.destroy()
                app.files_saved(paths, parent)

        dialog.actions(1, "选择目录并导出", lambda: app.try_run(save, dialog))

    button(frame, "导出个人成绩", lambda: app.try_run(export, parent)).pack(anchor="e", pady=(10, 0))


def cards(parent, pairs):
    frame = ttk.Frame(parent)
    frame.pack(fill="x", pady=(0, 14))
    items = []
    for label, value in pairs:
        card = ttk.Frame(frame, style="Card.TFrame", padding=(16, 11))
        ttk.Label(card, text=label, style="CardMuted.TLabel").pack(anchor="w")
        value_label = ttk.Label(card, text=value, style="CardValue.TLabel")
        value_label.pack(anchor="w", pady=(2, 0))
        items.append((card, value_label))

    last_columns = 0

    def layout(event):
        nonlocal last_columns
        columns = len(items)
        label_font = font.nametofont("TkDefaultFont", root=frame)
        value_font = font.nametofont("SgmValueFont", root=frame)
        normal_width = sum(max(label_font.measure(label), value_font.measure(str(value))) + 39
                           for label, value in pairs)
        if normal_width > event.width:
            columns = (len(items) + 1) // 2
        if columns != last_columns:
            for column in range(len(items)):
                frame.columnconfigure(column, weight=1 if column < columns else 0)
            compact = columns < len(items)
            for i, (item, label) in enumerate(items):
                item.configure(padding=(13, 5) if compact else (16, 11))
                label.configure(style="CardCompactValue.TLabel" if compact else "CardValue.TLabel")
                item.grid(row=i // columns, column=i % columns, sticky="nsew", padx=(0, 7), pady=(0, 6))
            last_columns = columns

    frame.bind("<Configure>", layout)
    for i, (item, _) in enumerate(items):
        frame.columnconfigure(i, weight=1)
        item.grid(row=0, column=i, sticky="nsew", padx=(0, 7), pady=(0, 6))
    return frame


def page_analysis(app):
    body = app.page("成绩分析", "班级排名和单科统计根据当前已保存的成绩计算。")
    tools = toolbar(body)
    class_choice = Choice(tools, named_choices(app.records("classes")), width=15)
    class_choice.pack(side="left", padx=(0, 8))
    course = Choice(tools, [], width=22)
    course.pack(side="left", padx=(0, 8))
    metric = Choice(tools, METRICS, "total", width=8)
    metric.pack(side="left", padx=(0, 8))
    order = Choice(tools, ORDERS, "desc", width=7)
    order.pack(side="left")
    handling = toolbar(body)
    output = ttk.Frame(body)
    output.pack(fill="both", expand=True)

    def class_selected():
        class_id = class_choice.value()
        course.set_options(named_choices(app.records("courses", class_id)) if class_id else [])

    def selected_class():
        value = class_choice.value()
        if not value:
            raise ValueError("请选择可查看的班级。")
        return value

    def selected_course():
        value = course.value()
        if not value:
            raise ValueError("请选择课程。")
        return value

    def clear_output():
        for widget in output.winfo_children():
            widget.destroy()

    def ranking():
        course_id = selected_course() if metric.value() == "subject" else ""
        values = app.reports("ranking", selected_class(), metric.value(), course_id, order.value() == "asc")
        ranking_button.configure(style="Primary.TButton")
        statistics_button.configure(style="TButton")
        clear_output()
        grid = Grid(output, ("名次", "学号", "姓名", metric.get()), widths=(100, 165, 220, 120),
                    numeric=(0, 3))
        grid.pack(fill="both", expand=True)
        grid.replace((rank, student, name, number(score)) for rank, student, name, score in values)
        app.status(f"共 {len(values)} 人参与排名")

    def statistics():
        info = app.reports("statistics", selected_class(), selected_course())
        students, recorded, missing, average, high, low, pass_rate, bands, passed, failed = info
        ranking_button.configure(style="TButton")
        statistics_button.configure(style="Primary.TButton")
        clear_output()
        cards(output, [("已录人数", f"{recorded} / {students}"), ("缺失人数", missing), ("平均分", number(average)),
                       ("最高 / 最低", f"{number(high)} / {number(low)}"),
                       ("及格 / 不及格", f"{passed} / {failed}"),
                       ("及格率", "—" if pass_rate is None else f"{pass_rate:.1%}")])
        chart = tk.Canvas(output, background=WHITE, highlightthickness=1, highlightbackground=LINE, height=205)
        chart.pack(fill="both", expand=True)
        chart.bind("<Configure>", lambda event: draw_bands(chart, event.width, event.height, bands))
        app.status(f"{class_choice.get()} · {course.get()}")

    def export_chart():
        class_id, course_id = selected_class(), selected_course()
        dialog = Dialog(app.root, "导出成绩图表")
        kind = choose_field(dialog.body, "图表类型", 0, [("bar", "分数段柱状图"), ("pie", "成绩分布饼图")])

        def save():
            folder = filedialog.askdirectory(parent=dialog, initialdir=app.data_dir)
            if folder:
                files = app.reports("export_chart", class_id, course_id, kind.value() == "bar", folder)
                dialog.destroy()
                app.files_saved(files)

        dialog.actions(1, "选择目录并导出", lambda: app.try_run(save, dialog))

    def export_class():
        class_id = selected_class()
        dialog = Dialog(app.root, "导出班级报表")
        kind = choose_field(dialog.body, "报表内容", 0, [("class_grades", "班级全科成绩"),
            ("class_students", "班级名单"), ("ranking", "排名"),
            ("statistics_all", "全班各科统计"), ("statistics", "当前科目统计")])
        ttk.Label(dialog.body, text="排名沿用分析页的指标和顺序；单科报表沿用所选课程。", style="Subtitle.TLabel").grid(
            row=1, column=0, columnspan=2, sticky="w", pady=6)

        def save():
            folder = filedialog.askdirectory(parent=dialog, initialdir=app.data_dir)
            if folder:
                report = kind.value()
                course_id = ""
                if report == "statistics" or (report == "ranking" and metric.value() == "subject"):
                    course_id = selected_course()
                report_kind = "statistics" if report == "statistics_all" else report
                paths = app.reports("export_text", report_kind, "", class_id, course_id,
                                    metric.value(), order.value() == "asc", folder, ())
                dialog.destroy()
                app.files_saved(paths)

        dialog.actions(2, "选择目录并导出", lambda: app.try_run(save, dialog))

    class_choice.bind("<<ComboboxSelected>>", lambda _event: app.try_run(class_selected))
    ranking_button = button(handling, "查询排名", lambda: app.try_run(ranking), True)
    ranking_button.pack(side="left")
    statistics_button = button(handling, "单科统计", lambda: app.try_run(statistics))
    statistics_button.pack(side="left", padx=8)
    button(handling, "导出图表", lambda: app.try_run(export_chart)).pack(side="left")
    button(handling, "导出班级报表", lambda: app.try_run(export_class)).pack(side="left", padx=8)
    class_selected()
    if class_choice.value():
        ranking()
    else:
        ttk.Label(output, text="暂无可查看的班级。", style="Subtitle.TLabel").pack(anchor="w", pady=15)


def draw_bands(canvas, width, height, bands):
    canvas.delete("all")
    if not bands or width < 240 or height < 105:
        return
    compact = height < 165
    left, right = 55, width - 24
    top, bottom = (53, height - 31) if compact else (71, height - 42)
    count_peak = max(1, *(count for _, _, _, count in bands))
    heading = "TkHeadingFont" if compact else "SgmSectionFont"
    canvas.create_text(18, 10, text="分数段分布", anchor="nw", fill=INK, font=heading)
    canvas.create_text(right, 12, text="单位：人", anchor="ne", fill=MUTED, font="SgmCaptionFont")
    for tick in sorted({0, count_peak // 2, count_peak}):
        y = bottom - (bottom - top) * tick / count_peak
        canvas.create_line(left, y, right, y, fill=LINE, dash=(4, 4) if tick else ())
        canvas.create_text(left - 10, y, text=str(tick), anchor="e", fill=MUTED, font="SgmCaptionFont")
    band_width = (right - left) / len(bands)
    for i, (low, high, include_upper, count) in enumerate(bands):
        center = left + band_width * (i + 0.5)
        bar_height = (bottom - top) * count / count_peak
        bar_end = bottom - bar_height
        if count:
            canvas.create_rectangle(center - band_width * 0.24, bar_end, center + band_width * 0.24, bottom,
                                    fill=ACCENT if count == count_peak else "#76b3a8", outline="")
        canvas.create_text(center, bar_end - 8, anchor="s", text=str(count), fill=INK, font="TkHeadingFont")
        canvas.create_text(center, bottom + (6 if compact else 11), anchor="n",
                           text=f"[{low:g}, {high:g}{']' if include_upper else ')'}",
                           fill=MUTED, font="SgmCaptionFont")


def page_audit(app):
    title = "个人登录记录" if app.role == "student" else "操作日志"
    body = app.page(title)
    controls = toolbar(body)
    headings = ("时间", "用户名", "账号 ID", "角色", "动作", "对象", "结果", "说明")
    grid = Grid(body, headings, widths=(165, 108, 94, 80, 163, 94, 72, 180))
    grid.pack(fill="both", expand=True)
    filters = [""] * 5

    def refresh():
        records = app.reports("audit", *filters)
        grid.replace((timestamp.replace("T", " ", 1), username, account_id or "—", ROLE_NAMES.get(role, "未知"),
                      action, target, "成功" if result == 0 else "失败", audit_description(result, description))
                     for timestamp, username, account_id, role, action, target, result, description in records)
        app.status(f"{len(records)} 条日志")

    def filter_dialog():
        dialog = Dialog(app.root, "筛选日志", width=575)
        values = {}
        for i, label in enumerate(AUDIT_FIELDS):
            if i == 0 and app.role != "admin" or i == 1 and app.role == "student":
                continue
            values[i] = field(dialog.body, label, i, filters[i])
        ttk.Label(dialog.body, text="时间格式 YYYY-MM-DDTHH:MM:SS+08:00", style="Subtitle.TLabel").grid(
            row=5, column=0, columnspan=2, sticky="w", pady=(7, 0))

        def apply():
            for i, value in values.items():
                filters[i] = value.get().strip()
            refresh()
            dialog.destroy()

        dialog.actions(6, "应用筛选", lambda: app.try_run(apply, dialog))

    def export():
        folder = filedialog.askdirectory(parent=app.root, initialdir=app.data_dir)
        if folder:
            paths = app.reports("export_text", "audit", "", "", "", "total", False, folder, tuple(filters))
            app.files_saved(paths)

    def clear():
        if messagebox.askyesno("清空日志", "清空已有操作日志？系统会保留一条清空记录。", parent=app.root):
            app.reports("clear_audit")
            filters[:] = [""] * 5
            refresh()

    button(controls, "刷新", lambda: app.try_run(refresh), True).pack(side="left")
    button(controls, "筛选", filter_dialog).pack(side="left", padx=8)
    button(controls, "导出日志", lambda: app.try_run(export)).pack(side="left")
    if app.role == "admin":
        button(controls, "清空日志", lambda: app.try_run(clear)).pack(side="right")
    refresh()


def audit_description(result, detail):
    if detail == "first administrator initialized":
        return "已创建首位管理员"
    if detail in {"operation completed", "account operation completed"}:
        return "操作完成"
    if detail in {"operation rejected", "account operation rejected"}:
        return ERROR_NAMES[result] if result < len(ERROR_NAMES) else "操作失败"
    return detail


def page_backups(app):
    body = app.page("备份与恢复", "备份与恢复使用已有的状态文件格式。")
    card = ttk.Frame(body, style="Card.TFrame", padding=24)
    card.pack(fill="x")
    ttk.Label(card, text="当前数据目录", style="CardMuted.TLabel").pack(anchor="w")
    ttk.Label(card, text=str(app.data_dir), style="Card.TLabel", wraplength=750).pack(anchor="w", pady=(4, 18))
    buttons = ttk.Frame(card, style="Card.TFrame")
    buttons.pack(anchor="w")

    def backup():
        directory = filedialog.askdirectory(parent=app.root, initialdir=app.data_dir)
        if directory:
            app.files_saved([app.reports("backup", directory)])

    def restore():
        path = filedialog.askopenfilename(parent=app.root, initialdir=app.data_dir,
                                          filetypes=[("备份文件", "*.txt"), ("所有文件", "*")])
        if path and messagebox.askyesno("确认恢复", "恢复会替换当前数据并结束会话。是否使用选中的备份？",
                                       parent=app.root):
            app.reports("restore", path)
            app.login_screen("备份已恢复，请重新登录。")

    button(buttons, "创建备份", lambda: app.try_run(backup), True).pack(side="left")
    button(buttons, "从备份恢复", lambda: app.try_run(restore)).pack(side="left", padx=(8, 0))


def page_profile(app):
    body = app.page("个人资料")
    student_id, name, gender, grade, class_id, contact = app.records("student", app.student_id)
    fields = (("学号", student_id), ("姓名", name), ("性别", gender), ("年级", grade),
              ("班级编号", class_id), ("联系方式", contact or "—"))
    card = ttk.Frame(body, style="Card.TFrame", padding=22)
    card.pack(fill="x")
    for i, (label, value) in enumerate(fields):
        ttk.Label(card, text=label, style="CardMuted.TLabel").grid(row=i, column=0, sticky="w", padx=(0, 24), pady=7)
        ttk.Label(card, text=value, style="Card.TLabel").grid(row=i, column=1, sticky="w", pady=7)
