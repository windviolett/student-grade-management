
#include "sgm/academic/module.hpp"
#include "academic_validation.hpp"

#include <algorithm>
#include <string>
#include <vector>
#include <cmath>
#include <ctime>
#include <set>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>

namespace sgm {
namespace academic {

namespace {



template <typename T>
Result<T> notImplementedResult(const char* method) {
    return Result<T>::failure(
        ErrorCode::NotImplemented,
        std::string(method) + " is not implemented yet"
    );
}

// 以班级档案中的教师编号判断带班关系，班级调整后权限随之更新。
bool teacherOwnsClass(
    const Principal& principal,
    const Id& classId,
    const DatabaseState& state
) {
    for (const ClassInfo& item : state.classes) {
        if (item.classId == classId &&
            item.teacherId == principal.teacherId) {
            return true;
        }
    }
    return false;
}

// 根据真实数据判断用户是否可以访问学生
bool canAccessStudent(
    const Principal& principal,
    const Student& student,
    const DatabaseState& state
) {
    if (principal.role == Role::Admin) {
        return true;
    }

    if (principal.role == Role::Student) {
        return principal.studentId == student.studentId;
    }

    if (principal.role == Role::Teacher) {
        return teacherOwnsClass(principal, student.classId, state);
    }

    return false;
}

// 根据学号查找学生
std::vector<Student>::const_iterator findStudent(
    const DatabaseState& state,
    const Id& studentId
) {
    return std::find_if(
        state.students.begin(),
        state.students.end(),
        [&studentId](const Student& student) {
            return student.studentId == studentId;
        }
    );
}

// 创建审计事件
AuditEvent makeAuditEvent(
    const Principal* principal,
    const DatabaseState* state,
    const std::string& action,
    const std::string& target,
    const std::string& detail,
    ErrorCode outcome
) {
    AuditEvent event;

    event.action = action;
    event.target = target;
    event.detail = detail;
    event.outcome = outcome;

    if (principal != NULL) {
        event.actorKnown = true;
        event.actorAccountId = principal->accountId;
        event.actorRole = principal->role;

        if (state != NULL) {
            for (const AccountRecord& account : state->accounts) {
                if (account.info.accountId == principal->accountId) {
                    event.actorUsername = account.info.username;
                    break;
                }
            }
        }
    }

    return event;
}

// 写入失败事件后返回业务错误，便于区分业务拒绝与日志故障。
Status failureWithAudit(
    IAuditSink& audit,
    const Principal* principal,
    const DatabaseState* state,
    const std::string& action,
    const std::string& target,
    ErrorCode code,
    const std::string& message
) {
    AuditEvent event = makeAuditEvent(
        principal, state, action, target, message, code
    );

    Status logged = audit.record(event);

    if (!logged.ok()) {
        return Status::failure(
            ErrorCode::AuditUnavailable,
            "Failed to record audit event"
        );
    }

    return Status::failure(code, message);
}

// 查询结果发生错误时记录审计
template <typename T>
Result<T> resultFailureWithAudit(
    IAuditSink& audit,
    const Principal* principal,
    const DatabaseState* state,
    const std::string& action,
    const std::string& target,
    ErrorCode code,
    const std::string& message
) {
    Status status = failureWithAudit(
        audit, principal, state, action, target, code, message
    );

    return Result<T>::failure(status.code, status.message);
}

// 查询成功后记录审计
Status recordReadSuccess(
    IAuditSink& audit,
    const Principal* principal,
    const DatabaseState* state,
    const std::string& action,
    const std::string& target
) {
    AuditEvent event = makeAuditEvent(
        principal, state, action, target, "", ErrorCode::Ok
    );

    Status logged = audit.record(event);

    if (!logged.ok()) {
        return Status::failure(
            ErrorCode::AuditUnavailable,
            "Failed to record read operation"
        );
    }

    return Status::success();
}
// 最小存储单位是百分之一分。例如 85.50 分保存为整数 8550。
bool convertScore(double score, int& hundredths) {

    // 检查是否为有限数，并且在 0~100 之间
    if (!std::isfinite(score) || score < 0.0 || score > 100.0) {
        return false;
    }

    double scaled = score * 100.0;
    double rounded = std::round(scaled);

    // 放大后应接近整数。允许浮点舍入误差，拒绝超出两位小数的有效数字。
    if (std::fabs(scaled - rounded) > 1e-8) {
        return false;
    }

    hundredths = static_cast<int>(rounded);
    return true;
}



// 成绩更新时间统一写为东八区时间，与基础模块保存的日志格式一致。
std::string currentTimestampPlus0800() {

    std::time_t now = std::time(NULL);

    // UTC 时间加 8 小时
    now += static_cast<std::time_t>(8 * 60 * 60);

    std::tm* utcPlus8 = std::gmtime(&now);

    if (utcPlus8 == NULL) {
        return "";
    }

    char buffer[32] = {};

    if (std::strftime(
        buffer,
        sizeof(buffer),
        "%Y-%m-%dT%H:%M:%S+08:00",
        utcPlus8
    ) == 0) {
        return "";
    }

    return std::string(buffer);
}
}


class AcademicService : public IAcademicService {
public:

    AcademicService(
        IDataStore& store,
        IAccessControl& access,
        IAuditSink& audit
    )
        : store_(store), access_(access), audit_(audit) {
    }

    // ==================== 学生管理 ====================

    // 搜索学生
    Result<std::vector<Student> > searchStudents(
        const SessionToken& token,
        const StudentQuery& query
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return resultFailureWithAudit<std::vector<Student> >(
                audit_, NULL, NULL, "student.search", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState state = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return resultFailureWithAudit<std::vector<Student> >(
                audit_, NULL, &state, "student.search", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;
        Status listPermission = access_.check(
            token, Operation::ReadStudent, ResourceScope()
        );
        if (!listPermission.ok()) {
            return resultFailureWithAudit<std::vector<Student> >(
                audit_, &principal, &state, "student.search", "",
                listPermission.code, listPermission.message
            );
        }

        // 指定班级时，先检查班级是否存在
        if (!query.classId.empty()) {

            Status idStatus = detail::validateId(
                query.classId, "classId"
            );

            if (!idStatus.ok()) {
                return resultFailureWithAudit<std::vector<Student> >(
                    audit_, &principal, &state, "student.search",
                    query.classId, idStatus.code, idStatus.message
                );
            }

            bool classExists = false;

            for (const ClassInfo& item : state.classes) {
                if (item.classId == query.classId) {
                    classExists = true;
                    break;
                }
            }

            if (!classExists) {
                return resultFailureWithAudit<std::vector<Student> >(
                    audit_, &principal, &state, "student.search",
                    query.classId, ErrorCode::NotFound,
                    "Class does not exist"
                );
            }

            // 学生不能通过指定班级查询其他同学
            if (principal.role == Role::Student) {

                bool ownClass = false;

                for (const Student& student : state.students) {
                    if (student.studentId == principal.studentId &&
                        student.classId == query.classId) {
                        ownClass = true;
                        break;
                    }
                }

                if (!ownClass) {
                    return resultFailureWithAudit<std::vector<Student> >(
                        audit_, &principal, &state, "student.search",
                        query.classId, ErrorCode::PermissionDenied,
                        "Student cannot access another class"
                    );
                }
            }

            // 教师只能查询自己负责的班级
            if (principal.role == Role::Teacher &&
                !teacherOwnsClass(principal, query.classId, state)) {

                return resultFailureWithAudit<std::vector<Student> >(
                    audit_, &principal, &state, "student.search",
                    query.classId, ErrorCode::PermissionDenied,
                    "Teacher cannot access another class"
                );
            }

            ResourceScope classScope;
            classScope.classId = query.classId;

            Status permission = access_.check(
                token, Operation::ReadStudent, classScope
            );

            if (!permission.ok()) {
                return resultFailureWithAudit<std::vector<Student> >(
                    audit_, &principal, &state, "student.search",
                    query.classId, permission.code, permission.message
                );
            }
        }

        std::vector<Student> result;

        for (const Student& student : state.students) {

            // 按班级筛选
            if (!query.classId.empty() &&
                student.classId != query.classId) {
                continue;
            }

            // 按学号或姓名关键词筛选
            if (!query.keyword.empty()) {

                bool matchId =
                    student.studentId.find(query.keyword) != std::string::npos;

                bool matchName =
                    student.name.find(query.keyword) != std::string::npos;

                if (!matchId && !matchName) {
                    continue;
                }
            }

            // 按真实身份过滤
            if (!canAccessStudent(principal, student, state)) {
                continue;
            }

            ResourceScope scope;
            scope.studentId = student.studentId;
            scope.classId = student.classId;

            Status permission = access_.check(
                token, Operation::ReadStudent, scope
            );

            if (!permission.ok()) {

                if (permission.code == ErrorCode::PermissionDenied) {
                    continue;
                }

                return resultFailureWithAudit<std::vector<Student> >(
                    audit_, &principal, &state, "student.search",
                    student.studentId, permission.code,
                    permission.message
                );
            }

            result.push_back(student);
        }

        Status logged = recordReadSuccess(
            audit_, &principal, &state, "student.search", ""
        );

        if (!logged.ok()) {
            return Result<std::vector<Student> >::failure(
                logged.code, logged.message
            );
        }

        return Result<std::vector<Student> >::success(result);
    }


    // 查询单个学生
    Result<Student> getStudent(
        const SessionToken& token,
        const Id& studentId
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return resultFailureWithAudit<Student>(
                audit_, NULL, NULL, "student.get", studentId,
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState state = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return resultFailureWithAudit<Student>(
                audit_, NULL, &state, "student.get", studentId,
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        if (!detail::validateId(studentId, "studentId").ok()) {
            return resultFailureWithAudit<Student>(
                audit_, &principal, &state, "student.get", studentId,
                ErrorCode::InvalidArgument, "Invalid student ID"
            );
        }

        std::vector<Student>::const_iterator it =
            findStudent(state, studentId);

        if (it == state.students.end()) {
            return resultFailureWithAudit<Student>(
                audit_, &principal, &state, "student.get", studentId,
                ErrorCode::NotFound, "Student does not exist"
            );
        }

        if (!canAccessStudent(principal, *it, state)) {
            return resultFailureWithAudit<Student>(
                audit_, &principal, &state, "student.get", studentId,
                ErrorCode::PermissionDenied,
                "You cannot access this student"
            );
        }

        ResourceScope scope;
        scope.studentId = it->studentId;
        scope.classId = it->classId;

        Status permission = access_.check(
            token, Operation::ReadStudent, scope
        );

        if (!permission.ok()) {
            return resultFailureWithAudit<Student>(
                audit_, &principal, &state, "student.get", studentId,
                permission.code, permission.message
            );
        }

        Status logged = recordReadSuccess(
            audit_, &principal, &state, "student.get", studentId
        );

        if (!logged.ok()) {
            return Result<Student>::failure(
                logged.code, logged.message
            );
        }

        return Result<Student>::success(*it);
    }


    // 管理员批量创建学生
    Status createStudents(
        const SessionToken& token,
        const std::vector<Student>& students
    ) override {

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "student.create", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, NULL, "student.create", "",
                ErrorCode::PermissionDenied,
                "Only administrators can create students"
            );
        }

        Status permission = access_.check(
            token, Operation::CreateStudent, ResourceScope()
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, NULL, "student.create", "",
                permission.code, permission.message
            );
        }

        if (students.empty()) {
            return failureWithAudit(
                audit_, &principal, NULL, "student.create", "",
                ErrorCode::InvalidArgument,
                "Student list cannot be empty"
            );
        }

        std::vector<Id> studentIds;
        studentIds.reserve(students.size());
        for (const Student& student : students) {
            studentIds.push_back(student.studentId);
        }
        Status validation = detail::validateUniqueIds(studentIds, "studentIds");
        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, NULL, "student.create", "",
                validation.code, validation.message
            );
        }

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, &principal, NULL, "student.create", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        // 加入副本，原始数据不会被直接修改
        for (const Student& student : students) {
            nextState.students.push_back(student);
        }

