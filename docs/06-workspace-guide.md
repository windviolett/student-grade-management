# 三人独立工作区使用说明

三人各自管理一个完整模块目录，源码、私有头文件、测试、模块说明和构建配置都留在自己的范围。共享合同只保留一份。各自在自己的电脑使用独立克隆和分支；同一台电脑并行开发时也使用不同克隆或 Git 工作树，避免共用工作目录及暂存区。

本次已建立下列三个模块目录及规则，没有额外创建三份完整 Git 克隆。目录和 AGENTS 是协作边界，修改范围脚本提供额外检查；它们不构成操作系统权限隔离。

## 每个人从哪里开始

| 成员 | 工作目录 | 先读的文件 | 公开入口 |
| --- | --- | --- | --- |
| A | `workspaces/a_foundation/` | [AGENTS](../workspaces/a_foundation/AGENTS.md)、[任务说明](../workspaces/a_foundation/TASKS.md) | `sgm/foundation/module.hpp` |
| B | `workspaces/b_academic/` | [AGENTS](../workspaces/b_academic/AGENTS.md)、[任务说明](../workspaces/b_academic/TASKS.md) | `sgm/academic/module.hpp` |
| C | `workspaces/c_analytics/` | [AGENTS](../workspaces/c_analytics/AGENTS.md)、[任务说明](../workspaces/c_analytics/TASKS.md) | `sgm/analysis/module.hpp` |

三人还需读根 [AGENTS.md](../AGENTS.md)。给 AI 分配任务时直接指定本人角色和目录；编辑器可打开完整仓库，使共同头文件可见，修改范围仍限本人工作区。

```text
AGENTS.md       本人的实现和提交规范
TASKS.md        本人的任务及验收要求
CMakeLists.txt  本人的源码列表和测试目标
include/sgm/    公开 module.hpp；detail 内的头文件为私有
src/            生产源码，不放 main 和测试替身
tests/          本人的测试及替身
docs/           模块使用说明
build/          本人构建结果，已忽略
runtime/        本人临时数据和输出，已忽略
```

A 另有 app 目录负责主程序和装配。build、runtime 按需生成，不提交运行数据或编译产物。

## 依赖和装配

业务行为仍以 [contracts.hpp](../include/sgm/contracts.hpp) 为共同合同。三个 module.hpp 是创建和连接模块的公开入口；三个完整模块工厂目前仍待实现。

A 已另外提供 `createAccountIdentityService`，可创建支持账号列表和启停的局部实现，见 [账号对接说明](../workspaces/a_foundation/docs/account-identity.md)。它接收可信运行时注入的依赖；完整 `openFoundation`、B/C 工厂及整套运行时仍待实现。

- A 基础库提供存储、权限、账号、审计及备份，本身不依赖 B/C。
- B 接收存储、权限及日志写接口，返回 IAcademicService。
- C 接收相同接口，报表额外接收权限化日志查询，返回分析和报表服务。
- B/C 不相互链接、不包含另一人的私有头文件。A 的 app 只通过三个公开入口装配。

A 先建立基础运行时，再创建 B/C 服务；先销毁 B/C，再销毁 A，保证注入引用有效。菜单中的 Principal 只用于展示，业务服务每次自行鉴权。

共享合同、根构建、共同文档和工具通过单独的 integration 分支维护。普通 A/B/C 分支不能修改共享文件。集成也不能改写 B/C 私有源码或测试，故障交由作者分别修复。

## 独立构建

以 B 为例，在仓库根执行：

```sh
cmake -S workspaces/b_academic -B workspaces/b_academic/build
cmake --build workspaces/b_academic/build
cmake -E chdir workspaces/b_academic/build ctest --output-on-failure
```

A、C 将目录替换为 a_foundation、c_analytics。Visual Studio 等多配置构建器在 build 时加 `--config Debug`，ctest 加 `-C Debug`；编译器不在 PATH 时按本机工具链指定生成器和编译器路径。

