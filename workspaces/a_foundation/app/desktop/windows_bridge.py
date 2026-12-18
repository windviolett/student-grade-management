"""Windows 上的 Tk 窗口通过子进程调用 WSL 中的 C++ 服务。"""

import json
from pathlib import Path, PureWindowsPath
import subprocess
import sys

HERE = Path(__file__).resolve()
FILE_ARGUMENT = {"import_grades": 0, "backup": 0, "restore": 0, "export_chart": 3, "export_text": 6}

# 将文件选择框返回的路径转为 Linux 进程可以访问的形式。
def linux_path(value):
    path = PureWindowsPath(value)
    head = path.drive.split("\\")
    if head[2:3] and head[2].lower() in ("wsl.localhost", "wsl$") and head[-1] == HERE.drive.split("\\")[-1]:
        return "/" + "/".join(path.parts[1:])
    if path.is_absolute() and len(path.drive) == 2:
        return "/mnt/" + path.drive[0].lower() + "/" + "/".join(path.parts[1:])
    raise ValueError("请选择本机磁盘或当前 Ubuntu 中的路径。")


def windows_path(value):
    if value.startswith("/mnt/") and len(value) >= 7 and value[6] == "/":
        return str(PureWindowsPath(value[5].upper() + ":/", value[7:]))
    return str(PureWindowsPath(HERE.anchor, value.lstrip("/")))

# 在同一个子进程中保持连接，页面间共享会话和数据目录锁。
class Connection:
    def __init__(self):
        distribution = HERE.drive.split("\\")[-1]
        self.worker = subprocess.Popen(
            ["wsl.exe", "--distribution", distribution, "--exec", "python3", "-B", linux_path(HERE)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW,
            text=True, encoding="utf-8",
        )

    def request(self, area, action, args):
        self.worker.stdin.write(json.dumps([area, action, args]) + "\n")
        self.worker.stdin.flush()
        line = self.worker.stdout.readline()
        if not line:
            raise RuntimeError("无法连接 Ubuntu 中的成绩管理服务，请重新打开程序。")
        success, value = json.loads(line)
        if not success:
            raise RuntimeError(value)
        return value

    def close(self):
        self.worker.stdin.close()
        self.worker.wait()
        self.worker.stdout.close()


def open_database(directory):
    connection = Connection()
    try:
        connection.request("database", "open", (linux_path(directory),))
    except Exception:
        connection.close()
        raise
    return connection


def restore_initial_demo(directory):
    connection = Connection()
    try:
        connection.request("database", "restore_demo", (linux_path(directory),))
    finally:
        connection.close()

# 只转换涉及文件的参数和结果，账号、学号等普通文本保持原值。
def call(connection, area, action, args):
    if action in FILE_ARGUMENT:
        args = list(args)
        index = FILE_ARGUMENT[action]
        args[index] = linux_path(args[index])
    value = connection.request(area, action, args)
    if action == "backup":
        return windows_path(value)
    if action in {"export_chart", "export_text"}:
        return [windows_path(path) for path in value]
    return value


def as_tuple(value):
    return tuple(as_tuple(item) for item in value) if isinstance(value, list) else value

# 在子进程中逐行读取请求，执行后按相同顺序返回结果。
def serve():
    from desktop import bridge, legacy_console_running
    from demo import restore_initial_demo

    database = None
    for request in sys.stdin:
        try:
            area, action, args = json.loads(request)
            if area == "database":
                directory = Path(args[0]).resolve()
                if legacy_console_running(directory):
                    raise RuntimeError("请先关闭正在使用此数据目录的终端程序。")
                if action == "open":
                    database = bridge.open_database(str(directory))
                elif action == "restore_demo":
                    restore_initial_demo(directory)
                else:
                    raise ValueError("未知的数据库操作。")
                value = None
            else:
                value = bridge.call(database, area, action, as_tuple(args))
            result = (True, value)
        except (OSError, ValueError, RuntimeError, TypeError) as error:
            result = (False, str(error))
        print(json.dumps(result), flush=True)


if __name__ == "__main__":
    serve()
