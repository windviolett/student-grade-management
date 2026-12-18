import math
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from widgets import (ACCENT, INK, LINE, MUTED, ROLE_NAMES, WHITE, Choice, Dialog, Grid,
                     button, choose_field, field, named_choices, number, panel, toolbar)

METRICS = [("total", "总分"), ("average", "平均分"), ("subject", "单科")]
ORDERS = [("desc", "降序"), ("asc", "升序")]
ERROR_NAMES = (
    "成功", "功能尚未实现", "输入参数无效", "身份验证失败", "权限不足", "请先修改密码",
    "找不到目标", "目标已存在", "数据发生冲突", "目标正在被引用", "读写失败", "数据格式错误", "审计日志不可用",
)
AUDIT_FIELDS = ("操作者账号 ID", "动作代码", "起始时间（含）", "结束时间（不含）", "关键词")

# 成绩表按班级展开，一行对应一名学生，每门课程占一列。
def page_grades(app):
    body = app.page("成绩录入")
    controls = toolbar(body)
    group = Choice(controls, named_choices(app.records("classes")), width=18)
    group.pack(side="left", padx=(0, 8))
    table_area = ttk.Frame(body)
    table_area.pack(fill="both", expand=True)
    table = None
    courses = []
    focused_course = ""

    def load_class():
        nonlocal table, courses, focused_course
        focused_course = ""
        if table is not None:
            table.destroy()
        class_id = group.value()
        courses = app.records("courses", class_id) if class_id else []
        headings = ["学号", "姓名", *(row[1] for row in courses)]
        table = Grid(table_area, headings, widths=[98, 122] + [170] * len(courses),
                     numeric=range(2, len(headings)))
        table.pack(fill="both", expand=True)
        table.tree.bind("<Button-1>", choose_column)
        table.on_open(lambda: app.try_run(edit_score))
        refresh()

    def choose_column(event):
        nonlocal focused_course
        column = table.tree.identify_column(event.x)
        index = int(column[1:]) - 3 if column else -1
        focused_course = courses[index][0] if 0 <= index < len(courses) else ""

    def refresh(student_id=""):
        class_id = group.value()
        if not class_id:
            app.status("暂无班级，请在班级管理中建立班级。")
            return
        students = app.records("students", class_id, "")
        # 每门课用已通过权限检查的单科排名填一列，零分照常显示，缺失项标为未录入。
        scores = {}
        for course_id, _, _ in courses:
            for _, sid, _, value in app.reports("ranking", class_id, "subject", course_id, False):
                scores[sid, course_id] = number(value)
        table.replace((sid, name, *(scores.get((sid, c[0]), "未录入") for c in courses))
                      for sid, name, *_ in students)
        for i, row in enumerate(table.values):
            if row[0] == student_id:
                table.tree.selection_set(str(i))
                table.tree.see(str(i))
                break
        if courses:
            missing = len(courses) * len(students) - len(scores)
            app.status(f"{len(students)} 名学生    {missing} 项未录入    双击成绩可修改")
        else:
            app.status("请先为当前班级设置课程。")

    def selected():
        rows = table.selected()
        if not rows:
            raise ValueError("请先选择一名学生。")
        return rows[0][:2]
    # 从选中行取得学号，课程与分数由录入窗口提供。
    def edit_score():
        student_id, name = selected()
        if not courses:
            raise ValueError("当前班级尚未设置课程。")
        existing = {row[1]: row for row in app.records("grades", student_id)}
        first_missing = next((row[0] for row in courses if row[0] not in existing), courses[0][0])
        dialog = Dialog(app.root, "录入成绩")
        field(dialog.body, "学生", 0, f"{name}  ·  {student_id}", locked=True)
        subject = choose_field(dialog.body, "课程", 1, named_choices(courses), focused_course or first_missing)
        score = field(dialog.body, "成绩（0–100）", 2)
        entry = dialog.body.grid_slaves(row=2, column=1)[0]
        details = ttk.Label(dialog.body, style="Subtitle.TLabel")
        details.grid(row=3, column=0, columnspan=2, sticky="w", pady=(8, 0))

        def fill(_event=None):
            row = existing.get(subject.value())
            score.set(number(row[2]) if row else "")
            if row:
                updated = row[3].replace("T", " ", 1)[:16]
                details.configure(text=f"上次修改    {updated}    {row[4]}")
            else:
                details.configure(text="该科成绩尚未录入")
            entry.focus_set()
            entry.selection_range(0, "end")

        def save():
            try:
                value = float(score.get())
            except ValueError:
                raise ValueError("请输入 0 到 100 之间的分数。") from None
            if not math.isfinite(value) or not 0 <= value <= 100:
                raise ValueError("成绩应在 0 到 100 之间。")
            app.records("save_grade", student_id, subject.value(), value)
            dialog.destroy()
            refresh(student_id)
            app.status(f"已保存 {name} 的成绩")

        def remove():
            if subject.value() not in existing:
                raise ValueError("本门课程还没有成绩。")
            if messagebox.askyesno("删除成绩", f"删除{name}的{subject.get()}成绩？", parent=dialog):
                app.records("delete_grade", student_id, subject.value())
                dialog.destroy()
                refresh(student_id)
                app.status("成绩已删除")

        if app.role == "admin":
            button(dialog.body, "删除成绩", lambda: app.try_run(remove, dialog)).grid(
                row=4, column=0, sticky="w", pady=(18, 0))
        subject.bind("<<ComboboxSelected>>", fill)
        entry.bind("<Return>", lambda _: app.try_run(save, dialog))
        dialog.actions(4, "保存成绩", lambda: app.try_run(save, dialog))
        fill()

    group.bind("<<ComboboxSelected>>", lambda _: app.try_run(load_class))
    button(controls, "录入成绩", lambda: app.try_run(edit_score), True).pack(side="right")
    button(controls, "TXT 批量导入", lambda: app.try_run(lambda: import_grades(app, refresh))).pack(
        side="right", padx=(0, 8))
    button(controls, "个人汇总", lambda: app.try_run(
        lambda: summary_window(app, selected()[0]))).pack(side="right", padx=(0, 8))
    load_class()

