
#include "sgm/academic/module.hpp"

#include <algorithm>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <fstream>
#include <cstdio>
#include <sstream>

using namespace sgm;

int failures = 0;

void check(const std::string& name, bool condition) {
    if (condition) {
        std::cout << "[PASS] " << name << std::endl;
    } else {
        std::cout << "[FAIL] " << name << std::endl;
        ++failures;
    }
}

// ==================== 模拟数据存储 ====================

class FakeStore : public IDataStore {
public:
    DatabaseState data;
    int commitCount = 0;
    bool failSnapshot = false;
    bool failCommit = false;
    std::vector<AuditEvent> committedEvents;

    Result<DatabaseState> snapshot() const override {
        if (failSnapshot) {
            return Result<DatabaseState>::failure(ErrorCode::IoError, "Snapshot unavailable");
        }
        return Result<DatabaseState>::success(data);
    }

    Status commit(
        std::uint64_t expectedRevision,
        const DatabaseState& nextState,
        const std::vector<AuditEvent>& events
    ) override {

        if (failCommit || data.revision != expectedRevision) {
            return Status::failure(
                ErrorCode::Conflict,
                "Revision conflict"
            );
        }

        data = nextState;
        data.revision = expectedRevision + 1;

        ++commitCount;

        committedEvents.insert(
            committedEvents.end(),
            events.begin(),
            events.end()
        );

        return Status::success();
    }
};

// ==================== 模拟权限系统 ====================


class FakeAccess : public IAccessControl {
public:
    explicit FakeAccess(const FakeStore& store) : store_(store) {}

    std::map<std::string, Principal> principals;

    // 教师负责的班级
    std::map<Id, Id> teacherClasses;

    // 学生所属的班级
    std::map<Id, Id> studentClasses;

    Result<Principal> principal(
        const SessionToken& token
    ) const override {

        std::map<std::string, Principal>::const_iterator it =
            principals.find(token);

        if (it == principals.end()) {
            return Result<Principal>::failure(
                ErrorCode::Unauthenticated,
                "Invalid token"
            );
        }

        return Result<Principal>::success(it->second);
    }

    Status check(
        const SessionToken& token,
        Operation operation,
        const ResourceScope& scope
    ) const override {

        Result<Principal> result = principal(token);

        if (!result.ok()) {
            return result.status;
        }

        Principal p = result.value;
        if (p.mustChangePassword) {
            return Status::failure(
                ErrorCode::PasswordChangeRequired, "Change the initial password first"
            );
        }

        // A 会在检查带班级范围的请求时先解析班级。
        if (operation == Operation::ManageClasses && !scope.classId.empty() &&
            std::none_of(store_.data.classes.begin(), store_.data.classes.end(),
                         [&scope](const ClassInfo& group) {
                             return group.classId == scope.classId;
                         })) {
            return Status::failure(ErrorCode::NotFound, "Class does not exist");
        }

        // 管理员可以执行本测试涉及的全部操作
        if (p.role == Role::Admin) {
            return Status::success();
        }

        if (scope.classId.empty() && scope.studentId.empty() && scope.accountId.empty() &&
            (operation == Operation::ReadStudent || operation == Operation::ReadClasses ||
             operation == Operation::ReadTeachers ||
             (operation == Operation::ImportGrades && p.role == Role::Teacher))) {
            return Status::success();
        }

        // 学生只能查看自己班级对应的教师
        if (operation == Operation::ReadTeachers &&
            p.role == Role::Student) {

            std::map<Id, Id>::const_iterator it =
                studentClasses.find(p.studentId);

            if (!scope.classId.empty() &&
                it != studentClasses.end() &&
                it->second == scope.classId) {
                return Status::success();
            }
        }

        // 教师只能查看自己负责班级对应的教师
        if (operation == Operation::ReadTeachers &&
            p.role == Role::Teacher) {

            std::map<Id, Id>::const_iterator it =
                teacherClasses.find(p.teacherId);

            if (!scope.classId.empty() &&
                it != teacherClasses.end() &&
                it->second == scope.classId) {
                return Status::success();
            }
        }

        // 学生只能查看自己的班级
        if (operation == Operation::ReadClasses &&
            p.role == Role::Student) {

            std::map<Id, Id>::const_iterator it =
                studentClasses.find(p.studentId);

            if (!scope.classId.empty() &&
                it != studentClasses.end() &&
                it->second == scope.classId) {
                return Status::success();
            }
        }

        // 教师只能查看自己负责的班级
        if (operation == Operation::ReadClasses &&
            p.role == Role::Teacher) {

            std::map<Id, Id>::const_iterator it =
                teacherClasses.find(p.teacherId);

            if (!scope.classId.empty() &&
                it != teacherClasses.end() &&
                it->second == scope.classId) {
                return Status::success();
            }
        }
        // 学生只能查看自己班级的课程
if (operation == Operation::ReadCourses &&
    p.role == Role::Student) {

    std::map<Id, Id>::const_iterator it =
        studentClasses.find(p.studentId);

    if (!scope.classId.empty() &&
        it != studentClasses.end() &&
        it->second == scope.classId) {
        return Status::success();
    }
}

// 教师只能查看自己负责班级的课程
if (operation == Operation::ReadCourses &&
    p.role == Role::Teacher) {

    std::map<Id, Id>::const_iterator it =
        teacherClasses.find(p.teacherId);

    if (!scope.classId.empty() &&
        it != teacherClasses.end() &&
        it->second == scope.classId) {
        return Status::success();
    }
}

        // 学生只能读取本人
        if (operation == Operation::ReadStudent &&
            p.role == Role::Student) {

            if (!scope.studentId.empty()) {
                return scope.studentId == p.studentId
                    ? Status::success()
                    : Status::failure(ErrorCode::PermissionDenied, "Cannot read another student");
            }

            if (!scope.classId.empty()) {
                std::map<Id, Id>::const_iterator it =
                    studentClasses.find(p.studentId);

                if (it != studentClasses.end() &&
                    it->second == scope.classId) {
                    return Status::success();
                }
            }
        }

        // 教师只能读取或修改自己负责班级的学生
        if ((operation == Operation::ReadStudent ||
             operation == Operation::EditStudent) &&
            p.role == Role::Teacher) {

            std::map<Id, Id>::const_iterator it =
                teacherClasses.find(p.teacherId);

            if (it != teacherClasses.end() &&
                it->second == scope.classId) {
                return Status::success();
            }
        }
                // 学生只能查询本人成绩
        if (operation == Operation::ReadGrades &&
            p.role == Role::Student) {

            if (!scope.studentId.empty() &&
                scope.studentId == p.studentId) {
                return Status::success();
            }
        }

        // 教师只能查询和录入自己负责班级的成绩
        if ((operation == Operation::ReadGrades ||
             operation == Operation::WriteGrades) &&
            p.role == Role::Teacher) {

            std::map<Id, Id>::const_iterator it =
                teacherClasses.find(p.teacherId);

            if (!scope.classId.empty() &&
                it != teacherClasses.end() &&
                it->second == scope.classId) {
                return Status::success();
            }
        }
                // 教师只能导入自己负责班级的成绩
        if (operation == Operation::ImportGrades &&
            p.role == Role::Teacher) {

            std::map<Id, Id>::const_iterator it =
                teacherClasses.find(p.teacherId);

            if (!scope.classId.empty() &&
                it != teacherClasses.end() &&
                it->second == scope.classId) {

                return Status::success();
            }
        }
        // 其他操作一律拒绝
        return Status::failure(
            ErrorCode::PermissionDenied,
            "Permission denied"
        );
    }

private:
    const FakeStore& store_;
};

// ==================== 模拟审计系统 ====================

class FakeAudit : public IAuditSink {
public:
    std::vector<AuditEvent> records;

    Status record(const AuditEvent& event) override {
        records.push_back(event);
        return Status::success();
    }
};

// ==================== 测试数据 ====================

