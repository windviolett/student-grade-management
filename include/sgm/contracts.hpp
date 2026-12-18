#ifndef SGM_CONTRACTS_HPP
#define SGM_CONTRACTS_HPP

// 三个模块共用这份类型和接口声明。改动字段时要同时核对文件格式、调用方和测试。
// 业务规则分别由基础服务、教务服务和分析报表服务实现。
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sgm {

typedef std::string Id;  // 账号、学号、班级等编号保留前导零。
typedef std::string SessionToken;  // 标识一次登录，操作人由会话表解析。

enum class Role { Student, Teacher, Admin };
enum class ErrorCode {
    Ok, NotImplemented, InvalidArgument, Unauthenticated, PermissionDenied,
    PasswordChangeRequired, NotFound, AlreadyExists, Conflict, InUse,
    IoError, FormatError, AuditUnavailable
};
// 只关心成败时返回状态。默认值表示尚未实现，成功必须显式给出。
struct Status {
    ErrorCode code;
    std::string message;
    explicit Status(ErrorCode c = ErrorCode::NotImplemented,
                    const std::string& m = "not implemented") : code(c), message(m) {}
    bool ok() const { return code == ErrorCode::Ok; }
    static Status success() { return Status(ErrorCode::Ok, ""); }
    static Status failure(ErrorCode c, const std::string& m) { return Status(c, m); }
};
// 带数据的调用统一返回状态和结果。通常先检查 ok()，导入失败时还能读取错误行。
template <typename T>
struct Result {
    Status status;
    T value;
    Result() : status(), value() {}
    bool ok() const { return status.ok(); }
    static Result<T> success(T v) {
        Result<T> r; r.status = Status::success(); r.value = std::move(v); return r;
    }
    static Result<T> failure(ErrorCode c, const std::string& m) {
        Result<T> r; r.status = Status::failure(c, m); return r;
    }
};

struct Student {
    Id studentId;
    std::string name, gender, gradeLevel;
    Id classId;
    std::string contact;
};

struct Teacher {
    Id teacherId;
    std::string name, contact;
};

struct ClassInfo {
    Id classId;
    std::string name;
    Id teacherId;  // 班主任决定教师的班级管理范围。
    std::vector<Id> courseIds;  // 应修课顺序也决定成绩表的列顺序。
};

struct Course {
    Id courseId;
    std::string name;
    double credits = 1.0;
};

struct AccountInfo {
    Id accountId;
    std::string username;
    Role role = Role::Student;
    bool enabled = true;
    bool mustChangePassword = true;  // 首次登录或重置密码后，先改密再使用业务功能。
    Id studentId;  // 学生和教师分别绑定对应档案，管理员两项均为空。
    Id teacherId;
};

// 口令校验资料仅供内部保存和验证。列表、菜单和报表只接收公开账号信息。
struct PasswordRecord {
    std::string algorithm, salt, digest;
    std::uint32_t workFactor = 0;
};
struct AccountRecord {
    AccountInfo info;
    PasswordRecord password;
};
// 学号和课程号共同标识一条成绩。缺分时没有这条记录，零分仍有记录。
struct GradeKey { Id studentId, courseId; };
struct GradeInput {
    Id studentId, courseId;
    double score = 0.0;  // 录入值须为 0 至 100 的有限数，最多两位小数。
};
struct GradeRecord {
    Id studentId, courseId;
    int scoreHundredths = 0;  // 以百分之一分为单位，8500 表示 85.00 分。
    std::string updatedAt;
    Id updatedBy;
};

struct DatabaseState {
    unsigned schemaVersion = 1;
    std::uint64_t revision = 0;  // 保存时用它检查读取后数据是否发生过变化。
    std::vector<AccountRecord> accounts;
    std::vector<Student> students;
    std::vector<Teacher> teachers;
    std::vector<ClassInfo> classes;
    std::vector<Course> courses;
    std::vector<GradeRecord> grades;
};
// 从会话和当前账号记录得到的操作人，和下面的目标范围分开传递。
struct Principal {
    Id accountId;
    Role role = Role::Student;
    Id studentId, teacherId;
    bool mustChangePassword = false;
};
struct LoginResult { SessionToken token; AccountInfo account; };
struct AccountCreate { AccountInfo account; std::string initialPassword; };
struct PasswordReset { Id accountId; std::string temporaryPassword; };

enum class Operation {
    ReadStudent, EditStudent, CreateStudent, DeleteStudent,
    ReadGrades, WriteGrades, DeleteGrades, ImportGrades,
    ReadClasses, ReadCourses, ReadTeachers,
    ManageClasses, ManageCourses, ManageTeachers, ManageAccounts,
    ReadOwnRank, ReadClassRanking, ReadClassStatistics,
    ExportOwnGrades, ExportClassData, ReadAudit, ClearAudit,
    CreateBackup, RestoreBackup
};
// 按操作填写目标资源。传入学生和班级时，两者必须与已存档案一致。
struct ResourceScope { Id studentId, classId, accountId; };
struct StudentQuery { Id classId; std::string keyword; };

struct AuditEvent {
    bool actorKnown = false;  // 无法确认身份时忽略角色，不能把默认枚举值当成真实角色。
    Id actorAccountId;
    std::string actorUsername;
    Role actorRole = Role::Student;
    std::string action, target, detail;
    ErrorCode outcome = ErrorCode::Ok;
};
struct AuditRecord {
    Id logId;
    std::string occurredAt;
    AuditEvent event;
};
struct AuditQuery {
    Id actorAccountId;
    std::string action, fromInclusive, toExclusive, keyword;  // 查询时间含起点、不含终点。
};

// 基础模块持有实际服务，教务与分析模块只借用接口。
// 存储和日志写入只交给业务服务，菜单通过上层接口操作数据。
class IDataStore {
public:
    virtual ~IDataStore() {}
    virtual Result<DatabaseState> snapshot() const = 0;
    // 版本一致且关联有效时，业务数据与成功事件一起保存，修订号递增。
    // 提交失败时保留原业务状态，调用方可另记失败事件。
    virtual Status commit(std::uint64_t expectedRevision,
                          const DatabaseState& nextState,
                          const std::vector<AuditEvent>& events) = 0;
};
// 纯虚函数约定两项能力。先从会话取得身份，再检查该身份能否对目标执行指定操作。
class IAccessControl {
public:
    virtual ~IAccessControl() {}
    // 根据会话查询当前账号，角色以存储中的记录为准。
    virtual Result<Principal> principal(const SessionToken& token) const = 0;
    virtual Status check(const SessionToken& token, Operation operation,
                         const ResourceScope& scope) const = 0;
};
// 只提供写入日志的能力，查询和清空另由日志服务负责。
class IAuditSink {
public:
    virtual ~IAuditSink() {}
    virtual Status record(const AuditEvent& event) = 0;
};
// 校验返回两层信息。状态表示验证流程是否成功，布尔值表示密码是否匹配。
class IPasswordHasher {
public:
    virtual ~IPasswordHasher() {}
    virtual Result<PasswordRecord> hash(const std::string& password) const = 0;
    virtual Result<bool> verify(const std::string& password,
                                const PasswordRecord& stored) const = 0;
};
// 会话标识代表操作人，账号列表中的编号代表被操作对象。
class IIdentityService {
public:
    virtual ~IIdentityService() {}
    virtual Result<LoginResult> login(const std::string& username,
                                      const std::string& password) = 0;
    virtual Status logout(const SessionToken& token) = 0;
    virtual Status changePassword(const SessionToken& token,
                                   const std::string& oldPassword,
                                   const std::string& newPassword) = 0;
    virtual Result<std::vector<AccountInfo> > listAccounts(const SessionToken& token) = 0;
    // 下面各批量操作都要整批校验，任一目标有误时不提交本批账号变更。
    virtual Status createAccounts(const SessionToken& token,
                                   const std::vector<AccountCreate>& accounts) = 0;
    virtual Status setAccountsEnabled(const SessionToken& token,
                                       const std::vector<Id>& accountIds, bool enabled) = 0;
    virtual Status resetPasswords(const SessionToken& token,
                                   const std::vector<PasswordReset>& resets) = 0;
    virtual Status deleteAccounts(const SessionToken& token,
                                   const std::vector<Id>& accountIds) = 0;
};

class IAuditService {
public:
    virtual ~IAuditService() {}
    virtual Result<std::vector<AuditRecord> > query(const SessionToken& token,
                                                   const AuditQuery& query) = 0;
    // 仅管理员可以清空。清空后保留本次操作的记录，避免递归写日志。
    virtual Status clear(const SessionToken& token) = 0;
};

struct BackupReceipt { std::string filePath; std::uint64_t sourceRevision = 0; };
class IBackupService {
public:
    virtual ~IBackupService() {}
    virtual Result<BackupReceipt> createBackup(const SessionToken& token,
                                               const std::string& outputDirectory) = 0;
    // 先验证完整备份，恢复成功后撤销所有旧会话。
    virtual Status restoreBackup(const SessionToken& token,
                                   const std::string& backupPath) = 0;
};
// 档案明确区分新增和修改。成绩导入则允许选择只新增或同时更新已有成绩。
enum class WriteMode { CreateOnly, UpdateOnly };
enum class ImportMode { InsertOnly, Upsert };
struct ImportIssue { std::size_t line = 0; ErrorCode code = ErrorCode::FormatError; std::string message; };
struct ImportResult {
    bool committed = false;
    std::size_t inserted = 0, updated = 0;
    std::vector<ImportIssue> issues;
};

// 教务模块维护师生档案、班级、课程和成绩。每次请求均须核对真实访问范围。
class IAcademicService {
public:
    virtual ~IAcademicService() {}
    // 列表先按权限过滤，再把可见结果交给调用方。
    virtual Result<std::vector<Student> > searchStudents(const SessionToken& token,
                                                        const StudentQuery& query) = 0;
    virtual Result<Student> getStudent(const SessionToken& token, const Id& studentId) = 0;
    virtual Status createStudents(const SessionToken& token,
                                   const std::vector<Student>& students) = 0;
    virtual Status updateStudent(const SessionToken& token, const Student& student) = 0;
    // 仅管理员可删学生。先移除绑定账号，删除档案时一并清理该生成绩。
    virtual Status deleteStudents(const SessionToken& token,
                                   const std::vector<Id>& studentIds) = 0;
    virtual Result<std::vector<ClassInfo> > listClasses(const SessionToken& token) = 0;
    virtual Status saveClass(const SessionToken& token, const ClassInfo& classInfo,
                               WriteMode mode) = 0;
    virtual Status deleteClasses(const SessionToken& token,
                                  const std::vector<Id>& classIds) = 0;
    virtual Result<std::vector<Course> > listCourses(const SessionToken& token,
                                                    const Id& classId) = 0;
    virtual Status saveCourse(const SessionToken& token, const Course& course, WriteMode mode) = 0;
    virtual Status deleteCourses(const SessionToken& token,
                                  const std::vector<Id>& courseIds) = 0;
    virtual Result<std::vector<Teacher> > listTeachers(const SessionToken& token) = 0;
    virtual Status saveTeacher(const SessionToken& token, const Teacher& teacher, WriteMode mode) = 0;
    virtual Status deleteTeachers(const SessionToken& token,
                                   const std::vector<Id>& teacherIds) = 0;
    virtual Result<std::vector<GradeRecord> > listGrades(const SessionToken& token,
                                                       const Id& studentId) = 0;
    virtual Status upsertGrades(const SessionToken& token,
                                 const std::vector<GradeInput>& grades) = 0;
    virtual Status deleteGrades(const SessionToken& token,
                                 const std::vector<GradeKey>& keys) = 0;
    // 校验失败时返回错误状态和问题行，原有成绩全部保留。
    virtual Result<ImportResult> importGrades(const SessionToken& token,
                                              const std::string& inputPath,
                                              ImportMode mode) = 0;
};

enum class RankMetric { Total, Average, Subject };
enum class SortOrder { Ascending, Descending };
struct RankQuery {
    Id classId;
    RankMetric metric = RankMetric::Total;
    Id courseId;  // 仅单科排名需要课程编号。
    SortOrder order = SortOrder::Descending;
};
struct RankRow {
    Id studentId;
    std::string studentName;
    double value = 0.0;
    std::size_t rank = 0;
};
struct OwnRank {
    RankMetric metric = RankMetric::Total;
    Id courseId;
    bool available = false;  // 未参评时忽略名次，仍可显示参评人数。
    std::size_t rank = 0, participantCount = 0;
};
struct CourseScore {
    Id courseId;
    std::string courseName;
    bool recorded = false;
    double score = 0.0;  // 未录入时忽略此值，避免把缺分当成零分。
};
struct StudentSummary {
    Id studentId;
    std::size_t requiredCount = 0, recordedCount = 0;
    std::vector<CourseScore> scores;
    double total = 0.0;
    bool averageAvailable = false;
    double average = 0.0;
    bool gpaAvailable = false;
    double gpa = 0.0;
};
struct ScoreBand {
    int lowerHundredths = 0, upperHundredths = 0;
    bool includeUpper = false;
    std::size_t count = 0;
};
struct SubjectStatistics {
    Id classId, courseId;
    std::size_t studentCount = 0, recordedCount = 0, missingCount = 0;
    bool valuesAvailable = false;
    double average = 0.0, highest = 0.0, lowest = 0.0;
    std::size_t passedCount = 0, failedCount = 0;
    bool passRateAvailable = false;
    double passRate = 0.0;  // 以已录人数为分母，结果在 0 到 1 之间。
    std::vector<ScoreBand> bands;
};

// 分析服务只读取教学数据，排名和统计均按本次快照计算。
class IAnalyticsService {
public:
    virtual ~IAnalyticsService() {}
    virtual Result<StudentSummary> summarizeStudent(const SessionToken& token,
                                                     const Id& studentId) = 0;
    // 学生只能取得自己的名次和参评人数，不返回其他同学的成绩行。
    virtual Result<std::vector<OwnRank> > studentRanks(const SessionToken& token,
                                                      const Id& studentId) = 0;
    virtual Result<std::vector<RankRow> > rankClass(const SessionToken& token,
                                                   const RankQuery& query) = 0;
    virtual Result<SubjectStatistics> summarizeSubject(const SessionToken& token,
                                                        const Id& classId,
                                                        const Id& courseId) = 0;
};

enum class ReportKind { StudentGrades, ClassStudents, ClassGrades, Ranking, Statistics, Audit };
struct ExportRequest {
    ReportKind kind = ReportKind::StudentGrades;
    Id studentId, classId, courseId;
    RankMetric rankMetric = RankMetric::Total;
    SortOrder order = SortOrder::Descending;
    AuditQuery auditQuery;
    std::string outputDirectory;
};
struct ExportReceipt {
    std::vector<std::string> filePaths;
    std::size_t rowCount = 0;
    std::uint64_t sourceRevision = 0;
};
enum class ChartKind { DistributionPie, ScoreBandsBar };
struct ChartRequest {
    Id classId, courseId;
    ChartKind kind = ChartKind::DistributionPie;
    std::string outputDirectory;
};

// 报表和页面共用计算规则，导出时重新核对请求范围。
class IReportService {
public:
    virtual ~IReportService() {}
    virtual Result<ExportReceipt> exportTxt(const SessionToken& token,
                                             const ExportRequest& request) = 0;
    // 保存一份矢量图和一份对应的统计文本。
    virtual Result<ExportReceipt> exportChart(const SessionToken& token,
                                               const ChartRequest& request) = 0;
};

}
#endif