# 区分仅新增与允许更新两种导入方式，实际解析和提交由教务服务处理。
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
    # 导入失败时显示原始文件行号，让用户能直接定位需要修正的记录。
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
    window.minsize(710, 510)
    window.geometry(f"+{max(0, app.root.winfo_rootx() + (app.root.winfo_width() - 760) // 2)}"
                    f"+{max(0, app.root.winfo_rooty() + (app.root.winfo_height() - 560) // 2)}")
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

# 合并个人成绩汇总和本人名次，分别展示单科名次与综合名次。
def render_summary(app, frame, student_id, parent):
    sid, total_courses, recorded, total, average, gpa, scores = app.reports("summary", student_id)
    ranks = app.reports("own_ranks", student_id)
    overall = {metric: (rank, participants) for metric, course, rank, participants in ranks if not course}
    subjects = {course: (rank, participants) for _, course, rank, participants in ranks if course}
    profile = app.records("student", sid)
    top = toolbar(frame)
    ttk.Label(top, text=f"{profile[1]}    {sid}", font="SgmSectionFont").pack(side="left")

    def place(value):
        rank, participants = value
        return f"第 {rank} 名 / {participants} 人" if rank is not None else "未参与排名"

    border, summary = panel(frame)
    border.pack(fill="x", pady=(0, 20))
    metrics = [("总分", number(total) if recorded else "—", place(overall["总分"])),
               ("平均分", number(average), place(overall["平均分"])),
               ("绩点", number(gpa), ""), ("已录课程", f"{recorded} / {total_courses}", "")]
    for i, (label, value, note) in enumerate(metrics):
        summary.columnconfigure(i * 2, weight=1, uniform="summary")
        if i:
            tk.Frame(summary, background=LINE, width=1).grid(row=0, column=i * 2 - 1, sticky="ns", pady=21)
        item = ttk.Frame(summary, style="Card.TFrame", padding=(18, 15))
        item.grid(row=0, column=i * 2, sticky="nsew")
        ttk.Label(item, text=label, style="CardMuted.TLabel").pack(anchor="w")
        ttk.Label(item, text=value, style="CardValue.TLabel").pack(anchor="w", pady=(4, 0))
        if note:
            ttk.Label(item, text=note, style="CardMuted.TLabel", font="SgmCaptionFont").pack(anchor="w", pady=(4, 0))

    table = Grid(frame, ("课程编号", "课程名称", "成绩", "班内名次", "参评人数"),
                 widths=(110, 185, 92, 102, 106), height=5, numeric=(2, 3, 4))
    table.pack(fill="both", expand=True)
    rows = []
    for course, name, score in scores:
        rank, participants = subjects.get(course, (None, 0))
        result = number(score) if score is not None else "未录入"
        rows.append((course, name, result, rank if rank is not None else "—", participants))
    table.replace(rows)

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

    button(top, "导出个人成绩", lambda: app.try_run(export, parent), True).pack(side="right")