Principal makePrincipal(
    Role role,
    const Id& accountId,
    const Id& studentId = "",
    const Id& teacherId = ""
) {
    Principal p;
    p.role = role;
    p.accountId = accountId;
    p.studentId = studentId;
    p.teacherId = teacherId;
    return p;
}

struct Fixture {
    FakeStore store;
    FakeAccess access;
    FakeAudit audit;

    std::unique_ptr<IAcademicService> service;

    Fixture() : access(store) {

        // 两名教师
        Teacher t1;
        t1.teacherId = "T001";
        t1.name = "Teacher One";

        Teacher t2;
        t2.teacherId = "T002";
        t2.name = "Teacher Two";

        store.data.teachers.push_back(t1);
        store.data.teachers.push_back(t2);

        // 一门公共课程
        Course course;
        course.courseId = "CPP";
        course.name = "C++";
        course.credits = 3.0;

        store.data.courses.push_back(course);

        // 两个班级
        ClassInfo c1;
        c1.classId = "C01";
        c1.name = "Class One";
        c1.teacherId = "T001";
        c1.courseIds.push_back("CPP");

        ClassInfo c2;
        c2.classId = "C02";
        c2.name = "Class Two";
        c2.teacherId = "T002";
        c2.courseIds.push_back("CPP");

        store.data.classes.push_back(c1);
        store.data.classes.push_back(c2);

        // 两名学生
        Student s1;
        s1.studentId = "S001";
        s1.name = "Student One";
        s1.gender = "female";
        s1.gradeLevel = "2025";
        s1.classId = "C01";
        s1.contact = "111";

        Student s2;
        s2.studentId = "S002";
        s2.name = "Student Two";
        s2.gender = "male";
        s2.gradeLevel = "2025";
        s2.classId = "C02";
        s2.contact = "222";

        store.data.students.push_back(s1);
        store.data.students.push_back(s2);

        // 模拟管理员身份
        access.principals["admin"] =
            makePrincipal(Role::Admin, "A001");

        // 模拟教师身份
        access.principals["teacher1"] =
            makePrincipal(Role::Teacher, "A002", "", "T001");

        access.principals["teacher2"] =
            makePrincipal(Role::Teacher, "A003", "", "T002");

        // 模拟学生身份
        access.principals["student1"] =
            makePrincipal(Role::Student, "A004", "S001");

        access.principals["student2"] =
            makePrincipal(Role::Student, "A005", "S002");

        // 设置教师班级关系
        access.teacherClasses["T001"] = "C01";
        access.teacherClasses["T002"] = "C02";

        // 设置学生班级关系
        access.studentClasses["S001"] = "C01";
        access.studentClasses["S002"] = "C02";

        // 创建被测试的服务
        service = academic::createAcademicService(
            store, access, audit
        );
    }
};

// ==================== 具体测试 ====================

// 1. 管理员批量创建学生
void testAdminCreate() {
    Fixture f;

    Student s;
    s.studentId = "S003";
    s.name = "Student Three";
    s.gender = "female";
    s.gradeLevel = "2025";
    s.classId = "C01";
    s.contact = "333";

    std::vector<Student> students;
    students.push_back(s);

    Status result = f.service->createStudents("admin", students);

    check("Admin creates student", result.ok());
    check("Student is saved", f.store.data.students.size() == 3);
    check("Successful creation commits once", f.store.commitCount == 1);
}

// 建档必须先通过权限服务，拒绝时只记一次失败事件。
void testStudentCreationPermission() {
    Fixture f;
    Student student = f.store.data.students.front();
    student.studentId = "S003";
    const Status teacher = f.service->createStudents("teacher1", {student});
    check("Teacher cannot create students",
          teacher.code == ErrorCode::PermissionDenied && f.audit.records.size() == 1 &&
          f.audit.records.back().actorAccountId == "A002" &&
          f.audit.records.back().action == "student.create");

    f.access.principals["admin"].mustChangePassword = true;
    const Status blocked = f.service->createStudents("admin", {student});
    check("Admin must change password before creating a student",
          blocked.code == ErrorCode::PasswordChangeRequired && f.audit.records.size() == 2 &&
          f.audit.records.back().outcome == ErrorCode::PasswordChangeRequired &&
          f.store.commitCount == 0 && f.store.data.students.size() == 2);
}

void testSameClassPrivacy() {
    Fixture f;
    f.store.data.students[1].classId = "C01";
    f.access.studentClasses["S002"] = "C01";
    const auto profile = f.service->getStudent("student1", "S002");
    const auto grades = f.service->listGrades("student1", "S002");
    const auto visible = f.service->searchStudents("student1", StudentQuery());
    check("Same class never grants access to a peer",
          profile.status.code == ErrorCode::PermissionDenied &&
          grades.status.code == ErrorCode::PermissionDenied &&
          visible.ok() && visible.value.size() == 1 && visible.value.front().studentId == "S001");
}
// 2. 重复学号必须拒绝
void testDuplicateStudent() {
    Fixture f;

    Student s = f.store.data.students[0];

    std::vector<Student> students;
    students.push_back(s);

    Status result = f.service->createStudents("admin", students);

    check("Duplicate student ID rejected",
          result.code == ErrorCode::AlreadyExists);

    s.studentId = "S003";
    Status duplicateBatch = f.service->createStudents("admin", {s, s});
    check("Duplicate ID within student creation batch returns InvalidArgument",
          duplicateBatch.code == ErrorCode::InvalidArgument);

    check("Duplicate creation changes no data",
          f.store.data.students.size() == 2 &&
          f.store.commitCount == 0);
}

// 3. 学生只能查询本人
void testStudentOwnAccess() {
    Fixture f;

    Result<Student> result =
        f.service->getStudent("student1", "S001");

    check("Student can read own information", result.ok());

    StudentQuery query;

    Result<std::vector<Student> > list =
        f.service->searchStudents("student1", query);

    check("Student list contains only self",
          list.ok() && list.value.size() == 1 &&
          list.value[0].studentId == "S001");
}

// 4. 学生不能查询其他学生
void testStudentOtherAccess() {
    Fixture f;

    Result<Student> result =
        f.service->getStudent("student1", "S002");

    check("Student cannot read another student",
          result.status.code == ErrorCode::PermissionDenied);
}

// 5. 教师可以查询自己负责的班级
void testTeacherOwnClass() {
    Fixture f;

    StudentQuery query;
    query.classId = "C01";

    Result<std::vector<Student> > result =
        f.service->searchStudents("teacher1", query);

    check("Teacher can read own class",
          result.ok() && result.value.size() == 1 &&
          result.value[0].studentId == "S001");
}

// 6. 教师不能查询其他班级
void testTeacherOtherClass() {
    Fixture f;

    StudentQuery query;
    query.classId = "C02";

    Result<std::vector<Student> > result =
        f.service->searchStudents("teacher1", query);

    check("Teacher cannot read another class",
          result.status.code == ErrorCode::PermissionDenied);
}

// 7. 教师可以修改自己班级学生的联系方式
void testTeacherUpdateContact() {
    Fixture f;

    Student student = f.store.data.students[0];
    student.contact = "999999";

    Status result =
        f.service->updateStudent("teacher1", student);

    check("Teacher can update own class contact", result.ok());

    check("Updated contact is saved",
          f.store.data.students[0].contact == "999999");

    check("Successful update commits once",
          f.store.commitCount == 1);
}