        // 检查 ID 唯一性和所有数据关联
        validation = detail::validateDatabaseState(nextState);

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "student.create", "",
                validation.code, validation.message
            );
        }

        AuditEvent event = makeAuditEvent(
            &principal, &snapshot.value,
            "student.create", "",
            "Created " + std::to_string(students.size()) + " students",
            ErrorCode::Ok
        );

        std::vector<AuditEvent> events;
        events.push_back(event);

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "student.create", "",
                committed.code, committed.message
            );
        }

        return Status::success();
    }


    // 修改学生资料
    Status updateStudent(
        const SessionToken& token,
        const Student& student
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "student.update",
                student.studentId,
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "student.update",
                student.studentId,
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        std::vector<Student>::iterator it = std::find_if(
            nextState.students.begin(),
            nextState.students.end(),
            [&student](const Student& item) {
                return item.studentId == student.studentId;
            }
        );

        if (it == nextState.students.end()) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "student.update", student.studentId,
                ErrorCode::NotFound, "Student does not exist"
            );
        }

        Student oldStudent = *it;

        // 学生本人不可修改资料
        if (principal.role == Role::Student) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "student.update", student.studentId,
                ErrorCode::PermissionDenied,
                "Students cannot modify student records"
            );
        }

        // 教师只能修改自己班级的学生
        if (principal.role == Role::Teacher &&
            !canAccessStudent(principal, oldStudent, nextState)) {

            return failureWithAudit(
                audit_, &principal, &nextState,
                "student.update", student.studentId,
                ErrorCode::PermissionDenied,
                "Teacher cannot modify another class"
            );
        }

        ResourceScope scope;
        scope.studentId = oldStudent.studentId;
        scope.classId = oldStudent.classId;

        Status permission = access_.check(
            token, Operation::EditStudent, scope
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "student.update", student.studentId,
                permission.code, permission.message
            );
        }

        // 学号创建后不可修改
        if (student.studentId != oldStudent.studentId) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "student.update", student.studentId,
                ErrorCode::InvalidArgument,
                "Student ID cannot be changed"
            );
        }

        // 教师可以改姓名、性别和联系方式。转班、调整年级由管理员处理。
        if (principal.role == Role::Teacher) {

            if (student.classId != oldStudent.classId ||
                student.gradeLevel != oldStudent.gradeLevel) {

                return failureWithAudit(
                    audit_, &principal, &nextState,
                    "student.update", student.studentId,
                    ErrorCode::PermissionDenied,
                    "Teacher cannot change class or grade level"
                );
            }
        }

        // 转班前检查已有成绩是否仍属于目标班级开设的课程
        if (student.classId != oldStudent.classId) {

            std::vector<ClassInfo>::const_iterator targetClass =
                std::find_if(
                    nextState.classes.begin(),
                    nextState.classes.end(),
                    [&student](const ClassInfo& item) {
                        return item.classId == student.classId;
                    }
                );

            if (targetClass != nextState.classes.end()) {

                for (const GradeRecord& grade : nextState.grades) {

                    if (grade.studentId != student.studentId) {
                        continue;
                    }

                    bool courseAssigned =
                        std::find(
                            targetClass->courseIds.begin(),
                            targetClass->courseIds.end(),
                            grade.courseId
                        ) != targetClass->courseIds.end();

                    if (!courseAssigned) {
                        return failureWithAudit(
                            audit_, &principal, &snapshot.value,
                            "student.update", student.studentId,
                            ErrorCode::InUse,
                            "Student has grades for courses not assigned to the target class"
                        );
                    }
                }
            }
        }
        *it = student;

        Status validation = detail::validateDatabaseState(nextState);

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "student.update", student.studentId,
                validation.code, validation.message
            );
        }

        AuditEvent event = makeAuditEvent(
            &principal, &snapshot.value,
            "student.update", student.studentId,
            "Updated student information", ErrorCode::Ok
        );

        std::vector<AuditEvent> events;
        events.push_back(event);

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "student.update", student.studentId,
                committed.code, committed.message
            );
        }

        return Status::success();
    }


    // 批量删除学生前先查账号绑定，删除时同步移除对应成绩。