def page_analysis(app):
    body = app.page("成绩分析")
    switch = toolbar(body)
    tabs = ttk.Frame(switch)
    tabs.pack(side="left")
    controls = toolbar(body)
    group = Choice(controls, named_choices(app.records("classes")), width=14)
    group.pack(side="left", padx=(0, 10))
    course = Choice(controls, [], width=18)
    metric = Choice(controls, METRICS, "total", width=7)
    order = Choice(controls, ORDERS, "desc", width=6)
    output = ttk.Frame(body)
    output.pack(fill="both", expand=True)
    mode = "ranking"
    chart_type = tk.StringVar(body, value="bar")

    def selected_class():
        if not group.value():
            raise ValueError("请选择班级。")
        return group.value()

    def selected_course():
        if not course.value():
            raise ValueError("请选择课程。")
        return course.value()
    # 切换排名和统计时清除上一次结果，按指标决定是否要求指定课程。
    def refresh():
        for child in output.winfo_children():
            child.destroy()
        for control in (metric, course, order):
            control.pack_forget()
        if mode == "ranking":
            metric.pack(side="left", padx=(0, 10))
            if metric.value() == "subject":
                course.pack(side="left", padx=(0, 10))
            order.pack(side="left")
        else:
            course.pack(side="left")
        if not group.value():
            app.status("暂无可查看的班级。")
            return
        if (mode == "statistics" or metric.value() == "subject") and not course.value():
            app.status("当前班级尚未设置课程。")
            return
        if mode == "ranking":
            subject = selected_course() if metric.value() == "subject" else ""
            values = app.reports("ranking", selected_class(), metric.value(), subject, order.value() == "asc")
            score_title = "成绩" if subject else metric.get()
            table = Grid(output, ("名次", "学号", "姓名", score_title),
                         widths=(95, 165, 190, 130), numeric=(3,))
            table.pack(fill="both", expand=True)
            table.replace((rank, student, name, number(score)) for rank, student, name, score in values)
            app.status(f"{len(values)} 人参与排名" + ("" if subject else "    全部课程录齐后计入排名"))
        else:
            info = app.reports("statistics", selected_class(), selected_course())
            render_distribution(output, info, chart_type)
            app.status("")

    def class_selected(_event=None):
        items = app.records("courses", group.value()) if group.value() else []
        course.set_options(named_choices(items), course.value())
        refresh()

    def select_mode(selected):
        nonlocal mode
        mode = selected
        ranking_button.configure(style="Primary.TButton" if mode == "ranking" else "TButton")
        statistics_button.configure(style="Primary.TButton" if mode == "statistics" else "TButton")
        if mode == "statistics":
            chart_button.pack(side="right", padx=(0, 8))
        else:
            chart_button.pack_forget()
        refresh()
    # 导出图表时沿用当前班级和课程，图形类型可在保存前切换。
    def export_chart():
        class_id, course_id = selected_class(), selected_course()
        dialog = Dialog(app.root, "导出成绩图表")
        kind = choose_field(dialog.body, "图表类型", 0, [("bar", "分数段柱状图"), ("pie", "成绩分布饼图")], chart_type.get())

        def save():
            folder = filedialog.askdirectory(parent=dialog, initialdir=app.data_dir)
            if folder:
                files = app.reports("export_chart", class_id, course_id, kind.value() == "bar", folder)
                dialog.destroy()
                app.files_saved(files)

        dialog.actions(1, "选择目录并导出", lambda: app.try_run(save, dialog))
    # 不同报表需要的条件不同，单科报表还需选定课程。
    def export_class():
        class_id = selected_class()
        dialog = Dialog(app.root, "导出班级报表")
        kind = choose_field(dialog.body, "报表内容", 0, [("class_grades", "班级全科成绩"),
            ("class_students", "班级名单"), ("ranking", "排名"),
            ("statistics_all", "全班各科统计"), ("statistics", "当前科目统计")], "statistics" if mode == "statistics" else "ranking")
        subject = choose_field(dialog.body, "课程", 1, course.options, course.value())

        def update_scope(_event=None):
            required = kind.value() == "statistics" or (kind.value() == "ranking" and metric.value() == "subject")
            subject.configure(state="readonly" if required else "disabled")

        kind.bind("<<ComboboxSelected>>", update_scope)
        update_scope()

        def save():
            folder = filedialog.askdirectory(parent=dialog, initialdir=app.data_dir)
            if folder:
                report = kind.value()
                course_id = ""
                if report == "statistics" or (report == "ranking" and metric.value() == "subject"):
                    course_id = subject.value()
                    if not course_id:
                        raise ValueError("请选择课程。")
                report_kind = "statistics" if report == "statistics_all" else report
                ranking = report_kind == "ranking"
                paths = app.reports("export_text", report_kind, "", class_id, course_id,
                                    metric.value() if ranking else "total",
                                    ranking and order.value() == "asc", folder, ())
                dialog.destroy()
                app.files_saved(paths)

        dialog.actions(2, "选择目录并导出", lambda: app.try_run(save, dialog))

    ranking_button = button(tabs, "班级排名", lambda: app.try_run(lambda: select_mode("ranking")), True)
    ranking_button.pack(side="left")
    statistics_button = button(tabs, "单科统计", lambda: app.try_run(lambda: select_mode("statistics")))
    statistics_button.pack(side="left")
    button(switch, "导出班级报表", lambda: app.try_run(export_class)).pack(side="right")
    chart_button = button(switch, "导出图表", lambda: app.try_run(export_chart))
    button(controls, "刷新", lambda: app.try_run(refresh)).pack(side="right")
    group.bind("<<ComboboxSelected>>", lambda _: app.try_run(class_selected))
    for control in (metric, order, course):
        control.bind("<<ComboboxSelected>>", lambda _: app.try_run(refresh))
    class_selected()

