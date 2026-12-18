#include "sgm/foundation/module.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace sgm;
using namespace sgm::foundation;

void check(bool passed, const char* expression, int line) {
    if (!passed)
        throw std::runtime_error("line " + std::to_string(line) + ": " + expression);
}
#define CHECK(expression) check((expression), #expression, __LINE__)

void requireOk(const Status& status) {
    if (!status.ok()) throw std::runtime_error(status.message);
}

template <typename T>
T take(Result<T> result) {
    requireOk(result.status);
    return std::move(result.value);
}

const char* adminTemporary = "AdminTemp!23";
const char* adminPassword = "AdminChanged!83";
const char* memberTemporary = "MemberTemp!42";
const char* teacherPassword = "TeacherChanged!92";
const char* studentPassword = "StudentChanged!94";

struct Fixture {
    FoundationOptions options;
    std::unique_ptr<IFoundationModule> runtime;
    SessionToken admin, teacher, student;

    Fixture() {
        const auto unique = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        options.dataDirectory = "runtime/foundation-" + std::to_string(unique);
        runtime = take(openFoundation(options));
    }
    std::string path(const std::string& name) const { return options.dataDirectory + '/' + name; }
    IDataStore& store() { return runtime->store(); }
    IIdentityService& identity() { return runtime->identity(); }
    IAccessControl& access() { return runtime->accessControl(); }
    DatabaseState snapshot() { return take(store().snapshot()); }
    SessionToken login(const std::string& user, const std::string& password) {
        auto result = take(identity().login(user, password));
        CHECK(!result.token.empty());
        return result.token;
    }
};

