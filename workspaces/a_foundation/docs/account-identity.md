# 账号查询与启停增量实现

当前实现 A3 中的账号列表查询及启停，包含内部 vector 计算函数、IIdentityService 适配、私有会话撤销组件、公开创建入口，以及独立演示和测试。真实登录、密码处理、账号创建删除、文件持久化、全套日志与备份运行时仍待后续实现。

## 已实现接口

| 接口 | 当前行为 |
| --- | --- |
| listAccounts | 通过令牌、当前账号及权限策略验证管理员，返回 AccountInfo 副本，记录查询事件 |
| setAccountsEnabled | 预校验全部目标、保护当前及最后启用管理员，一次提交数据与审计，成功禁用后撤销全部相关会话 |
| 其余 IIdentityService 方法 | 明确返回 NotImplemented，不进行真实登录或密码操作 |

生产源码位于 src：account_collection 展示 vector 遍历、查找和引用重载；account_identity_service 提供两个合同接口的实现；session_registry 负责已有令牌的存储与撤销，不生成登录令牌。

完整工厂 openFoundation 及 IFoundationModule 暂未实现。这个增量已通过 A 的 module.hpp 提供 createAccountIdentityService，返回既有合同 IIdentityService；调用方不需要包含 src 中的头文件。共同合同 contracts.hpp 和 B、C 的接口没有变更。

## 接到 A 的运行时

下面的代码放在 A 的可信装配层中。store、access、audit 和 sessionInvalidator 由运行时持有，必须比 identity 活得更久；菜单仅接收 IIdentityService 和已登录的令牌。

```cpp
#include "sgm/foundation/module.hpp"

// 已有的存储、权限、日志及会话组件通过依赖注入复用。
std::unique_ptr<sgm::IIdentityService> identity =
    sgm::foundation::createAccountIdentityService(
        store, access, audit, sessionInvalidator);

sgm::Result<std::vector<sgm::AccountInfo> > accounts =
    identity->listAccounts(adminToken);
sgm::Status disabled = identity->setAccountsEnabled(
    adminToken, std::vector<sgm::Id>{"S001"}, false);
sgm::Status enabled = identity->setAccountsEnabled(
    adminToken, std::vector<sgm::Id>{"S001", "S002"}, true);
// 调用方检查 accounts.ok()、disabled.ok()、enabled.ok() 并反馈错误。
```

装配目标链接 sgm_foundation 即可。IAccountSessionInvalidator 仅公开按账号撤销会话的操作，具体会话表仍在 src。它必须和 access 使用同一份会话状态；撤销方法不允许抛出异常，确保数据与审计提交成功后立即撤销会话。后续正式权限组件可直接实现该钩子，也可适配同一份私有 SessionRegistry，不能给身份服务另建一份无关的会话表。

此入口不创建默认账号、不预置登录身份，也不打开磁盘文件。B、C 继续只使用共同合同及注入的服务，不需要链接 A 的实现。

## 关键规则

内部两个 setEnabled 的第二个参数分别为单个 Id 和 vector<Id>，单个版本复用批量版本。公开批量接口按目标数量选择重载，保持公共签名不变。先检查整批 ID 的格式及重复情况，再检查目标是否存在和管理员保护，全部目标通过检查后才修改快照。空批次、重复、非法或不存在 ID 都不产生部分结果；重复 ID 即使包含当前管理员或与不存在的 ID 混合，也返回 InvalidArgument。当前账号保护失败时丢弃候选快照，不提交数据或撤销会话。

列表仅返回公开资料，不返回 AccountRecord 中的凭据。查询或失败操作走 IAuditSink；成功修改只通过 IDataStore::commit 一次提交事件，不重复记成功日志。提交失败不撤销会话；禁用成功后立即撤销，会话不会随重新启用而复活。该增量沿用单线程运行约定。

启停请求在身份或批次校验失败时只记录 `accounts(count=N)`，不把未经验证的输入写入日志。目标校验通过后，自身保护失败或保存失败的事件保留实际账号 ID 列表，例如 `S001`、`S002` 或 `S001,S002`，便于区分失败操作的目标。

## 编译与运行

在仓库根执行：

```sh
cmake -S workspaces/a_foundation -B workspaces/a_foundation/build
cmake --build workspaces/a_foundation/build
cmake -E chdir workspaces/a_foundation/build ctest --output-on-failure
```

Windows 单配置构建的演示程序为 workspaces/a_foundation/build/a_account_demo.exe。双击后选择 5 可查看两个功能的自动演示，也可通过菜单分别查看、查询和启停。命令行加 `--auto` 可连续输出演示并以退出码表示是否通过。Visual Studio 等多配置构建器的程序在对应 Debug/Release 目录，构建及测试需指定配置。

演示和测试的内存存储、审计收集器和预置身份全部位于 tests/support；其密码标记不是真实密码算法，令牌为固定测试值。这些替身不编入生产库。演示仅验证两个接口的适配，不表示已经完成真实登录、正式数据校验及磁盘保存。

测试覆盖 vector 查询、两个重载、整批失败、非法输入、权限和强制改密、管理员保护、提交与日志失败、会话撤销和重新启用。a_identity_tests 包含 20 组行为用例，含当前管理员重复 ID、单个与批量启停保存失败的目标区分，以及未经校验输入的日志脱敏检查；a_account_public_api_tests 只包含公开 module.hpp 并链接生产库，验证外部调用方能创建服务、使用两个合同方法及正确连接会话撤销钩子。执行结果以实际构建输出为准，不能用演示身份替代正式登录模块。
