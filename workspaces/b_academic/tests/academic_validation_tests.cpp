
#include "academic_validation.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace sgm;
using namespace sgm::academic::detail;

int failures = 0;
int totalTests = 0;

void check(const std::string& name, bool condition) {
    ++totalTests;

    if (condition) {
        std::cout << "[PASS] " << name << std::endl;
    } else {
        std::cout << "[FAIL] " << name << std::endl;
        ++failures;
    }
}

DatabaseState makeValidState() {
    DatabaseState state;

    Teacher teacher;
    teacher.teacherId = "T001";
    teacher.name = "Teacher";
    state.teachers.push_back(teacher);

    Course course;
    course.courseId = "CPP";
    course.name = "C++";
    course.credits = 3.0;
    state.courses.push_back(course);

    ClassInfo classInfo;
    classInfo.classId = "C01";
    classInfo.name = "Class 1";
    classInfo.teacherId = "T001";
    classInfo.courseIds.push_back("CPP");
    state.classes.push_back(classInfo);

    Student student;
    student.studentId = "S001";
    student.name = "Student";
    student.classId = "C01";
    state.students.push_back(student);

    GradeRecord grade;
    grade.studentId = "S001";
    grade.courseId = "CPP";
    grade.scoreHundredths = 8500;
    state.grades.push_back(grade);

    return state;
}

int main() {

    // 分别检查合法编号、长度边界和不允许出现的字符。
    check("Normal ID", validateId("S001", "studentId").ok());
    check("Leading zeros", validateId("00123", "studentId").ok());
    check("Underscore", validateId("S_001", "studentId").ok());
    check("Hyphen", validateId("S-001", "studentId").ok());
    check("32 characters",
          validateId(std::string(32, 'A'), "studentId").ok());

    check("Empty ID", !validateId("", "studentId").ok());
    check("33 characters",
          !validateId(std::string(33, 'A'), "studentId").ok());
    check("Contains space", !validateId("S 001", "studentId").ok());
    check("Special character", !validateId("S@001", "studentId").ok());
    check("Chinese characters", !validateId("学生001", "studentId").ok());

    // 二、ID 唯一性测试
    check("Unique IDs",
          validateUniqueIds(
              std::vector<Id>{"S001", "S002", "S003"},
              "studentId").ok());

    check("Duplicate IDs",
          !validateUniqueIds(
              std::vector<Id>{"S001", "S002", "S001"},
              "studentId").ok());

    check("Leading zeros preserved",
          validateUniqueIds(
              std::vector<Id>{"00123", "123"},
              "studentId").ok());

    check("IDs are case-sensitive",
          validateUniqueIds(
              std::vector<Id>{"S001", "s001"},
              "studentId").ok());

    check("Duplicate exact IDs rejected",
          !validateUniqueIds(
              std::vector<Id>{"00123", "00123"},
              "studentId").ok());

    // 从一份有效数据出发，逐项破坏档案关联，检查能否拒绝无效数据。
    check("Valid database state",
          validateDatabaseState(makeValidState()).ok());

    DatabaseState state;

    state = makeValidState();
    state.students[0].classId = "C99";
    check("Student references missing class",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.classes[0].teacherId = "T99";
    check("Class references missing teacher",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.classes[0].courseIds.push_back("MATH");
    check("Class references missing course",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.classes[0].courseIds.push_back("CPP");
    check("Duplicate class course",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.grades[0].studentId = "S99";
    check("Grade references missing student",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.grades[0].courseId = "MATH";
    check("Grade references missing course",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    Course math;
    math.courseId = "MATH";
    math.name = "Math";
    state.courses.push_back(math);
    state.grades[0].courseId = "MATH";
    check("Grade course not assigned to class",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.grades.push_back(state.grades[0]);
    check("Duplicate grade key",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.grades[0].scoreHundredths = 10001;
    check("Invalid grade score",
          !validateDatabaseState(state).ok());

    state = makeValidState();
    state.students[0].studentId = "00123";
    state.grades[0].studentId = "00123";
    check("Database preserves leading zeros",
          validateDatabaseState(state).ok());

    state = makeValidState();
    state.students.push_back(state.students[0]);
    check("Duplicate student ID in database",
          !validateDatabaseState(state).ok());

    std::cout << "\nTotal tests: " << totalTests << std::endl;
    std::cout << "Total failures: " << failures << std::endl;

    return failures == 0 ? 0 : 1;
}