# 图表和文字共用同一份分段统计，切换显示方式无需重新计算成绩。
def render_distribution(parent, info, chart_type):
    students, recorded, missing, average, high, low, pass_rate, bands, passed, failed = info
    border, content = panel(parent)
    border.pack(fill="both", expand=True)
    stats = ttk.Frame(content, style="Card.TFrame", padding=(22, 14))
    stats.pack(side="right", fill="y")
    tk.Frame(content, bg=LINE, width=1).pack(side="right", fill="y", pady=16)
    stats.columnconfigure(1, weight=1)
    rows = (("已录人数", f"{recorded} / {students}"), ("未录人数", str(missing)),
            ("平均分", number(average)), ("最高分", number(high)), ("最低分", number(low)),
            ("及格人数", str(passed)), ("不及格人数", str(failed)),
            ("及格率", "—" if pass_rate is None else f"{pass_rate:.1%}"))
    for index, (title, value) in enumerate(rows):
        stats.rowconfigure(index, weight=1, uniform="stat")
        ttk.Label(stats, text=title, style="CardMuted.TLabel").grid(row=index, column=0, sticky="w", padx=(0, 27))
        ttk.Label(stats, text=value, style="Card.TLabel", font="TkHeadingFont",
                  foreground=ACCENT if index in (2, 7) else INK).grid(row=index, column=1, sticky="e")
    plot = ttk.Frame(content, style="Card.TFrame", padding=(20, 15, 20, 10))
    plot.pack(fill="both", expand=True)
    heading = ttk.Frame(plot, style="Card.TFrame")
    heading.pack(fill="x")
    ttk.Label(heading, text="成绩分布", style="CardSection.TLabel").pack(side="left")
    graph = tk.Canvas(plot, background=WHITE, highlightthickness=0, width=1, height=1)
    graph.pack(fill="both", expand=True, pady=(8, 0))

    def redraw(_event=None):
        for kind, control in views.items():
            control.configure(style="Link.TButton" if kind == chart_type.get() else "Quiet.TButton")
        draw_bands(graph, bands, pie=chart_type.get() == "pie")

    def choose(kind):
        chart_type.set(kind)
        redraw()

    views = {}
    for kind, title in (("pie", "饼图"), ("bar", "柱状图")):
        control = button(heading, title, lambda kind=kind: choose(kind))
        control.pack(side="right", padx=(8, 0))
        views[kind] = control
    graph.bind("<Configure>", redraw)


