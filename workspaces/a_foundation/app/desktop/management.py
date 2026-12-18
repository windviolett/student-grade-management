import tkinter as tk
from tkinter import messagebox, ttk

from widgets import (ROLE_NAMES, Choice, Dialog, Grid, button, choose_field, field,
                     named_choices, toolbar)

RECORDS = {
    "students": ("学生档案", "学生", ("学号", "姓名", "性别", "年级", "班级", "联系方式")),
    "teachers": ("教师档案", "教师", ("教师编号", "姓名", "联系方式")),
    "classes": ("班级管理", "班级", ("班级编号", "班级名称", "班主任", "课程")),
    "courses": ("课程管理", "课程", ("课程编号", "课程名称", "学分")),
}

# 教师、班级、课程和学生共用档案页，用类别选择字段和操作。
def page_records(app, key):
    title, noun, headings = RECORDS[key]
    body = app.page(title)
    controls = toolbar(body)
    widths = (82, 100, 70, 86, 119, 198) if key == "students" else None
    grid = Grid(body, headings, widths=widths, multiple=app.role == "admin")
    grid.pack(fill="both", expand=True)
    records = []
    query = tk.StringVar(body)
    if key == "students":
        classes = Choice(controls, [], width=14)
        classes.pack(side="left", padx=(0, 10))
        classes.bind("<<ComboboxSelected>>", lambda _: app.try_run(refresh))
        lookup = ttk.Entry(controls, textvariable=query, width=13)
        lookup.pack(side="left", padx=(0, 8))
        lookup.bind("<Return>", lambda _: app.try_run(refresh))
        button(controls, "查询", lambda: app.try_run(refresh)).pack(side="left")
        hint = ttk.Label(lookup, text="学号或姓名", style="CardMuted.TLabel", cursor="xterm")
        hint.bind("<Button-1>", lambda _: lookup.focus_set())
        lookup.bind("<FocusIn>", lambda _: hint.place_forget())
        lookup.bind("<FocusOut>", lambda _: hint.place(x=8, rely=.5, anchor="w") if not query.get() else None)
        hint.place(x=8, rely=.5, anchor="w")

    def refresh():
        if key == "students":
            groups = app.records("classes")
            class_names = {row[0]: row[1] for row in groups}
            classes.set_options([("", "全部班级"), *named_choices(groups)], classes.value())
            collection = app.records(key, classes.value(), query.get().strip())
        elif key == "courses":
            collection = app.records(key, "")
        else:
            collection = app.records(key)
        records[:] = collection
        if key in {"students", "teachers"}:
            grid.tree["displaycolumns"] = "#all" if any(row[-1] for row in records) else grid.columns[:-1]
        if key == "students":
            grid.replace((*row[:4], class_names.get(row[4], row[4]), row[5] or "—") for row in records)
        elif key == "classes":
            teachers = {row[0]: row[1] for row in app.records("teachers")}
            courses = {row[0]: row[1] for row in app.records("courses", "")}
            grid.replace((cid, name, teachers.get(teacher, teacher),
                          "、".join(courses.get(course, course) for course in subjects) or "—")
                         for cid, name, teacher, subjects in records)
        else:
            grid.replace(tuple(value if value != "" else "—" for value in row) for row in records)
        app.status(f"{len(records)} 条{noun}档案" if key in {"students", "teachers"} else f"{len(records)} 条记录")

    def edit():
        selected = grid.selected()
        if len(selected) != 1:
            raise ValueError("请选择一条要修改的记录。")
        chosen = next(row for row in records if row[0] == selected[0][0])
        edit_record(app, key, chosen, refresh)

    def remove():
        selected = grid.selected()
        if not selected:
            raise ValueError("请选择要删除的记录。")
        if messagebox.askyesno("确认删除", f"删除选中的 {len(selected)} 条{noun}记录？", parent=app.root):
            app.records(f"delete_{key}", tuple(row[0] for row in selected))
            refresh()
            app.status("删除成功")

    if app.role == "admin":
        button(controls, f"新增{noun}", lambda: app.try_run(lambda: edit_record(app, key, None, refresh)), True).pack(side="right")
        button(controls, "删除", lambda: app.try_run(remove)).pack(side="right", padx=(0, 8))
    if app.role == "admin" or key == "students":
        button(controls, "修改", lambda: app.try_run(edit)).pack(side="right", padx=(0, 8))
        grid.on_open(lambda: app.try_run(edit))
    if key != "students":
        button(controls, "刷新", lambda: app.try_run(refresh)).pack(side="left")
    refresh()

