# 文件格式与输出约定

本文件定义待实现的格式，版本均为 v1。仓库中的样例使用虚构身份，不是任何真实学生成绩。正式数据和备份只保存在本机，不提交 GitHub。

## 共用文本规则

- UTF-8，写出时不带 BOM，读取时接受文件开头的一个 UTF-8 BOM；接受 LF 或 CRLF。
- 字段用制表符分隔。字段内的反斜线、制表符、换行、回车分别写成 `\\`、`\t`、`\n`、`\r`；解析时逐字符还原，不能简单连续替换。未知转义报错。
- 空字段保留；文件末尾允许一个空行，数据中间不接受无意义空行。不支持注释行。
- 数字使用点作小数点，不使用千位分隔；写出分数保留两位小数。ID 保留前导零。
- 时间统一为带时区的 `YYYY-MM-DDTHH:MM:SS+08:00`。v1 只支持此时区格式，按完整时间比较；区间起点含、终点不含。
- 文件类型标志、版本、列数或必填字段不正确都报错，并保留物理行号；未知版本不得尝试当作旧版读取。

## 成绩导入文件

第一行是类型及版本，第二行固定列名，第三行起为数据。显示为 `\t` 的地方在实际文件中是制表符：

```text
SGM_GRADES\t1
student_id\tcourse_id\tscore
S001\tCPP\t90.00
S001\tMATH\t80.00
```

可直接使用 [有效样例](../data/examples/grades_valid.txt) 和 [无效样例](../data/examples/grades_invalid.txt)。必须先按[样例说明](../data/examples/README.md)建立基础资料。

导入不创建学生、班级、科目或账号。每行的学生和科目必须已经存在，且科目属于学生所在班级。教师无权导入其他班级；学生无权导入。分数必须是完整解析的普通十进制数，允许 `0`、`85.5`、`100.00`，拒绝 `85abc`、`NaN`、`inf`、科学计数法和超过两位小数的文本。

两种模式只影响库中已有键：`InsertOnly` 拒绝覆盖，`Upsert` 允许覆盖。任意模式都拒绝同一文件内重复的“学号＋科目”。先解析全文件、再校验权限和引用、最后一次提交；无效样例的第 4 行为 101 分，因此即使第 3 行合法，也不能导入任何一行。空数据文件返回 `InvalidArgument`。

## 本地状态文件

建议 A 使用单个 `data/live/state.txt` 保存业务、账号凭据及审计。`DatabaseState` 只暴露业务部分，内部日志不经由 `snapshot()` 交给 B、C 修改。单文件结构让成绩修改与对应日志能够一次替换，避免一个成功而另一个丢失。

| 行标签 | 后续字段顺序 |
| --- | --- |
| `SGM_STATE` | `1`，必须是第一行 |
| `META` | `revision`，非负整数版本号 |
| `TEACHER` | teacher_id，name，contact |
| `COURSE` | course_id，name，credits |
| `CLASS` | class_id，name，teacher_id |
| `CLASS_COURSE` | class_id，course_id，order_index；班级科目顺序从 0 开始且连续 |
| `STUDENT` | student_id，name，gender，grade_level，class_id，contact |
| `ACCOUNT` | account_id，username，role，enabled，must_change_password，student_id，teacher_id，password_algorithm，work_factor，salt，digest |
| `GRADE` | student_id，course_id，score_hundredths，updated_at，updated_by |
| `AUDIT` | log_id，occurred_at，actor_known，actor_account_id，actor_username，actor_role，action，target，detail，outcome |

角色序列化为 `STUDENT`、`TEACHER`、`ADMIN`；未知身份的审计角色写为 `UNKNOWN`。布尔字段只允许 `0/1`。错误码用与头文件同名的字符串保存，不依赖枚举整数值。`work_factor` 的含义由密码算法确定，其余必要参数须采用算法约定的完整编码保存，实际密码绝不落盘。

记录可按类型分组输出，解析后统一校验引用。日志与成绩中的历史操作者可以已经删除，保留其历史 ID 不算悬空业务引用。学生、班级、课程、班主任及当前账号绑定则必须有效。状态必须至少保留一个启用的管理员。

提交步骤：检查 `expectedRevision`，校验候选业务状态，合入新的审计记录，生成 `revision + 1`，写临时文件并校验，再以支持安全替换的方式替换正式文件；成功后才更新内存。不能先删除正式库再写新库。启动时发现临时文件或损坏文件应明确提示恢复，不能默认创建空库。v1 面向单进程控制台程序，不支持多进程同时写同一份数据。

全量备份采用相同格式，另存到 `backups/`。恢复时必须校验格式、全部引用、密码记录和启用管理员，恢复前保存当前状态。恢复成功分配比当前与备份均大的新版本号，追加恢复记录并撤销所有会话；不能直接把旧版本号倒退。临时文件和真实备份均不入库。

## 审计动作

动作名建议统一为下表中的前缀，后续新增动作应继续使用同一风格。

| 事件 | 动作示例 | 目标示例 |
| --- | --- | --- |
| 登录、退出、改密 | `auth.login`、`auth.logout`、`auth.password_change` | 账号 ID 或受限制的尝试用户名 |
| 账号管理 | `account.create`、`account.enable`、`account.disable`、`account.reset_password`、`account.delete` | 账号 ID 或批量条数 |
| 资料增删改查 | `student.search`、`student.read`、`student.create`、`student.update`、`student.delete`；class/course/teacher 同理 | 学号、班级或科目 ID |
| 成绩操作 | `grade.read`、`grade.upsert`、`grade.delete`、`grade.import` | 学号＋科目，或导入条数 |
| 统计与排名 | `analytics.summary`、`analytics.rank`、`analytics.statistics` | 学号或班级＋科目 |
| 导出与图表 | `report.export`、`chart.export` | 报表类型、范围和生成文件名 |
| 日志与备份 | `audit.query`、`audit.clear`、`backup.create`、`backup.restore` | 查询条件摘要、条数或备份名 |