// 8. 教师可以维护联系方式，但无权通过修改档案把学生转到其他班级。
void testTeacherTransferStudent() {

    {
        Fixture f;

        Student student = f.store.data.students[0];
        student.classId = "C02";

        Status result =
            f.service->updateStudent("teacher1", student);

        check("Teacher cannot transfer student",
              result.code == ErrorCode::PermissionDenied);

        check("Rejected transfer changes no data",
              f.store.data.students[0].classId == "C01" &&
              f.store.commitCount == 0);
    }

    // 管理员转班时，已有成绩对应的课程未在目标班级开设
    {
        Fixture f;

        GradeRecord grade;
        grade.studentId = "S001";
        grade.courseId = "CPP";
        grade.scoreHundredths = 8500;
        f.store.data.grades.push_back(grade);

        // 仅在本次测试中移除 C02 的 CPP 课程
        f.store.data.classes[1].courseIds.clear();

        Student student = f.store.data.students[0];
        student.classId = "C02";

        Status result =
            f.service->updateStudent("admin", student);

        check("Admin transfer with unassigned graded course returns InUse",
              result.code == ErrorCode::InUse);

        check("Rejected graded transfer changes no data",
              f.store.data.students[0].classId == "C01" &&
              f.store.commitCount == 0);
    }
}

void testDeleteStudentAndGrades() {
    Fixture f;

    GradeRecord grade;
    grade.studentId = "S001";
    grade.courseId = "CPP";
    grade.scoreHundredths = 8500;
    f.store.data.grades.push_back(grade);

    Status result = f.service->deleteStudents(
        "admin", std::vector<Id>{"S001"}
    );

    check("Admin deletes student", result.ok());
    check("Student profile is removed",
          f.store.data.students.size() == 1);
    check("Student grades are cascade deleted",
          f.store.data.grades.empty());
    check("Deletion commits once",
          f.store.commitCount == 1);
}

void testDeleteLinkedAccountStudent() {
    Fixture f;

    AccountRecord account;
    account.info.accountId = "A004";
    account.info.role = Role::Student;
    account.info.studentId = "S001";

    f.store.data.accounts.push_back(account);

    Status result = f.service->deleteStudents(
        "admin", std::vector<Id>{"S001"}
    );

    check("Cannot delete student with linked account",
          result.code == ErrorCode::InUse);

    check("Linked account rejection changes no data",
          f.store.data.students.size() == 2 &&
          f.store.commitCount == 0);
}

void testDeleteStudentBatchAtomic() {
    Fixture f;

    Status result = f.service->deleteStudents(
        "admin", std::vector<Id>{"S001", "S999"}
    );

    check("Invalid deletion batch rejected",
          result.code == ErrorCode::NotFound);

    check("Failed deletion batch changes no data",
          f.store.data.students.size() == 2 &&
          f.store.commitCount == 0);
}

// 创建一个测试用班级
ClassInfo makeTestClass() {
    ClassInfo c;
    c.classId = "C03";
    c.name = "Class Three";
    c.teacherId = "T001";
    c.courseIds.push_back("CPP");
    return c;
}

// 测试不同角色查看班级
void testClassList() {
    Fixture f;

    Result<std::vector<ClassInfo> > adminResult =
        f.service->listClasses("admin");

    check("Admin sees all classes",
          adminResult.ok() && adminResult.value.size() == 2);

    Result<std::vector<ClassInfo> > teacherResult =
        f.service->listClasses("teacher1");

    check("Teacher sees own class only",
          teacherResult.ok() &&
          teacherResult.value.size() == 1 &&
          teacherResult.value[0].classId == "C01");

    Result<std::vector<ClassInfo> > studentResult =
        f.service->listClasses("student1");

    check("Student sees own class only",
          studentResult.ok() &&
          studentResult.value.size() == 1 &&
          studentResult.value[0].classId == "C01");
}

// 测试新增和修改班级
void testSaveClass() {
    Fixture f;

    ClassInfo c = makeTestClass();

    Status created = f.service->saveClass(
        "admin", c, WriteMode::CreateOnly
    );

    check("Admin creates class", created.ok());
    check("New class is saved",
          f.store.data.classes.size() == 3);

    c.name = "Updated Class";

    Status updated = f.service->saveClass(
        "admin", c, WriteMode::UpdateOnly
    );

    check("Admin updates class", updated.ok());
    check("Updated class name is saved",
          f.store.data.classes[2].name == "Updated Class");

          // 已有成绩引用的课程不能从班级课程列表中移除
          {
              Fixture f;

              GradeRecord grade;
              grade.studentId = "S001";
              grade.courseId = "CPP";
              grade.scoreHundredths = 8500;
              f.store.data.grades.push_back(grade);

              ClassInfo existingClass = f.store.data.classes[0];
              existingClass.courseIds.clear();

              Status rejected = f.service->saveClass(
                  "admin", existingClass, WriteMode::UpdateOnly
              );

              check("Rejected class course removal returns InUse",
                    rejected.code == ErrorCode::InUse);

              check("Rejected class course removal changes no data",
                    f.store.data.classes[0].courseIds.size() == 1 &&
                    f.store.data.classes[0].courseIds[0] == "CPP" &&
                    f.store.commitCount == 0);
          }
}

// 测试重复班级和无效教师引用
void testInvalidClass() {
    Fixture f;

    ClassInfo c;
    c.classId = "C01";
    c.name = "Duplicate Class";
    c.teacherId = "T001";
    c.courseIds.push_back("CPP");

    Status duplicate = f.service->saveClass(
        "admin", c, WriteMode::CreateOnly
    );

    check("Duplicate class rejected",
          duplicate.code == ErrorCode::AlreadyExists);

    c.classId = "C03";
    c.teacherId = "T999";

    Status invalidTeacher = f.service->saveClass(
        "admin", c, WriteMode::CreateOnly
    );

    check("Nonexistent teacher rejected",
          invalidTeacher.code == ErrorCode::NotFound);

    check("Invalid class creation changes no data",
          f.store.data.classes.size() == 2 &&
          f.store.commitCount == 0);
}

// 测试教师不能管理班级
void testTeacherCannotSaveClass() {
    Fixture f;

    ClassInfo c = makeTestClass();

    Status result = f.service->saveClass(
        "teacher1", c, WriteMode::CreateOnly
    );

    check("Teacher cannot create or manage classes",
          result.code == ErrorCode::PermissionDenied);

    check("Unauthorized class operation changes no data",
          f.store.data.classes.size() == 2 &&
          f.store.commitCount == 0);
}

// 测试删除班级
void testDeleteClass() {
    Fixture f;

    // C01 仍然有学生，不能删除
    Status blocked = f.service->deleteClasses(
        "admin", std::vector<Id>{"C01"}
    );

    check("Cannot delete class containing students",
          blocked.code == ErrorCode::InUse);

    // 新建一个没有学生的班级
    ClassInfo c = makeTestClass();

    f.service->saveClass(
        "admin", c, WriteMode::CreateOnly
    );

    // 删除空班级
    Status deleted = f.service->deleteClasses(
        "admin", std::vector<Id>{"C03"}
    );

    check("Admin deletes empty class", deleted.ok());

    check("Deleted class is removed",
          f.store.data.classes.size() == 2);
}

// 测试批量删除的原子性
void testDeleteClassBatchAtomic() {
    Fixture f;

    ClassInfo c = makeTestClass();

    f.service->saveClass(
        "admin", c, WriteMode::CreateOnly
    );

    Status result = f.service->deleteClasses(
        "admin", std::vector<Id>{"C03", "C99"}
    );

    check("Invalid class deletion batch rejected",
          result.code == ErrorCode::NotFound);

    Status duplicate = f.service->deleteClasses("admin", {"C03", "C03"});
    check("Repeated class ID in deletion batch returns InvalidArgument",
          duplicate.code == ErrorCode::InvalidArgument);

    check("Failed batch changes no class data",
          f.store.data.classes.size() == 3 &&
          f.store.commitCount == 1);
}

// ==================== 教师管理测试 ====================

// 创建测试教师
Teacher makeTestTeacher() {
    Teacher teacher;
    teacher.teacherId = "T003";
    teacher.name = "Teacher Three";
    teacher.contact = "333333";
    return teacher;
}