Status deleteStudents(
    const SessionToken& token,
    const std::vector<Id>& studentIds
) override {

    Result<DatabaseState> snapshot = store_.snapshot();

    if (!snapshot.ok()) {
        return failureWithAudit(
            audit_, NULL, NULL, "student.delete", "",
            snapshot.status.code, snapshot.status.message
        );
    }

    DatabaseState nextState = snapshot.value;

    Result<Principal> principalResult = access_.principal(token);

    if (!principalResult.ok()) {
        return failureWithAudit(
            audit_, NULL, &nextState, "student.delete", "",
            principalResult.status.code,
            principalResult.status.message
        );
    }

    Principal principal = principalResult.value;

    // 只有管理员可以删除学生
    if (principal.role != Role::Admin) {
        return failureWithAudit(
            audit_, &principal, &nextState, "student.delete", "",
            ErrorCode::PermissionDenied,
            "Only administrators can delete students"
        );
    }

    if (studentIds.empty()) {
        return failureWithAudit(
            audit_, &principal, &nextState, "student.delete", "",
            ErrorCode::InvalidArgument,
            "Student ID list cannot be empty"
        );
    }

    // 检查删除目标的 ID 格式和重复情况
    Status validation =
        detail::validateUniqueIds(studentIds, "studentIds");

    if (!validation.ok()) {
        return failureWithAudit(
            audit_, &principal, &nextState, "student.delete", "",
            validation.code, validation.message
        );
    }

    std::vector<AuditEvent> events;

    // 逐个验证删除目标
    for (const Id& studentId : studentIds) {

        std::vector<Student>::const_iterator it =
            findStudent(nextState, studentId);

        if (it == nextState.students.end()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "student.delete", studentId,
                ErrorCode::NotFound,
                "Student does not exist"
            );
        }

        ResourceScope scope;
        scope.studentId = studentId;
        scope.classId = it->classId;

        Status permission = access_.check(
            token, Operation::DeleteStudent, scope
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "student.delete", studentId,
                permission.code, permission.message
            );
        }

        // 学生仍有登录账号时，须先通过账号服务解除绑定。
        for (const AccountRecord& account : nextState.accounts) {

            if (account.info.role == Role::Student &&
                account.info.studentId == studentId) {

                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "student.delete", studentId,
                    ErrorCode::InUse,
                    "Delete the linked student account first"
                );
            }
        }

        // 为本次删除准备审计事件
        events.push_back(makeAuditEvent(
            &principal,
            &snapshot.value,
            "student.delete",
            studentId,
            "Deleted student profile and related grades",
            ErrorCode::Ok
        ));
    }

    // 删除学生档案
    nextState.students.erase(
        std::remove_if(
            nextState.students.begin(),
            nextState.students.end(),
            [&studentIds](const Student& student) {
                return std::find(
                    studentIds.begin(),
                    studentIds.end(),
                    student.studentId
                ) != studentIds.end();
            }
        ),
        nextState.students.end()
    );

    // 同时删除这些学生的所有成绩
    nextState.grades.erase(
        std::remove_if(
            nextState.grades.begin(),
            nextState.grades.end(),
            [&studentIds](const GradeRecord& grade) {
                return std::find(
                    studentIds.begin(),
                    studentIds.end(),
                    grade.studentId
                ) != studentIds.end();
            }
        ),
        nextState.grades.end()
    );

    // 所有检查通过后，一次性提交
    Status committed = store_.commit(
        snapshot.value.revision,
        nextState,
        events
    );

    if (!committed.ok()) {
        return failureWithAudit(
            audit_, &principal, &snapshot.value,
            "student.delete", "",
            committed.code, committed.message
        );
    }

    return Status::success();
}



    // ==================== 班级管理 ====================

    // 查询班级：管理员查看全部，教师查看自己负责的班级，
    // 学生只查看自己所在的班级
    Result<std::vector<ClassInfo> > listClasses(
        const SessionToken& token
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return resultFailureWithAudit<std::vector<ClassInfo> >(
                audit_, NULL, NULL, "class.list", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState state = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return resultFailureWithAudit<std::vector<ClassInfo> >(
                audit_, NULL, &state, "class.list", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;
        Status listPermission = access_.check(
            token, Operation::ReadClasses, ResourceScope()
        );
        if (!listPermission.ok()) {
            return resultFailureWithAudit<std::vector<ClassInfo> >(
                audit_, &principal, &state, "class.list", "",
                listPermission.code, listPermission.message
            );
        }

        std::vector<ClassInfo> result;

        for (const ClassInfo& item : state.classes) {

            bool visible = false;

            if (principal.role == Role::Admin) {
                visible = true;
            }
            else if (principal.role == Role::Teacher) {
                visible = (item.teacherId == principal.teacherId);
            }
            else if (principal.role == Role::Student) {
                for (const Student& student : state.students) {
                    if (student.studentId == principal.studentId &&
                        student.classId == item.classId) {
                        visible = true;
                        break;
                    }
                }
            }

            if (!visible) {
                continue;
            }

            ResourceScope scope;
            scope.classId = item.classId;

            Status permission = access_.check(
                token, Operation::ReadClasses, scope
            );

            if (!permission.ok()) {
                if (permission.code == ErrorCode::PermissionDenied) {
                    continue;
                }

                return resultFailureWithAudit<std::vector<ClassInfo> >(
                    audit_, &principal, &state, "class.list",
                    item.classId, permission.code, permission.message
                );
            }

            result.push_back(item);
        }

        Status logged = recordReadSuccess(
            audit_, &principal, &state, "class.list", ""
        );

        if (!logged.ok()) {
            return Result<std::vector<ClassInfo> >::failure(
                logged.code, logged.message
            );
        }

        return Result<std::vector<ClassInfo> >::success(result);
    }


    // 新增或修改班级
    Status saveClass(
        const SessionToken& token,
        const ClassInfo& classInfo,
        WriteMode mode
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "class.save", classInfo.classId,
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "class.save",
                classInfo.classId,
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        // 只有管理员可以维护班级
        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, &nextState, "class.save",
                classInfo.classId, ErrorCode::PermissionDenied,
                "Only administrators can manage classes"
            );
        }

        // 新增班级还未入库。先检查管理员权限，再在快照中验证班级。
        Status permission = access_.check(
            token, Operation::ManageClasses, ResourceScope()
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "class.save",
                classInfo.classId, permission.code, permission.message
            );
        }

        // 检查班级 ID 格式
        Status validation = detail::validateId(
            classInfo.classId, "classId"
        );

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "class.save",
                classInfo.classId, validation.code, validation.message
            );
        }

        // 检查班级课程列表是否重复
        validation = detail::validateUniqueIds(
            classInfo.courseIds, "courseIds"
        );

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "class.save",
                classInfo.classId, validation.code, validation.message
            );
        }

        // 查找现有班级
        std::vector<ClassInfo>::iterator it = std::find_if(
            nextState.classes.begin(),
            nextState.classes.end(),
            [&classInfo](const ClassInfo& item) {
                return item.classId == classInfo.classId;
            }
        );

        // CreateOnly：只能新增
        if (mode == WriteMode::CreateOnly &&
            it != nextState.classes.end()) {

            return failureWithAudit(
                audit_, &principal, &nextState, "class.save",
                classInfo.classId, ErrorCode::AlreadyExists,
                "Class already exists"
            );
        }

        // UpdateOnly：只能修改已有班级
        if (mode == WriteMode::UpdateOnly &&
            it == nextState.classes.end()) {

            return failureWithAudit(
                audit_, &principal, &nextState, "class.save",
                classInfo.classId, ErrorCode::NotFound,
                "Class does not exist"
            );
        }

        // 修改班级课程前，检查本班已有成绩是否仍对应新课程列表
        if (it != nextState.classes.end()) {
            for (const GradeRecord& grade : nextState.grades) {
                std::vector<Student>::const_iterator student =
                    std::find_if(
                        nextState.students.begin(),
                        nextState.students.end(),
                        [&grade](const Student& item) {
                            return item.studentId == grade.studentId;
                        }
                    );

                if (student == nextState.students.end() ||
                    student->classId != classInfo.classId) {
                    continue;
                }

                bool courseStillAssigned =
                    std::find(
                        classInfo.courseIds.begin(),
                        classInfo.courseIds.end(),
                        grade.courseId
                    ) != classInfo.courseIds.end();

                if (!courseStillAssigned) {
                    return failureWithAudit(
                        audit_, &principal, &snapshot.value,
                        "class.save", classInfo.classId,
                        ErrorCode::InUse,
                        "Class has grades for courses being removed"
                    );
                }
            }
        }

        if (mode == WriteMode::CreateOnly) {
            nextState.classes.push_back(classInfo);
        }
        else {
            *it = classInfo;
        }

        // 检查班主任、课程和学生等数据关联
        validation = detail::validateDatabaseState(nextState);

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value, "class.save",
                classInfo.classId, validation.code, validation.message
            );
        }

        // 创建成功操作的审计事件
        std::vector<AuditEvent> events;

        events.push_back(makeAuditEvent(
            &principal, &snapshot.value,
            "class.save", classInfo.classId,
            "Saved class information", ErrorCode::Ok
        ));

        // 一次性提交
        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value, "class.save",
                classInfo.classId, committed.code, committed.message
            );
        }

        return Status::success();
    }


    // 删除班级
    Status deleteClasses(
        const SessionToken& token,
        const std::vector<Id>& classIds
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "class.delete", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "class.delete", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        // 只有管理员可以删除班级
        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, &nextState, "class.delete", "",
                ErrorCode::PermissionDenied,
                "Only administrators can delete classes"
            );
        }

        if (classIds.empty()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "class.delete", "",
                ErrorCode::InvalidArgument,
                "Class ID list cannot be empty"
            );
        }

        Status validation = detail::validateUniqueIds(
            classIds, "classIds"
        );

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "class.delete", "",
                validation.code, validation.message
            );
        }

        std::vector<AuditEvent> events;

        // 先检查整个删除批次
        for (const Id& classId : classIds) {

            std::vector<ClassInfo>::const_iterator it = std::find_if(
                nextState.classes.begin(),
                nextState.classes.end(),
                [&classId](const ClassInfo& item) {
                    return item.classId == classId;
                }
            );

            if (it == nextState.classes.end()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "class.delete", classId,
                    ErrorCode::NotFound, "Class does not exist"
                );
            }

            ResourceScope scope;
            scope.classId = classId;

            Status permission = access_.check(
                token, Operation::ManageClasses, scope
            );

            if (!permission.ok()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "class.delete", classId,
                    permission.code, permission.message
                );
            }

            // 仍有学生的班级不能删除
            for (const Student& student : nextState.students) {
                if (student.classId == classId) {
                    return failureWithAudit(
                        audit_, &principal, &snapshot.value,
                        "class.delete", classId,
                        ErrorCode::InUse,
                        "Class still contains students"
                    );
                }
            }

            events.push_back(makeAuditEvent(
                &principal, &snapshot.value,
                "class.delete", classId,
                "Deleted class", ErrorCode::Ok
            ));
        }

        // 所有检查通过后再真正删除
        nextState.classes.erase(
            std::remove_if(
                nextState.classes.begin(),
                nextState.classes.end(),
                [&classIds](const ClassInfo& item) {
                    return std::find(
                        classIds.begin(),
                        classIds.end(),
                        item.classId
                    ) != classIds.end();
                }
            ),
            nextState.classes.end()
        );

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "class.delete", "", committed.code, committed.message
            );
        }

        return Status::success();
    }


    // ==================== 课程管理 ====================


    // 管理员可查全部课程，其他角色的课程列表受班级范围限制。

    // 查询指定班级的应修课程，保持班级中原有的课程顺序
    Result<std::vector<Course> > listCourses(
        const SessionToken& token,
        const Id& classId
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return resultFailureWithAudit<std::vector<Course> >(
                audit_, NULL, NULL, "course.list", classId,
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState state = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return resultFailureWithAudit<std::vector<Course> >(
                audit_, NULL, &state, "course.list", classId,
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        // 管理员传入空班级编号时，返回全部课程
        if (classId.empty()) {

            if (principal.role != Role::Admin) {
                return resultFailureWithAudit<std::vector<Course> >(
                    audit_, &principal, &state, "course.list", classId,
                    ErrorCode::PermissionDenied,
                    "Only administrators can list all courses"
                );
            }

            ResourceScope scope;
            scope.classId = "";

            Status permission = access_.check(
                token, Operation::ReadCourses, scope
            );

            if (!permission.ok()) {
                return resultFailureWithAudit<std::vector<Course> >(
                    audit_, &principal, &state, "course.list", classId,
                    permission.code, permission.message
                );
            }

            Status logged = recordReadSuccess(
                audit_, &principal, &state, "course.list", classId
            );

            if (!logged.ok()) {
                return Result<std::vector<Course> >::failure(
                    logged.code, logged.message
                );
            }

            return Result<std::vector<Course> >::success(state.courses);
        }


        Status validation = detail::validateId(classId, "classId");

        if (!validation.ok()) {
            return resultFailureWithAudit<std::vector<Course> >(
                audit_, &principal, &state, "course.list", classId,
                validation.code, validation.message
            );
        }

        std::vector<ClassInfo>::const_iterator classIt =
            std::find_if(
                state.classes.begin(),
                state.classes.end(),
                [&classId](const ClassInfo& item) {
                    return item.classId == classId;
                }
            );

        if (classIt == state.classes.end()) {
            return resultFailureWithAudit<std::vector<Course> >(
                audit_, &principal, &state, "course.list", classId,
                ErrorCode::NotFound, "Class does not exist"
            );
        }

        // 根据真实班级关系检查访问范围
        bool visible = false;

        if (principal.role == Role::Admin) {
            visible = true;
        }
        else if (principal.role == Role::Teacher) {
            visible = teacherOwnsClass(principal, classId, state);
        }
        else if (principal.role == Role::Student) {
            for (const Student& student : state.students) {
                if (student.studentId == principal.studentId &&
                    student.classId == classId) {
                    visible = true;
                    break;
                }
            }
        }

        if (!visible) {
            return resultFailureWithAudit<std::vector<Course> >(
                audit_, &principal, &state, "course.list", classId,
                ErrorCode::PermissionDenied,
                "Cannot access courses of another class"
            );
        }

        ResourceScope scope;
        scope.classId = classId;

        Status permission = access_.check(
            token, Operation::ReadCourses, scope
        );

        if (!permission.ok()) {
            return resultFailureWithAudit<std::vector<Course> >(
                audit_, &principal, &state, "course.list", classId,
                permission.code, permission.message
            );
        }

        std::vector<Course> result;

        // 按照 classInfo.courseIds 的顺序返回课程
        for (const Id& courseId : classIt->courseIds) {

            std::vector<Course>::const_iterator courseIt =
                std::find_if(
                    state.courses.begin(),
                    state.courses.end(),
                    [&courseId](const Course& course) {
                        return course.courseId == courseId;
                    }
                );

            if (courseIt == state.courses.end()) {
                return resultFailureWithAudit<std::vector<Course> >(
                    audit_, &principal, &state,
                    "course.list", courseId,
                    ErrorCode::NotFound,
                    "Class references a nonexistent course"
                );
            }

            result.push_back(*courseIt);
        }

        Status logged = recordReadSuccess(
            audit_, &principal, &state, "course.list", classId
        );

        if (!logged.ok()) {
            return Result<std::vector<Course> >::failure(
                logged.code, logged.message
            );
        }

        return Result<std::vector<Course> >::success(result);
    }


    // 新增或修改课程
    Status saveCourse(
        const SessionToken& token,
        const Course& course,
        WriteMode mode
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "course.save", course.courseId,
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "course.save", course.courseId,
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        // 只有管理员可以维护课程资料
        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "course.save", course.courseId,
                ErrorCode::PermissionDenied,
                "Only administrators can manage courses"
            );
        }

        Status permission = access_.check(
            token, Operation::ManageCourses, ResourceScope()
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "course.save", course.courseId,
                permission.code, permission.message
            );
        }

        Status validation = detail::validateId(
            course.courseId, "courseId"
        );

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "course.save", course.courseId,
                validation.code, validation.message
            );
        }

        if (course.name.empty()) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "course.save", course.courseId,
                ErrorCode::InvalidArgument,
                "Course name cannot be empty"
            );
        }

        // 学分必须是有限正数
        if (!std::isfinite(course.credits) ||
            course.credits <= 0.0) {

            return failureWithAudit(
                audit_, &principal, &nextState,
                "course.save", course.courseId,
                ErrorCode::InvalidArgument,
                "Course credits must be a finite positive number"
            );
        }

        std::vector<Course>::iterator it = std::find_if(
            nextState.courses.begin(),
            nextState.courses.end(),
            [&course](const Course& item) {
                return item.courseId == course.courseId;
            }
        );

        if (mode == WriteMode::CreateOnly &&
            it != nextState.courses.end()) {

            return failureWithAudit(
                audit_, &principal, &nextState,
                "course.save", course.courseId,
                ErrorCode::AlreadyExists,
                "Course already exists"
            );
        }

        if (mode == WriteMode::UpdateOnly &&
            it == nextState.courses.end()) {

            return failureWithAudit(
                audit_, &principal, &nextState,
                "course.save", course.courseId,
                ErrorCode::NotFound,
                "Course does not exist"
            );
        }

        if (mode == WriteMode::CreateOnly) {
            nextState.courses.push_back(course);
        }
        else {
            *it = course;
        }

        validation = detail::validateDatabaseState(nextState);

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "course.save", course.courseId,
                validation.code, validation.message
            );
        }

        std::vector<AuditEvent> events;

        events.push_back(makeAuditEvent(
            &principal, &snapshot.value,
            "course.save", course.courseId,
            "Saved course information", ErrorCode::Ok
        ));

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "course.save", course.courseId,
                committed.code, committed.message
            );
        }

        return Status::success();
    }


    // 删除课程：被班级或成绩引用时禁止删除
    Status deleteCourses(
        const SessionToken& token,
        const std::vector<Id>& courseIds
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "course.delete", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "course.delete", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, &nextState, "course.delete", "",
                ErrorCode::PermissionDenied,
                "Only administrators can delete courses"
            );
        }

        Status permission = access_.check(
            token, Operation::ManageCourses, ResourceScope()
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "course.delete", "",
                permission.code, permission.message
            );
        }

        if (courseIds.empty()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "course.delete", "",
                ErrorCode::InvalidArgument,
                "Course ID list cannot be empty"
            );
        }

        Status validation = detail::validateUniqueIds(
            courseIds, "courseIds"
        );

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "course.delete", "",
                validation.code, validation.message
            );
        }

        std::vector<AuditEvent> events;

        // 先检查整个删除批次
        for (const Id& courseId : courseIds) {

            std::vector<Course>::const_iterator it = std::find_if(
                nextState.courses.begin(),
                nextState.courses.end(),
                [&courseId](const Course& item) {
                    return item.courseId == courseId;
                }
            );

            if (it == nextState.courses.end()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "course.delete", courseId,
                    ErrorCode::NotFound, "Course does not exist"
                );
            }

            // 检查是否被班级的应修课程引用
            for (const ClassInfo& classInfo : nextState.classes) {
                if (std::find(
                    classInfo.courseIds.begin(),
                    classInfo.courseIds.end(),
                    courseId
                ) != classInfo.courseIds.end()) {

                    return failureWithAudit(
                        audit_, &principal, &snapshot.value,
                        "course.delete", courseId,
                        ErrorCode::InUse,
                        "Course is still assigned to a class"
                    );
                }
            }

            // 检查是否被成绩记录引用
            for (const GradeRecord& grade : nextState.grades) {
                if (grade.courseId == courseId) {
                    return failureWithAudit(
                        audit_, &principal, &snapshot.value,
                        "course.delete", courseId,
                        ErrorCode::InUse,
                        "Course is still referenced by grades"
                    );
                }
            }

            events.push_back(makeAuditEvent(
                &principal, &snapshot.value,
                "course.delete", courseId,
                "Deleted course", ErrorCode::Ok
            ));
        }

        // 全部检查通过后统一删除
        nextState.courses.erase(
            std::remove_if(
                nextState.courses.begin(),
                nextState.courses.end(),
                [&courseIds](const Course& course) {
                    return std::find(
                        courseIds.begin(),
                        courseIds.end(),
                        course.courseId
                    ) != courseIds.end();
                }
            ),
            nextState.courses.end()
        );

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "course.delete", "",
                committed.code, committed.message
            );
        }

        return Status::success();
    }



    // ==================== 教师管理 ====================

    // 管理员查看全部，教师查看本人，学生查看本班班主任
    Result<std::vector<Teacher> > listTeachers(
        const SessionToken& token
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return resultFailureWithAudit<std::vector<Teacher> >(
                audit_, NULL, NULL, "teacher.list", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState state = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return resultFailureWithAudit<std::vector<Teacher> >(
                audit_, NULL, &state, "teacher.list", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        Status permission = access_.check(
            token, Operation::ReadTeachers, ResourceScope()
        );
        if (!permission.ok()) {
            return resultFailureWithAudit<std::vector<Teacher> >(
                audit_, &principal, &state, "teacher.list", "",
                permission.code, permission.message
            );
        }

        Id teacherId;
        if (principal.role == Role::Teacher) {
            teacherId = principal.teacherId;
        } else if (principal.role == Role::Student) {
            auto student = findStudent(state, principal.studentId);
            if (student == state.students.end() || student->classId.empty()) {
                return resultFailureWithAudit<std::vector<Teacher> >(
                    audit_, &principal, &state, "teacher.list", "",
                    ErrorCode::PermissionDenied,
                    "No accessible class for this account"
                );
            }
            ResourceScope scope;
            scope.classId = student->classId;
            permission = access_.check(token, Operation::ReadTeachers, scope);
            if (!permission.ok()) {
                return resultFailureWithAudit<std::vector<Teacher> >(
                    audit_, &principal, &state, "teacher.list", scope.classId,
                    permission.code, permission.message
                );
            }

            auto classIt = std::find_if(
                state.classes.begin(), state.classes.end(),
                [&scope](const ClassInfo& item) {
                    return item.classId == scope.classId;
                }
            );
            if (classIt != state.classes.end()) {
                teacherId = classIt->teacherId;
            }
        }

        std::vector<Teacher> result;

        for (const Teacher& teacher : state.teachers) {
            if (principal.role == Role::Admin ||
                (!teacherId.empty() && teacher.teacherId == teacherId)) {
                result.push_back(teacher);
            }
        }

        Status logged = recordReadSuccess(
            audit_, &principal, &state, "teacher.list", teacherId
        );

        if (!logged.ok()) {
            return Result<std::vector<Teacher> >::failure(
                logged.code, logged.message
            );
        }

        return Result<std::vector<Teacher> >::success(result);
    }


    // 新增或修改教师
    Status saveTeacher(
        const SessionToken& token,
        const Teacher& teacher,
        WriteMode mode
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "teacher.save",
                teacher.teacherId,
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "teacher.save",
                teacher.teacherId,
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.save",
                teacher.teacherId, ErrorCode::PermissionDenied,
                "Only administrators can manage teachers"
            );
        }

        Status permission = access_.check(
            token, Operation::ManageTeachers, ResourceScope()
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.save",
                teacher.teacherId, permission.code, permission.message
            );
        }

        Status validation = detail::validateId(
            teacher.teacherId, "teacherId"
        );

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.save",
                teacher.teacherId, validation.code, validation.message
            );
        }

        if (teacher.name.empty()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.save",
                teacher.teacherId, ErrorCode::InvalidArgument,
                "Teacher name cannot be empty"
            );
        }

        std::vector<Teacher>::iterator it = std::find_if(
            nextState.teachers.begin(),
            nextState.teachers.end(),
            [&teacher](const Teacher& item) {
                return item.teacherId == teacher.teacherId;
            }
        );

        if (mode == WriteMode::CreateOnly &&
            it != nextState.teachers.end()) {

            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.save",
                teacher.teacherId, ErrorCode::AlreadyExists,
                "Teacher already exists"
            );
        }

        if (mode == WriteMode::UpdateOnly &&
            it == nextState.teachers.end()) {

            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.save",
                teacher.teacherId, ErrorCode::NotFound,
                "Teacher does not exist"
            );
        }

        if (mode == WriteMode::CreateOnly) {
            nextState.teachers.push_back(teacher);
        } else {
            *it = teacher;
        }

        validation = detail::validateDatabaseState(nextState);

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value, "teacher.save",
                teacher.teacherId, validation.code, validation.message
            );
        }

        std::vector<AuditEvent> events;

        events.push_back(makeAuditEvent(
            &principal, &snapshot.value,
            "teacher.save", teacher.teacherId,
            "Saved teacher information", ErrorCode::Ok
        ));

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value, "teacher.save",
                teacher.teacherId, committed.code, committed.message
            );
        }

        return Status::success();
    }


    // 删除教师：被班级或账号引用时禁止删除
    Status deleteTeachers(
        const SessionToken& token,
        const std::vector<Id>& teacherIds
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "teacher.delete", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "teacher.delete", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.delete", "",
                ErrorCode::PermissionDenied,
                "Only administrators can delete teachers"
            );
        }

        Status permission = access_.check(
            token, Operation::ManageTeachers, ResourceScope()
        );

        if (!permission.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.delete", "",
                permission.code, permission.message
            );
        }

        if (teacherIds.empty()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.delete", "",
                ErrorCode::InvalidArgument,
                "Teacher ID list cannot be empty"
            );
        }

        Status validation = detail::validateUniqueIds(
            teacherIds, "teacherIds"
        );

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &nextState, "teacher.delete", "",
                validation.code, validation.message
            );
        }

        std::vector<AuditEvent> events;

        // 先检查整个删除批次
        for (const Id& teacherId : teacherIds) {

            std::vector<Teacher>::const_iterator it = std::find_if(
                nextState.teachers.begin(),
                nextState.teachers.end(),
                [&teacherId](const Teacher& item) {
                    return item.teacherId == teacherId;
                }
            );

            if (it == nextState.teachers.end()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "teacher.delete", teacherId,
                    ErrorCode::NotFound, "Teacher does not exist"
                );
            }

            // 班级仍由该教师负责时不能删除
            for (const ClassInfo& classInfo : nextState.classes) {
                if (classInfo.teacherId == teacherId) {
                    return failureWithAudit(
                        audit_, &principal, &snapshot.value,
                        "teacher.delete", teacherId,
                        ErrorCode::InUse,
                        "Teacher is still assigned to a class"
                    );
                }
            }

            // 教师账号必须先由 A 删除
            for (const AccountRecord& account : nextState.accounts) {
                if (account.info.teacherId == teacherId) {
                    return failureWithAudit(
                        audit_, &principal, &snapshot.value,
                        "teacher.delete", teacherId,
                        ErrorCode::InUse,
                        "Delete the linked teacher account first"
                    );
                }
            }

            events.push_back(makeAuditEvent(
                &principal, &snapshot.value,
                "teacher.delete", teacherId,
                "Deleted teacher", ErrorCode::Ok
            ));
        }

        // 全部检查通过后统一删除
        nextState.teachers.erase(
            std::remove_if(
                nextState.teachers.begin(),
                nextState.teachers.end(),
                [&teacherIds](const Teacher& teacher) {
                    return std::find(
                        teacherIds.begin(),
                        teacherIds.end(),
                        teacher.teacherId
                    ) != teacherIds.end();
                }
            ),
            nextState.teachers.end()
        );

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "teacher.delete", "",
                committed.code, committed.message
            );
        }

        return Status::success();
    }

    // ==================== 成绩管理 ====================


    // 学号和课程编号共同标识一条成绩，查询、更新和删除都沿用这组标识。

    // 查询指定学生的成绩
    Result<std::vector<GradeRecord> > listGrades(
        const SessionToken& token,
        const Id& studentId
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return resultFailureWithAudit<std::vector<GradeRecord> >(
                audit_, NULL, NULL, "grade.list", studentId,
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState state = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return resultFailureWithAudit<std::vector<GradeRecord> >(
                audit_, NULL, &state, "grade.list", studentId,
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        Status validation = detail::validateId(studentId, "studentId");

        if (!validation.ok()) {
            return resultFailureWithAudit<std::vector<GradeRecord> >(
                audit_, &principal, &state, "grade.list", studentId,
                validation.code, validation.message
            );
        }

        // 查找学生
        std::vector<Student>::const_iterator studentIt =
            findStudent(state, studentId);

        if (studentIt == state.students.end()) {
            return resultFailureWithAudit<std::vector<GradeRecord> >(
                audit_, &principal, &state, "grade.list", studentId,
                ErrorCode::NotFound, "Student does not exist"
            );
        }

        // 根据真实班级关系检查访问权限
        if (!canAccessStudent(principal, *studentIt, state)) {
            return resultFailureWithAudit<std::vector<GradeRecord> >(
                audit_, &principal, &state, "grade.list", studentId,
                ErrorCode::PermissionDenied,
                "Cannot access this student's grades"
            );
        }

        ResourceScope scope;
        scope.studentId = studentId;
        scope.classId = studentIt->classId;

        Status permission = access_.check(
            token, Operation::ReadGrades, scope
        );

        if (!permission.ok()) {
            return resultFailureWithAudit<std::vector<GradeRecord> >(
                audit_, &principal, &state, "grade.list", studentId,
                permission.code, permission.message
            );
        }

        std::vector<GradeRecord> result;

        for (const GradeRecord& grade : state.grades) {
            if (grade.studentId == studentId) {
                result.push_back(grade);
            }
        }

        Status logged = recordReadSuccess(
            audit_, &principal, &state, "grade.list", studentId
        );

        if (!logged.ok()) {
            return Result<std::vector<GradeRecord> >::failure(
                logged.code, logged.message
            );
        }

        return Result<std::vector<GradeRecord> >::success(result);
    }


    // 批量录入和改分共用此入口。输入以分为单位，写入前统一转换成整数。
    Status upsertGrades(
        const SessionToken& token,
        const std::vector<GradeInput>& grades
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "grade.upsert", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "grade.upsert", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        // 学生不能录入或修改成绩
        if (principal.role != Role::Admin &&
            principal.role != Role::Teacher) {

            return failureWithAudit(
                audit_, &principal, &nextState,
                "grade.upsert", "",
                ErrorCode::PermissionDenied,
                "Students cannot modify grades"
            );
        }

        if (grades.empty()) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "grade.upsert", "",
                ErrorCode::InvalidArgument,
                "Grade list cannot be empty"
            );
        }

        std::set<std::pair<Id, Id> > batchKeys;
        std::vector<AuditEvent> events;

        // 先检查每一条成绩
        for (const GradeInput& input : grades) {

            Status validation = detail::validateId(
                input.studentId, "studentId"
            );

            if (!validation.ok()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.studentId,
                    validation.code, validation.message
                );
            }

            validation = detail::validateId(
                input.courseId, "courseId"
            );

            if (!validation.ok()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.courseId,
                    validation.code, validation.message
                );
            }

            // 同批次的学生与课程组合必须唯一，避免前一项被后一项悄悄覆盖。
            std::pair<Id, Id> key(
                input.studentId, input.courseId
            );

            if (!batchKeys.insert(key).second) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.studentId,
                    ErrorCode::InvalidArgument,
                    "Duplicate student-course key in batch"
                );
            }

            // 查找学生
            std::vector<Student>::const_iterator studentIt =
                findStudent(nextState, input.studentId);

            if (studentIt == nextState.students.end()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.studentId,
                    ErrorCode::NotFound,
                    "Student does not exist"
                );
            }

            // 查找课程
            std::vector<Course>::const_iterator courseIt =
                std::find_if(
                    nextState.courses.begin(),
                    nextState.courses.end(),
                    [&input](const Course& course) {
                        return course.courseId == input.courseId;
                    }
                );

            if (courseIt == nextState.courses.end()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.courseId,
                    ErrorCode::NotFound,
                    "Course does not exist"
                );
            }

            // 成绩课程必须属于学生所在班级
            std::vector<ClassInfo>::const_iterator classIt =
                std::find_if(
                    nextState.classes.begin(),
                    nextState.classes.end(),
                    [&studentIt](const ClassInfo& item) {
                        return item.classId == studentIt->classId;
                    }
                );

            if (classIt == nextState.classes.end() ||
                std::find(
                    classIt->courseIds.begin(),
                    classIt->courseIds.end(),
                    input.courseId
                ) == classIt->courseIds.end()) {

                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.courseId,
                    ErrorCode::InvalidArgument,
                    "Course is not assigned to student's class"
                );
            }

            // 以档案中的班级核对教师权限，不能仅凭请求中的学号决定是否允许改分。
            if (!canAccessStudent(principal, *studentIt, nextState)) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.studentId,
                    ErrorCode::PermissionDenied,
                    "Cannot modify grades of another class"
                );
            }
            // 把查到的班级和学号一起交给权限服务，核实本次操作的实际范围。
            ResourceScope scope;
            scope.studentId = input.studentId;
            scope.classId = studentIt->classId;

            Status permission = access_.check(
                token, Operation::WriteGrades, scope
            );

            if (!permission.ok()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.studentId,
                    permission.code, permission.message
                );
            }

            // 转换为百分之一分的整数
            int scoreHundredths = 0;

            if (!convertScore(input.score, scoreHundredths)) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.studentId,
                    ErrorCode::InvalidArgument,
                    "Score must be finite, between 0 and 100, "
                    "and have at most two decimal places"
                );
            }

            // 按学号与课程编号同时匹配，查找本次操作要修改的记录。
            std::vector<GradeRecord>::iterator gradeIt =
                std::find_if(
                    nextState.grades.begin(),
                    nextState.grades.end(),
                    [&input](const GradeRecord& grade) {
                        return grade.studentId == input.studentId &&
                               grade.courseId == input.courseId;
                    }
                );

            GradeRecord record;
            record.studentId = input.studentId;
            record.courseId = input.courseId;
            record.scoreHundredths = scoreHundredths;
            record.updatedAt = currentTimestampPlus0800();
            record.updatedBy = principal.accountId;

            if (record.updatedAt.empty()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.upsert", input.studentId,
                    ErrorCode::IoError,
                    "Cannot generate grade update timestamp"
                );
            }
            // 未找到时新增，找到时整体替换，更新人和更新时间一起写入。
            if (gradeIt == nextState.grades.end()) {
                nextState.grades.push_back(record);
            }
            else {
                *gradeIt = record;
            }

            events.push_back(makeAuditEvent(
                &principal, &snapshot.value,
                "grade.upsert",
                input.studentId + "/" + input.courseId,
                "Created or updated grade",
                ErrorCode::Ok
            ));
        }

        // 最后检查完整数据状态
        Status validation = detail::validateDatabaseState(nextState);

        if (!validation.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "grade.upsert", "",
                validation.code, validation.message
            );
        }

        // 所有项目都通过校验后再提交一次，任一项失败均保留原成绩。
        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "grade.upsert", "",
                committed.code, committed.message
            );
        }

        return Status::success();
    }


    // 删除成绩：只有管理员可以删除
    Status deleteGrades(
        const SessionToken& token,
        const std::vector<GradeKey>& keys
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            return failureWithAudit(
                audit_, NULL, NULL, "grade.delete", "",
                snapshot.status.code, snapshot.status.message
            );
        }

        DatabaseState nextState = snapshot.value;

        Result<Principal> principalResult = access_.principal(token);

        if (!principalResult.ok()) {
            return failureWithAudit(
                audit_, NULL, &nextState, "grade.delete", "",
                principalResult.status.code,
                principalResult.status.message
            );
        }

        Principal principal = principalResult.value;

        if (principal.role != Role::Admin) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "grade.delete", "",
                ErrorCode::PermissionDenied,
                "Only administrators can delete grades"
            );
        }

        if (keys.empty()) {
            return failureWithAudit(
                audit_, &principal, &nextState,
                "grade.delete", "",
                ErrorCode::InvalidArgument,
                "Grade key list cannot be empty"
            );
        }

        std::set<std::pair<Id, Id> > uniqueKeys;
        std::vector<AuditEvent> events;

        // 先验证整个删除批次
        for (const GradeKey& key : keys) {

            Status validation = detail::validateId(
                key.studentId, "studentId"
            );

            if (!validation.ok()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.delete", key.studentId,
                    validation.code, validation.message
                );
            }

            validation = detail::validateId(
                key.courseId, "courseId"
            );

            if (!validation.ok()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.delete", key.courseId,
                    validation.code, validation.message
                );
            }

            std::pair<Id, Id> pairKey(
                key.studentId, key.courseId
            );

            if (!uniqueKeys.insert(pairKey).second) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.delete", key.studentId,
                    ErrorCode::InvalidArgument,
                    "Duplicate grade key in deletion batch"
                );
            }

            // 检查学生是否存在
            std::vector<Student>::const_iterator studentIt =
                findStudent(nextState, key.studentId);

            if (studentIt == nextState.students.end()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.delete", key.studentId,
                    ErrorCode::NotFound,
                    "Student does not exist"
                );
            }

            ResourceScope scope;
            scope.studentId = key.studentId;
            scope.classId = studentIt->classId;

            Status permission = access_.check(
                token, Operation::DeleteGrades, scope
            );

            if (!permission.ok()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.delete", key.studentId,
                    permission.code, permission.message
                );
            }

            // 必须存在对应成绩
            std::vector<GradeRecord>::const_iterator gradeIt =
                std::find_if(
                    nextState.grades.begin(),
                    nextState.grades.end(),
                    [&key](const GradeRecord& grade) {
                        return grade.studentId == key.studentId &&
                               grade.courseId == key.courseId;
                    }
                );
            // 批量删除时，若某条记录不存在，之前对副本的修改也一并放弃。
            if (gradeIt == nextState.grades.end()) {
                return failureWithAudit(
                    audit_, &principal, &snapshot.value,
                    "grade.delete", key.studentId,
                    ErrorCode::NotFound,
                    "Grade record does not exist"
                );
            }

            events.push_back(makeAuditEvent(
                &principal, &snapshot.value,
                "grade.delete",
                key.studentId + "/" + key.courseId,
                "Deleted grade record",
                ErrorCode::Ok
            ));
        }

        // 所有检查通过后统一删除
        nextState.grades.erase(
            std::remove_if(
                nextState.grades.begin(),
                nextState.grades.end(),
                [&uniqueKeys](const GradeRecord& grade) {
                    return uniqueKeys.find(
                        std::make_pair(
                            grade.studentId, grade.courseId
                        )
                    ) != uniqueKeys.end();
                }
            ),
            nextState.grades.end()
        );

        Status committed = store_.commit(
            snapshot.value.revision, nextState, events
        );

        if (!committed.ok()) {
            return failureWithAudit(
                audit_, &principal, &snapshot.value,
                "grade.delete", "",
                committed.code, committed.message
            );
        }

        return Status::success();
    }


        // TXT 成绩批量导入
    Result<ImportResult> importGrades(
        const SessionToken& token,
        const std::string& inputPath,
        ImportMode mode
    ) override {

        Result<DatabaseState> snapshot = store_.snapshot();

        if (!snapshot.ok()) {
            Result<ImportResult> result;
            result.status = failureWithAudit(
                audit_, NULL, NULL,
                "grade.import", inputPath,
                snapshot.status.code,
                snapshot.status.message
            );

            ImportIssue issue;
            issue.line = 0;
            issue.code = snapshot.status.code;
            issue.message = snapshot.status.message;
            result.value.issues.push_back(issue);

            return result;
        }

        Result<Principal> principalResult =
            access_.principal(token);

        if (!principalResult.ok()) {
            Result<ImportResult> result;
            result.status = failureWithAudit(
                audit_, NULL, &snapshot.value,
                "grade.import", inputPath,
                principalResult.status.code,
                principalResult.status.message
            );

            ImportIssue issue;
            issue.line = 0;
            issue.code = principalResult.status.code;
            issue.message = principalResult.status.message;
            result.value.issues.push_back(issue);

            return result;
        }

        Principal principal = principalResult.value;

        // 遇到首个错误即停止导入，记录失败事件并把行号和原因返回给界面。
        auto failImport = [&](
            std::size_t lineNumber,
            ErrorCode code,
            const std::string& message,
            const std::string& target
        ) -> Result<ImportResult> {

            Result<ImportResult> result;

            result.status = failureWithAudit(
                audit_, &principal, &snapshot.value,
                "grade.import", target, code, message
            );

            ImportIssue issue;
            issue.line = lineNumber;
            issue.code = code;
            issue.message = message;

            result.value.issues.push_back(issue);

            return result;
        };

        Status permission = access_.check(
            token, Operation::ImportGrades, ResourceScope()
        );
        if (!permission.ok()) {
            return failImport(0, permission.code, permission.message, inputPath);
        }

        // 只有管理员和教师可以导入
        if (principal.role != Role::Admin &&
            principal.role != Role::Teacher) {

            return failImport(
                0,
                ErrorCode::PermissionDenied,
                "Only administrators and teachers can import grades",
                inputPath
            );
        }

        if (inputPath.empty()) {
            return failImport(
                0,
                ErrorCode::InvalidArgument,
                "Input file path cannot be empty",
                inputPath
            );
        }

        if (mode != ImportMode::InsertOnly &&
            mode != ImportMode::Upsert) {

            return failImport(
                0,
                ErrorCode::InvalidArgument,
                "Invalid import mode",
                inputPath
            );
        }

        // 以二进制方式读取，保留原始换行和 BOM 信息
        std::ifstream input(
            inputPath.c_str(),
            std::ios::in | std::ios::binary
        );

        if (!input.is_open()) {
            return failImport(
                0,
                ErrorCode::IoError,
                "Cannot open import file",
                inputPath
            );
        }

        // 读取所有物理行
        std::vector<std::string> lines;
        std::string line;

        while (std::getline(input, line)) {

            // 读取换行后去掉行尾残留的回车符，兼容不同系统生成的文本。
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }

            lines.push_back(line);
        }

        if (input.bad()) {
            return failImport(
                0,
                ErrorCode::IoError,
                "Error occurred while reading import file",
                inputPath
            );
        }

        if (lines.empty()) {
            return failImport(
                0,
                ErrorCode::InvalidArgument,
                "Import file is empty",
                inputPath
            );
        }

        // 允许文件开头存在一个 UTF-8 BOM
        if (lines[0].size() >= 3 &&
            lines[0].compare(
                0, 3, "\xEF\xBB\xBF"
            ) == 0) {

            lines[0].erase(0, 3);
        }

        // 允许文件末尾存在一行空行
        if (!lines.empty() && lines.back().empty()) {
            lines.pop_back();
        }

        // 制表符分隔字段，反斜线引出的转义序列按文件约定还原。
        auto parseTsvLine = [](
            const std::string& text,
            std::vector<std::string>& fields,
            std::string& error
        ) -> bool {

            std::string field;

            for (std::size_t i = 0; i < text.size(); ++i) {

                char ch = text[i];

                if (ch == '\t') {
                    fields.push_back(field);
                    field.clear();
                    continue;
                }

                if (ch == '\\') {

                    if (i + 1 >= text.size()) {
                        error = "Incomplete escape sequence";
                        return false;
                    }

                    char escaped = text[++i];

                    switch (escaped) {
                    case '\\':
                        field.push_back('\\');
                        break;

                    case 't':
                        field.push_back('\t');
                        break;

                    case 'n':
                        field.push_back('\n');
                        break;

                    case 'r':
                        field.push_back('\r');
                        break;

                    default:
                        error = "Unknown escape sequence";
                        return false;
                    }

                    continue;
                }

                field.push_back(ch);
            }

            fields.push_back(field);
            return true;
        };

        // 检查文件第一行：SGM_GRADES<TAB>1
        std::vector<std::string> fields;
        std::string parseError;

        if (!parseTsvLine(lines[0], fields, parseError) ||
            fields.size() != 2 ||
            fields[0] != "SGM_GRADES" ||
            fields[1] != "1") {

            return failImport(
                1,
                ErrorCode::FormatError,
                "Invalid file type or version header",
                inputPath
            );
        }

        // 检查第二行固定列名
        fields.clear();
        parseError.clear();

        if (lines.size() < 2 ||
            !parseTsvLine(lines[1], fields, parseError) ||
            fields.size() != 3 ||
            fields[0] != "student_id" ||
            fields[1] != "course_id" ||
            fields[2] != "score") {

            return failImport(
                2,
                ErrorCode::FormatError,
                "Invalid grade column header",
                inputPath
            );
        }

        if (lines.size() <= 2) {
            return failImport(
                0,
                ErrorCode::InvalidArgument,
                "No grade records in import file",
                inputPath
            );
        }

        // 单行解析后的成绩
        struct ParsedGrade {
            Id studentId;
            Id courseId;
            int scoreHundredths;
            std::size_t line;
        };

        std::vector<ParsedGrade> parsedGrades;

        std::set<std::pair<Id, Id> > uniqueKeys;

        // 逐位解析十进制成绩，文本精度直接按小数位数判断。
        auto parseScore = [](
            const std::string& text,
            int& scoreHundredths
        ) -> bool {

            if (text.empty()) {
                return false;
            }

            std::size_t dot = text.find('.');

            if (dot != std::string::npos) {

                if (dot == 0 ||
                    dot + 1 >= text.size() ||
                    text.find('.', dot + 1) != std::string::npos) {
                    return false;
                }

                std::size_t decimalCount =
                    text.size() - dot - 1;

                if (decimalCount > 2) {
                    return false;
                }
            }

            std::size_t integerEnd =
                dot == std::string::npos ? text.size() : dot;

            int whole = 0;

            for (std::size_t i = 0; i < integerEnd; ++i) {

                char ch = text[i];

                if (ch < '0' || ch > '9') {
                    return false;
                }

                int digit = ch - '0';

// 在乘法前检查，防止超长数字导致整数溢出
            if (whole > (100 - digit) / 10) {
                return false;
        }

        whole = whole * 10 + digit;
            }

            int fraction = 0;

            if (dot != std::string::npos) {

                std::size_t decimalCount =
                    text.size() - dot - 1;

                for (std::size_t i = dot + 1;
                     i < text.size(); ++i) {

                    char ch = text[i];

                    if (ch < '0' || ch > '9') {
                        return false;
                    }

                    fraction = fraction * 10 + (ch - '0');
                }

                if (decimalCount == 1) {
                    fraction *= 10;
                }
            }

            if (whole == 100 && fraction != 0) {
                return false;
            }

            scoreHundredths = whole * 100 + fraction;

            return true;
        };

        // 第一步先检查文件头、列名和每行格式，暂不改动成绩。
        for (std::size_t i = 2; i < lines.size(); ++i) {

            std::size_t lineNumber = i + 1;

            if (lines[i].empty()) {
                return failImport(
                    lineNumber,
                    ErrorCode::FormatError,
                    "Unexpected empty data line",
                    inputPath
                );
            }

            fields.clear();
            parseError.clear();

            if (!parseTsvLine(lines[i], fields, parseError)) {
                return failImport(
                    lineNumber,
                    ErrorCode::FormatError,
                    parseError,
                    inputPath
                );
            }

            if (fields.size() != 3) {
                return failImport(
                    lineNumber,
                    ErrorCode::FormatError,
                    "Each grade row must contain exactly three fields",
                    inputPath
                );
            }

            // 检查学号
            Status validation = detail::validateId(
                fields[0], "studentId"
            );

            if (!validation.ok()) {
                return failImport(
                    lineNumber,
                    validation.code,
                    validation.message,
                    fields[0]
                );
            }

            // 检查课程编号
            validation = detail::validateId(
                fields[1], "courseId"
            );

            if (!validation.ok()) {
                return failImport(
                    lineNumber,
                    validation.code,
                    validation.message,
                    fields[1]
                );
            }

            // 检查成绩
            int scoreHundredths = 0;

            if (!parseScore(fields[2], scoreHundredths)) {
                return failImport(
                    lineNumber,
                    ErrorCode::InvalidArgument,
                    "Score must be a decimal number from 0 to 100 with at most two decimal places",
                    fields[0] + "/" + fields[1]
                );
            }

            // 检查文件内是否存在重复成绩键
            std::pair<Id, Id> key(fields[0], fields[1]);

            if (!uniqueKeys.insert(key).second) {
                return failImport(
                    lineNumber,
                    ErrorCode::InvalidArgument,
                    "Duplicate student/course key in import file",
                    fields[0] + "/" + fields[1]
                );
            }

            ParsedGrade grade;
            grade.studentId = fields[0];
            grade.courseId = fields[1];
            grade.scoreHundredths = scoreHundredths;
            grade.line = lineNumber;

            parsedGrades.push_back(grade);
        }

        // 第二步逐行核对学号、班级开课情况和操作人的权限。
        for (const ParsedGrade& grade : parsedGrades) {

            std::vector<Student>::const_iterator studentIt =
                findStudent(snapshot.value, grade.studentId);

            if (studentIt == snapshot.value.students.end()) {
                return failImport(
                    grade.line,
                    ErrorCode::NotFound,
                    "Student does not exist",
                    grade.studentId
                );
            }

            std::vector<Course>::const_iterator courseIt =
                std::find_if(
                    snapshot.value.courses.begin(),
                    snapshot.value.courses.end(),
                    [&grade](const Course& course) {
                        return course.courseId == grade.courseId;
                    }
                );

            if (courseIt == snapshot.value.courses.end()) {
                return failImport(
                    grade.line,
                    ErrorCode::NotFound,
                    "Course does not exist",
                    grade.courseId
                );
            }

            std::vector<ClassInfo>::const_iterator classIt =
                std::find_if(
                    snapshot.value.classes.begin(),
                    snapshot.value.classes.end(),
                    [&studentIt](const ClassInfo& item) {
                        return item.classId == studentIt->classId;
                    }
                );

            if (classIt == snapshot.value.classes.end()) {
                return failImport(
                    grade.line,
                    ErrorCode::NotFound,
                    "Student class does not exist",
                    studentIt->classId
                );
            }

            if (std::find(
                    classIt->courseIds.begin(),
                    classIt->courseIds.end(),
                    grade.courseId
                ) == classIt->courseIds.end()) {

                return failImport(
                    grade.line,
                    ErrorCode::InvalidArgument,
                    "Course is not assigned to student's class",
                    grade.studentId + "/" + grade.courseId
                );
            }

            // 教师必须确实负责该学生所在班级
            if (principal.role == Role::Teacher &&
                !teacherOwnsClass(
                    principal,
                    studentIt->classId,
                    snapshot.value
                )) {

                return failImport(
                    grade.line,
                    ErrorCode::PermissionDenied,
                    "Teacher cannot import grades for another class",
                    grade.studentId
                );
            }

            ResourceScope scope;
            scope.studentId = grade.studentId;
            scope.classId = studentIt->classId;

            Status permission = access_.check(
                token, Operation::ImportGrades, scope
            );

            if (!permission.ok()) {
                return failImport(
                    grade.line,
                    permission.code,
                    permission.message,
                    grade.studentId
                );
            }

            // 仅新增模式遇到已有成绩即拒绝本批，允许更新时才可覆盖。
            std::vector<GradeRecord>::const_iterator existing =
                std::find_if(
                    snapshot.value.grades.begin(),
                    snapshot.value.grades.end(),
                    [&grade](const GradeRecord& item) {
                        return item.studentId == grade.studentId &&
                               item.courseId == grade.courseId;
                    }
                );

            if (mode == ImportMode::InsertOnly &&
                existing != snapshot.value.grades.end()) {

                return failImport(
                    grade.line,
                    ErrorCode::AlreadyExists,
                    "Grade already exists in InsertOnly mode",
                    grade.studentId + "/" + grade.courseId
                );
            }
        }

        // 第三步在副本中新增或更新成绩，分别统计两类操作的条数。
        DatabaseState nextState = snapshot.value;

        std::vector<AuditEvent> events;

        std::size_t inserted = 0;
        std::size_t updated = 0;

        for (const ParsedGrade& inputGrade : parsedGrades) {

            std::vector<GradeRecord>::iterator gradeIt =
                std::find_if(
                    nextState.grades.begin(),
                    nextState.grades.end(),
                    [&inputGrade](const GradeRecord& item) {
                        return item.studentId == inputGrade.studentId &&
                               item.courseId == inputGrade.courseId;
                    }
                );

            GradeRecord record;
            record.studentId = inputGrade.studentId;
            record.courseId = inputGrade.courseId;
            record.scoreHundredths = inputGrade.scoreHundredths;
            record.updatedAt = currentTimestampPlus0800();
            record.updatedBy = principal.accountId;

            if (record.updatedAt.empty()) {
                return failImport(
                    inputGrade.line,
                    ErrorCode::IoError,
                    "Cannot generate grade update timestamp",
                    inputGrade.studentId
                );
            }

            if (gradeIt == nextState.grades.end()) {
                nextState.grades.push_back(record);
                ++inserted;
            } else {
                *gradeIt = record;
                ++updated;
            }

            events.push_back(makeAuditEvent(
                &principal,
                &snapshot.value,
                "grade.import",
                inputGrade.studentId + "/" + inputGrade.courseId,
                "Imported grade",
                ErrorCode::Ok
            ));
        }

        // 检查最终数据状态
        Status validation =
            detail::validateDatabaseState(nextState);

        if (!validation.ok()) {
            return failImport(
                0,
                validation.code,
                validation.message,
                inputPath
            );
        }

        // 整批成绩和对应的日志一起提交，成功后才返回实际写入的条数。
        Status committed = store_.commit(
            snapshot.value.revision,
            nextState,
            events
        );

        if (!committed.ok()) {
            return failImport(
                0,
                committed.code,
                committed.message,
                inputPath
            );
        }

        ImportResult importResult;
        importResult.committed = true;
        importResult.inserted = inserted;
        importResult.updated = updated;

        return Result<ImportResult>::success(importResult);
    }
