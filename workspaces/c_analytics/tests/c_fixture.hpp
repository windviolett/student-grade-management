#ifndef SGM_C_TESTS_FIXTURE_HPP
#define SGM_C_TESTS_FIXTURE_HPP

// 按项目样例建立两名教师、两个班级和五名学生，供分析与导出测试复用。
// 全部为虚构内容，不含真实账号或密码。
#include <map>
#include <string>
#include <vector>

#include "sgm/contracts.hpp"

namespace fixture {

using sgm::ClassInfo;
using sgm::Course;
using sgm::CourseScore;
using sgm::DatabaseState;
using sgm::ErrorCode;
using sgm::GradeRecord;
using sgm::Id;
using sgm::Operation;
using sgm::Principal;
using sgm::ResourceScope;
using sgm::Result;
using sgm::Role;
using sgm::SessionToken;
using sgm::Status;
using sgm::Student;
using sgm::Teacher;

inline Status okStatus() {
    return Status::success();
}

inline Status denied() {
    return Status::failure(ErrorCode::PermissionDenied, "测试替身：越权");
}

inline GradeRecord makeGrade(const Id& studentId, const Id& courseId, int hundredths);
inline sgm::AccountRecord makeAccount(const Id& accountId, const std::string& username, Role role,
                                      const Id& studentId, const Id& teacherId);

inline DatabaseState sampleState() {
    DatabaseState state;
    state.schemaVersion = 1;
    state.revision = 7;

    Teacher first;
    first.teacherId = "T001";
    first.name = "示例教师甲";
    state.teachers.push_back(first);

    Teacher second;
    second.teacherId = "T002";
    second.name = "示例教师乙";
    state.teachers.push_back(second);

    Course cpp;
    cpp.courseId = "CPP";
    cpp.name = "C++程序设计";
    cpp.credits = 1.0;
    state.courses.push_back(cpp);

    Course math;
    math.courseId = "MATH";
    math.name = "数学";
    math.credits = 1.0;
    state.courses.push_back(math);

    ClassInfo c01;
    c01.classId = "C01";
    c01.name = "示例一班";
    c01.teacherId = "T001";
    c01.courseIds.push_back("CPP");
    c01.courseIds.push_back("MATH");
    state.classes.push_back(c01);

    ClassInfo c02;
    c02.classId = "C02";
    c02.name = "示例二班";
    c02.teacherId = "T002";
    c02.courseIds.push_back("CPP");
    c02.courseIds.push_back("MATH");
    state.classes.push_back(c02);

    const char* ids[5] = {"S001", "S002", "S003", "S004", "S005"};
    const char* names[5] = {"示例甲", "示例乙", "示例丙", "示例丁", "示例戊"};
    for (int index = 0; index < 5; ++index) {
        Student student;
        student.studentId = ids[index];
        student.name = names[index];
        student.gender = "未填写";
        student.gradeLevel = "2026";
        student.classId = index < 4 ? "C01" : "C02";
        state.students.push_back(student);
    }
    // 前两名学生同分，第三名学生缺少数学成绩，分别覆盖并列与缺分。
    state.grades.push_back(makeGrade("S001", "CPP", 9000));
    state.grades.push_back(makeGrade("S001", "MATH", 8000));
    state.grades.push_back(makeGrade("S002", "CPP", 9000));
    state.grades.push_back(makeGrade("S002", "MATH", 8000));
    state.grades.push_back(makeGrade("S003", "CPP", 6000));
    state.grades.push_back(makeGrade("S004", "CPP", 8000));
    state.grades.push_back(makeGrade("S004", "MATH", 8000));
    state.grades.push_back(makeGrade("S005", "CPP", 5000));
    state.grades.push_back(makeGrade("S005", "MATH", 10000));

    state.accounts.push_back(makeAccount("A001", "admin", Role::Admin, "", ""));
    state.accounts.push_back(makeAccount("AT001", "teacher1", Role::Teacher, "", "T001"));
    state.accounts.push_back(makeAccount("AT002", "teacher2", Role::Teacher, "", "T002"));
    state.accounts.push_back(makeAccount("AS001", "student1", Role::Student, "S001", ""));
    state.accounts.push_back(makeAccount("AS002", "student2", Role::Student, "S002", ""));
    state.accounts.push_back(makeAccount("AS003", "student3", Role::Student, "S003", ""));
    state.accounts.push_back(makeAccount("AS004", "student4", Role::Student, "S004", ""));
    state.accounts.push_back(makeAccount("AS005", "student5", Role::Student, "S005", ""));
    return state;
}

inline GradeRecord makeGrade(const Id& studentId, const Id& courseId, int hundredths) {
    GradeRecord grade;
    grade.studentId = studentId;
    grade.courseId = courseId;
    grade.scoreHundredths = hundredths;
    grade.updatedAt = "2026-11-01T15:00:00+08:00";
    grade.updatedBy = "AT001";
    return grade;
}

inline sgm::AccountRecord makeAccount(const Id& accountId, const std::string& username, Role role,
                                      const Id& studentId, const Id& teacherId) {
    sgm::AccountRecord account;
    account.info.accountId = accountId;
    account.info.username = username;
    account.info.role = role;
    account.info.enabled = true;
    account.info.mustChangePassword = false;
    account.info.studentId = studentId;
    account.info.teacherId = teacherId;
    account.password.algorithm = "test";
    return account;
}

inline Principal adminPrincipal() {
    Principal principal;
    principal.accountId = "A001";
    principal.role = Role::Admin;
    return principal;
}

inline Principal teacherPrincipal(const Id& teacherId, const Id& accountId) {
    Principal principal;
    principal.accountId = accountId;
    principal.role = Role::Teacher;
    principal.teacherId = teacherId;
    return principal;
}

inline Principal studentPrincipal(const Id& studentId, const Id& accountId) {
    Principal principal;
    principal.accountId = accountId;
    principal.role = Role::Student;
    principal.studentId = studentId;
    return principal;
}
// 存储替身提供可替换的内存快照，测试不依赖本地业务文件。
class FakeStore : public sgm::IDataStore {
public:
    explicit FakeStore(const DatabaseState& state) : state_(state) {}