// 测试教师列表
void testTeacherList() {
    Fixture f;

    Result<std::vector<Teacher> > adminResult =
        f.service->listTeachers("admin");

    check("Admin lists all teachers",
          adminResult.ok() && adminResult.value.size() == 2);

    Result<std::vector<Teacher> > teacherResult =
        f.service->listTeachers("teacher1");

    check("Teacher lists own teacher record",
          teacherResult.ok() &&
          teacherResult.value.size() == 1 &&
          teacherResult.value[0].teacherId == "T001");

    Result<std::vector<Teacher> > studentResult =
        f.service->listTeachers("student1");

    check("Student lists own class teacher",
          studentResult.ok() &&
          studentResult.value.size() == 1 &&
          studentResult.value[0].teacherId == "T001");

    Result<std::vector<Teacher> > otherStudentResult =
        f.service->listTeachers("student2");

    check("Another student lists own class teacher",
          otherStudentResult.ok() &&
          otherStudentResult.value.size() == 1 &&
          otherStudentResult.value[0].teacherId == "T002");

    f.store.data.classes.clear();
    f.access.teacherClasses.clear();
    auto unassigned = f.service->listTeachers("teacher1");
    check("Unassigned teacher lists own teacher record",
          unassigned.ok() && unassigned.value.size() == 1 &&
          unassigned.value[0].teacherId == "T001");
}

void testInitialPasswordRequired() {
    Fixture f;
    f.access.principals["teacher1"].mustChangePassword = true;
    f.store.data.students.clear();
    f.store.data.classes.clear();

    auto students = f.service->searchStudents("teacher1", StudentQuery());
    auto classes = f.service->listClasses("teacher1");
    auto teachers = f.service->listTeachers("teacher1");
    auto imported = f.service->importGrades("teacher1", "", ImportMode::InsertOnly);
    check("Initial password must change even when academic lists are empty",
          students.status.code == ErrorCode::PasswordChangeRequired &&
          classes.status.code == ErrorCode::PasswordChangeRequired &&
          teachers.status.code == ErrorCode::PasswordChangeRequired);
    check("Initial password must change before validating import input",
          imported.status.code == ErrorCode::PasswordChangeRequired &&
          !imported.value.committed && f.store.commitCount == 0);
}

// 测试新增和修改教师
void testSaveTeacher() {
    Fixture f;

    Teacher teacher = makeTestTeacher();

    Status created = f.service->saveTeacher(
        "admin", teacher, WriteMode::CreateOnly
    );

    check("Admin creates teacher", created.ok());
    check("New teacher is saved",
          f.store.data.teachers.size() == 3);

    teacher.name = "Updated Teacher";
    teacher.contact = "999999";

    Status updated = f.service->saveTeacher(
        "admin", teacher, WriteMode::UpdateOnly
    );

    check("Admin updates teacher", updated.ok());
    check("Updated teacher information is saved",
          f.store.data.teachers[2].name == "Updated Teacher");
}

// 测试重复教师 ID 和非法资料
void testInvalidTeacher() {
    Fixture f;

    Teacher teacher = makeTestTeacher();

    // 重复教师 ID
    teacher.teacherId = "T001";

    Status duplicate = f.service->saveTeacher(
        "admin", teacher, WriteMode::CreateOnly
    );

    check("Duplicate teacher ID rejected",
          duplicate.code == ErrorCode::AlreadyExists);

    // 教师姓名不能为空
    teacher.teacherId = "T003";
    teacher.name = "";

    Status invalid = f.service->saveTeacher(
        "admin", teacher, WriteMode::CreateOnly
    );

    check("Empty teacher name rejected",
          invalid.code == ErrorCode::InvalidArgument);

    check("Invalid teacher creation changes no data",
          f.store.data.teachers.size() == 2 &&
          f.store.commitCount == 0);
}

// 测试教师不能管理教师资料
void testTeacherCannotManageTeachers() {
    Fixture f;

    Teacher teacher = makeTestTeacher();

    Status result = f.service->saveTeacher(
        "teacher1", teacher, WriteMode::CreateOnly
    );

    check("Teacher cannot create another teacher",
          result.code == ErrorCode::PermissionDenied);

    check("Unauthorized teacher operation changes no data",
          f.store.data.teachers.size() == 2 &&
          f.store.commitCount == 0);
}

// 测试删除教师
void testDeleteTeacher() {
    Fixture f;

    // T001 正在负责 C01，不能删除
    Status blocked = f.service->deleteTeachers(
        "admin", std::vector<Id>{"T001"}
    );

    check("Cannot delete teacher assigned to a class",
          blocked.code == ErrorCode::InUse);

    // 创建一个没有负责班级的教师
    Teacher teacher = makeTestTeacher();

    Status created = f.service->saveTeacher(
        "admin", teacher, WriteMode::CreateOnly
    );

    check("Create unassigned teacher", created.ok());

    // 删除没有被引用的教师
    Status deleted = f.service->deleteTeachers(
        "admin", std::vector<Id>{"T003"}
    );

    check("Admin deletes unassigned teacher", deleted.ok());

    check("Deleted teacher is removed",
          f.store.data.teachers.size() == 2);
}

// 测试教师账号关联保护
void testDeleteLinkedTeacherAccount() {
    Fixture f;

    // 创建没有负责班级的教师
    Teacher teacher = makeTestTeacher();

    f.service->saveTeacher(
        "admin", teacher, WriteMode::CreateOnly
    );

    // 模拟该教师仍然有账号
    AccountRecord account;
    account.info.accountId = "A005";
    account.info.role = Role::Teacher;
    account.info.teacherId = "T003";

    f.store.data.accounts.push_back(account);

    Status result = f.service->deleteTeachers(
        "admin", std::vector<Id>{"T003"}
    );

    check("Cannot delete teacher with linked account",
          result.code == ErrorCode::InUse);

    check("Linked account rejection changes no teacher data",
          f.store.data.teachers.size() == 3);
}

// 测试批量删除的原子性
void testDeleteTeacherBatchAtomic() {
    Fixture f;

    Teacher teacher = makeTestTeacher();

    f.service->saveTeacher(
        "admin", teacher, WriteMode::CreateOnly
    );

    Status result = f.service->deleteTeachers(
        "admin", std::vector<Id>{"T003", "T999"}
    );

    check("Invalid teacher deletion batch rejected",
          result.code == ErrorCode::NotFound);

    check("Failed teacher deletion batch changes no data",
          f.store.data.teachers.size() == 3 &&
          f.store.commitCount == 1);
}

// ==================== 课程管理测试 ====================

Course makeTestCourse() {
    Course course;
    course.courseId = "MATH";
    course.name = "Mathematics";
    course.credits = 4.0;
    return course;
}

// 测试课程查询和权限
void testCourseList() {
    Fixture f;

    Result<std::vector<Course> > adminResult =
        f.service->listCourses("admin", "C01");

    check("Admin lists class courses",
          adminResult.ok() &&
          adminResult.value.size() == 1 &&
          adminResult.value[0].courseId == "CPP");

        // 管理员查询全部课程
    Result<std::vector<Course> > allCourses =
        f.service->listCourses("admin", "");

    check("Admin lists all courses",
          allCourses.ok() &&
          allCourses.value.size() == f.store.data.courses.size() &&
          allCourses.value.size() == 1 &&
          allCourses.value[0].courseId == "CPP");

    // 教师不能通过空班级编号查询全部课程
    Result<std::vector<Course> > teacherAllCourses =
        f.service->listCourses("teacher1", "");

    check("Teacher cannot list all courses",
          teacherAllCourses.status.code == ErrorCode::PermissionDenied);

    Result<std::vector<Course> > teacherResult =
        f.service->listCourses("teacher1", "C01");

    check("Teacher lists own class courses",
          teacherResult.ok() &&
          teacherResult.value.size() == 1);

    Result<std::vector<Course> > teacherDenied =
        f.service->listCourses("teacher1", "C02");

    check("Teacher cannot list another class courses",
          teacherDenied.status.code == ErrorCode::PermissionDenied);

    Result<std::vector<Course> > studentResult =
        f.service->listCourses("student1", "C01");

    check("Student lists own class courses",
          studentResult.ok() &&
          studentResult.value.size() == 1);

    Result<std::vector<Course> > studentDenied =
        f.service->listCourses("student1", "C02");

    check("Student cannot list another class courses",
          studentDenied.status.code == ErrorCode::PermissionDenied);
}

