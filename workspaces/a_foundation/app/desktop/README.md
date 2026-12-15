# 成绩管理系统桌面版

桌面版使用 Tk 显示图形界面，账号、权限、档案、成绩和报表由项目原有的 C++ 服务处理。Ubuntu 桌面和 Windows 原生窗口共用这一套服务。

## 构建桌面模块

在 Ubuntu 22.04 或 WSL 的 Ubuntu 22.04 里，从仓库根目录运行以下命令。

```bash
sudo apt install build-essential cmake libssl-dev python3-dev python3-tk
desktop=workspaces/a_foundation/app/desktop
cmake -S "$desktop" -B "$desktop/build"
cmake --build "$desktop/build" --parallel
```

## 准备答辩演示

第一次使用时，在同一个终端生成一套虚构档案、成绩和演示账号。已有演示库可以直接打开，脚本会拒绝覆盖已有目录。

```bash
demo=workspaces/a_foundation/runtime/defense-demo
python3 "$desktop/demo.py" "$demo"
```

登录页可以直接选择管理员（`demo_admin`）、教师（`t001`）或学生（`s001`）。新建演示库时，三个快捷账号共用一个本机生成的简短密码。需要手动登录时，可在演示目录的 `.sgm-defense-demo.json` 中查看初始登录信息。请把该文件和演示数据留在本机。

### Ubuntu 桌面或 WSLg

```bash
python3 "$desktop/desktop.py" --demo --data-dir "$demo"
```

### Windows 原生窗口

Windows 上需要带 Tk 的 Python 3.10 或更新版本。先在 WSL 中完成上面的构建和演示库准备。在资源管理器中通过 `\\wsl.localhost` 打开 Ubuntu 里的仓库根目录，从这里打开 PowerShell，运行以下命令。

```powershell
$root = (Get-Location).Path
python -B "$root\workspaces\a_foundation\app\desktop\desktop.py" --demo --data-dir "$root\workspaces\a_foundation\runtime\defense-demo"
```

Windows 负责显示窗口，WSL 子进程通过标准输入和输出调用 C++ 服务，无需启动 WSLg。使用其他演示目录时，把 `--data-dir` 改为同一发行版中的实际演示目录。

## 演示操作

1. 管理员进入学生档案，可按班级、学号或姓名查询，查看账号和班级的绑定关系。
2. 右上角切换到教师，双击成绩表中的分数或「未录入」单元格，输入分数后按回车。在「成绩分析」中查看班级排名、单科分布和统计结果。
3. 切换到学生，核对本人的成绩、平均分、绩点和班内名次。再切回管理员，从「操作日志」查询刚才的修改。

在「显示」中调整字号，按 F11 切换全屏，按 Esc 退出全屏。退出登录后点击「还原演示数据」会恢复预设账号与初始成绩。需要保留现场修改时，请先由管理员创建备份。

## 日常使用

在 Ubuntu 中从仓库根目录启动普通模式。

```bash
python3 workspaces/a_foundation/app/desktop/desktop.py
```

普通模式使用 `data/live/`，首次打开会提示创建管理员。可在登录页切换数据目录，也可用 `--data-dir` 指定目录。答辩演示请使用独立目录。
