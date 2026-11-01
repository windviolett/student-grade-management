# 公共接口与业务约定

接口版本为 v1，唯一的可编译声明在 [include/sgm/contracts.hpp](../include/sgm/contracts.hpp)。本文补充调用责任、权限和计算口径。具体类尚待各成员实现，不能直接实例化头文件中的抽象接口。

建议使用 C++11、标准库、控制台菜单和本地 TXT。这样可兼容本机现有 GCC 4.9.2，不要求数据库或 Qt。若后续改为图形界面，应复用这些业务服务，避免把权限和计算公式写进窗口事件。

## 所有模块共同遵守的规则

1. ID 使用字符串，保留前导零；业务 ID 区分大小写，创建后不可重命名。ID 仅允许字母、数字、下划线和短横线，长度 1–32，不得用作未经检查的文件路径。
2. UI 从 `login()` 取得不透明 `SessionToken`。业务函数调用 `principal()` 和 `check()` 获取当前真实身份，不能接受 UI 自报的角色、学号或班级作为权限依据。
3. 先校验身份，再根据存储中的真实学生、班级及教师绑定核验范围。批量操作逐一检查全部目标；任意一项失败，全部不写入。空批次和重复 ID 返回 `InvalidArgument`。
4. 查询列表默认返回调用者可见范围内的数据。显式指定了无权访问的班级或其他学生时，返回 `PermissionDenied`，不能悄悄返回全校数据。
5. 普通函数返回 `Status`，有数据的返回 `Result<T>`。只有 `.ok()` 为真时才能使用 `.value`；**导入失败时读取 `.value.issues` 是唯一约定的例外**。默认构造结果为 `NotImplemented`，避免空实现被误报为成功。
6. 预期业务错误转为明确错误码；文件失败转为 `IoError` 或 `FormatError`，菜单不展示未处理异常。失败不修改原数据，不能仅打印错误后仍返回成功。
7. 查询及失败操作用 `IAuditSink::record()` 记录；成功修改用 `IDataStore::commit()` 同时提交数据和审计事件，避免重复记账。鉴权与日志底层的内部读取不再递归记日志。
8. 每次业务操作读取新快照，在副本中完成校验，以旧 `revision` 提交。版本不一致返回 `Conflict`，调用方重新读取和检查后才能重试。
9. 禁止业务代码直接修改正式文件；`IDataStore` 和 `AccountRecord` 只供受信任服务使用，菜单和导出只能拿到 `AccountInfo` 等公开数据。

## 类型与数据关系

| 类型 | 主要字段或含义 | 维护者 |
| --- | --- | --- |
| `Student` | 学号、姓名、性别、年级、班级、联系方式 | B |
| `Teacher` | 教师 ID、姓名、联系方式 | B |
| `ClassInfo` | 班级 ID、名称、班主任 ID、科目 ID 列表 | B |
| `Course` | 科目 ID、名称、正数学分；未另行设置时为 1 | B |
| `AccountInfo` | 账号 ID、用户名、角色、启用与强制改密标志、对应学生或教师 ID | A |
| `AccountRecord` | 账号公开字段及内部密码派生值；不包含明文密码 | A |
| `GradeInput` | 录入参数，分数使用 `double`，范围 0–100 | B |
| `GradeRecord` | 学号与科目构成唯一键；分数以百分之一分整数保存，8500 表示 85.00 | B |
| `DatabaseState` | 一次完整业务快照，含版本号与上述记录；日志由存储实现内部维护 | A |
| `AuditEvent` | 事件发起者、动作、目标、详情、结果；时间和日志 ID 由 A 生成 | A 定义，所有服务提交 |
| `StudentSummary` | 各科成绩、已录科目数、总分、平均分、绩点及有效性标志 | C |
| `SubjectStatistics` | 班级单科的录入覆盖、缺失、极值、平均、及格率和分段人数 | C |

每个学生属于一个班级，班级列出应修科目；允许不同班级采用同一组科目。一个教师可以管理多个班级，一个班级只有一名班主任。学生账号一对一绑定学生，教师账号一对一绑定教师；管理员的两个绑定字段均为空。班级、科目、学生及教师不存在时，不能建立悬空引用。

## A 的基础设施接口