目前各源码列表为空，库是接口目标，构建检查本人公开头文件和共同合同；通过不表示业务完成。开始实现时在本人 CMake 文件的 SGM_A_SOURCES、SGM_B_SOURCES 或 SGM_C_SOURCES 中明确列出自己的 src 下 cpp 文件，构建自动变成静态库。app 和测试文件不能混入生产库。行为测试在本人 CMake 文件追加，使用本人的测试替身。

根目录的 CMake 可以一起检查三个模块。三个实际服务和 A 的 app/main.cpp 完成后，再用 `-DSGM_BUILD_APP=ON` 构建完整程序；缺少入口会明确报错，不生成空壳应用。

## 修改范围检查

使用 Python 3 标准库即可运行，例如 B：

```sh
python tools/check_member_scope.py --member B --base origin/main
```

脚本只读 Git 信息，不提交、删除或切换分支。检查从与 base 的共同祖先开始的提交、暂存、未暂存及未忽略新文件；重命名同时检查原路径和新路径，删除也核验归属。

不传 base 时只检查本地未提交变化。base 不存在会报错，不能假装通过；先更新远端引用或指定真实基线。

A/B/C 只允许自己的树。INTEGRATION 允许共享文件、A 的入口和 B/C 的任务、规范、CMake 及公开 module.hpp 协调，仍拒绝 B/C 私有实现和测试。构建产物与 runtime 即使强制暂存也会被拦截；接口兼容性和数据内容仍需评审。

## 分支 提交与评审

每项功能使用 `work/a/<主题>`、`work/b/<主题>` 或 `work/c/<主题>`；提交示例为 `feat(b): validate imported grades`。共享调整使用 `integration/<主题>`，例如 `build(shared): add module target`。

1. 在本人独立克隆中同步 main，从 main 创建自己的主题分支。
2. 只改本人目录，执行独立构建及相关验证，再运行范围检查。
3. 查看 diff，显式暂存本人路径，一个提交解决一个具体问题。
4. 按用户授权共享分支和 PR，写清任务编号、实际验证及接口影响。
5. 另一人查看后由 A 组织合并。遇到共享接口问题先协调，不直接重写其他人的实现。

已准备的 [PR 检查流程](../.github/workflows/workspace-checks.yml) 会按来源分支识别角色，执行范围检查，分别构建三个工作区和根项目。角色来自分支约定，不是 GitHub 登录人的身份认证。集成分支创建 PR 后触发远端检查，结果以实际检查页面为准；服务器端必需检查、分支保护和审阅者配置未更改。

工作流采用 GitHub 官方 [checkout](https://github.com/actions/checkout) 和 [setup-python](https://github.com/actions/setup-python) 的用法，仅请求读仓库权限。它能发现误改路径，不能替代评审或按账号设置的访问控制。

## 提交时显示自己的账号

在自己的克隆中配置一次本仓库身份，再交给 AI 代操作时沿用该身份。不要修改他人的克隆或全局身份，也不要把三人的提交都设置为组长。

```sh
git config --local user.name "你的GitHub用户名"
git config --local user.email "你自己的GitHub关联邮箱"
```

可以使用自己账号的 GitHub 隐私邮箱，格式及关联方式见 [GitHub 提交邮箱说明](https://docs.github.com/en/account-and-profile/how-tos/email-preferences/setting-your-commit-email-address)。提交前检查 `git var GIT_AUTHOR_IDENT`；已经发布的历史署名不会因更改这个设置自动更新。发现旧署名有误先协调，日常协作不强制推送公共分支。

## 给各自 AI 的开工说明

- A：本次角色 A。先读根 AGENTS 和 a_foundation 的 AGENTS、TASKS，只在 A 目录实现本次功能；共享变更另列，按当前授权执行 Git 操作。
- B：本次角色 B。先读根 AGENTS 和 b_academic 的 AGENTS、TASKS，依赖公共合同和注入接口，只改 B 目录并验证范围。
- C：本次角色 C。先读根 AGENTS 和 c_analytics 的 AGENTS、TASKS，使用统一计算口径，只改 C 目录并验证范围。

个人实验报告计划和人工/AI 对比记录继续留在聊天或用户指定本地位置；这次不恢复之前撤销的个人实验文件。