    Result<DatabaseState> snapshot() const {
        return Result<DatabaseState>::success(state_);
    }

    Status commit(std::uint64_t, const DatabaseState&, const std::vector<sgm::AuditEvent>&) {
        return Status::failure(ErrorCode::NotImplemented, "测试替身不提交数据");
    }

    void setState(const DatabaseState& state) {
        state_ = state;
    }

private:
    DatabaseState state_;
};
// 通过预置身份和班级关系模拟权限检查，便于独立测试分析模块。
class FakeAccess : public sgm::IAccessControl {
public:
    explicit FakeAccess(const FakeStore* store) : store_(store) {}

    void addSession(const SessionToken& token, const Principal& principal) {
        sessions_[token] = principal;
    }

    void removeSession(const SessionToken& token) {
        sessions_.erase(token);
    }

    Result<Principal> principal(const SessionToken& token) const {
        std::map<SessionToken, Principal>::const_iterator found = sessions_.find(token);
        if (found == sessions_.end()) {
            return Result<Principal>::failure(ErrorCode::Unauthenticated, "会话不存在或已失效");
        }
        return Result<Principal>::success(found->second);
    }

    Status check(const SessionToken& token, Operation operation, const ResourceScope& scope) const {
        const Result<Principal> current = principal(token);
        if (!current.ok()) {
            return current.status;
        }
        const Principal& who = current.value;
        if (who.mustChangePassword) {
            return Status::failure(ErrorCode::PasswordChangeRequired, "必须先修改密码");
        }

        switch (operation) {
            case Operation::ReadGrades:
            case Operation::ReadOwnRank:
                return canReadStudent(who, scope.studentId);
            case Operation::ReadClassRanking:
            case Operation::ReadClassStatistics:
                return canReadClass(who, scope.classId);
            case Operation::ExportOwnGrades:
                if (who.role == Role::Student) {
                    return scope.studentId == who.studentId ? okStatus() : denied();
                }
                return canExport(who, scope);
            case Operation::ExportClassData:
                return canExport(who, scope);
            case Operation::ReadAudit:
                return okStatus();
            default:
                return Status::failure(ErrorCode::PermissionDenied, "测试替身未覆盖该操作");
        }
    }

private:
    Status canExport(const Principal& who, const ResourceScope& scope) const {
        if (who.role == Role::Admin) {
            return okStatus();
        }
        if (who.role != Role::Teacher) {
            return denied();
        }
        if (!scope.classId.empty()) {
            return classTeacher(scope.classId) == who.teacherId ? okStatus() : denied();
        }
        if (!scope.studentId.empty()) {
            return canReadStudent(who, scope.studentId);
        }
        return denied();
    }