| 函数 | 输入与返回 | 必须保证的行为 |
| --- | --- | --- |
| `IDataStore::snapshot()` | 返回 `Result<DatabaseState>` | 完整只读副本；读取失败不得当成空库 |
| `IDataStore::commit(expectedRevision, nextState, events)` | 版本、候选状态、非空事件列表 → `Status` | 校验唯一键及全部引用；一次持久化业务与日志；成功后版本加一；失败保留旧状态 |
| `IAccessControl::principal(token)` | 会话 → 当前 `Principal` | 验证会话存在、账号仍启用；身份来自当前账号状态 |
| `IAccessControl::check(token, operation, scope)` | 会话、动作、资源范围 → `Status` | 覆盖下方权限表；强制改密会话拒绝业务操作 |
| `IAuditSink::record(event)` | 内部事件 → `Status` | 生成时间和唯一日志 ID，规范转义；不得记录密码或会话令牌 |
| `IPasswordHasher::hash(password)` | 明文仅在内存使用 → `PasswordRecord` | 使用可靠库的带盐密码派生函数，保存算法与参数，不以 `std::hash` 代替 |
| `IPasswordHasher::verify(password, stored)` | 密码与派生记录 → `Result<bool>` | 不输出密码；库错误与密码不匹配应区分返回 |

`ResourceScope` 含 `studentId`、`classId` 和 `accountId`。不适用字段留空；同时提供的字段必须相互一致。具体资源的信息应由服务从快照取得，不能只核验用户输入的 `classId`。空范围不代表无条件授权：例如 `ManageAccounts` 即使空范围，也只允许管理员。

首次启动仅在确认没有数据文件时进入管理员初始化流程。已有文件损坏时停止加载并提示恢复，不得静默重置成空库。密码库选型和实际实现由 A 在首阶段完成，公共接口不绑定某一家库；若工具链需额外依赖，应在 README 写清构建方法。

## A 的账号 日志和备份接口

| 函数 | 使用者 | 成功结果与关键限制 |
| --- | --- | --- |
| `login(username, password)` | 未登录用户 | 返回 `LoginResult`；用户名不区分 ASCII 大小写，统一小写保存；禁用或密码错误不发令牌；失败也记日志 |
| `logout(token)` | 已登录用户 | 销毁当前会话，记录退出；重复退出返回 `Unauthenticated` |
| `changePassword(token, oldPassword, newPassword)` | 本人，含强制改密会话 | 校验旧密码，更新派生值并清除强制标志；撤销该账号所有旧会话，重新登录 |
| `listAccounts(token)` | 管理员 | 仅返回 `AccountInfo`，不返回密码派生记录 |
| `createAccounts(token, accounts)` | 管理员 | 用户名和账号 ID 唯一，角色绑定正确；强制首次改密；整批创建 |
| `setAccountsEnabled(token, accountIds, enabled)` | 管理员 | 整批启停；禁用立即撤销相关会话 |
| `resetPasswords(token, resets)` | 管理员 | 每项提供临时密码；整批重置并设置强制改密；撤销相关会话 |
| `deleteAccounts(token, accountIds)` | 管理员 | 只删账号与凭据，保留业务档案和历史审计；撤销相关会话 |
| `IAuditService::query(token, query)` | 按日志权限 | 账号、动作、时间区间 `[fromInclusive,toExclusive)`、关键词可筛选；空字段表示不过滤，权限仍生效 |
| `IAuditService::clear(token)` | 管理员 | 清空旧日志后留下 `audit.clear` 记录，包含操作者和清空条数；菜单先确认 |
| `createBackup(token, outputDirectory)` | 管理员 | 返回路径和源版本号；包含业务、账号凭据和日志，不包含会话 |
| `restoreBackup(token, backupPath)` | 管理员 | 先完整校验并创建恢复前备份，再原子替换；成功后所有会话失效；失败保留原库 |

用户名建议约束为 3–32 位 ASCII 字母、数字、下划线、点或短横线；密码建议 8–64 字节且不得含控制字符。这些是小组规则。首次初始化与重置要求本人后续改密，仓库不保存实际密码。禁止禁用、删除最后一个启用的管理员；对自己的删除或禁用应拒绝，避免管理入口丢失。

学生日志查询仅限本人 `auth.login` 记录；教师仅限本人的操作记录；管理员可查全量日志。未知用户的失败登录用 `actorKnown=false`，角色显示 `UNKNOWN`，尝试登录的用户名作为受长度限制并转义后的目标，不能伪造一个已认证身份。

## B 的资料与成绩接口

以下函数均位于 `IAcademicService`，所有写入均为整批成功或整批失败。

