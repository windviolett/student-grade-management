
#include "academic_validation.hpp"

#include <set>
#include <map>
#include <utility>

namespace sgm {
namespace academic {
namespace detail {

// 编号只允许 1 到 32 个英文字母、数字、下划线或连字符。
Status validateId(const Id& id, const std::string& fieldName) {

    if (id.empty() || id.size() > 32) {
        return Status::failure(
            ErrorCode::InvalidArgument,
            fieldName + " length must be between 1 and 32"
        );
    }

    for (std::string::const_iterator it = id.begin();
         it != id.end(); ++it) {

        unsigned char ch = static_cast<unsigned char>(*it);

        bool isLetter =
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= 'a' && ch <= 'z');

        bool isDigit = (ch >= '0' && ch <= '9');
        bool isSpecial = (ch == '_' || ch == '-');

        if (!isLetter && !isDigit && !isSpecial) {
            return Status::failure(
                ErrorCode::InvalidArgument,
                fieldName + " contains invalid characters"
            );
        }
    }

    return Status::success();
}

// 先检查每个编号的格式，再用集合判重。重复时按调用场景返回错误码。
Status validateUniqueIds(
    const std::vector<Id>& ids,
    const std::string& fieldName,
    ErrorCode duplicateCode
) {
    std::set<Id> seen;

    for (const Id& id : ids) {

        Status status = validateId(id, fieldName);
        if (!status.ok()) return status;

        if (!seen.insert(id).second) {
            return Status::failure(
                duplicateCode,
                fieldName + " contains duplicate ID: " + id
            );
        }
    }

    return Status::success();
}

// 检查整个数据库的数据关系
Status validateDatabaseState(const DatabaseState& state) {

    std::vector<Id> studentIds;
    std::vector<Id> teacherIds;
    std::vector<Id> classIds;
    std::vector<Id> courseIds;

    for (const Student& student : state.students)
        studentIds.push_back(student.studentId);

    for (const Teacher& teacher : state.teachers)
        teacherIds.push_back(teacher.teacherId);

    for (const ClassInfo& classInfo : state.classes)
        classIds.push_back(classInfo.classId);

    for (const Course& course : state.courses)
        courseIds.push_back(course.courseId);

    // 检查四类 ID 的格式和唯一性
    Status status;

    status = validateUniqueIds(studentIds, "studentId", ErrorCode::AlreadyExists);
    if (!status.ok()) return status;

    status = validateUniqueIds(teacherIds, "teacherId", ErrorCode::AlreadyExists);
    if (!status.ok()) return status;

    status = validateUniqueIds(classIds, "classId", ErrorCode::AlreadyExists);
    if (!status.ok()) return status;

    status = validateUniqueIds(courseIds, "courseId", ErrorCode::AlreadyExists);
    if (!status.ok()) return status;

    // 预先建立各类编号集合，后续逐条核对学生、班级和课程之间的引用。
    std::set<Id> studentSet(studentIds.begin(), studentIds.end());
    std::set<Id> teacherSet(teacherIds.begin(), teacherIds.end());
    std::set<Id> classSet(classIds.begin(), classIds.end());
    std::set<Id> courseSet(courseIds.begin(), courseIds.end());

    std::map<Id, Id> studentClassMap;
    std::map<Id, std::set<Id> > classCourseMap;

    // 检查学生所属班级
    for (const Student& student : state.students) {

        status = validateId(student.classId, "student.classId");
        if (!status.ok()) return status;

        if (classSet.find(student.classId) == classSet.end()) {
            return Status::failure(
                ErrorCode::NotFound,
                "Student references a nonexistent class: " + student.classId
            );
        }

        studentClassMap[student.studentId] = student.classId;
    }

    // 检查班主任及班级课程
    for (const ClassInfo& classInfo : state.classes) {

        status = validateId(classInfo.teacherId, "class.teacherId");
        if (!status.ok()) return status;

        if (teacherSet.find(classInfo.teacherId) == teacherSet.end()) {
            return Status::failure(
                ErrorCode::NotFound,
                "Class references a nonexistent teacher: " + classInfo.teacherId
            );
        }

        status = validateUniqueIds(
            classInfo.courseIds, "class.courseIds", ErrorCode::AlreadyExists
        );
        if (!status.ok()) return status;

        for (const Id& courseId : classInfo.courseIds) {

            if (courseSet.find(courseId) == courseSet.end()) {
                return Status::failure(
                    ErrorCode::NotFound,
                    "Class references a nonexistent course: " + courseId
                );
            }

            classCourseMap[classInfo.classId].insert(courseId);
        }
    }

    // 以学号和课程编号为组合键判重，并确认课程属于该学生所在班级。
    std::set<std::pair<Id, Id> > gradeKeys;

    for (const GradeRecord& grade : state.grades) {

        status = validateId(grade.studentId, "grade.studentId");
        if (!status.ok()) return status;

        status = validateId(grade.courseId, "grade.courseId");
        if (!status.ok()) return status;

        if (studentSet.find(grade.studentId) == studentSet.end()) {
            return Status::failure(
                ErrorCode::NotFound,
                "Grade references a nonexistent student"
            );
        }

        if (courseSet.find(grade.courseId) == courseSet.end()) {
            return Status::failure(
                ErrorCode::NotFound,
                "Grade references a nonexistent course"
            );
        }

        const Id& classId = studentClassMap[grade.studentId];

        if (classCourseMap[classId].find(grade.courseId)
            == classCourseMap[classId].end()) {
            return Status::failure(
                ErrorCode::InvalidArgument,
                "Grade course is not assigned to student's class"
            );
        }

        std::pair<Id, Id> key(grade.studentId, grade.courseId);

        if (!gradeKeys.insert(key).second) {
            return Status::failure(
                ErrorCode::AlreadyExists,
                "Duplicate grade record"
            );
        }

        if (grade.scoreHundredths < 0 ||
            grade.scoreHundredths > 10000) {
            return Status::failure(
                ErrorCode::InvalidArgument,
                "Grade score must be between 0 and 100"
            );
        }
    }

    return Status::success();
}

}
}
}