// 测试课程新增和修改
void testSaveCourse() {
    Fixture f;

    Course course = makeTestCourse();

    Status created = f.service->saveCourse(
        "admin", course, WriteMode::CreateOnly
    );

    check("Admin creates course", created.ok());

    check("New course is saved",
          f.store.data.courses.size() == 2);

    course.name = "Advanced Mathematics";
    course.credits = 5.0;

    Status updated = f.service->saveCourse(
        "admin", course, WriteMode::UpdateOnly
    );

    check("Admin updates course", updated.ok());

    check("Updated course information is saved",
          f.store.data.courses[1].name == "Advanced Mathematics" &&
          f.store.data.courses[1].credits == 5.0);
}

// 测试课程资料校验
void testInvalidCourse() {
    Fixture f;

    Course course = makeTestCourse();
    course.courseId = "CPP";

    Status duplicate = f.service->saveCourse(
        "admin", course, WriteMode::CreateOnly
    );

    check("Duplicate course ID rejected",
          duplicate.code == ErrorCode::AlreadyExists);

    course.courseId = "MATH";
    course.name = "";

    Status emptyName = f.service->saveCourse(
        "admin", course, WriteMode::CreateOnly
    );

    check("Empty course name rejected",
          emptyName.code == ErrorCode::InvalidArgument);

    course.name = "Mathematics";
    course.credits = 0.0;

    Status invalidCredits = f.service->saveCourse(
        "admin", course, WriteMode::CreateOnly
    );

    check("Invalid course credits rejected",
          invalidCredits.code == ErrorCode::InvalidArgument);

    check("Invalid course creation changes no data",
          f.store.data.courses.size() == 1 &&
          f.store.commitCount == 0);
}

// 教师不能新增课程
void testTeacherCannotManageCourses() {
    Fixture f;

    Course course = makeTestCourse();

    Status result = f.service->saveCourse(
        "teacher1", course, WriteMode::CreateOnly
    );

    check("Teacher cannot manage courses",
          result.code == ErrorCode::PermissionDenied);

    check("Unauthorized course operation changes no data",
          f.store.data.courses.size() == 1 &&
          f.store.commitCount == 0);
}

// 测试班级应修课程顺序
void testClassCourseOrder() {
    Fixture f;

    Course course = makeTestCourse();

    Status created = f.service->saveCourse(
        "admin", course, WriteMode::CreateOnly
    );

    check("Create course for class relation", created.ok());

    ClassInfo classInfo = f.store.data.classes[0];
    classInfo.courseIds.clear();
    classInfo.courseIds.push_back("MATH");
    classInfo.courseIds.push_back("CPP");

    Status updated = f.service->saveClass(
        "admin", classInfo, WriteMode::UpdateOnly
    );

    check("Update class required courses", updated.ok());

    Result<std::vector<Course> > result =
        f.service->listCourses("admin", "C01");

    check("Class course order is preserved",
          result.ok() &&
          result.value.size() == 2 &&
          result.value[0].courseId == "MATH" &&
          result.value[1].courseId == "CPP");
}

// 测试课程删除保护
void testDeleteCourse() {
    Fixture f;

    // CPP 已经被 C01 和 C02 引用
    Status blocked = f.service->deleteCourses(
        "admin", std::vector<Id>{"CPP"}
    );

    check("Cannot delete course assigned to classes",
          blocked.code == ErrorCode::InUse);

    // 新建一个没有被引用的课程
    Course course = makeTestCourse();

    Status created = f.service->saveCourse(
        "admin", course, WriteMode::CreateOnly
    );

    check("Create unassigned course", created.ok());

    Status deleted = f.service->deleteCourses(
        "admin", std::vector<Id>{"MATH"}
    );

    check("Admin deletes unassigned course", deleted.ok());

    check("Deleted course is removed",
          f.store.data.courses.size() == 1);
}

// 测试批量删除课程的原子性
void testDeleteCourseBatchAtomic() {
    Fixture f;

    Course course = makeTestCourse();

    f.service->saveCourse(
        "admin", course, WriteMode::CreateOnly
    );

    Status result = f.service->deleteCourses(
        "admin", std::vector<Id>{"MATH", "X999"}
    );

    check("Invalid course deletion batch rejected",
          result.code == ErrorCode::NotFound);

    check("Failed course deletion batch changes no data",
          f.store.data.courses.size() == 2 &&
          f.store.commitCount == 1);
}

// ==================== 成绩管理测试 ====================

// 创建测试成绩
GradeInput makeTestGradeInput(
    const Id& studentId,
    const Id& courseId,
    double score
) {
    GradeInput grade;
    grade.studentId = studentId;
    grade.courseId = courseId;
    grade.score = score;
    return grade;
}

// 创建测试成绩删除键
GradeKey makeTestGradeKey(
    const Id& studentId,
    const Id& courseId
) {
    GradeKey key;
    key.studentId = studentId;
    key.courseId = courseId;
    return key;
}

// 公共步骤失败时只记录一次失败日志，不能提交本批中的任何修改。
void testContextAndCommitFailures() {
    Fixture f;
    f.store.failSnapshot = true;
    const auto unavailable = f.service->getStudent("admin", "S001");
    check("Snapshot failure keeps query target",
          unavailable.status.code == ErrorCode::IoError && f.audit.records.size() == 1 &&
          f.audit.records.back().action == "student.get" && f.audit.records.back().target == "S001");

    f.store.failSnapshot = false;
    const GradeInput grade = makeTestGradeInput("S001", "CPP", 85.25);
    const auto rejected = f.service->upsertGrades("unknown", {grade});
    check("Unknown actor rejected before writing",
          rejected.code == ErrorCode::Unauthenticated && f.audit.records.size() == 2 &&
          f.audit.records.back().action == "grade.upsert" && !f.audit.records.back().actorKnown &&
          f.store.data.grades.empty() && f.store.commitCount == 0);

    f.store.failCommit = true;
    const auto conflict = f.service->upsertGrades("admin", {grade});
    check("Conflict records one failure and discards grade and success events",
          conflict.code == ErrorCode::Conflict && f.audit.records.size() == 3 &&
          f.audit.records.back().outcome == ErrorCode::Conflict &&
          f.audit.records.back().action == "grade.upsert" && f.audit.records.back().actorKnown &&
          f.store.data.grades.empty() && f.store.committedEvents.empty() && f.store.commitCount == 0);
}
// 测试管理员录入和修改成绩
void testGradeUpsert() {
    Fixture f;

    GradeInput grade =
        makeTestGradeInput("S001", "CPP", 85.25);

    Status created = f.service->upsertGrades(
        "admin",
        std::vector<GradeInput>{grade}
    );

    check("Admin creates a grade", created.ok());

    check("Grade is saved",
          f.store.data.grades.size() == 1);

    check("Grade is stored in hundredths",
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].scoreHundredths == 8525);

    check("Grade records the operator",
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].updatedBy == "A001");

    check("Grade creation commits once",
          f.store.commitCount == 1);

    // 修改已有成绩
    GradeInput updated =
        makeTestGradeInput("S001", "CPP", 90.50);

    Status updateResult = f.service->upsertGrades(
        "admin",
        std::vector<GradeInput>{updated}
    );

    check("Admin updates an existing grade",
          updateResult.ok());

    check("Updated grade is saved correctly",
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].scoreHundredths == 9050);

    check("Grade update commits once",
          f.store.commitCount == 2);
}

