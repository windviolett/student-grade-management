# C 模块使用说明（分析与报表）

> 面向：A 的装配层、菜单实现者、验收和答辩时的演示者。
> 这里只讲“怎么用”；计算口径、权限设计、格式细节见 [模块说明](模块说明.md)。

---

## 1. 它能做什么

| 能力 | 接口 | 谁会用 |
| --- | --- | --- |
| 个人汇总：各科成绩、已录/应录、总分、平均分、绩点 | `summarizeStudent` | 学生查成绩、教师看学生 |
| 本人名次：总分、平均分、每门单科 | `studentRanks` | 学生查排名 |
| 班级榜单：总分/平均分/单科，升降序、并列 | `rankClass` | 教师看班级排名 |
| 单科统计：人数、覆盖、极值、均值、及格率、五段人数 | `summarizeSubject` | 教师看学情 |
| TXT 报表：个人成绩、班级资料、班级全科、排名、统计、日志 | `exportTxt` | 学生/教师/管理员导出 |
| 图表：饼图、柱状图 SVG + 同口径统计 TXT | `exportChart` | 教师生成图表 |

模块只读数据，不改任何成绩、学生、班级；所有写操作在 A、B 那边。

---

## 2. 快速开始

### 2.1 构建

在仓库根目录：

```sh
cmake -S workspaces/c_analytics -B workspaces/c_analytics/build -G Ninja
cmake --build workspaces/c_analytics/build
```

得到静态库 `libsgm_c_analytics.a`（MSVC 下是 `.lib`）。作为根工程的子目录时，库目标名同样是 `sgm_c_analytics`。

### 2.2 初始化

```cpp
#include "sgm/analysis/c_module.hpp"   // 旧路径 sgm/analysis/module.hpp 也可用

sgm::analysis::AnalyticsDependencies deps;
deps.store        = dataStore;      // A：IDataStore
deps.access       = accessControl;  // A：IAccessControl
deps.audit        = auditSink;      // A：IAuditSink
deps.auditService = auditService;   // A：IAuditService，只有导出“操作日志”时才需要

sgm::analysis::AnalyticsModule module = sgm::analysis::createAnalyticsModule(deps);
// module.analytics → IAnalyticsService
// module.reports   → IReportService
```

只做分析、不需要导出时，也可以只创建 `createAnalyticsService(deps)`。

依赖对象必须比服务活得久：A 先建存储/权限/审计，再建 C；销毁顺序反过来。

### 2.3 第一个调用

```cpp
sgm::Result<sgm::StudentSummary> summary =
    module.analytics->summarizeStudent(token, "S001");

if (!summary.ok()) {
    std::cout << "失败：" << summary.status.message << "\n";
    return;
}

std::cout << "总分 " << summary.value.total
          << "，已录 " << summary.value.recordedCount
          << " / 应录 " << summary.value.requiredCount << "\n";
```

`Result<T>` 只有 `.ok()` 为真时才能读 `.value`；失败时读 `.status.code` 和 `.status.message`。

---

## 3. 六个接口

### 3.1 `summarizeStudent(token, studentId)`

**返回** `Result<StudentSummary>`。

```cpp
auto result = analytics->summarizeStudent(token, "S001");
if (result.ok()) {
    for (const auto& s : result.value.scores) {
        std::cout << s.courseName << "：";
        if (s.recorded) std::cout << s.score;
        else            std::cout << "未录入";
        std::cout << "\n";
    }
    if (result.value.averageAvailable)
        std::cout << "平均分 " << result.value.average << "\n";
    else
        std::cout << "暂无成绩\n";
}
```

要点：

- `scores` 按班级应修科目顺序返回，**每门课都有**，包括没录的（`recorded == false`）。
- 未录不能显示成 0 分；`averageAvailable == false` 时显示“暂无成绩”。
- `gpaAvailable == false` 表示没录齐或学分异常，绩点显示 `NA`。

### 3.2 `studentRanks(token, studentId)`