private:
    IDataStore& store_;
    IAccessControl& access_;
    IAuditSink& audit_;
};


// 用工厂隐藏实现类，菜单和测试都通过教务接口调用业务方法。
std::unique_ptr<IAcademicService> createAcademicService(
    IDataStore& store,
    IAccessControl& access,
    IAuditSink& audit
) {
    return std::unique_ptr<IAcademicService>(
        new AcademicService(store, access, audit)
    );
}


// ==================== 学业管理控制台菜单 ====================

Status runAcademicMenu(
    IAcademicService& service,
    const SessionToken& token,
    const Principal& displayPrincipal
) {

    // 统一输入函数
    auto readLine = [](
        const std::string& prompt,
        std::string& value
    ) -> bool {

        std::cout << prompt;
        return static_cast<bool>(std::getline(std::cin, value));
    };

    // 输入错误时重试，只有输入结束才退出。
    auto readDouble = [&](
        const std::string& prompt,
        double& value
    ) -> bool {

        std::string input;

        while (readLine(prompt, input)) {
            std::istringstream stream(input);
            if ((stream >> value) && std::isfinite(value)) {
                stream >> std::ws;
                if (stream.eof()) {
                    return true;
                }
            }
            std::cout << "输入无效，请输入完整的数字。\n";
        }
        return false;
    };

    auto confirmDelete = [&](const std::string& target) -> bool {
        std::string answer;
        if (!readLine("确认删除 " + target + "？（y/N）：", answer)) {
            return false;
        }
        if (answer == "y" || answer == "Y") {
            return true;
        }
        std::cout << "已取消删除。\n";
        return false;
    };

    // 统一显示操作结果
    auto showStatus = [](
        const Status& status
    ) {

        if (status.ok()) {
            std::cout << "操作成功！" << std::endl;
        } else {
            std::cout
                << "操作失败，错误码："
                << static_cast<int>(status.code)
                << "\n原因：" << status.message
                << std::endl;
        }
    };

    auto editStudent = [&](bool allowTransfer) -> bool {
        Id id;
        if (!readLine("输入要修改的学号：", id)) return false;

        Result<Student> result = service.getStudent(token, id);
        if (!result.ok()) {
            showStatus(result.status);
            return true;
        }

        Student student = result.value;
        std::string value;
        std::cout << "直接回车表示保留原值。\n";

        if (!readLine("姓名：", value)) return false;
        if (!value.empty()) student.name = value;

        if (!readLine("性别：", value)) return false;
        if (!value.empty()) student.gender = value;

        if (allowTransfer) {
            if (!readLine("年级：", value)) return false;
            if (!value.empty()) student.gradeLevel = value;

            if (!readLine("班级编号：", value)) return false;
            if (!value.empty()) student.classId = value;
        }

        if (!readLine("联系方式：", value)) return false;
        if (!value.empty()) student.contact = value;

        showStatus(service.updateStudent(token, student));
        return true;
    };

    // 显示学生列表
    auto showStudents = [](
        const Result<std::vector<Student> >& result
    ) {

        if (!result.ok()) {
            std::cout << "查询失败："
                      << result.status.message << std::endl;
            return;
        }

        if (result.value.empty()) {
            std::cout << "没有找到学生。" << std::endl;
            return;
        }

        std::cout << "\n学号\t姓名\t性别\t年级\t班级\t联系方式\n";

        for (const Student& student : result.value) {
            std::cout
                << student.studentId << '\t'
                << student.name << '\t'
                << student.gender << '\t'
                << student.gradeLevel << '\t'
                << student.classId << '\t'
                << student.contact << '\n';
        }
    };

    // 显示成绩
    auto showGrades = [](
        const Result<std::vector<GradeRecord> >& result
    ) {

        if (!result.ok()) {
            std::cout << "查询失败："
                      << result.status.message << std::endl;
            return;
        }

        if (result.value.empty()) {
            std::cout << "该学生目前没有已录入的成绩。"
                      << std::endl;
            return;
        }

        std::cout << "\n学号\t课程编号\t成绩\n";

        for (const GradeRecord& grade : result.value) {
            std::cout
                << grade.studentId << '\t'
                << grade.courseId << '\t'
                << std::fixed << std::setprecision(2)
                << grade.scoreHundredths / 100.0
                << '\n';
        }
    };

    // 显示成绩导入结果
    auto showImportResult = [](
        const Result<ImportResult>& result
    ) {

        if (!result.ok()) {

            std::cout << "导入失败："
                      << result.status.message << std::endl;

            for (const ImportIssue& issue : result.value.issues) {
                std::cout
                    << "错误行：" << issue.line
                    << "，原因：" << issue.message
                    << '\n';
            }

            return;
        }

        std::cout << "导入成功！" << std::endl;
        std::cout << "新增成绩：" << result.value.inserted
                  << std::endl;
        std::cout << "更新成绩：" << result.value.updated
                  << std::endl;
    };

    // 解析逗号分隔的课程编号
    auto parseCourseIds = [](
        const std::string& text
    ) -> std::vector<Id> {

        std::vector<Id> ids;
        std::istringstream stream(text);
        std::string id;

        while (std::getline(stream, id, ',')) {

            std::size_t first = id.find_first_not_of(" \t");
            std::size_t last = id.find_last_not_of(" \t");

            if (first != std::string::npos) {
                ids.push_back(
                    id.substr(first, last - first + 1)
                );
            }
        }

        return ids;
    };

    std::string choice;

    while (true) {

        std::cout << "\n========== 学业成绩管理系统 ==========\n";

        if (displayPrincipal.role == Role::Admin) {

            std::cout
                << "当前身份：管理员\n"
                << "1. 查询学生\n"
                << "2. 新增学生\n"
                << "3. 修改学生\n"
                << "4. 删除学生\n"
                << "5. 查看班级\n"
                << "6. 新增/修改班级\n"
                << "7. 删除班级\n"
                << "8. 查看教师\n"
                << "9. 新增/修改教师\n"
                << "10. 删除教师\n"
                << "11. 查看课程\n"
                << "12. 新增/修改课程\n"
                << "13. 删除课程\n"
                << "14. 查询学生成绩\n"
                << "15. 录入/修改成绩\n"
                << "16. 删除成绩\n"
                << "17. TXT成绩批量导入\n"
                << "0. 退出菜单\n";

        } else if (displayPrincipal.role == Role::Teacher) {

            std::cout
                << "当前身份：教师\n"
                << "1. 查询本班学生\n"
                << "2. 查询学生成绩\n"
                << "3. 录入/修改成绩\n"
                << "4. TXT成绩批量导入\n"
                << "5. 修改本班学生资料\n"
                << "0. 退出菜单\n";

        } else {

            std::cout
                << "当前身份：学生\n"
                << "1. 查看个人资料\n"
                << "2. 查看个人成绩\n"
                << "0. 退出菜单\n";
        }

        if (!readLine("请输入菜单编号：", choice)) {
            return Status::success();
        }

        if (choice == "0") {
            std::cout << "已退出学业管理菜单。" << std::endl;
            return Status::success();
        }

        // ==================== 管理员菜单 ====================

        if (displayPrincipal.role == Role::Admin) {

            if (choice == "1") {

                StudentQuery query;

                readLine("输入班级编号（留空表示全部）：",
                         query.classId);

                readLine("输入姓名或学号关键词（可留空）：",
                         query.keyword);

                showStudents(service.searchStudents(token, query));
            }

            else if (choice == "2") {

                Student student;

                if (!readLine("学号：", student.studentId) ||
                    !readLine("姓名：", student.name) ||
                    !readLine("性别：", student.gender) ||
                    !readLine("年级：", student.gradeLevel) ||
                    !readLine("班级编号：", student.classId) ||
                    !readLine("联系方式：", student.contact)) {
                    return Status::success();
                }

                showStatus(
                    service.createStudents(
                        token,
                        std::vector<Student>{student}
                    )
                );
            }

            else if (choice == "3") {
                if (!editStudent(true)) {
                    return Status::success();
                }
            }

            else if (choice == "4") {

                Id id;

                if (!readLine("输入要删除的学号：", id)) {
                    return Status::success();
                }
                if (!confirmDelete(id)) continue;

                showStatus(
                    service.deleteStudents(
                        token,
                        std::vector<Id>{id}
                    )
                );
            }

            else if (choice == "5") {

                Result<std::vector<ClassInfo> > result =
                    service.listClasses(token);

                if (!result.ok()) {
                    std::cout << result.status.message << std::endl;
                    continue;
                }

                for (const ClassInfo& item : result.value) {
                    std::cout
                        << item.classId << '\t'
                        << item.name << '\t'
                        << item.teacherId << '\n';
                }
            }

            else if (choice == "6") {

                ClassInfo classInfo;
                std::string mode;
                std::string courseText;

                if (!readLine("班级编号：", classInfo.classId) ||
                    !readLine("班级名称：", classInfo.name) ||
                    !readLine("班主任编号：", classInfo.teacherId) ||
                    !readLine("课程编号（英文逗号分隔）：", courseText) ||
                    !readLine("操作模式（1新增 2修改）：", mode)) {
                    return Status::success();
                }

                classInfo.courseIds = parseCourseIds(courseText);

                while (mode != "1" && mode != "2") {
                    std::cout << "输入无效，请输入 1 或 2。" << std::endl;
                    if (!readLine("操作模式（1新增 2修改）：", mode)) {
                        return Status::success();
                    }
                }

                WriteMode writeMode =
                    mode == "1" ?
                    WriteMode::CreateOnly :
                    WriteMode::UpdateOnly;

                showStatus(
                    service.saveClass(token, classInfo, writeMode)
                );
            }

            else if (choice == "7") {

                Id id;

                if (!readLine("输入要删除的班级编号：", id)) {
                    return Status::success();
                }
                if (!confirmDelete(id)) continue;

                showStatus(
                    service.deleteClasses(
                        token,
                        std::vector<Id>{id}
                    )
                );
            }

            else if (choice == "8") {

                Result<std::vector<Teacher> > result =
                    service.listTeachers(token);

                if (!result.ok()) {
                    std::cout << result.status.message << std::endl;
                    continue;
                }

                for (const Teacher& teacher : result.value) {
                    std::cout
                        << teacher.teacherId << '\t'
                        << teacher.name << '\t'
                        << teacher.contact << '\n';
                }
            }

            else if (choice == "9") {

                Teacher teacher;
                std::string mode;

                if (!readLine("教师编号：", teacher.teacherId) ||
                    !readLine("教师姓名：", teacher.name) ||
                    !readLine("联系方式：", teacher.contact) ||
                    !readLine("操作模式（1新增 2修改）：", mode)) {
                    return Status::success();
                }

                while (mode != "1" && mode != "2") {
                    std::cout << "输入无效，请输入 1 或 2。" << std::endl;
                    if (!readLine("操作模式（1新增 2修改）：", mode)) {
                        return Status::success();
                    }
                }

                WriteMode writeMode =
                    mode == "1" ?
                    WriteMode::CreateOnly :
                    WriteMode::UpdateOnly;

                showStatus(
                    service.saveTeacher(token, teacher, writeMode)
                );
            }

            else if (choice == "10") {

                Id id;

                if (!readLine("输入要删除的教师编号：", id)) {
                    return Status::success();
                }
                if (!confirmDelete(id)) continue;

                showStatus(
                    service.deleteTeachers(
                        token,
                        std::vector<Id>{id}
                    )
                );
            }

            else if (choice == "11") {

                Result<std::vector<Course> > result =
                    service.listCourses(token, "");

                if (!result.ok()) {
                    std::cout << result.status.message << std::endl;
                    continue;
                }

                for (const Course& course : result.value) {
                    std::cout
                        << course.courseId << '\t'
                        << course.name << '\t'
                        << course.credits << '\n';
                }
            }

            else if (choice == "12") {

                Course course;
                std::string mode;

                if (!readLine("课程编号：", course.courseId) ||
                    !readLine("课程名称：", course.name) ||
                    !readDouble("课程学分：", course.credits) ||
                    !readLine("操作模式（1新增 2修改）：", mode)) {
                    return Status::success();
                }

                while (mode != "1" && mode != "2") {
                    std::cout << "输入无效，请输入 1 或 2。" << std::endl;
                    if (!readLine("操作模式（1新增 2修改）：", mode)) {
                        return Status::success();
                    }
                }

                WriteMode writeMode =
                    mode == "1" ?
                    WriteMode::CreateOnly :
                    WriteMode::UpdateOnly;

                showStatus(
                    service.saveCourse(token, course, writeMode)
                );
            }

            else if (choice == "13") {

                Id id;

                if (!readLine("输入要删除的课程编号：", id)) {
                    return Status::success();
                }
                if (!confirmDelete(id)) continue;

                showStatus(
                    service.deleteCourses(
                        token,
                        std::vector<Id>{id}
                    )
                );
            }

            else if (choice == "14") {

                Id studentId;

                if (!readLine("学生学号：", studentId)) {
                    return Status::success();
                }

                showGrades(
                    service.listGrades(token, studentId)
                );
            }

            else if (choice == "15") {

                GradeInput grade;

                if (!readLine("学生学号：", grade.studentId) ||
                    !readLine("课程编号：", grade.courseId) ||
                    !readDouble("成绩（0～100）：", grade.score)) {
                    return Status::success();
                }

                showStatus(
                    service.upsertGrades(
                        token,
                        std::vector<GradeInput>{grade}
                    )
                );
            }

            else if (choice == "16") {

                GradeKey key;

                if (!readLine("学生学号：", key.studentId) ||
                    !readLine("课程编号：", key.courseId)) {
                    return Status::success();
                }
                if (!confirmDelete(key.studentId + " / " + key.courseId)) continue;

                showStatus(
                    service.deleteGrades(
                        token,
                        std::vector<GradeKey>{key}
                    )
                );
            }

            else if (choice == "17") {

                std::string path;
                std::string mode;

                if (!readLine("TXT文件路径：", path) ||
                    !readLine("导入模式（1仅新增 2新增或更新）：", mode)) {
                    return Status::success();
                }

                while (mode != "1" && mode != "2") {
                    std::cout << "输入无效，请输入 1 或 2。" << std::endl;
                    if (!readLine("导入模式（1仅新增 2新增或更新）：", mode)) {
                        return Status::success();
                    }
                }

                ImportMode importMode =
                    mode == "1" ?
                    ImportMode::InsertOnly :
                    ImportMode::Upsert;

                showImportResult(
                    service.importGrades(token, path, importMode)
                );
            }

            else {
                std::cout << "无效的菜单编号。" << std::endl;
            }
        }

        // ==================== 教师菜单 ====================

        else if (displayPrincipal.role == Role::Teacher) {

            if (choice == "1") {
                StudentQuery query;
                if (!readLine("输入班级编号（留空表示所有所辖班级）：",
                              query.classId) ||
                    !readLine("输入姓名或学号关键词（可留空）：", query.keyword)) {
                    return Status::success();
                }

                showStudents(service.searchStudents(token, query));
            }

            else if (choice == "2") {

                Id studentId;

                if (!readLine("学生学号：", studentId)) {
                    return Status::success();
                }

                showGrades(service.listGrades(token, studentId));
            }

            else if (choice == "3") {

                GradeInput grade;

                if (!readLine("学生学号：", grade.studentId) ||
                    !readLine("课程编号：", grade.courseId) ||
                    !readDouble("成绩（0～100）：", grade.score)) {
                    return Status::success();
                }

                showStatus(
                    service.upsertGrades(
                        token,
                        std::vector<GradeInput>{grade}
                    )
                );
            }

            else if (choice == "4") {

                std::string path;
                std::string mode;

                if (!readLine("TXT文件路径：", path) ||
                    !readLine("导入模式（1仅新增 2新增或更新）：", mode)) {
                    return Status::success();
                }

                while (mode != "1" && mode != "2") {
                    std::cout << "输入无效，请输入 1 或 2。" << std::endl;
                    if (!readLine("导入模式（1仅新增 2新增或更新）：", mode)) {
                        return Status::success();
                    }
                }

                ImportMode importMode =
                    mode == "1" ?
                    ImportMode::InsertOnly :
                    ImportMode::Upsert;

                showImportResult(
                    service.importGrades(token, path, importMode)
                );
            }

            else if (choice == "5") {
                if (!editStudent(false)) {
                    return Status::success();
                }
            }

            else {
                std::cout << "无效的菜单编号。" << std::endl;
            }
        }

        // ==================== 学生菜单 ====================

        else {

            if (choice == "1") {

                Result<Student> result =
                    service.getStudent(
                        token,
                        displayPrincipal.studentId
                    );

                if (result.ok()) {

                    const Student& student = result.value;

                    std::cout
                        << "学号：" << student.studentId
                        << "\n姓名：" << student.name
                        << "\n性别：" << student.gender
                        << "\n年级：" << student.gradeLevel
                        << "\n班级：" << student.classId
                        << "\n联系方式：" << student.contact
                        << std::endl;

                } else {
                    std::cout << result.status.message << std::endl;
                }
            }

            else if (choice == "2") {

                showGrades(
                    service.listGrades(
                        token,
                        displayPrincipal.studentId
                    )
                );
            }

            else {
                std::cout << "无效的菜单编号。" << std::endl;
            }
        }
    }
}
}
}
