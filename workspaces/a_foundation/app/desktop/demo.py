"""Prepare and open the separate dataset used in the live presentation."""

import argparse
from dataclasses import dataclass
import json
import os
from pathlib import Path
from secrets import randbelow, token_urlsafe
import sys
from tempfile import NamedTemporaryFile, TemporaryDirectory, mkdtemp

MARKER = ".sgm-defense-demo.json"
ROLES = ("admin", "teacher", "student")
ROLE_LABELS = {"admin": "管理员", "teacher": "教师 T001", "student": "学生 S001"}
TEACHERS = (("T001", "李文清"), ("T002", "何志远"))
CLASSES = (("C01", "计科一班", "T001"), ("C02", "计科二班", "T002"))
STUDENTS = (
    ("S001", "林悦", "女", "C01"), ("S002", "陈子航", "男", "C01"),
    ("S003", "宋雨桐", "女", "C01"), ("S004", "周扬", "男", "C01"),
    ("S005", "徐嘉宁", "女", "C02"),
)
APP_DIR = Path(__file__).resolve().parent
PROJECT = APP_DIR.parents[3]


@dataclass(frozen=True)
class DemoPreset:
    accounts: dict
    update_file: Path
    baseline: Path

    @classmethod
    def load(cls, directory):
        with (directory / MARKER).open(encoding="utf-8") as source:
            data = json.load(source)
        if data.get("kind") != "sgm-defense-demo-v1":
            raise ValueError("此目录缺少有效的答辩演示配置。")

        def local_file(key):
            path = (directory / data[key]).resolve(strict=True)
            if not path.is_relative_to(directory) or not path.is_file():
                raise ValueError("找不到演示目录中的预置文件。")
            return path

        accounts = {role: tuple(data["accounts"][role]) for role in ROLES}
        if any(len(login) != 2 or not all(isinstance(value, str) and value for value in login)
               for login in accounts.values()):
            raise ValueError("演示账号配置不完整。")
        return cls(accounts, local_file("update_file"), local_file("baseline"))


