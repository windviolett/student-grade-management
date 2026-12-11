# 成绩管理系统桌面版

桌面版使用 Tk 显示界面，账号、档案、成绩和报表仍由项目的 C++ 服务处理。以下命令在 Ubuntu 22.04 桌面或启用 WSLg 的 Ubuntu 22.04 下从仓库根目录运行。

## 构建

```bash
sudo apt install build-essential cmake libssl-dev python3-dev python3-tk
desktop=workspaces/a_foundation/app/desktop
cmake -S "$desktop" -B "$desktop/build"
cmake --build "$desktop/build" --parallel
```

## 答辩演示

首次运行时生成一套虚构档案、成绩和演示账号。目录已经存在时，直接运行最后一行。

```bash
demo=workspaces/a_foundation/runtime/defense-demo
python3 "$desktop/demo.py" "$demo"
python3 "$desktop/desktop.py" --demo --data-dir "$demo"
```

登录页可以快捷进入管理员、教师 T001 和学生 S001。右上角可切换身份、调整字号或全屏。退出登录后点击「还原演示数据」可以恢复初始状态。样例和演示账号在本机生成，恢复前的副本留在对应演示目录中。

## 日常使用

```bash
python3 "$desktop/desktop.py"
```

普通模式使用 `data/live/`，首次打开会提示创建管理员。可在登录页切换数据目录，也可用 `--data-dir` 指定目录。答辩演示请使用独立目录。
