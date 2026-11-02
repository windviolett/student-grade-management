# student-grade-management

C++ 面向对象程序设计课程项目：学生成绩管理系统，三人小组协作开发。

当前仓库已整理需求、三人分工、公共函数接口、文件格式和验收计划。**A 已实现账号列表查询、单个及批量启停，以及可复用的公开创建入口**；完整登录、磁盘存储、B/C 业务和整套管理系统仍待实现。

## 先看这几份文档

| 文档 | 用途 |
| --- | --- |
| [需求核对与剩余工作](docs/01-requirements.md) | 逐项对照老师说明书，区分基础、进阶和报告要求 |
| [三人分工与开发安排](docs/02-team-plan.md) | A、B、C 的任务包、文件归属、十个工作日安排和协作方式 |
| [公共接口与业务约定](docs/03-interfaces.md) | 每个函数的职责、权限、错误返回、排名和绩点口径 |
| [文件格式与输出约定](docs/04-data-and-reports.md) | TXT 导入、状态存储、审计、备份、报表和 SVG 图表 |
| [验收清单与报告取证](docs/05-acceptance-and-reports.md) | 40 项待执行验收，以及两份课程报告的素材安排 |
| [三人独立工作区使用说明](docs/06-workspace-guide.md) | 目录隔离、独立构建、范围检查和提交规范 |
| [公共 C++11 头文件](include/sgm/contracts.hpp) | 可以直接包含并据此实现的类型和抽象服务接口 |
| [虚构测试数据](data/examples/README.md) | 导入样例、并列及缺失成绩的确定预期结果 |

## 三人认领

| 成员 | 主要工作 | 建议预算比例 |
| --- | --- | --- |
| A 组长 | 账号、权限、存储、日志、备份恢复、公共入口及集成 | 35% |
| B 成员二 | 学生、教师、班级、科目资料，成绩录入修改与批量导入 | 35% |
| C 成员三 | 个人汇总、绩点、排名、统计、TXT 导出及图表 | 30% |

预算比例用于排期，报告中的实际贡献比例在开发后填写。三人各自负责本模块的菜单、测试和报告素材。B、C 通过同一套存储和权限接口工作；正式文件只由 A 的存储实现管理。

## 各自的工作入口

| 成员 | 任务说明 | 实现与提交规范 |
| --- | --- | --- |
| A | [a_foundation/TASKS.md](workspaces/a_foundation/TASKS.md) | [A 的 AGENTS.md](workspaces/a_foundation/AGENTS.md) |
| B | [b_academic/TASKS.md](workspaces/b_academic/TASKS.md) | [B 的 AGENTS.md](workspaces/b_academic/AGENTS.md) |
| C | [c_analytics/TASKS.md](workspaces/c_analytics/TASKS.md) | [C 的 AGENTS.md](workspaces/c_analytics/AGENTS.md) |

先读根 [AGENTS.md](AGENTS.md)，每人只改本目录，源码、测试、说明和构建均独立；共享合同只读。给 AI 的开工说明和个人目录构建命令见工作区使用说明。

## 已接入的 A 功能

- 账号列表返回公开资料的副本，账号查询使用 vector 遍历。
- 单个及批量启停复用引用参数重载；批次全部通过校验后才统一提交。
- 管理员鉴权、当前及最后启用管理员保护、数据与审计一起提交、成功禁用后撤销会话。
- 公开 `createAccountIdentityService` 返回既有 `IIdentityService`，装配层只需包含 A 的 `module.hpp`。

详见 [实现及对接说明](workspaces/a_foundation/docs/account-identity.md)。这些代码已编入 `sgm_foundation`；演示的预置身份和内存替身只用于验证。后续仍需实现正式登录、存储、日志等基础服务，再装配完整程序。

```sh
cmake -S workspaces/a_foundation -B workspaces/a_foundation/build
cmake --build workspaces/a_foundation/build
cmake -E chdir workspaces/a_foundation/build ctest --output-on-failure
```

Windows 单配置构建后可运行 `workspaces/a_foundation/build/a_account_demo.exe --auto`，也可直接打开演示菜单；多配置构建使用对应的 Debug/Release 子目录。

## 技术与范围

建议 C++11、控制台、本地 TXT，不要求数据库。两种图表以 SVG 文件在本地浏览器打开，并保存配套统计 TXT。三类用户、角色权限、基础管理、排名统计、进阶导入导出、图表、日志和备份恢复均有任务归属。

绩点公式、缺失成绩、并列排名和删除保护采用文档中的小组约定；其中绩点不是学校官方公式，编码前应向任课老师确认。老师说明书允许控制台或图形界面，本方案先以控制台完成。

## 验证公共接口

若安装了 CMake 3.13 或以上及 C++ 编译器，可在项目根目录执行：

```sh
cmake -S . -B build
cmake --build build
cmake -E chdir build ctest -C Debug --output-on-failure
```

未安装 CMake 时，可先创建 `build` 目录，再用 GCC 编译：

```sh
g++ -std=c++11 -Wall -Wextra -pedantic -Iinclude tests/contract_smoke.cpp -o build/contract_smoke.exe
```

Windows 运行 `build\contract_smoke.exe`；Linux/macOS 可把输出名改为 `build/contract_smoke` 后运行。预期输出：

```text
C++11 contract checks passed.
```

已在 Windows 使用 GCC 4.9.2 和 CMake 4.4.4 验证工作区及根构建。本次 A 独立构建的 4 项 CTest、根构建的 7 项 CTest 全部通过，其中账号行为检查含 20 项用例，并包含只通过公开头文件创建服务的对接检查；范围检查工具的 10 项测试通过。实际服务及 app/main.cpp 完成后可启用 SGM_BUILD_APP；远端自动检查在 PR 创建后触发，结果以实际检查页面为准。

## 仓库纪律

`include/sgm/contracts.hpp` 为公共约定，改动前由三人确认；每个模块分别开发和评审后合并。真实账号凭据、成绩、日志、导出和备份保存在本机，仓库只提交源码、文档与虚构样例。
