# A 基础模块运行说明

| 任务 | 交付内容 |
| --- | --- |
| A1 | 独立构建、公开入口及使用虚构数据的验证程序 |
| A2 | 首次创建管理员、登录和退出、首次或重置后强制改密、改密后撤销旧会话 |
| A3 | 查询、批量创建、启停、重置和删除账号，保护管理员入口 |
| A4 | 根据存储中的学生、教师和班级绑定检查身份与操作范围 |
| A5 | 读写和校验 UTF-8 TXT，拒绝过期快照，一次保存数据和审计 |
| A6 | 保存日志，按身份和查询条件过滤，管理员清空后保留清空记录 |
| A7 | 备份、校验、保存恢复前副本、恢复并撤销会话 |
| A8 | A 独立控制台和三模块装配入口，三模块联调需要 B/C 的具体实现 |

## 构建和运行

从仓库根目录执行以下命令。

```sh
cmake -S workspaces/a_foundation -B workspaces/a_foundation/build
cmake --build workspaces/a_foundation/build
cmake -E chdir workspaces/a_foundation/build ctest --output-on-failure
```

项目使用 C++11。Windows 使用系统 CNG，本机 MinGW GCC 4.9.2 已验证。Linux 构建需要 OpenSSL Crypto 的头文件和库。两端采用相同的 PBKDF2-HMAC-SHA256 密码记录格式，保存随机盐和迭代参数。[Microsoft CNG](https://learn.microsoft.com/en-us/windows/win32/api/bcrypt/nf-bcrypt-bcryptderivekeypbkdf2) · [OpenSSL](https://docs.openssl.org/3.6/man3/PKCS5_PBKDF2_HMAC/)

Windows 的单配置构建生成 `workspaces/a_foundation/build/a_foundation_cli.exe`，Visual Studio 等多配置构建生成的程序在对应 Debug 或 Release 子目录。运行时可用 `--data-dir workspaces/a_foundation/runtime/manual` 指定演示数据目录。默认状态文件是工作目录下的 `data/live/state.txt`。

1. 首次运行时输入管理员用户名和初始密码。用初始密码登录后在菜单中改密，再用新密码登录。
2. 管理员可批量创建、启停、重置和删除账号，也可查询及清空日志、备份和恢复。创建学生或教师账号前，需要先建立对应档案。
3. 学生可查看本人登录记录，教师可查看本人操作记录。按时间筛选日志时使用 +08:00 时间，区间含起点且不含终点。
4. 普通备份默认保存到 `backups/`，恢复前的备份保存在数据目录的 `backups/` 子目录。恢复成功后重新登录。

若状态文件损坏或发现 `state.txt.tmp`，程序会提示恢复并保留现有文件。状态文件和备份包含账号密码派生值及档案，保存在本机。

## B/C 调用

装配入口用 `openFoundation(options)` 创建运行时，向 B/C 的工厂注入 `store()`、`accessControl()` 和 `auditSink()`。C 的日志导出用 `audit()` 获得按身份过滤的记录。应用退出时先释放 B/C 服务，再释放基础模块。

- 学生资料、成绩、个人名次和个人导出填写目标 `studentId`。班级名次、统计和导出填写 `classId`。同时传两者时，应与存储中学生的所属班级一致。
- 学生、班级和教师列表可先用空范围调用对应权限检查，再按身份过滤列表项。非管理员查课程要指定班级。教师导入前可用空范围检查角色，每行仍需要按目标学生或班级检查权限。B 的资料编辑另外限制教师可改字段。
- 写入前读取新快照，用其版本和成功审计事件一起提交。冲突后重新读取和核验。查询和失败操作经 `auditSink().record()` 记账。

## 验证

`a_foundation_runtime_tests` 通过公开接口使用虚构数据验证首次启动、强制改密、会话撤销、批次失败、三角色权限、日志筛选、版本冲突、坏文件、备份恢复和重启持久化。实验一接入的查询与启停继续通过原有测试和 `a_account_demo` 演示。

Windows 下 A 独立构建 5 项测试全部通过，根目录构建 8 项测试全部通过。控制台实测覆盖首次设置、改密、账号创建、重启、备份恢复以及中文和长路径存储。三模块装配源码通过编译检查，运行整合版需要 B/C 的服务实现。