**返回** `Result<std::vector<OwnRank>>`，第一条是总分，第二条是平均分，后面是每门单科。

```cpp
for (const auto& rank : result.value) {
    if (!rank.available) continue;              // 不参与排名
    std::cout << "第 " << rank.rank << " / " << rank.participantCount << "\n";
}
```

只返回自己的名次和参与人数，不含别人的分数行。

### 3.3 `rankClass(token, query)`

```cpp
sgm::RankQuery query;
query.classId = "C01";
query.metric  = sgm::RankMetric::Total;          // Total / Average / Subject
query.order   = sgm::SortOrder::Descending;      // 升序只改展示
// 单科：query.metric = sgm::RankMetric::Subject; query.courseId = "CPP";

auto rows = analytics->rankClass(token, query);
for (const auto& row : rows.value)
    std::cout << row.rank << "  " << row.studentId << "  " << row.value << "\n";
```

要点：

- `Subject` 必须给 `courseId`；`Total`/`Average` 不能给 `courseId`，否则 `InvalidArgument`。
- 名次是竞赛排名：同分同名次，下一个名次跳过（1、1、3）。
- 升序只是把行倒过来显示，`rank` 字段不变——不要自己再算一遍。
- 没录齐（总分/平均分）或没录该科（单科）的学生不参与，不占名次。

### 3.4 `summarizeSubject(token, classId, courseId)`

```cpp
auto stats = analytics->summarizeSubject(token, "C01", "CPP");
if (stats.ok()) {
    if (stats.value.valuesAvailable)
        std::cout << "平均 " << stats.value.average
                  << " 最高 " << stats.value.highest
                  << " 最低 " << stats.value.lowest << "\n";
    else
        std::cout << "暂无数据\n";

    std::cout << "已录 " << stats.value.recordedCount
              << " / 应录 " << stats.value.studentCount << "\n";
    if (stats.value.passRateAvailable)
        std::cout << "及格率 " << stats.value.passRate * 100 << "%\n";
}
```

要点：

- `recordedCount + missingCount == studentCount`。
- 及格率分母是 `recordedCount`，不是班级人数；未录不算不及格。
- 五段人数在 `bands`，每段有 `lowerHundredths`、`upperHundredths`、`includeUpper`、`count`。
- `valuesAvailable == false` 时均值/极值都不可用，不要打印 0。

### 3.5 `exportTxt(token, request)`

```cpp
sgm::ExportRequest request;
request.kind = sgm::ReportKind::ClassGrades;
request.classId = "C01";
request.outputDirectory = "exports";
// 排名：request.rankMetric / request.order / 单科时 request.courseId
// 日志：request.auditQuery

auto receipt = reports->exportTxt(token, request);
if (receipt.ok()) {
    std::cout << "已生成 " << receipt.value.rowCount << " 行：\n";
    for (const auto& path : receipt.value.filePaths) std::cout << "  " << path << "\n";
}
```

六种 `ReportKind` 的参数规则：

| kind | 必填 | 必须为空 |
| --- | --- | --- |
| `StudentGrades` | `studentId`；`courseId` 可选（单科） | `classId` |
| `ClassStudents` | `classId` | `studentId`、`courseId` |
| `ClassGrades` | `classId` | `studentId`、`courseId` |
| `Ranking` | `classId`；单科时 `courseId` | `studentId`；非单科时 `courseId` |
| `Statistics` | `classId`；`courseId` 可选（单科） | `studentId` |
| `Audit` | `auditQuery`（可全空表示不过滤） | 所有业务 ID |

`outputDirectory` 必填，模块会在其下建分类目录：

```text
exports/student/    个人成绩
exports/class/      班级资料、班级全科
exports/ranking/    排名表
exports/statistics/ 统计、图表配套 TXT
exports/audit/      操作日志
exports/charts/     SVG 图表
```

文件名：`类型_范围ID_YYYYMMDD_HHMMSS_序号.txt`，同秒重复导出自动递增，不覆盖。