日志同时覆盖成功、参数错误、越权和 I/O 失败。`detail` 只记录必要摘要，不保存密码、新旧密码、派生值或会话令牌。搜索日志、导出日志和清空日志各记一次，不在记录日志时再次记录“记录日志”。清空后的第一条是本次 `audit.clear`；恢复不能用备份中的旧日志把恢复操作本身抹掉。

## 报表请求参数

`ExportRequest.outputDirectory` 必填。下表未使用的 ID 字段必须为空；不适用的排名设置保留默认值，日志条件保持全空。不要因为参数为空而自动扩大到全校。

| `ReportKind` | 使用字段 | 可用角色与输出内容 |
| --- | --- | --- |
| `StudentGrades` | studentId 必填，courseId 可选，classId 空 | 学生本人、所辖教师或管理员；单科或全部应修科目 |
| `ClassStudents` | classId 必填 | 所辖教师或管理员；本班学生资料 |
| `ClassGrades` | classId 必填 | 所辖教师或管理员；本班全科成绩及汇总 |
| `Ranking` | classId、rankMetric、order；单科时 courseId 必填 | 所辖教师或管理员；仅符合参与条件的学生 |
| `Statistics` | classId 必填，courseId 可选 | 所辖教师或管理员；指定单科或本班所有科目 |
| `Audit` | auditQuery；所有业务 ID 留空 | 调用 A 的权限化日志查询；学生本人登录记录、教师本人操作、管理员全量 |

单科成绩导出筛选的是成绩明细，个人汇总仍以全部应修科目计算，并在报表中写明汇总范围，不能把单科分数误标为全科总分。

## TXT 报表结构

报表与原始导入文件用途不同，不直接把报表当作 `SGM_GRADES` 再导入。统一结构为：

```text
SGM_REPORT\t1
META\tkind\tStudentGrades
META\tsource_revision\t12
META\tgenerated_at\t2026-11-01T15:00:01+08:00
META\tstudent_id\tS001
META\tgpa_policy\tproject_linear_4_v1
COLUMNS\tcourse_id\tcourse_name\tcredits\trecorded\tscore
ROW\tCPP\tC++程序设计\t1.00\t1\t90.00
ROW\tMATH\t数学\t1.00\t1\t80.00
SUMMARY\trecorded_count\t2
SUMMARY\trequired_count\t2
SUMMARY\ttotal\t170.00
SUMMARY\taverage\t85.00
SUMMARY\tgpa\t3.50
```

时间和版本号仅为格式示例。缺失或不可计算字段写 `NA`；有效零分仍写 `0.00`。数据列建议如下，动态科目按 `ClassInfo.courseIds` 的顺序排列：

| 报表 | `COLUMNS` 字段 |
| --- | --- |
| 学生个人成绩 | course_id，course_name，credits，recorded，score；`SUMMARY` 附录入数、总分、平均分、绩点和公式标识 |
| 班级学生资料 | student_id，name，gender，grade_level，class_id，contact |
| 班级全科成绩 | student_id，name，class_id，各 course_id 对应成绩列，recorded_count，required_count，total，average，gpa |
| 排名 | rank，student_id，name，metric，course_id，value；元数据包含升降序及未参与人数 |
| 统计 | class_id，course_id，student_count，recorded_count，missing_count，average，highest，lowest，passed_count，failed_count，pass_rate，五个分段人数 |
| 操作日志 | log_id，occurred_at，actor_known，actor_account_id，actor_username，actor_role，action，target，detail，outcome |

及格率字段保存 0–1 的小数，界面再乘 100 显示百分比。输出记录按学号或时间稳定排序；日志同一时间以日志 ID 排序。`ExportReceipt.rowCount` 为 `ROW` 数量，`sourceRevision` 为导出读取的源版本，`filePaths` 为真实生成路径。

## 分类 命名与图表

建议目录为 `exports/student/`、`exports/class/`、`exports/ranking/`、`exports/statistics/`、`exports/audit/`、`exports/charts/`。文件名采用 `类型_范围ID_YYYYMMDD_HHMMSS_序号.扩展名`，同秒导出不得覆盖已有文件。例如 `student_grades_S001_20261101_150001_001.txt`。

图表输出为本地 SVG，同时保存同范围同版本的统计 TXT；`ExportReceipt.filePaths` 返回两个路径。饼图和柱状图都使用 [接口约定](03-interfaces.md)中的五个分数段，标出人数、比例、班级、科目和未录人数，图中统计与 TXT 完全一致。空班或无成绩时生成写明“暂无已录入成绩”的图和有效性字段为 `NA` 的统计，不进行零分母计算。

生成 SVG 时必须对文字作 XML 转义，不能把姓名等原文插入标记。图表不加载远程脚本或资源，在浏览器本地打开即可查看；这满足控制台方案的图表需求。若老师要求图表必须嵌入程序窗口，可把此输出层换成 Qt，计算接口保持不变。

只用经过校验的内部 ID 参与文件名，不用姓名和联系方式拼路径。目录无权限、磁盘写入失败或输出路径异常时返回明确错误，临时文件清理后保留原文件，禁止无提示覆盖。