BAND_COLORS = ("#bd624c", "#d39543", "#4c9b92", "#487fbc", "#234f8d")

# 根据分段人数绘制柱状图或饼图，画布尺寸决定各部分的位置。
def draw_bands(canvas, bands, *, pie=False):
    canvas.delete("all")
    width, height = canvas.winfo_width(), canvas.winfo_height()
    if width < 100 or height < 90:
        return
    total = sum(count for _, _, _, count in bands)
    if not total:
        canvas.create_text(width / 2, height / 2, text="当前课程还没有成绩", fill=MUTED, font="TkDefaultFont")
        return
    if pie:
        diameter = min(width * .5, height - 36)
        x, y = width * .29, height / 2
        radius = diameter / 2
        start = 90
        step = min(height / len(bands), 44)
        for i, ((low, high, closed, count), color) in enumerate(zip(bands, BAND_COLORS)):
            extent = 360 * count / total
            rect = (x - radius, y - radius, x + radius, y + radius)
            if count == total:
                canvas.create_oval(*rect, outline="", fill=color)
            elif count:
                canvas.create_arc(*rect, start=start, extent=-extent, outline=WHITE, width=2, fill=color)
            start -= extent
            key_y = y + (i - (len(bands) - 1) / 2) * step
            key_x = width * .59
            canvas.create_rectangle(key_x, key_y - 5, key_x + 10, key_y + 5, fill=color, outline="")
            label = f"[{low:g}, {high:g}{']' if closed else ')'}"
            canvas.create_text(key_x + 19, key_y, text=label, anchor="w", fill=INK, font="SgmCaptionFont")
            canvas.create_text(width - 6, key_y, text=f"{count / total:.0%}", anchor="e", fill=INK, font="TkHeadingFont")
        return
    left, right = 35, width - 6
    top, bottom = 42, height - 44
    peak = max(count for _, _, _, count in bands)
    interval = max(1, math.ceil(peak / 4))
    ceiling = math.ceil(peak / interval) * interval
    for tick in range(0, ceiling + 1, interval):
        y = bottom - (bottom - top) * tick / ceiling
        canvas.create_line(left, y, right, y, fill=LINE)
        canvas.create_text(left - 10, y, text=str(tick), anchor="e", fill=MUTED, font="SgmCaptionFont")
    band_width = (right - left) / len(bands)
    for i, (low, high, closed, count) in enumerate(bands):
        center = left + band_width * (i + .5)
        bar_end = bottom - (bottom - top) * count / ceiling
        half = min(39, band_width * .24)
        if count:
            canvas.create_rectangle(center - half, bar_end, center + half, bottom,
                                    fill=ACCENT if count == peak else "#729bcb", outline="")
        canvas.create_text(center, bar_end - 5, anchor="s", text=f"{count} 人", fill=INK, font="TkHeadingFont")
        canvas.create_text(center, bottom + 9, anchor="n", text=f"[{low:g}, {high:g}{']' if closed else ')'}",
                           fill=MUTED, font="SgmCaptionFont")