### 3.6 `exportChart(token, request)`

```cpp
sgm::ChartRequest request;
request.classId = "C01";
request.courseId = "CPP";
request.kind = sgm::ChartKind::DistributionPie;   // 或 ScoreBandsBar
request.outputDirectory = "exports";

auto receipt = reports->exportChart(token, request);   // 返回 2 个路径：SVG + TXT
```

- 两个文件成对生成：`exports/charts/...svg` + `exports/statistics/...txt`。
- 没有已录成绩时，图里写“暂无已录入成绩”，TXT 里统计值写 `NA`，不会报错。
- SVG 用浏览器打开即可，不依赖 Qt，不加载外部资源。

---

## 4. 返回数据怎么读

### 4.1 `StudentSummary`

| 字段 | 含义 |
| --- | --- |
| `scores` | 每门应修科目：`courseId`、`courseName`、`recorded`、`score` |
| `requiredCount` / `recordedCount` | 应录、已录科目数 |
| `total` | 已录成绩之和（没有已录时为 0，界面应显示“暂无成绩”） |
| `averageAvailable` / `average` | 平均分是否可用 / 数值 |
| `gpaAvailable` / `gpa` | 绩点是否可用 / 数值 |

### 4.2 `SubjectStatistics`

| 字段 | 含义 |
| --- | --- |
| `studentCount` | 班级人数 |
| `recordedCount` / `missingCount` | 已录 / 未录 |
| `valuesAvailable` | 均值、极值是否可用 |
| `average` / `highest` / `lowest` | 均值、最高、最低 |
| `passedCount` / `failedCount` | 及格 / 不及格人数（只统计已录） |
| `passRateAvailable` / `passRate` | 及格率可用性 / 0–1 的小数 |
| `bands` | 五个分数段的人数 |

### 4.3 `RankRow` / `OwnRank`

`RankRow`：`studentId`、`studentName`、`value`、`rank`。
`OwnRank`：`metric`、`courseId`、`available`、`rank`、`participantCount`。

### 4.4 `ExportReceipt`

`filePaths`（真实路径）、`rowCount`（`ROW` 行数）、`sourceRevision`（导出用的快照版本）。

---

## 5. 报表文件怎么读

所有 TXT 都是 `SGM_REPORT v1`，制表符分隔：

```text
SGM_REPORT	1
META	kind	StudentGrades
META	source_revision	7
META	generated_at	2026-12-10T17:40:00+08:00
META	student_id	S001
COLUMNS	course_id	course_name	credits	recorded	score
ROW	CPP	C++程序设计	1.00	1	90.00
ROW	MATH	数学	1.00	1	80.00
SUMMARY	recorded_count	2
SUMMARY	total	170.00
SUMMARY	average	85.00
SUMMARY	gpa	3.50
```

| 行类型 | 含义 |
| --- | --- |
| `SGM_REPORT` | 文件类型与版本，固定第一行 |
| `META` | 元数据：类型、版本号、生成时间、范围 ID |
| `COLUMNS` | 后面 `ROW` 的列名 |
| `ROW` | 一条数据 |
| `SUMMARY` | 汇总值 |

**`NA` 与 `0.00` 不同**：`NA` 是“没有这条记录/算不出来”，`0.00` 是“确实考了 0 分”。

单科导出（`StudentGrades` + `courseId`）只筛 `ROW`，`SUMMARY` 仍按全部应修科目算，并用 `META score_scope` 标明范围。

---

## 6. 错误码与处理

| code | 什么时候出现 | 界面建议 |
| --- | --- | --- |
| `Unauthenticated` | 令牌失效、已退出、账号被禁用 | 回登录页 |
| `PasswordChangeRequired` | 初始/重置密码未修改 | 引导改密 |
| `PermissionDenied` | 跨班、查看他人、学生查班级榜 | 提示无权限，不要显示“系统错误” |
| `InvalidArgument` | 缺参数、互斥字段同时给、科目不属于班级 | 检查调用参数（多半是菜单传错） |
| `NotFound` | 学生/班级/科目不存在 | 提示对象不存在 |
| `IoError` | 目录不可写、磁盘满 | 换目录或检查权限 |
| `AuditUnavailable` | 审计写不进去 | 提示稍后重试；若消息带路径，说明文件已生成 |
| `NotImplemented` | 依赖没注入（如日志服务为空） | 装配问题，找 A |

