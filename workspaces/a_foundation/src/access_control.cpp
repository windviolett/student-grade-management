#include "access_control.hpp"
#include "file_store.hpp"
#include "model_rules.hpp"
#include "session_registry.hpp"

namespace sgm { namespace foundation {
namespace {

Status denied() {
    return Status::failure(ErrorCode::PermissionDenied, "operation is outside this account's permissions");
}

Status invalidScope() {
    return Status::failure(ErrorCode::InvalidArgument, "invalid or inconsistent resource scope");
}
// 先按角色筛掉无权执行的动作。通过这里后，还要核对具体学生、班级或账号。
bool permitRole(Role role, Operation operation) {
    switch (operation) {
        case Operation::ReadStudent:
        case Operation::ReadGrades:
        case Operation::ReadClasses:
        case Operation::ReadCourses:
        case Operation::ReadTeachers:
        case Operation::ReadOwnRank:
        case Operation::ExportOwnGrades:
        case Operation::ReadAudit:
            return true;
        case Operation::EditStudent:
        case Operation::WriteGrades:
        case Operation::ImportGrades:
        case Operation::ReadClassRanking:
        case Operation::ReadClassStatistics:
        case Operation::ExportClassData:
            return role == Role::Teacher || role == Role::Admin;
        case Operation::CreateStudent:
        case Operation::DeleteStudent:
        case Operation::DeleteGrades:
        case Operation::ManageClasses:
        case Operation::ManageCourses:
        case Operation::ManageTeachers:
        case Operation::ManageAccounts:
        case Operation::ClearAudit:
        case Operation::CreateBackup:
        case Operation::RestoreBackup:
            return role == Role::Admin;
    }
    return false;
}

bool allowListScope(Operation operation) {
    // 允许先请求列表的操作仍须逐项过滤，成绩导入也要逐行核对所属班级。
    return operation == Operation::ReadStudent || operation == Operation::ReadClasses ||
        operation == Operation::ReadTeachers || operation == Operation::ImportGrades;
}

bool needsStudent(Operation operation) {
    return operation == Operation::ReadGrades || operation == Operation::ReadOwnRank ||
        operation == Operation::ExportOwnGrades || operation == Operation::EditStudent ||
        operation == Operation::WriteGrades;
}

}

AccessControl::AccessControl(const FileStore& store, const SessionRegistry& sessions)
    : store_(store), sessions_(sessions) {}
// 会话只提供账号编号。每次从当前记录取得角色、启用状态和绑定档案。
Result<Principal> AccessControl::principal(const SessionToken& token) const {
    const auto accountId = sessions_.accountFor(token);
    if (!accountId.ok()) return Result<Principal>::failure(accountId.status.code, accountId.status.message);
    const AccountRecord* account = findAccountRecord(store_.current().data, accountId.value);
    if (!account || !account->info.enabled)
        return Result<Principal>::failure(ErrorCode::Unauthenticated, "account is no longer active");

    Principal principal;
    principal.accountId = account->info.accountId;
    principal.role = account->info.role;
    principal.studentId = account->info.studentId;
    principal.teacherId = account->info.teacherId;
    principal.mustChangePassword = account->info.mustChangePassword;
    return Result<Principal>::success(std::move(principal));
}
// 先确认操作人和动作，再校验目标。管理员也要满足范围字段之间的一致性。
Status AccessControl::check(const SessionToken& token, Operation operation, const ResourceScope& scope) const {
    const auto resolved = principal(token);
    if (!resolved.ok()) return resolved.status;
    const Principal& actor = resolved.value;
    if (actor.mustChangePassword)
        return Status::failure(ErrorCode::PasswordChangeRequired, "change the initial password first");
    if (!permitRole(actor.role, operation)) return denied();
    if ((!scope.accountId.empty() && !validId(scope.accountId)) ||
        (!scope.studentId.empty() && !validId(scope.studentId)) ||
        (!scope.classId.empty() && !validId(scope.classId)))
        return invalidScope();
    // 日志和账号管理使用账号范围，不接收学号或班级编号。
    if (operation == Operation::ReadAudit || operation == Operation::ManageAccounts) {
        if (!scope.studentId.empty() || !scope.classId.empty()) return invalidScope();
        if (actor.role == Role::Admin || scope.accountId.empty() || scope.accountId == actor.accountId)
            return Status::success();
        return denied();
    }
    if (!scope.accountId.empty()) return invalidScope();

    // 学生只能查询本人。先挡住其他学号，再查档案，避免透露该学号是否存在。
    if (actor.role == Role::Student && !scope.studentId.empty() && scope.studentId != actor.studentId)
        return denied();
    const DatabaseState& state = store_.current().data;
    const Student* student = nullptr;
    if (!scope.studentId.empty()) {
        student = findStudent(state, scope.studentId);
        if (!student) return Status::failure(ErrorCode::NotFound, "student does not exist");
        if (!scope.classId.empty() && scope.classId != student->classId) return invalidScope();
    }
    const Id& classId = student ? student->classId : scope.classId;  // 同时给出两项时，以档案中的班级为准。
    const ClassInfo* group = nullptr;
    if (!classId.empty()) {
        group = findClass(state, classId);
        if (!group) return Status::failure(ErrorCode::NotFound, "class does not exist");
    }
    if (actor.role == Role::Admin) return Status::success();

    if (needsStudent(operation) && !student) return invalidScope();
    // 普通用户查询课程、班级排名、统计或导出时，必须能确定目标班级。
    // 需要具体学生的操作还必须先找到该生，不能只给班级编号。
    if (!group) return allowListScope(operation) ? Status::success() : invalidScope();
    if (actor.role == Role::Teacher)  // 教师权限随班主任分配变化。
        return group->teacherId == actor.teacherId ? Status::success() : denied();

    const Student* own = findStudent(state, actor.studentId);
    return own && own->classId == group->classId ? Status::success() : denied();
}

} }