// 测试成绩查询和录入权限
void testGradePermissions() {
    Fixture f;

    GradeInput initial =
        makeTestGradeInput("S001", "CPP", 70.00);

    f.service->upsertGrades(
        "admin",
        std::vector<GradeInput>{initial}
    );

    // 教师修改自己班级学生的成绩
    GradeInput teacherGrade =
        makeTestGradeInput("S001", "CPP", 82.50);

    Status teacherUpdate = f.service->upsertGrades(
        "teacher1",
        std::vector<GradeInput>{teacherGrade}
    );

    check("Teacher updates grade in own class",
          teacherUpdate.ok());

    check("Teacher grade update is saved",
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].scoreHundredths == 8250);

    // 教师不能修改其他班级学生的成绩
    GradeInput otherGrade =
        makeTestGradeInput("S001", "CPP", 90.00);

    Status otherTeacherUpdate = f.service->upsertGrades(
        "teacher2",
        std::vector<GradeInput>{otherGrade}
    );

    check("Teacher cannot update another class grade",
          !otherTeacherUpdate.ok());

    // 学生不能修改自己的成绩
    Status studentUpdate = f.service->upsertGrades(
        "student1",
        std::vector<GradeInput>{otherGrade}
    );

    check("Student cannot update own grade",
          !studentUpdate.ok());

    check("Rejected grade updates change no data",
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].scoreHundredths == 8250 &&
          f.store.commitCount == 2);

    // 学生查询自己的成绩
    Result<std::vector<GradeRecord> > ownGrades =
        f.service->listGrades("student1", "S001");

    check("Student can read own grades",
          ownGrades.ok() && ownGrades.value.size() == 1);

    // 学生不能查询其他学生的成绩
    Result<std::vector<GradeRecord> > otherStudentGrades =
        f.service->listGrades("student1", "S002");

    check("Student cannot read another student's grades",
          !otherStudentGrades.ok());

    // 教师查询自己班级的成绩
    Result<std::vector<GradeRecord> > teacherGrades =
        f.service->listGrades("teacher1", "S001");

    check("Teacher can read own class grades",
          teacherGrades.ok() && teacherGrades.value.size() == 1);

    // 教师不能查询其他班级的成绩
    Result<std::vector<GradeRecord> > otherClassGrades =
        f.service->listGrades("teacher1", "S002");

    check("Teacher cannot read another class grades",
          !otherClassGrades.ok());
}

// 测试成绩范围、小数位数和批量录入
void testGradeValidation() {
    Fixture f;

    const double invalidScores[] = {
        -1.00,
        100.01,
        85.123
    };

    const char* names[] = {
        "Negative grade rejected",
        "Grade above 100 rejected",
        "Grade with more than two decimal places rejected"
    };

    for (int i = 0; i < 3; ++i) {
        GradeInput grade =
            makeTestGradeInput("S001", "CPP", invalidScores[i]);

        Status result = f.service->upsertGrades(
            "admin",
            std::vector<GradeInput>{grade}
        );

        check(names[i], !result.ok());

        check("Invalid grade causes no data mutation",
              f.store.data.grades.empty() &&
              f.store.commitCount == 0);
    }

    // 同一批次不能包含重复的学生和课程组合
    std::vector<GradeInput> duplicated;

    duplicated.push_back(
        makeTestGradeInput("S001", "CPP", 80.00)
    );

    duplicated.push_back(
        makeTestGradeInput("S001", "CPP", 90.00)
    );

    Status duplicateResult =
        f.service->upsertGrades("admin", duplicated);

    check("Duplicate grade keys in one batch rejected",
          !duplicateResult.ok());

    check("Rejected duplicate batch changes no data",
          f.store.data.grades.empty() &&
          f.store.commitCount == 0);
}

// 同批混入无权修改的学生时，前面合法的成绩也必须保持原值。
void testGradeBatchAtomic() {
    Fixture f;

    GradeInput first =
        makeTestGradeInput("S001", "CPP", 75.00);

    f.service->upsertGrades(
        "admin",
        std::vector<GradeInput>{first}
    );

    // 教师同时修改自己班级和其他班级的学生成绩
    std::vector<GradeInput> batch;

    batch.push_back(
        makeTestGradeInput("S001", "CPP", 90.00)
    );

    batch.push_back(
        makeTestGradeInput("S002", "CPP", 95.00)
    );

    Status result =
        f.service->upsertGrades("teacher1", batch);

    check("Cross-class grade batch rejected",
          !result.ok());

    Status duplicate = f.service->upsertGrades("teacher1", {batch[0], batch[0]});
    check("Repeated grade key in upsert batch returns InvalidArgument",
          duplicate.code == ErrorCode::InvalidArgument);
    // 唯一一次提交来自准备数据时写入的 75 分，两次失败操作都不能增加提交次数。
    check("Failed grade batch changes no data",
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].scoreHundredths == 7500 &&
          f.store.commitCount == 1);
}

// 测试成绩删除及删除权限
void testDeleteGrades() {
    Fixture f;

    std::vector<GradeInput> grades;

    grades.push_back(
        makeTestGradeInput("S001", "CPP", 80.00)
    );

    grades.push_back(
        makeTestGradeInput("S002", "CPP", 90.00)
    );

    Status created = f.service->upsertGrades("admin", grades);

    check("Prepare grades for deletion test", created.ok());

    // 教师不允许删除成绩
    GradeKey firstKey = makeTestGradeKey("S001", "CPP");

    Status teacherDelete = f.service->deleteGrades(
        "teacher1",
        std::vector<GradeKey>{firstKey}
    );

    check("Teacher cannot delete grades",
          !teacherDelete.ok());

    check("Unauthorized deletion changes no data",
          f.store.data.grades.size() == 2 &&
          f.store.commitCount == 1);

    // 批量删除时包含不存在的记录，整个批次应失败
    std::vector<GradeKey> invalidBatch;

    invalidBatch.push_back(
        makeTestGradeKey("S001", "CPP")
    );

    invalidBatch.push_back(
        makeTestGradeKey("S999", "CPP")
    );

    Status failedBatch =
        f.service->deleteGrades("admin", invalidBatch);

    check("Invalid grade deletion batch rejected",
          !failedBatch.ok());

    Status duplicate = f.service->deleteGrades("admin", {firstKey, firstKey});
    check("Repeated grade key in deletion batch returns InvalidArgument",
          duplicate.code == ErrorCode::InvalidArgument);

    check("Failed deletion batch changes no data",
          f.store.data.grades.size() == 2 &&
          f.store.commitCount == 1);

    // 管理员正常删除成绩
    Status deleted = f.service->deleteGrades(
        "admin",
        std::vector<GradeKey>{firstKey}
    );

    check("Admin deletes a grade", deleted.ok());

    check("Deleted grade is removed",
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].studentId == "S002");

    check("Successful grade deletion commits once",
          f.store.commitCount == 2);
}
// ==================== TXT 成绩导入测试 ====================

// 为导入测试扩充独立数据，不改变原有 Fixture
void prepareGradeImportFixture(Fixture& f) {

    // S002 调整到 C01，符合官方样例
    for (Student& student : f.store.data.students) {
        if (student.studentId == "S002") {
            student.classId = "C01";
        }
    }

    f.access.studentClasses["S002"] = "C01";

    // 补充 S003
    Student s3;
    s3.studentId = "S003";
    s3.name = "Example Three";
    s3.gender = "未填写";
    s3.gradeLevel = "2026";
    s3.classId = "C01";
    f.store.data.students.push_back(s3);
    f.access.studentClasses["S003"] = "C01";

    // 补充 S004
    Student s4;
    s4.studentId = "S004";
    s4.name = "Example Four";
    s4.gender = "未填写";
    s4.gradeLevel = "2026";
    s4.classId = "C01";
    f.store.data.students.push_back(s4);
    f.access.studentClasses["S004"] = "C01";

    // 补充 S005
    Student s5;
    s5.studentId = "S005";
    s5.name = "Example Five";
    s5.gender = "未填写";
    s5.gradeLevel = "2026";
    s5.classId = "C02";
    f.store.data.students.push_back(s5);
    f.access.studentClasses["S005"] = "C02";

    // 添加数学课程
    Course math;
    math.courseId = "MATH";
    math.name = "Mathematics";
    math.credits = 1.0;
    f.store.data.courses.push_back(math);

    // 两个班级均增加数学课程
    for (ClassInfo& classInfo : f.store.data.classes) {
        classInfo.courseIds.push_back("MATH");
    }
}