std::string readBytes(const std::string& path) {
    std::ifstream input(path.c_str(), std::ios::binary);
    CHECK(input.good());
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void writeBytes(const std::string& path, const std::string& bytes) {
    std::ofstream output(path.c_str(), std::ios::binary | std::ios::trunc);
    output << bytes;
    output.close();
    CHECK(output.good());
}

AuditEvent academicEvent() {
    AuditEvent event;
    event.actorKnown = true;
    event.actorAccountId = "ADMIN";
    event.action = "grade.upsert";
    event.target = "0001+CPP";
    return event;
}

ResourceScope studentScope(const Id& id) {
    ResourceScope scope;
    scope.studentId = id;
    return scope;
}

ResourceScope classScope(const Id& id) {
    ResourceScope scope;
    scope.classId = id;
    return scope;
}

AccountCreate member(const Id& id, const std::string& username, Role role, const Id& link) {
    AccountCreate request;
    request.account.accountId = id;
    request.account.username = username;
    request.account.role = role;
    request.account.mustChangePassword = false;
    request.initialPassword = memberTemporary;
    if (role == Role::Student) request.account.studentId = link;
    if (role == Role::Teacher) request.account.teacherId = link;
    return request;
}
// 从空目录启动，验证首次建号、登录、强制改密以及旧会话失效。
void initializeAndAuthenticate(Fixture& fixture) {
    CHECK(fixture.runtime->needsAdminInitialization());
    CHECK(fixture.store().snapshot().status.code == ErrorCode::NotFound);
    CHECK(fixture.runtime->initializeAdmin("bad username", adminTemporary).code == ErrorCode::InvalidArgument);
    CHECK(fixture.runtime->initializeAdmin("admin", "short").code == ErrorCode::InvalidArgument);
    requireOk(fixture.runtime->initializeAdmin("StudyAdmin", adminTemporary));
    CHECK(!fixture.runtime->needsAdminInitialization());
    CHECK(fixture.runtime->initializeAdmin("someone", adminPassword).code == ErrorCode::Conflict);

    const auto failed = fixture.identity().login("unknown_user", "NeverLogged!75");
    CHECK(failed.status.code == ErrorCode::Unauthenticated && failed.value.token.empty());
    CHECK(fixture.identity().login("STUDYADMIN", "WrongPassword!65").status.code == ErrorCode::Unauthenticated);
    const SessionToken first = fixture.login("studyAdmin", adminTemporary);
    const SessionToken second = fixture.login("StudyAdmin", adminTemporary);
    const SessionToken third = fixture.login("STUDYADMIN", adminTemporary);
    CHECK(first != second && second != third);
    CHECK(take(fixture.access().principal(first)).mustChangePassword);
    CHECK(fixture.identity().listAccounts(first).status.code == ErrorCode::PasswordChangeRequired);
    CHECK(fixture.access().check(first, Operation::ReadGrades, ResourceScope()).code ==
          ErrorCode::PasswordChangeRequired);
    requireOk(fixture.identity().logout(third));
    CHECK(fixture.identity().logout(third).code == ErrorCode::Unauthenticated);

    CHECK(fixture.identity().changePassword(first, adminTemporary, adminTemporary).code == ErrorCode::InvalidArgument);
    requireOk(fixture.identity().changePassword(first, adminTemporary, adminPassword));
    CHECK(fixture.access().principal(first).status.code == ErrorCode::Unauthenticated);
    CHECK(fixture.access().principal(second).status.code == ErrorCode::Unauthenticated);
    CHECK(fixture.identity().login("studyadmin", adminTemporary).status.code == ErrorCode::Unauthenticated);
    fixture.admin = fixture.login("StudyAdmin", adminPassword);
    CHECK(!take(fixture.access().principal(fixture.admin)).mustChangePassword);
    const std::string state = readBytes(fixture.path("state.txt"));
    for (const std::string& secret : {std::string(adminTemporary), std::string(adminPassword), fixture.admin,
                                    std::string("NeverLogged!75"), std::string("WrongPassword!65")})
        CHECK(state.find(secret) == std::string::npos);
}

void saveAcademicData(Fixture& fixture) {
    auto state = fixture.snapshot();
    const auto oldRevision = state.revision;
    state.teachers = {{"T01", "Teacher One", ""}, {"T02", "Teacher Two", "x\\t"}};
    Course course;
    course.courseId = "CPP";
    course.name = "面向对象程序设计";
    course.credits = 2.625;
    Course mathematics;
    mathematics.courseId = "MATH";
    mathematics.name = "Mathematics";
    state.courses = {course, mathematics};
    state.classes = {{"C01", "Class 1", "T01", {"MATH", "CPP"}}, {"C02", "Class 2", "T02", {"CPP"}}};
    state.students = {
        {"0001", "测试甲", "X", "2", "C01", "line\twith\r\n\\characters"},
        {"0002", "测试乙", "X", "2", "C02", ""},
        {"0003", "测试丙", "X", "2", "C01", ""}
    };
    GradeRecord zero;
    zero.studentId = "0001";
    zero.courseId = "CPP";
    zero.updatedAt = "2026-11-20T10:00:00+08:00";
    zero.updatedBy = "FORMER_ACCOUNT";
    state.grades.push_back(zero);
    requireOk(fixture.store().commit(oldRevision, state, {academicEvent()}));
    CHECK(fixture.store().commit(oldRevision, state, {academicEvent()}).code == ErrorCode::Conflict);
    const auto saved = fixture.snapshot();
    CHECK(saved.revision == oldRevision + 1);
    state.classes[0].teacherId = "MISSING";
    CHECK(fixture.store().commit(saved.revision, state, {academicEvent()}).code == ErrorCode::NotFound);
    CHECK(fixture.store().commit(saved.revision, saved, {}).code == ErrorCode::InvalidArgument);
    CHECK(fixture.snapshot().revision == saved.revision);
}
// 建立教师与学生档案后，分别检查三种身份能访问的目标。
void createMembersAndCheckScopes(Fixture& f) {
    auto t = member("AT01", "TeacherOne", Role::Teacher, "T01");
    auto s = member("AS01", "StudentOne", Role::Student, "0001");
    auto other = member("AS02", "studentone", Role::Student, "0002");
    CHECK(f.identity().createAccounts(f.admin, {t, s, other}).code == ErrorCode::AlreadyExists);
    other.account.username = "otherStudent";
    other.account.studentId = "MISSING";
    CHECK(f.identity().createAccounts(f.admin, {t, other}).code == ErrorCode::NotFound);
    CHECK(take(f.identity().listAccounts(f.admin)).size() == 1);

    requireOk(f.identity().createAccounts(f.admin, {t, s}));
    const auto state = f.snapshot();
    CHECK(state.accounts.size() == 3);
    CHECK(state.accounts[1].password.salt != state.accounts[2].password.salt);
    CHECK(state.accounts[1].password.digest != state.accounts[2].password.digest);
    CHECK(state.accounts[2].info.username == "studentone");
    CHECK(state.accounts[2].info.mustChangePassword);
    const auto teacherTemporary = f.login("TEACHERONE", memberTemporary);
    const auto studentTemporary = f.login("StudentOne", memberTemporary);
    CHECK(f.access().check(studentTemporary, Operation::ReadOwnRank, studentScope("0001")).code ==
          ErrorCode::PasswordChangeRequired);
    requireOk(f.identity().changePassword(teacherTemporary, memberTemporary, teacherPassword));
    requireOk(f.identity().changePassword(studentTemporary, memberTemporary, studentPassword));
    f.teacher = f.login("teacherone", teacherPassword);
    f.student = f.login("studentone", studentPassword);

    requireOk(f.access().check(f.student, Operation::ReadGrades, studentScope("0001")));
    requireOk(f.access().check(f.student, Operation::ReadClasses, classScope("C01")));
    requireOk(f.access().check(f.student, Operation::ReadCourses, classScope("C01")));
    requireOk(f.access().check(f.student, Operation::ReadTeachers, ResourceScope()));
    CHECK(f.access().check(f.student, Operation::ReadGrades, studentScope("0002")).code == ErrorCode::PermissionDenied);
    CHECK(f.access().check(f.student, Operation::WriteGrades, studentScope("0001")).code == ErrorCode::PermissionDenied);
    CHECK(f.access().check(f.student, Operation::ReadClassRanking, classScope("C01")).code == ErrorCode::PermissionDenied);
    CHECK(f.access().check(f.student, Operation::ReadCourses, ResourceScope()).code == ErrorCode::InvalidArgument);
    requireOk(f.access().check(f.teacher, Operation::WriteGrades, studentScope("0001")));
    requireOk(f.access().check(f.teacher, Operation::ImportGrades, ResourceScope()));
    CHECK(f.access().check(f.teacher, Operation::WriteGrades, studentScope("0002")).code == ErrorCode::PermissionDenied);
    CHECK(f.access().check(f.teacher, Operation::ReadClassStatistics, classScope("C02")).code == ErrorCode::PermissionDenied);
    CHECK(f.access().check(f.teacher, Operation::DeleteGrades, studentScope("0001")).code == ErrorCode::PermissionDenied);
    CHECK(f.identity().listAccounts(f.teacher).status.code == ErrorCode::PermissionDenied);
    auto mixed = studentScope("0001");
    mixed.classId = "C02";
    CHECK(f.access().check(f.admin, Operation::ReadGrades, mixed).code == ErrorCode::InvalidArgument);
    requireOk(f.access().check(f.admin, Operation::WriteGrades, studentScope("0002")));

    auto reassigned = f.snapshot();
    reassigned.classes[0].teacherId = "T02";
    requireOk(f.store().commit(reassigned.revision, reassigned, {academicEvent()}));
    CHECK(f.access().check(f.teacher, Operation::WriteGrades, studentScope("0001")).code == ErrorCode::PermissionDenied);
    reassigned.revision = f.snapshot().revision;
    reassigned.classes[0].teacherId = "T01";
    requireOk(f.store().commit(reassigned.revision, reassigned, {academicEvent()}));
}
// 同时检查筛选条件和角色限制，防止通过查询参数扩大可见范围。
void filterAudit(Fixture& f) {
    auto& audit = f.runtime->audit();
    const auto studentRows = take(audit.query(f.student, AuditQuery()));
    CHECK(studentRows.size() == 2);
    for (const auto& row : studentRows)
        CHECK(row.event.actorAccountId == "AS01" && row.event.action == "auth.login" && row.event.actorKnown);
    const auto teacherRows = take(audit.query(f.teacher, AuditQuery()));
    CHECK(!teacherRows.empty());
    for (const auto& row : teacherRows) CHECK(row.event.actorAccountId == "AT01" && row.event.actorKnown);
    AuditQuery filter;
    filter.actorAccountId = "AS01";
    CHECK(audit.query(f.teacher, filter).status.code == ErrorCode::PermissionDenied);
    CHECK(audit.clear(f.teacher).code == ErrorCode::PermissionDenied);
    CHECK(f.runtime->backup().createBackup(f.teacher, f.path("denied")).status.code == ErrorCode::PermissionDenied);

    filter = AuditQuery();
    filter.action = "auth.login";
    filter.keyword = "unknown_user";
    const auto unknown = take(audit.query(f.admin, filter));
    CHECK(unknown.size() == 1 && !unknown.front().event.actorKnown);
    CHECK(unknown.front().event.outcome == ErrorCode::Unauthenticated);
    filter.fromInclusive = unknown.front().occurredAt;
    CHECK(take(audit.query(f.admin, filter)).size() == 1);
    filter.toExclusive = filter.fromInclusive;
    CHECK(take(audit.query(f.admin, filter)).empty());
    filter.fromInclusive = "2026-02-30T00:00:00+08:00";
    CHECK(audit.query(f.admin, filter).status.code == ErrorCode::InvalidArgument);
}
// 对照备份前后的数据，再重新打开目录以检查持久化结果。
void verifyBackupAndRestart(Fixture& f) {
    auto& backup = f.runtime->backup();
    const auto original = f.snapshot();
    const auto saved = take(backup.createBackup(f.admin, f.path("copies")));
    CHECK(saved.sourceRevision == original.revision);
    const auto second = take(backup.createBackup(f.admin, f.path("copies")));
    CHECK(second.filePath != saved.filePath);
    const auto deepDirectory = f.path("copies/" + std::string(96, 'a') + '/' + std::string(96, 'b'));
    CHECK(take(backup.createBackup(f.admin, deepDirectory)).filePath.find(deepDirectory) == 0);
    writeBytes(f.path("bad-backup.txt"), "SGM_STATE\t9\n");
    CHECK(backup.restoreBackup(f.admin, f.path("bad-backup.txt")).code == ErrorCode::FormatError);
    CHECK(f.access().principal(f.admin).ok());

    auto changed = f.snapshot();
    changed.grades.front().scoreHundredths = 9250;
    const std::string oldBytes = readBytes(f.path("state.txt"));
    writeBytes(f.path("state.txt.tmp"), "unpublished state");
    CHECK(f.store().commit(changed.revision, changed, {academicEvent()}).code == ErrorCode::IoError);
    CHECK(f.snapshot().revision == changed.revision);
    CHECK(f.snapshot().grades.front().scoreHundredths == 0);
    CHECK(readBytes(f.path("state.txt")) == oldBytes);
    CHECK(readBytes(f.path("state.txt.tmp")) == "unpublished state");
    CHECK(f.identity().listAccounts(f.admin).status.code == ErrorCode::AuditUnavailable);
    CHECK(openFoundation(f.options).status.code == ErrorCode::IoError);
    CHECK(std::remove(f.path("state.txt.tmp").c_str()) == 0);

    requireOk(f.store().commit(changed.revision, changed, {academicEvent()}));
    const auto beforeRestore = f.snapshot().revision;
    requireOk(backup.restoreBackup(f.admin, saved.filePath));
    const auto restored = f.snapshot();
    CHECK(restored.grades.front().scoreHundredths == 0);
    CHECK(restored.revision == beforeRestore + 1 && restored.revision > saved.sourceRevision);
    CHECK(f.access().principal(f.admin).status.code == ErrorCode::Unauthenticated);
    CHECK(f.access().principal(f.student).status.code == ErrorCode::Unauthenticated);
    CHECK(f.access().principal(f.teacher).status.code == ErrorCode::Unauthenticated);

    const std::string bytes = readBytes(f.path("state.txt"));
    f.runtime.reset();
    writeBytes(f.path("state.txt"), bytes + "STUDENT\tbad\\q\n");
    const auto interrupted = openFoundation(f.options);
    CHECK(interrupted.status.code == ErrorCode::FormatError);
    CHECK(interrupted.status.message.find("line ") != std::string::npos);
    CHECK(readBytes(f.path("state.txt")) == bytes + "STUDENT\tbad\\q\n");

    std::string compatible = "\xef\xbb\xbf";
    for (char c : bytes) {
        if (c == '\n') compatible += '\r';
        compatible += c;
    }
    writeBytes(f.path("state.txt"), compatible + "\r\n");
    f.runtime = take(openFoundation(f.options));
    CHECK(!f.runtime->needsAdminInitialization());
    const auto reopened = f.snapshot();
    CHECK(reopened.revision == restored.revision);
    CHECK(reopened.students[0].studentId == "0001");
    CHECK(reopened.students[0].contact == "line\twith\r\n\\characters");
    CHECK(reopened.courses[0].credits == 2.625);
    CHECK(reopened.classes[0].courseIds == (std::vector<Id>{"MATH", "CPP"}));

    f.admin = f.login("StudyAdmin", adminPassword);
    f.student = f.login("StudentOne", studentPassword);
    f.teacher = f.login("TeacherOne", teacherPassword);
    AuditQuery filter;
    filter.action = "backup.restore";
    const auto events = take(f.runtime->audit().query(f.admin, filter));
    CHECK(events.size() == 1);
    const std::string prefix = "restored state; previous state saved as ";
    CHECK(events[0].event.detail.find(prefix) == 0);
    const auto preBackup = readBytes(f.path("backups/" + events[0].event.detail.substr(prefix.size())));
    CHECK(preBackup.find("GRADE\t0001\tCPP\t9250\t") != std::string::npos);
}
// 验证账号维护和日志清空，清空操作本身应有记录。
void manageAccountsAndClearAudit(Fixture& f) {
    auto& identity = f.identity();
    CHECK(identity.deleteAccounts(f.admin, {"ADMIN"}).code == ErrorCode::PermissionDenied);
    CHECK(identity.setAccountsEnabled(f.admin, {"ADMIN"}, false).code == ErrorCode::PermissionDenied);
    requireOk(identity.setAccountsEnabled(f.admin, {"AT01"}, false));
    CHECK(f.access().principal(f.teacher).status.code == ErrorCode::Unauthenticated);
    CHECK(identity.login("TeacherOne", teacherPassword).status.code == ErrorCode::Unauthenticated);
    requireOk(identity.setAccountsEnabled(f.admin, {"AT01"}, true));
    CHECK(f.access().principal(f.teacher).status.code == ErrorCode::Unauthenticated);

    CHECK(identity.resetPasswords(f.admin, {{"AS01", "TempReset!99"}, {"X01", "TempReset!98"}}).code ==
          ErrorCode::NotFound);
    CHECK(f.access().principal(f.student).ok());
    requireOk(identity.resetPasswords(f.admin, {{"AS01", "TempReset!99"}}));
    CHECK(f.access().principal(f.student).status.code == ErrorCode::Unauthenticated);
    CHECK(identity.login("StudentOne", studentPassword).status.code == ErrorCode::Unauthenticated);
    const auto temporary = f.login("studentone", "TempReset!99");
    CHECK(take(f.access().principal(temporary)).mustChangePassword);

    requireOk(identity.deleteAccounts(f.admin, {"AS01"}));
    CHECK(f.access().principal(temporary).status.code == ErrorCode::Unauthenticated);
    CHECK(f.snapshot().students.size() == 3 && f.snapshot().grades.size() == 1);
    requireOk(identity.createAccounts(f.admin, {member("AS01", "StudentOne", Role::Student, "0003")}));
    const auto newcomer = f.login("StudentOne", memberTemporary);
    requireOk(identity.changePassword(newcomer, memberTemporary, studentPassword));
    f.student = f.login("StudentOne", studentPassword);
    CHECK(take(f.access().principal(f.student)).studentId == "0003");
    CHECK(take(f.runtime->audit().query(f.student, AuditQuery())).size() == 2);

    requireOk(f.runtime->audit().clear(f.admin));
    const auto after = take(f.runtime->audit().query(f.admin, AuditQuery()));
    CHECK(after.size() == 1 && after[0].event.action == "audit.clear");
    CHECK(after[0].event.actorAccountId == "ADMIN" && after[0].event.detail.find("cleared ") == 0);
}

}

int main() {
    try {
        Fixture fixture;
        initializeAndAuthenticate(fixture);
        saveAcademicData(fixture);
        createMembersAndCheckScopes(fixture);
        filterAudit(fixture);
        verifyBackupAndRestart(fixture);
        manageAccountsAndClearAudit(fixture);
        std::cout << "Foundation runtime checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