| 函数 | 参数与返回 | 权限与业务边界 |
| --- | --- | --- |
| `searchStudents(token, query)` | `StudentQuery{classId,keyword}` → 学生列表 | 学生仅本人；教师仅所辖班；管理员全局。关键词为学号或姓名的子串，空关键词返回可见列表 |
| `getStudent(token, studentId)` | 学号 → `Student` | 学生本人、所辖教师、管理员 |
| `createStudents(token, students)` | 学生列表 → `Status` | 管理员；先有班级，再建学生档案，再由 A 建账号 |
| `updateStudent(token, student)` | 完整学生对象 → `Status` | 学号不可变；教师仅可改姓名、性别、联系方式；转班与年级更正由管理员处理 |
| `deleteStudents(token, studentIds)` | 学号列表 → `Status` | 管理员；先删除关联账号，再删除档案及其成绩；有账号引用时返回 `InUse` |
| `listClasses(token)` | → 班级列表 | 学生本人班、教师所辖班、管理员全局 |
| `saveClass(token, classInfo, mode)` | 班级与 `CreateOnly/UpdateOnly` → `Status` | 管理员；班主任和科目必须存在，科目不重复 |
| `deleteClasses(token, classIds)` | 班级列表 → `Status` | 管理员；仍有学生时返回 `InUse` |
| `listCourses(token, classId)` | 班级 → 科目列表 | 按班级权限；空 `classId` 仅管理员可用，返回全部科目 |
| `saveCourse(token, course, mode)` | 科目与写入模式 → `Status` | 管理员；学分必须为有限正数 |
| `deleteCourses(token, courseIds)` | 科目列表 → `Status` | 管理员；被班级或成绩引用时返回 `InUse` |
| `listTeachers(token)` | → 教师列表 | 学生仅本班班主任，教师仅本人，管理员全局 |
| `saveTeacher(token, teacher, mode)` | 教师与写入模式 → `Status` | 管理员；创建教师档案后才能创建对应教师账号 |
| `deleteTeachers(token, teacherIds)` | 教师列表 → `Status` | 管理员；被班级或账号引用时返回 `InUse` |
| `listGrades(token, studentId)` | 学号 → 已录成绩列表 | 学生本人、所辖教师、管理员；空列表是尚未录入，不等于所有科目为零 |
| `upsertGrades(token, grades)` | `GradeInput` 列表 → `Status` | 教师所辖班或管理员；科目必须为该学生班级应修科目；已有键更新，否则新增 |
| `deleteGrades(token, keys)` | `GradeKey` 列表 → `Status` | 管理员；删除表示未录入，不写零分替代 |
| `importGrades(token, inputPath, mode)` | TXT 路径与导入模式 → `Result<ImportResult>` | 教师所辖班或管理员；行号错误、无权班级和重复键均使整批失败 |

`WriteMode::CreateOnly` 遇到已有 ID 返回 `AlreadyExists`；`UpdateOnly` 遇到不存在的 ID 返回 `NotFound`。从班级移除仍有成绩引用的科目、或把已有成绩的学生转入不包含原科目的班级，返回 `InUse`，由管理员明确清理有关成绩后再操作，不能静默丢弃。

`GradeInput.score` 拒绝非有限数、越界值与超过两位小数的真实输入。UI 和文件解析应检查整段数字都已解析，再由服务复核。转换时使用四舍五入后的百分之一分整数，并允许正常的二进制浮点表示误差；不要依靠浮点数精确相等判断合法小数。成绩记录的时间及操作者由服务设置，调用者不能伪造。

导入全部预校验后只调用一次 `commit()`。`InsertOnly` 遇到库中已有成绩报错；`Upsert` 可以覆盖已有成绩，但同一文件中重复的“学号＋科目”仍是错误。成功时 `committed=true`，`inserted/updated` 为实际条数；失败时 `.status` 为失败、`committed=false`、两个计数为零，并在 `.value.issues` 返回行号与原因。没有改动的失败仍应记录一次失败日志。

## C 的分析与输出接口

| 函数 | 返回 | 权限与参数 |
| --- | --- | --- |
| `summarizeStudent(token, studentId)` | `StudentSummary` | 本人、所辖教师、管理员；列出该班所有应修科目和录入标志 |
| `studentRanks(token, studentId)` | `OwnRank` 列表 | 本人、所辖教师、管理员；返回总分、平均分及所有单科的本人名次和参与人数 |
| `rankClass(token, query)` | `RankRow` 列表 | 教师所辖班或管理员；`Subject` 必须指定本班科目，其他指标的 `courseId` 必须为空 |
| `summarizeSubject(token, classId, courseId)` | `SubjectStatistics` | 教师所辖班或管理员；科目必须属于该班 |
| `exportTxt(token, request)` | `ExportReceipt` | 按报表类型验证必填及互斥参数，详见数据格式文档 |
| `exportChart(token, request)` | `ExportReceipt` | 教师所辖班或管理员；生成指定单科的 SVG 及同口径 TXT |

每次分析和导出使用最新数据，不保留需要手动刷新才能更新的排名缓存。“刷新”菜单再次调用分析函数即可。分析服务与报表服务复用同一组以 `const DatabaseState&` 为输入的内部计算函数；一个报表固定使用一次快照，不能逐行重复读取造成混合版本。内部计算函数不鉴权、不做文件 I/O，公开服务入口负责鉴权及日志。