// 在 B 工作区 runtime 目录创建临时 TXT 文件
std::string createImportTestFile(
    const std::string& fileName,
    const std::string& content
) {
    std::string path =
        "workspaces/b_academic/runtime/" + fileName;

    std::ofstream output(
        path.c_str(),
        std::ios::out | std::ios::binary | std::ios::trunc
    );

    if (!output.is_open()) {
        return "";
    }

    output << content;

    if (!output.good()) {
        output.close();
        std::remove(path.c_str());
        return "";
    }

    output.close();
    return path;
}

// 测试官方有效成绩文件
void testImportValidSample() {

    Fixture f;
    prepareGradeImportFixture(f);

    Result<ImportResult> result =
        f.service->importGrades(
            "admin",
            "data/examples/grades_valid.txt",
            ImportMode::InsertOnly
        );

    check("Import valid official grade file",
          result.ok() && result.value.committed);

    check("Valid file inserts nine grades",
          result.ok() &&
          result.value.inserted == 9 &&
          result.value.updated == 0 &&
          f.store.data.grades.size() == 9);

    check("Valid import commits once",
          f.store.commitCount == 1);

    bool correctScore = false;

    for (const GradeRecord& grade : f.store.data.grades) {
        if (grade.studentId == "S001" &&
            grade.courseId == "CPP" &&
            grade.scoreHundredths == 9000) {
            correctScore = true;
        }
    }

    check("Imported grade is stored correctly",
          correctScore);
}

// 测试官方无效文件的整批失败
void testImportInvalidSample() {

    Fixture f;
    prepareGradeImportFixture(f);

    Result<ImportResult> result =
        f.service->importGrades(
            "admin",
            "data/examples/grades_invalid.txt",
            ImportMode::InsertOnly
        );

    check("Invalid official file is rejected",
          !result.ok());

    check("Invalid official file reports line four",
          !result.value.issues.empty() &&
          result.value.issues[0].line == 4);

    check("Invalid file imports no grades",
          f.store.data.grades.empty());

    check("Invalid file performs no business commit",
          f.store.commitCount == 0);
}

// 测试 InsertOnly 和 Upsert
void testImportModes() {

    Fixture f;
    prepareGradeImportFixture(f);

    const std::string path =
        "data/examples/grades_valid.txt";

    Result<ImportResult> first =
        f.service->importGrades(
            "admin", path, ImportMode::InsertOnly
        );

    check("Prepare existing grades for import modes",
          first.ok() &&
          f.store.data.grades.size() == 9);

    // InsertOnly 不允许覆盖已经存在的成绩
    Result<ImportResult> duplicate =
        f.service->importGrades(
            "admin", path, ImportMode::InsertOnly
        );

    check("InsertOnly rejects existing grades",
          duplicate.status.code == ErrorCode::AlreadyExists &&
          !duplicate.value.issues.empty() &&
          duplicate.value.issues[0].line == 3);

    check("Rejected InsertOnly changes no grades",
          f.store.data.grades.size() == 9 &&
          f.store.commitCount == 1);

    // Upsert 允许覆盖已有成绩
    Result<ImportResult> update =
        f.service->importGrades(
            "admin", path, ImportMode::Upsert
        );

    check("Upsert accepts existing grades",
          update.ok() && update.value.committed);

    check("Upsert updates nine existing grades",
          update.ok() &&
          update.value.inserted == 0 &&
          update.value.updated == 9);

    check("Upsert commits once",
          f.store.commitCount == 2);
}

// 测试教师班级权限
void testImportTeacherPermissions() {

    Fixture f;
    prepareGradeImportFixture(f);

    // 官方文件包含 C01 和 C02，T001 不能全部导入
    Result<ImportResult> crossClass =
        f.service->importGrades(
            "teacher1",
            "data/examples/grades_valid.txt",
            ImportMode::InsertOnly
        );

    check("Teacher cross-class import rejected",
          !crossClass.ok());

    check("Teacher cross-class error reports line ten",
          !crossClass.value.issues.empty() &&
          crossClass.value.issues[0].line == 10);

    check("Cross-class import changes no grades",
          f.store.data.grades.empty() &&
          f.store.commitCount == 0);

    // 生成一个只包含 C01 学生的文件
    std::string path = createImportTestFile(
        "grades_c01.txt",
        "SGM_GRADES\t1\n"
        "student_id\tcourse_id\tscore\n"
        "S001\tCPP\t91.25\n"
        "S002\tMATH\t88.00\n"
    );

    check("Create teacher class import file",
          !path.empty());

    if (!path.empty()) {

        Result<ImportResult> ownClass =
            f.service->importGrades(
                "teacher1",
                path,
                ImportMode::InsertOnly
            );

        check("Teacher imports own class grades",
              ownClass.ok() &&
              ownClass.value.inserted == 2);

        check("Teacher import saves both grades",
              f.store.data.grades.size() == 2);

        std::remove(path.c_str());
    }
}

// 测试学生不能导入成绩
void testImportStudentDenied() {

    Fixture f;
    prepareGradeImportFixture(f);

    Result<ImportResult> result =
        f.service->importGrades(
            "student1",
            "data/examples/grades_valid.txt",
            ImportMode::InsertOnly
        );

    check("Student cannot import grades",
          !result.ok() &&
          result.status.code == ErrorCode::PermissionDenied);

    check("Student import changes no grades",
          f.store.data.grades.empty() &&
          f.store.commitCount == 0);
}

// 测试文件内部重复记录
void testImportDuplicateRows() {

    Fixture f;
    prepareGradeImportFixture(f);

    std::string path = createImportTestFile(
        "grades_duplicate.txt",
        "SGM_GRADES\t1\n"
        "student_id\tcourse_id\tscore\n"
        "S001\tCPP\t80.00\n"
        "S001\tCPP\t90.00\n"
    );

    check("Create duplicate grade file",
          !path.empty());

    if (!path.empty()) {

        Result<ImportResult> result =
            f.service->importGrades(
                "admin",
                path,
                ImportMode::InsertOnly
            );

        check("Duplicate rows in file rejected",
              result.status.code == ErrorCode::InvalidArgument);

        check("Duplicate row reports line four",
              !result.value.issues.empty() &&
              result.value.issues[0].line == 4 &&
              result.value.issues[0].code == ErrorCode::InvalidArgument);

        check("Duplicate file imports no grades",
              f.store.data.grades.empty() &&
              f.store.commitCount == 0);

        std::remove(path.c_str());
    }
}
// ==================== 菜单入口测试 ====================

void testAcademicMenuEntryAndExit() {
    Fixture f;

    auto runMenuTest = [&](const std::string& token,
                           const Principal& principal,
                           const std::string& roleName,
                           const std::string& testName) {

        std::istringstream input("0\n");
        std::ostringstream output;

        std::streambuf* oldCin = std::cin.rdbuf();
        std::streambuf* oldCout = std::cout.rdbuf();

        std::cin.rdbuf(input.rdbuf());
        std::cout.rdbuf(output.rdbuf());

       Status result = academic::runAcademicMenu(
    *f.service, token, principal
);
        std::cin.rdbuf(oldCin);
        std::cout.rdbuf(oldCout);

        std::string displayed = output.str();

        check(
            testName,
            result.ok() &&
            displayed.find(roleName) != std::string::npos &&
            displayed.find("已退出") != std::string::npos
        );
    };

    runMenuTest(
        "admin",
        f.access.principals["admin"],
        "管理员",
        "Admin menu opens and exits"
    );

    runMenuTest(
        "teacher1",
        f.access.principals["teacher1"],
        "教师",
        "Teacher menu opens and exits"
    );

    runMenuTest(
        "student1",
        f.access.principals["student1"],
        "学生",
        "Student menu opens and exits"
    );
}

