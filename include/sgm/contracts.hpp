#ifndef SGM_CONTRACTS_HPP
#define SGM_CONTRACTS_HPP

// C++11 collaboration contract v1. This file defines types and interfaces only.
// No authentication, persistence, grade, or reporting feature is implemented here.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sgm {

typedef std::string Id;
typedef std::string SessionToken;

enum class Role { Student, Teacher, Admin };
enum class ErrorCode {
    Ok, NotImplemented, InvalidArgument, Unauthenticated, PermissionDenied,
    PasswordChangeRequired, NotFound, AlreadyExists, Conflict, InUse,
    IoError, FormatError, AuditUnavailable
};

struct Status {
    ErrorCode code;
    std::string message;
    explicit Status(ErrorCode c = ErrorCode::NotImplemented,
                    const std::string& m = "not implemented") : code(c), message(m) {}
    bool ok() const { return code == ErrorCode::Ok; }
    static Status success() { return Status(ErrorCode::Ok, ""); }
    static Status failure(ErrorCode c, const std::string& m) { return Status(c, m); }
};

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
    Id teacherId;
    std::vector<Id> courseIds;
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
    bool mustChangePassword = true;
    Id studentId; // Exactly one matching link for Student / Teacher; both empty for Admin.
    Id teacherId;
};

// Internal persistence types. Never return these to a menu or a report.
struct PasswordRecord {
    std::string algorithm, salt, digest;
    std::uint32_t workFactor = 0;
};
struct AccountRecord {
    AccountInfo info;
    PasswordRecord password;
};

struct GradeKey { Id studentId, courseId; };
struct GradeInput {
    Id studentId, courseId;
    double score = 0.0; // Public input: finite, 0..100, at most two decimal places.
};
struct GradeRecord {
    Id studentId, courseId;
    int scoreHundredths = 0; // Internal canonical value: 8500 means 85.00 points.
    std::string updatedAt;
    Id updatedBy;
};

struct DatabaseState {
    unsigned schemaVersion = 1;
    std::uint64_t revision = 0;
    std::vector<AccountRecord> accounts;
    std::vector<Student> students;
    std::vector<Teacher> teachers;
    std::vector<ClassInfo> classes;
    std::vector<Course> courses;
    std::vector<GradeRecord> grades;
};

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

struct ResourceScope { Id studentId, classId, accountId; };
struct StudentQuery { Id classId; std::string keyword; };

struct AuditEvent {
    bool actorKnown = false; // False for unauthenticated attempts; role is then ignored.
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
    std::string action, fromInclusive, toExclusive, keyword;
};

// A owns all concrete infrastructure implementations.
// Trusted service code only: menus must never receive IDataStore or IAuditSink.
class IDataStore {
public:
    virtual ~IDataStore() {}
    virtual Result<DatabaseState> snapshot() const = 0;
    // Must be atomic for domain data + audit events, validate all foreign keys,
    // increment revision, and leave the old state intact on failure.
    virtual Status commit(std::uint64_t expectedRevision,
                          const DatabaseState& nextState,
                          const std::vector<AuditEvent>& events) = 0;
};

class IAccessControl {
public:
    virtual ~IAccessControl() {}
    // Resolve an opaque token against current account state; never trust UI roles.
    virtual Result<Principal> principal(const SessionToken& token) const = 0;
    virtual Status check(const SessionToken& token, Operation operation,
                         const ResourceScope& scope) const = 0;
};

class IAuditSink {
public:
    virtual ~IAuditSink() {}
    virtual Status record(const AuditEvent& event) = 0;
};

class IPasswordHasher {
public:
    virtual ~IPasswordHasher() {}
    virtual Result<PasswordRecord> hash(const std::string& password) const = 0;
    virtual Result<bool> verify(const std::string& password,
                                const PasswordRecord& stored) const = 0;
};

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
    // Every batch below is all-or-nothing.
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
    // Admin only. Clearing leaves a fresh audit.clear record; no recursive logging.
    virtual Status clear(const SessionToken& token) = 0;
};

struct BackupReceipt { std::string filePath; std::uint64_t sourceRevision = 0; };
class IBackupService {
public:
    virtual ~IBackupService() {}
    virtual Result<BackupReceipt> createBackup(const SessionToken& token,
                                               const std::string& outputDirectory) = 0;
    // Validate the entire backup first; on success invalidate every session.
    virtual Status restoreBackup(const SessionToken& token,
                                   const std::string& backupPath) = 0;
};

enum class WriteMode { CreateOnly, UpdateOnly };
enum class ImportMode { InsertOnly, Upsert };
struct ImportIssue { std::size_t line = 0; ErrorCode code = ErrorCode::FormatError; std::string message; };
struct ImportResult {
    bool committed = false;
    std::size_t inserted = 0, updated = 0;
    std::vector<ImportIssue> issues;
};

// B owns concrete AcademicService and all data-entry menus.
class IAcademicService {
public:
    virtual ~IAcademicService() {}
    // Lists are filtered to the caller's permitted scope before returning.
    virtual Result<std::vector<Student> > searchStudents(const SessionToken& token,
                                                        const StudentQuery& query) = 0;
    virtual Result<Student> getStudent(const SessionToken& token, const Id& studentId) = 0;
    virtual Status createStudents(const SessionToken& token,
                                   const std::vector<Student>& students) = 0;
    virtual Status updateStudent(const SessionToken& token, const Student& student) = 0;
    // Admin only; linked accounts must first be removed. Cascade-delete grades.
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
    // Validation failure: failed status plus issues; zero mutations.
    virtual Result<ImportResult> importGrades(const SessionToken& token,
                                              const std::string& inputPath,
                                              ImportMode mode) = 0;
};

enum class RankMetric { Total, Average, Subject };
enum class SortOrder { Ascending, Descending };
struct RankQuery {
    Id classId;
    RankMetric metric = RankMetric::Total;
    Id courseId; // Required only for Subject.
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
    bool available = false;
    std::size_t rank = 0, participantCount = 0;
};
struct CourseScore {
    Id courseId;
    std::string courseName;
    bool recorded = false;
    double score = 0.0; // Ignore when recorded is false.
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
    double passRate = 0.0; // 0..1; denominator = recordedCount.
    std::vector<ScoreBand> bands;
};

// C owns AnalyticsService; it never changes students, classes, courses or grades.
class IAnalyticsService {
public:
    virtual ~IAnalyticsService() {}
    virtual Result<StudentSummary> summarizeStudent(const SessionToken& token,
                                                     const Id& studentId) = 0;
    // Students may obtain only their own rank positions, never classmates' rows.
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

// C owns ReportService. Reuse analytics results and the same scope checks.
class IReportService {
public:
    virtual ~IReportService() {}
    virtual Result<ExportReceipt> exportTxt(const SessionToken& token,
                                             const ExportRequest& request) = 0;
    // Save an SVG and matching TXT statistics; no Qt dependency is required.
    virtual Result<ExportReceipt> exportChart(const SessionToken& token,
                                               const ChartRequest& request) = 0;
};

} // namespace sgm
#endif