### 分数与统计口径

- 未录入用“没有该成绩记录”表示；`CourseScore.recorded=false` 时其数值字段不可展示为零分。
- 总分为已录成绩之和；平均分除以已录科目数。零门已录时 `averageAvailable=false`，显示“暂无成绩”；未录齐时同时显示“已录 x / 应录 y”。
- 总分和平均分排名仅纳入本班应修科目非空且全部录齐的学生。单科排名纳入已录该科的学生。未满足条件的本人 `OwnRank.available=false`，显示“未参与排名”。
- 并列采用竞赛排名：`1,2,2,4`，同分按学号升序稳定展示。升序只改变显示顺序，名次仍按分数越高越靠前定义；同分次序仍按学号升序。
- 及格线为 60；及格人数与不及格人数只统计已录学生，及格率为 `passedCount / recordedCount`。同时展示未录人数和录入覆盖率，不能让未录入被当作及格或不及格。
- 已录人数为零时，极值、均值、及格率标志均为 false，显示“暂无数据”，不显示伪造的 0 分或 0% 结论。
- 分段固定为 `[0,60)`、`[60,70)`、`[70,80)`、`[80,90)`、`[90,100]`，人数之和等于已录人数。饼图与柱状图使用同一组分段数据；未录人数在说明中单列。
- 计算使用整数成绩，除法使用浮点；展示最后再保留两位小数，不能先四舍五入每行再求和。

### 绩点提案

说明书要求绩点，但未给出学校换算公式。本项目先采用可解释的课程演示规则：单科分数低于 60 为 0；60–90 之间为 `(分数 - 50) / 10`；90 分及以上为 4.0。总绩点为 `Σ(单科绩点 × 学分) / Σ学分`。默认各科一学分；仅全部应修科目录齐且学分总和为正时 `gpaAvailable=true`。

这不是北京交通大学官方绩点公式，应在演示和报告中标明“项目约定公式”，并在编码前向任课老师确认；如有正式口径，只需调整 C 的内部计算函数和对应验收数据，不改公共接口。

## 权限矩阵

| 操作 | 学生 | 教师 | 管理员 |
| --- | --- | --- | --- |
| 修改本人密码、退出 | 本人 | 本人 | 本人 |
| 查学生资料、成绩、汇总 | 本人 | 所辖班级 | 全局 |
| 查本人排名位置 | 本人 | 所辖班级内目标学生 | 全局 |
| 查完整班级排名和统计 | 不允许 | 所辖班级 | 全局 |
| 编辑学生资料 | 不允许 | 姓名、性别、联系方式 | 全局可编辑字段 |
| 新建或删除学生、调整班级和科目、维护教师 | 不允许 | 不允许 | 允许 |
| 录入、覆盖和导入成绩 | 不允许 | 所辖班级 | 全局 |
| 删除成绩 | 不允许 | 不允许 | 允许 |
| 管理账号、备份恢复、清空日志 | 不允许 | 不允许 | 允许 |
| 导出个人成绩 | 本人 | 所辖班级内目标学生 | 全局 |
| 导出班级资料、成绩、榜单、统计和图表 | 不允许 | 所辖班级 | 全局 |
| 检索或导出日志 | 本人登录记录 | 本人操作记录 | 全量 |

学生的只读限制指业务资料和成绩；自主改密及个人导出仍被允许。隐藏菜单不能替代以上检查，直接调用服务接口也必须被拦截。

## 错误码

| 错误码 | 典型情况 |
| --- | --- |
| `NotImplemented` | 尚未提供具体实现，不能用于宣称完成 |
| `InvalidArgument` | 非法分数、缺少参数、空批次、重复输入 ID |
| `Unauthenticated` | 会话过期、退出后使用、被禁用或重置密码后继续使用 |
| `PermissionDenied` | 学生改成绩、教师跨班、普通用户管理账号 |
| `PasswordChangeRequired` | 初始或重置后的密码尚未更改 |
| `NotFound` / `AlreadyExists` | 目标不存在 / 唯一键冲突 |
| `Conflict` | 提交的快照版本过期 |
| `InUse` | 删除仍被引用的学生、教师、班级或科目 |
| `IoError` / `FormatError` | 文件无法读写 / 文本结构不合法 |
| `AuditUnavailable` | 审计无法可靠保存，不能把操作回报为正常成功 |

数据修改与其审计写入失败时均不得提交业务。导出文件和审计无法跨文件天然形成一个事务：若文件已生成但最终日志失败，返回失败并明确提示残留路径，清理临时文件，避免用户误以为全部成功或盲目重复导出。