    Status canReadStudent(const Principal& who, const Id& studentId) const {
        if (who.role == Role::Admin) {
            return okStatus();
        }
        if (who.role == Role::Student) {
            return studentId == who.studentId ? okStatus() : denied();
        }
        if (studentId.empty()) {
            return denied();
        }
        const Id classId = studentClass(studentId);
        if (classId.empty()) {
            return Status::failure(ErrorCode::NotFound, "学生不存在");
        }
        return classTeacher(classId) == who.teacherId ? okStatus() : denied();
    }

    Status canReadClass(const Principal& who, const Id& classId) const {
        if (who.role == Role::Admin) {
            return okStatus();
        }
        if (who.role == Role::Teacher) {
            return classTeacher(classId) == who.teacherId ? okStatus() : denied();
        }
        return denied();
    }

    Id studentClass(const Id& studentId) const {
        const DatabaseState state = store_->snapshot().value;
        for (std::size_t index = 0; index < state.students.size(); ++index) {
            if (state.students[index].studentId == studentId) {
                return state.students[index].classId;
            }
        }
        return Id();
    }

    Id classTeacher(const Id& classId) const {
        const DatabaseState state = store_->snapshot().value;
        for (std::size_t index = 0; index < state.classes.size(); ++index) {
            if (state.classes[index].classId == classId) {
                return state.classes[index].teacherId;
            }
        }
        return Id();
    }

    const FakeStore* store_;
    std::map<SessionToken, Principal> sessions_;
};
// 记录服务发出的日志事件，测试可据此检查成功和拒绝路径。
class FakeAudit : public sgm::IAuditSink {
public:
    FakeAudit() : failNext(false) {}

    Status record(const sgm::AuditEvent& event) {
        if (failNext) {
            return Status::failure(ErrorCode::AuditUnavailable, "测试替身：审计不可用");
        }
        events.push_back(event);
        return Status::success();
    }

    std::size_t countOf(const std::string& action) const {
        std::size_t count = 0;
        for (std::size_t index = 0; index < events.size(); ++index) {
            if (events[index].action == action) {
                ++count;
            }
        }
        return count;
    }

    const sgm::AuditEvent* last() const {
        return events.empty() ? 0 : &events.back();
    }

    std::vector<sgm::AuditEvent> events;
    bool failNext;
};

class FakeAuditService : public sgm::IAuditService {
public:
    FakeAuditService() : queryCount(0), fail(false) {}

    Result<std::vector<sgm::AuditRecord> > query(const SessionToken&, const sgm::AuditQuery&) {
        ++queryCount;
        if (fail) {
            return Result<std::vector<sgm::AuditRecord> >::failure(ErrorCode::AuditUnavailable, "测试替身：日志不可用");
        }
        return Result<std::vector<sgm::AuditRecord> >::success(records);
    }

    Status clear(const SessionToken&) {
        return Status::failure(ErrorCode::NotImplemented, "测试替身不实现清空");
    }

    std::vector<sgm::AuditRecord> records;
    int queryCount;
    bool fail;
};

}

#endif