// ==================== 菜单实际操作测试 ====================

// 管理员通过菜单新增学生
void testAdminMenuCreatesStudent() {
    Fixture f;

    std::istringstream input(
        "2\nS003\nMenu Student\nfemale\n2026\nC01\n12345\n0\n"
    );
    std::ostringstream output;

    std::streambuf* oldCin = std::cin.rdbuf(input.rdbuf());
    std::streambuf* oldCout = std::cout.rdbuf(output.rdbuf());

    Status result = academic::runAcademicMenu(
        *f.service,
        "admin",
        f.access.principals["admin"]
    );

    std::cin.rdbuf(oldCin);
    std::cout.rdbuf(oldCout);

    bool found = false;

    for (const Student& student : f.store.data.students) {
        if (student.studentId == "S003" &&
            student.name == "Menu Student") {
            found = true;
        }
    }

    check("Admin creates student through menu",
          result.ok() && found);
}

// 教师通过菜单录入成绩
void testTeacherMenuWritesGrade() {
    Fixture f;

    std::istringstream input(
        "3\nS001\nCPP\n-1\n"
        "3\nS001\nCPP\n100.01\n"
        "3\nS001\nCPP\n99.999\n"
        "3\nS001\nCPP\nNaN\ninf\n85abc\n88.50\n0\n"
    );
    std::ostringstream output;

    std::streambuf* oldCin = std::cin.rdbuf(input.rdbuf());
    std::streambuf* oldCout = std::cout.rdbuf(output.rdbuf());

    Status result = academic::runAcademicMenu(
        *f.service,
        "teacher1",
        f.access.principals["teacher1"]
    );

    std::cin.rdbuf(oldCin);
    std::cout.rdbuf(oldCout);

    check("Teacher corrects invalid scores and writes a grade through menu",
          result.ok() &&
          output.str().find("输入无效") != std::string::npos &&
          output.str().find("已退出") != std::string::npos &&
          f.store.commitCount == 1 &&
          f.store.data.grades.size() == 1 &&
          f.store.data.grades[0].studentId == "S001" &&
          f.store.data.grades[0].scoreHundredths == 8850);
}

void testTeacherMenuSearchesAndEditsStudent() {
    Fixture f;
    Student third = f.store.data.students[0];
    third.studentId = "S003";
    third.name = "Additional Student";
    f.store.data.students.push_back(third);

    std::istringstream input(
        "1\n\nOne\n5\nS002\n5\nS001\nEdited One\n\n999\n0\n"
    );
    std::ostringstream output;
    auto oldCin = std::cin.rdbuf(input.rdbuf());
    auto oldCout = std::cout.rdbuf(output.rdbuf());
    Status result = academic::runAcademicMenu(
        *f.service, "teacher1", f.access.principals["teacher1"]
    );
    std::cin.rdbuf(oldCin);
    std::cout.rdbuf(oldCout);

    const auto displayed = output.str();
    check("Teacher menu searches permitted classes by keyword",
          displayed.find("Student One") != std::string::npos &&
          displayed.find("Additional Student") == std::string::npos &&
          displayed.find("Student Two") == std::string::npos);
    check("Teacher menu edits name and contact within their class",
          result.ok() && displayed.find("已退出") != std::string::npos &&
          displayed.find("操作失败") != std::string::npos &&
          f.store.commitCount == 1 &&
          f.store.data.students[0].name == "Edited One" &&
          f.store.data.students[0].contact == "999" &&
          f.store.data.students[0].classId == "C01" &&
          f.store.data.students[0].gradeLevel == "2025" &&
          f.store.data.students[1].contact == "222");
}

void testAdminMenuConfirmsGradeDeletion() {
    Fixture f;
    const auto grade = makeTestGradeInput("S001", "CPP", 85.50);
    check("Prepare grade for menu deletion test",
          f.service->upsertGrades("admin", {grade}).ok());

    std::istringstream input(
        "16\nS001\nCPP\n\n14\nS001\n16\nS001\nCPP\ny\n0\n"
    );
    std::ostringstream output;
    auto oldCin = std::cin.rdbuf(input.rdbuf());
    auto oldCout = std::cout.rdbuf(output.rdbuf());
    Status result = academic::runAcademicMenu(
        *f.service, "admin", f.access.principals["admin"]
    );
    std::cin.rdbuf(oldCin);
    std::cout.rdbuf(oldCout);

    const auto displayed = output.str();
    check("Blank confirmation cancels grade deletion",
          displayed.find("已取消删除") != std::string::npos &&
          displayed.find("85.50") != std::string::npos);
    check("Admin menu removes the grade after explicit confirmation",
          result.ok() && f.store.data.grades.empty() && f.store.commitCount == 2);
}

// 学生通过菜单查询本人成绩
void testStudentMenuReadsGrade() {
    Fixture f;

    GradeInput grade;
    grade.studentId = "S001";
    grade.courseId = "CPP";
    grade.score = 85.50;

    Status saved = f.service->upsertGrades(
        "admin",
        std::vector<GradeInput>{grade}
    );

    check("Prepare grade for student menu test", saved.ok());

    std::istringstream input("2\n0\n");
    std::ostringstream output;

    std::streambuf* oldCin = std::cin.rdbuf(input.rdbuf());
    std::streambuf* oldCout = std::cout.rdbuf(output.rdbuf());

    Status result = academic::runAcademicMenu(
        *f.service,
        "student1",
        f.access.principals["student1"]
    );

    std::cin.rdbuf(oldCin);
    std::cout.rdbuf(oldCout);

    check("Student reads own grade through menu",
          result.ok() &&
          output.str().find("85.50") != std::string::npos);
}




// 依次运行档案、成绩、导入和菜单测试，每个用例单独构造测试环境。
int main() {

    testContextAndCommitFailures();
    testAdminCreate();
    testStudentCreationPermission();
    testSameClassPrivacy();
    testDuplicateStudent();
    testStudentOwnAccess();
    testStudentOtherAccess();
    testTeacherOwnClass();
    testTeacherOtherClass();
    testTeacherUpdateContact();
    testTeacherTransferStudent();
    testDeleteStudentAndGrades();
    testDeleteLinkedAccountStudent();
    testClassList();
    testSaveClass();
    testDeleteStudentBatchAtomic();
    testInvalidClass();
    testTeacherCannotSaveClass();
    testDeleteClass();
    testDeleteClassBatchAtomic();
    testTeacherList();
    testInitialPasswordRequired();
    testSaveTeacher();
    testInvalidTeacher();
    testTeacherCannotManageTeachers();
    testDeleteTeacher();
    testDeleteLinkedTeacherAccount();
    testDeleteTeacherBatchAtomic();
    testCourseList();
    testSaveCourse();
    testInvalidCourse();
    testTeacherCannotManageCourses();
    testClassCourseOrder();
    testDeleteCourse();
    testDeleteCourseBatchAtomic();
    testGradeUpsert();
    testGradePermissions();
    testGradeValidation();
    testGradeBatchAtomic();
    testDeleteGrades();
    testImportValidSample();
    testImportInvalidSample();
    testImportModes();
    testImportTeacherPermissions();
    testImportStudentDenied();
    testImportDuplicateRows();
    testAcademicMenuEntryAndExit();
    testAdminMenuCreatesStudent();
    testTeacherMenuWritesGrade();
    testTeacherMenuSearchesAndEditsStudent();
    testAdminMenuConfirmsGradeDeletion();
    testStudentMenuReadsGrade();



    std::cout << "\nTotal failures: " << failures << std::endl;

    return failures == 0 ? 0 : 1;
}