def restore_initial_demo(directory):
    """Recover a prepared demo when its preset administrator can no longer sign in."""
    import fcntl

    directory = Path(directory).resolve(strict=True)
    preset = DemoPreset.load(directory)
    sys.path.insert(0, str(APP_DIR / "build"))
    import _sgm_desktop as bridge

    lease = os.open(directory, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
    try:
        try:
            fcntl.flock(lease, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            raise RuntimeError("请先关闭正在使用此演示库的其他窗口。") from error

        live = directory / "state.txt"
        if not live.is_file() or live.resolve() != live or (directory / "state.txt.tmp").exists():
            raise RuntimeError("演示状态文件异常，无法安全还原。")

        baseline = preset.baseline.read_bytes()
        with TemporaryDirectory(prefix="sgm-demo-restore-check-") as trial:
            (Path(trial) / "state.txt").write_bytes(baseline)
            db = bridge.open_database(trial)
            for role in ROLES:
                account = bridge.call(db, "account", "login", preset.accounts[role])
                if account[2] != role or account[4]:
                    raise RuntimeError("演示备份中的账号状态无效。")
                bridge.call(db, "account", "logout", ())
            del db

        recovery = directory / "recovery"
        recovery.mkdir(mode=0o700, exist_ok=True)
        if recovery.resolve() != recovery:
            raise RuntimeError("演示备份目录指向了其他位置。")
        archive = Path(mkdtemp(prefix="before-demo-reset-", dir=recovery)) / "state.txt"
        with archive.open("xb") as saved:
            os.fchmod(saved.fileno(), 0o600)
            saved.write(live.read_bytes())
            saved.flush()
            os.fsync(saved.fileno())

        candidate = None
        try:
            with NamedTemporaryFile(dir=directory, prefix=".demo-restore-", delete=False) as output:
                candidate = Path(output.name)
                output.write(baseline)
                output.flush()
                os.fsync(output.fileno())
            os.replace(candidate, live)
            os.fsync(lease)
        finally:
            if candidate is not None:
                candidate.unlink(missing_ok=True)
        return archive
    finally:
        os.close(lease)


def prepare(directory, example_file):
    """Build the snapshot with the same service calls used by the desktop forms."""
    directory = Path(directory).resolve()
    if directory.exists():
        raise FileExistsError(f"演示目录已存在：{directory}")

    sys.path.insert(0, str(APP_DIR / "build"))
    import _sgm_desktop as bridge

    directory.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=".sgm-defense-", dir=directory.parent) as temporary:
        draft = Path(temporary) / "prepared"
        draft.mkdir(mode=0o700)
        database = bridge.open_database(str(draft))

        def call(area, action, *args):
            return bridge.call(database, area, action, args)

        # Only the three local demo shortcuts share a short, per-dataset password.
        demo_password = f"demo{randbelow(10000):04d}"
        admin = ("demo_admin", demo_password)
        initial_admin = token_urlsafe(18)
        call("account", "initialize", admin[0], initial_admin)
        call("account", "login", admin[0], initial_admin)
        call("account", "change_password", initial_admin, admin[1])
        call("account", "login", *admin)

        for teacher_id, name in TEACHERS:
            call("records", "save_teacher", teacher_id, name, "", False)
        for course_id, name in (("CPP", "C++程序设计"), ("MATH", "数学")):
            call("records", "save_course", course_id, name, 1.0, False)
        for class_id, name, teacher in CLASSES:
            call("records", "save_class", class_id, name, teacher, ("CPP", "MATH"), False)
        for student_id, name, gender, class_id in STUDENTS:
            call("records", "save_student", student_id, name, gender, "2026", class_id, "", False)

        people = (("T001", "teacher"), ("T002", "teacher"),
                  ("S001", "student"), ("S002", "student"), ("S003", "student"))
        batch = [(key, key.lower(), role, key, token_urlsafe(18)) for key, role in people]
        call("account", "create_accounts", *batch)
        committed, inserted, updated, issues = call("records", "import_grades", str(example_file), False)
        if (committed, inserted, updated, issues) != (True, 9, 0, []):
            raise RuntimeError(f"初始成绩导入异常：{issues}")
        expected = [("S001", 1, 170.0), ("S002", 1, 170.0), ("S004", 3, 160.0)]
        initial = call("reports", "ranking", "C01", "total", "", False)
        if [(student, rank, value) for rank, student, _, value in initial] != expected:
            raise RuntimeError("演示初始排名和样例不一致。")

        accounts = {"admin": admin}
        call("account", "logout")
        for key, username, role, _, first in batch:
            password = demo_password if key in {"S001", "T001"} else token_urlsafe(18)
            call("account", "login", username, first)
            call("account", "change_password", first, password)
            if key in {"S001", "T001"}:
                accounts[role] = (username, password)

        call("account", "login", *admin)
        baseline = Path(call("reports", "backup", str(draft / "baseline")))
        call("account", "logout")

        update_file = draft / "演示成绩调整.txt"
        update_file.write_text(
            "SGM_GRADES\t1\nstudent_id\tcourse_id\tscore\nS001\tCPP\t85.00\nS004\tCPP\t75.00\n",
            encoding="utf-8",
        )
        marker = draft / MARKER
        marker.write_text(json.dumps({
            "kind": "sgm-defense-demo-v1",
            "accounts": accounts,
            "update_file": update_file.name,
            "baseline": baseline.relative_to(draft).as_posix(),
        }, ensure_ascii=False, indent=2), encoding="utf-8")
        marker.chmod(0o600)

        del call, database
        draft.rename(directory)
    return directory


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="创建一套独立的答辩演示数据")
    parser.add_argument("directory", type=Path, nargs="?", default=PROJECT / "runtime/defense-demo")
    options = parser.parse_args()
    print(prepare(options.directory, PROJECT / "data/examples/grades_valid.txt"))