AUDIT_ACTIONS = {
    "auth.login": "登录", "auth.logout": "退出登录", "auth.password_change": "修改密码",
    "account.initialize_admin": "初始化管理员", "account.create": "创建账号",
    "account.delete": "删除账号", "account.enable": "启用账号", "account.disable": "禁用账号",
    "account.list": "查看账号", "account.reset_password": "重置密码",
    "student.search": "查询学生", "student.get": "查看学生", "student.create": "新增学生",
    "student.delete": "删除学生", "student.update": "修改学生资料",
    "class.list": "查询班级", "class.save": "保存班级", "class.delete": "删除班级",
    "teacher.list": "查询教师", "teacher.save": "保存教师", "teacher.delete": "删除教师",
    "course.list": "查询课程", "course.save": "保存课程", "course.delete": "删除课程",
    "grade.list": "查看成绩", "grade.upsert": "保存成绩", "grade.delete": "删除成绩",
    "grade.import": "批量导入成绩", "analytics.rank": "查询排名", "analytics.summary": "个人汇总",
    "analytics.statistics": "查看统计", "report.export": "导出报表", "chart.export": "导出图表",
    "audit.query": "查询日志", "audit.clear": "清空日志", "backup.create": "创建备份",
    "backup.restore": "恢复备份",
}

AUDIT_TARGETS = {"accounts": "全部账号", "audit": "日志", "database": "数据库", "grades": "成绩"}

# 管理员、教师和学生共用日志页，查询结果的可见范围由服务层限定。
def page_audit(app):
    personal = app.role == "student"
    body = app.page("登录记录" if personal else "操作日志")
    controls = toolbar(body)
    headings = ("时间", "用户名", "角色", "操作", "对象", "结果")
    grid = Grid(body, headings, widths=(150, 140, 84, 132, 109, 68))
    grid.pack(fill="both", expand=True)
    filters = [""] * 5
    records = []

    def refresh():
        records[:] = reversed(app.reports("audit", *filters))
        grid.replace((timestamp[5:19].replace("T", " ", 1), username,
                      ROLE_NAMES.get(role, "未知"), AUDIT_ACTIONS.get(action, action),
                      AUDIT_TARGETS.get(target, target) or "—", "成功" if result == 0 else "失败")
                     for timestamp, username, _, role, action, target, result, _ in records)
        app.status(f"{len(records)} 条记录    双击可查看详情")

    def details():
        index = int(grid.tree.selection()[0])
        time, username, account_id, role, action, target, result, detail = records[index]
        dialog = Dialog(app.root, "日志详情")
        values = (("时间", time), ("操作人", f"{username}    {ROLE_NAMES.get(role, '未知')}"),
                  ("账号 ID", account_id or "—"), ("操作", AUDIT_ACTIONS.get(action, action)),
                  ("动作代码", action), ("对象", target or "—"),
                  ("结果", ERROR_NAMES[result] if 0 <= result < len(ERROR_NAMES) else str(result)),
                  ("说明", audit_description(result, detail) or "—"))
        for i, (label, value) in enumerate(values):
            ttk.Label(dialog.body, text=label, style="Subtitle.TLabel").grid(row=i, column=0, sticky="nw", padx=(0, 20), pady=4)
            ttk.Label(dialog.body, text=value, wraplength=400, justify="left").grid(row=i, column=1, sticky="w", pady=4)
        button(dialog.body, "关闭", dialog.destroy).grid(row=len(values), column=1, sticky="e", pady=(12, 0))

    grid.on_open(details)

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
            previous = filters[:]
            for i, value in values.items():
                filters[i] = value.get().strip()
            try:
                refresh()
            except (RuntimeError, ValueError):
                filters[:] = previous
                raise
            dialog.destroy()

        dialog.actions(6, "应用筛选", lambda: app.try_run(apply, dialog))
    # 导出沿用当前筛选项，保证文件和页面采用相同的筛选条件。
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

# 恢复备份会替换当前数据并结束会话，成功后切回登录页。
def page_backups(app):
    body = app.page("备份与恢复")
    card = ttk.Frame(body, style="Card.TFrame", padding=24)
    card.pack(fill="x")
    ttk.Label(card, text="当前数据目录", style="CardMuted.TLabel").pack(anchor="w")
    location = ttk.Label(card, text=str(app.data_dir), style="Card.TLabel", wraplength=620, justify="left")
    location.pack(anchor="w", pady=(4, 18))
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

# 用当前登录账号绑定的学号读取个人资料。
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