# 新增和编辑共用表单，编辑时沿用原档案的编号。
def edit_record(app, key, record, refresh):
    _, noun, headings = RECORDS[key]
    editing = record is not None
    rows = record if editing else ("",) * len(headings)
    classes = named_choices(app.records("classes")) if key == "students" and app.role == "admin" else []
    if key == "classes":
        teachers = named_choices(app.records("teachers"))
        courses = app.records("courses", "")
        if not teachers:
            raise ValueError("请先在教师档案中新增班主任。")
    if key == "students" and app.role == "admin" and not classes:
        raise ValueError("请先建立学生所属班级。")

    dialog = Dialog(app.root, ("修改" if editing else "新增") + noun)
    frame = dialog.body
    identifier = field(frame, headings[0], 0, rows[0], locked=editing)
    name = field(frame, "姓名" if key in {"students", "teachers"} else headings[1], 1, rows[1])

    if key == "teachers":
        contact = field(frame, "联系方式（可留空）", 2, rows[2])
        gather = lambda: (identifier.get().strip(), name.get().strip(), contact.get().strip())
        action_row = 3
    elif key == "courses":
        credits = field(frame, "学分", 2, rows[2] if editing else "1")
        def gather():
            try:
                value = float(credits.get())
            except ValueError:
                raise ValueError("请填写有效的学分。") from None
            return identifier.get().strip(), name.get().strip(), value
        action_row = 3
    elif key == "classes":
        teacher = choose_field(frame, "班主任", 2, teachers, rows[2])
        ttk.Label(frame, text="应修课程（可多选）").grid(row=3, column=0, sticky="nw", padx=(0, 14), pady=6)
        selected = tk.Listbox(frame, selectmode=tk.MULTIPLE, exportselection=False, height=5,
                              borderwidth=1, relief="solid", highlightthickness=0)
        selected.grid(row=3, column=1, sticky="ew", pady=6)
        existing = rows[3] if editing else []
        for i, course in enumerate(courses):
            selected.insert("end", f"{course[1]}  ·  {course[0]}")
            if course[0] in existing:
                selected.selection_set(i)
        gather = lambda: (identifier.get().strip(), name.get().strip(), teacher.value(),
                          tuple(courses[i][0] for i in selected.curselection()))
        action_row = 4
    else:
        gender = field(frame, "性别", 2, rows[2])
        year = field(frame, "年级", 3, rows[3], locked=app.role == "teacher")
        if app.role == "admin":
            grade_class = choose_field(frame, "班级", 4, classes, rows[4]).value
        else:
            grade_class = field(frame, "班级编号", 4, rows[4], locked=True).get
        contact = field(frame, "联系方式（可留空）", 5, rows[5])
        gather = lambda: (identifier.get().strip(), name.get().strip(), gender.get().strip(),
                          year.get().strip(), grade_class(), contact.get().strip())
        action_row = 6

    def save():
        singular = {"students": "student", "teachers": "teacher", "courses": "course", "classes": "class"}[key]
        app.records("save_" + singular, *gather(), editing)
        dialog.destroy()
        refresh()
        app.status("档案已保存" if key in {"students", "teachers"} else "记录已保存")

    dialog.actions(action_row, "保存", lambda: app.try_run(save, dialog))

# 账号页把选中的编号交给批量接口，不依赖列表中的显示顺序。
def page_accounts(app):
    body = app.page("账号管理")
    controls = toolbar(body)
    grid = Grid(body, ("账号 ID", "用户名", "角色", "启用状态", "密码状态", "绑定档案"),
                widths=(95, 145, 80, 112, 112, 115), multiple=True)
    grid.pack(fill="both", expand=True)

    def refresh():
        grid.replace([(account, username, ROLE_NAMES[role], "启用" if enabled else "禁用",
                       "待改密" if changing else "已改密", student or teacher or "—")
                      for account, username, role, enabled, changing, student, teacher in app.accounts("accounts")])
        app.status(f"{len(grid.values)} 个账号")

    def selected_ids():
        ids = tuple(row[0] for row in grid.selected())
        if not ids:
            raise ValueError("请先选择账号。")
        return ids

    def toggle(enabled):
        ids = selected_ids()
        label = "启用" if enabled else "禁用"
        if not enabled and not messagebox.askyesno("禁用账号", f"禁用 {len(ids)} 个选中账号并结束其登录会话？",
                                                  parent=app.root):
            return
        app.accounts("enable_accounts", ids, enabled)
        refresh()
        app.status(f"已{label} {len(ids)} 个账号")

    def remove():
        ids = selected_ids()
        if messagebox.askyesno("删除账号", f"删除选中的 {len(ids)} 个账号？", parent=app.root):
            app.accounts("delete_accounts", ids)
            refresh()
            app.status(f"已删除 {len(ids)} 个账号")

    button(controls, "创建账号", lambda: app.try_run(lambda: edit_accounts(app, refresh)), True).pack(side="left")
    button(controls, "启用", lambda: app.try_run(lambda: toggle(True))).pack(side="left", padx=(8, 0))
    button(controls, "禁用", lambda: app.try_run(lambda: toggle(False))).pack(side="left", padx=(8, 0))
    button(controls, "重置密码", lambda: app.try_run(lambda: reset_accounts(app, selected_ids(), refresh))).pack(side="left", padx=(8, 0))
    button(controls, "删除", lambda: app.try_run(remove)).pack(side="right")
    refresh()