失败时直接展示 `status.message` 即可，C 返回的是可读中文。

---

## 7. 权限与审计

- **调用方不用自己判断角色**：每个接口内部会调 `principal()` 和 `check()`，UI 传的角色不参与授权。
- 学生只能查自己的汇总和名次；班级榜单、统计、跨班导出都会返回 `PermissionDenied`。
- 每次调用都会写一条审计，菜单**不要**再重复记录：

  | 动作 | action |
  | --- | --- |
  | 个人汇总 | `analytics.summary` |
  | 名次/榜单 | `analytics.rank` |
  | 单科统计 | `analytics.statistics` |
  | TXT 导出 | `report.export` |
  | 图表导出 | `chart.export` |

- 成功操作如果审计失败，会返回 `AuditUnavailable`，不要当成功处理。

---

## 8. 常见问题

**Q：为什么平均分是 85，但应录 3 门只录了 2 门？**
平均分除以已录科目数，不是应录数；界面同时显示“已录 2 / 应录 3”。没录齐时绩点不可用。

**Q：为什么某学生没出现在榜单里？**
总分/平均分榜只收全部录齐的学生；单科榜只收录了这科的学生。不参与的人不计名次。

**Q：升序导出后名次怎么是 3、1、1？**
升序只改展示顺序，名次定义始终是分数越高越靠前，所以名次不反转。

**Q：为什么绩点是 NA？**
没录齐、或学分总和不为正。绩点是项目约定公式，不是学校官方口径。

**Q：`exportTxt` 返回成功但找不到文件？**
用 `receipt.filePaths` 里的绝对/相对路径，不要自己拼目录；文件在 `outputDirectory/<分类>/` 下。

**Q：同一秒导出两次会覆盖吗？**
不会，文件名自动加 `_001`、`_002`。

**Q：图表能嵌到窗口里吗？**
当前输出 SVG 文件，浏览器打开；要嵌界面需换 Qt 输出层，计算接口不变。

**Q：日志导出要什么依赖？**
`deps.auditService` 必须是 A 的 `IAuditService` 实例，否则返回 `NotImplemented`。

**Q：改了 B 的成绩，C 需要刷新吗？**
不需要，每次调用都读最新快照。

---

## 9. 给 A 的接入清单

- [ ] 在 `app` 里先创建 `IDataStore`、`IAccessControl`、`IAuditSink`、`IAuditService`
- [ ] 构造 `AnalyticsDependencies` 并调用 `createAnalyticsModule`
- [ ] 让 `IAccessControl::check` 覆盖 C 用到的 7 个 `Operation`（见 [模块说明](模块说明.md) 第 4 节）
- [ ] `IAuditSink::record` 支持“只记一笔、不提交业务”
- [ ] 菜单里按 [对接说明](对接说明.md) 第 5 节接 6–8 个分支
- [ ] 销毁顺序：先销毁 C，再销毁 A 的基础设施

---

## 10. 版本与兼容

| 项目 | 说明 |
| --- | --- |
| 语言标准 | C++11，标准库，无第三方依赖 |
| 合同版本 | `contracts.hpp` v1 |
| 头文件 | `include/sgm/analysis/c_module.hpp`；`module.hpp` 为兼容转发头 |
| 源码命名 | 全部 cpp/hpp 带 `c_` 前缀 |
| 报表格式 | `SGM_REPORT v1`，UTF-8 无 BOM、LF、制表符分隔 |
| 时间格式 | `YYYY-MM-DDTHH:MM:SS+08:00` |