# 先把完整的账号资料加入待创建列表，再一次提交。
def edit_accounts(app, refresh):
    current = app.accounts("accounts")
    linked_teachers = {row[6] for row in current}
    linked_students = {row[5] for row in current}
    teachers = named_choices(row for row in app.records("teachers") if row[0] not in linked_teachers)
    students = named_choices(row for row in app.records("students", "", "") if row[0] not in linked_students)

    dialog = Dialog(app.root, "创建账号", width=620)
    frame = dialog.body
    default_role = "teacher" if teachers else ("student" if students else "admin")
    role = choose_field(frame, "角色", 0, [("teacher", "教师"), ("student", "学生"), ("admin", "管理员")], default_role)
    binding = choose_field(frame, "绑定档案", 1, teachers)
    id_var = field(frame, "账号 ID", 2)
    username = field(frame, "登录用户名", 3)
    password = field(frame, "初始密码（8–64 字节）", 4, secret=True)
    queued = []
    table = Grid(frame, ("账号 ID", "登录用户名", "角色", "绑定档案"), height=2)
    table.grid(row=7, column=0, columnspan=2, sticky="nsew", pady=8)
    frame.rowconfigure(7, weight=1)
    hint = tk.StringVar(frame)
    ttk.Label(frame, textvariable=hint, style="Subtitle.TLabel").grid(row=5, column=0, columnspan=2, sticky="w")

    def fill_from_binding(_event=None):
        selected = binding.value()
        id_var.set(selected)
        username.set(selected.lower())
    # 切换角色时只列出可绑定的档案，并排除本批已选的人员。
    def refresh_bindings(_event=None):
        queued_links = {(item[2], item[3]) for item in queued}
        if role.value() == "admin":
            binding.set_options([("", "管理员无需人员档案")])
            hint.set("")
        else:
            available = teachers if role.value() == "teacher" else students
            binding.set_options((key, label) for key, label in available if (role.value(), key) not in queued_links)
            hint.set("" if binding.value() else "暂无可绑定档案，请先建立人员档案。")
        fill_from_binding()

    def redraw_queue():
        table.replace((key, login, ROLE_NAMES[kind], person or "—") for key, login, kind, person, _ in queued)

    def user_input():
        kind = role.value()
        person = binding.value()
        if kind != "admin" and not person:
            raise ValueError("请选择已有教师或学生档案。")
        key = id_var.get().strip()
        login = username.get().strip()
        initial = password.get()
        if not key or not login:
            raise ValueError("请填写账号 ID 和登录用户名。")
        if not 8 <= len(initial.encode("utf-8")) <= 64:
            raise ValueError("初始密码需要 8–64 字节。")
        return key, login, kind, person, initial

    def enqueue():
        item = user_input()
        if any(row[0] == item[0] or row[1].lower() == item[1].lower() for row in queued):
            raise ValueError("待创建列表中已有该账号 ID 或用户名。")
        queued.append(item)
        password.set("")
        redraw_queue()
        refresh_bindings()

    def dequeue():
        ids = {row[0] for row in table.selected()}
        queued[:] = [item for item in queued if item[0] not in ids]
        redraw_queue()
        refresh_bindings()

    def submit():
        batch = list(queued)
        if password.get() or not batch:
            batch.append(user_input())
        app.accounts("create_accounts", *batch)
        queued.clear()
        password.set("")
        dialog.destroy()
        refresh()
        app.status(f"已创建 {len(batch)} 个账号")

    actions = ttk.Frame(frame)
    actions.grid(row=6, column=0, columnspan=2, sticky="w", pady=(8, 0))
    button(actions, "加入列表", lambda: app.try_run(enqueue, dialog)).pack(side="left")
    button(actions, "移除", dequeue).pack(side="left", padx=8)
    role.bind("<<ComboboxSelected>>", refresh_bindings)
    binding.bind("<<ComboboxSelected>>", fill_from_binding)
    refresh_bindings()
    dialog.actions(8, "创建", lambda: app.try_run(submit, dialog))

# 批量重置使用选中的账号编号，下一次登录时需自行修改密码。
def reset_accounts(app, ids, refresh):
    dialog = Dialog(app.root, "设置临时密码")
    ttk.Label(dialog.body, text=f"为 {len(ids)} 个账号设置临时密码。重新登录后需改密。").grid(
        row=0, column=0, columnspan=2, sticky="w", pady=(0, 8))
    secret = field(dialog.body, "临时密码（8–64 字节）", 1, secret=True)

    def save():
        app.accounts("reset_passwords", *((account_id, secret.get()) for account_id in ids))
        secret.set("")
        dialog.destroy()
        refresh()
        app.status("临时密码已设置")

    dialog.actions(2, "确认重置", lambda: app.try_run(save, dialog))
