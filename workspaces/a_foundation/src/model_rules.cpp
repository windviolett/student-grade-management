#include "model_rules.hpp"
#include "password_hasher.hpp"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <map>
#include <set>

namespace sgm { namespace foundation {
namespace {

bool asciiLetter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool asciiDigit(char c) {
    return c >= '0' && c <= '9';
}

bool idCharacter(char c) {
    return asciiLetter(c) || asciiDigit(c) || c == '_' || c == '-';
}

int decimalPart(const std::string& text, std::size_t offset, std::size_t length) {
    int value = 0;
    for (std::size_t i = offset; i < offset + length; ++i) {
        if (!asciiDigit(text[i])) return -1;
        value = value * 10 + text[i] - '0';
    }
    return value;
}

Status invalid(const char* message) {
    return Status::failure(ErrorCode::InvalidArgument, message);
}

Status duplicate(const char* message) {
    return Status::failure(ErrorCode::AlreadyExists, message);
}

Status missing(const char* message) {
    return Status::failure(ErrorCode::NotFound, message);
}

}

bool validId(const Id& id) {
    return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), idCharacter);
}

bool validRole(Role role) {
    return role == Role::Student || role == Role::Teacher || role == Role::Admin;
}

bool validUsername(const std::string& name) {
    return name.size() >= 3 && name.size() <= 32 &&
        std::all_of(name.begin(), name.end(), [](char c) { return idCharacter(c) || c == '.'; });
}
// 用户名保存和登录匹配前统一转成小写，账号编号仍按原值比较。
std::string canonicalUsername(std::string name) {
    for (char& c : name)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return name;
}

bool validText(const std::string& text) {
    // 拒绝无效的 UTF-8、过长编码、代理码点、空字符和控制字符。
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char first = static_cast<unsigned char>(text[i++]);
        if (first < 0x80) {
            if ((first < 0x20 && first != '\t' && first != '\n' && first != '\r') || first == 0x7f)
                return false;
            continue;
        }
        if (first < 0xc2 || first > 0xf4) return false;
        int remaining = first < 0xe0 ? 1 : (first < 0xf0 ? 2 : 3);
        unsigned codepoint = first & (0x7f >> (remaining + 1));
        const unsigned minimum = remaining == 1 ? 0x80 : (remaining == 2 ? 0x800 : 0x10000);
        while (remaining-- > 0) {
            if (i == text.size()) return false;
            const unsigned char byte = static_cast<unsigned char>(text[i++]);
            if ((byte & 0xc0) != 0x80) return false;
            codepoint = (codepoint << 6) | (byte & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff))
            return false;
    }
    return true;
}
// 校验时间格式和日期取值，日志筛选才能直接按字符串比较时间。
bool validTimestamp(const std::string& timestamp) {
    if (timestamp.size() != 25 || timestamp[4] != '-' || timestamp[7] != '-' ||
        timestamp[10] != 'T' || timestamp[13] != ':' || timestamp[16] != ':' ||
        timestamp.compare(19, 6, "+08:00") != 0)
        return false;
    const int year = decimalPart(timestamp, 0, 4);
    const int month = decimalPart(timestamp, 5, 2);
    const int day = decimalPart(timestamp, 8, 2);
    const int hour = decimalPart(timestamp, 11, 2);
    const int minute = decimalPart(timestamp, 14, 2);
    const int second = decimalPart(timestamp, 17, 2);
    if (year < 1 || month < 1 || month > 12 || day < 1 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
        return false;
    const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leapYear = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return day <= days[month - 1] + (month == 2 && leapYear ? 1 : 0);
}

std::string currentTimestamp() {
    const std::time_t now = std::time(nullptr);
    if (now == static_cast<std::time_t>(-1)) return {};
    // 第一版文件格式统一采用东八区时间，不随运行设备的时区变化。
    const std::time_t shifted = now + 8 * 60 * 60;
    const std::tm* time = std::gmtime(&shifted);
    char text[32];
    if (!time || !std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S+08:00", time))
        return {};
    return text;
}

const AccountRecord* findAccountRecord(const DatabaseState& state, const Id& id) {
    for (const AccountRecord& account : state.accounts)
        if (account.info.accountId == id) return &account;
    return nullptr;
}

const Student* findStudent(const DatabaseState& state, const Id& id) {
    for (const Student& student : state.students)
        if (student.studentId == id) return &student;
    return nullptr;
}

const ClassInfo* findClass(const DatabaseState& state, const Id& id) {
    for (const ClassInfo& group : state.classes)
        if (group.classId == id) return &group;
    return nullptr;
}

Status validateAccounts(const DatabaseState& state) {
    std::set<Id> students, teachers;
    for (const Student& student : state.students) students.insert(student.studentId);
    for (const Teacher& teacher : state.teachers) teachers.insert(teacher.teacherId);
    // 分别检查账号编号、用户名和人员绑定，防止一个档案重复绑定。
    std::set<Id> ids, usernames, linkedStudents, linkedTeachers;
    bool hasEnabledAdmin = false;
    for (const AccountRecord& record : state.accounts) {
        const AccountInfo& info = record.info;
        if (!validId(info.accountId) || !validUsername(info.username) ||
            canonicalUsername(info.username) != info.username || !validRole(info.role))
            return invalid("invalid account ID, username or role");
        if (!ids.insert(info.accountId).second || !usernames.insert(info.username).second)
            return duplicate("duplicate account ID or username");
        switch (info.role) {
            case Role::Admin:
                if (!info.studentId.empty() || !info.teacherId.empty())
                    return invalid("administrator accounts have no profile binding");
                hasEnabledAdmin = hasEnabledAdmin || info.enabled;
                break;
            case Role::Student:
                if (!validId(info.studentId) || !info.teacherId.empty())
                    return invalid("student account requires a student ID and no teacher ID");
                if (!students.count(info.studentId)) return missing("account student does not exist");
                if (!linkedStudents.insert(info.studentId).second)
                    return duplicate("student already has an account");
                break;
            case Role::Teacher:
                if (!validId(info.teacherId) || !info.studentId.empty())
                    return invalid("teacher account requires a teacher ID and no student ID");
                if (!teachers.count(info.teacherId)) return missing("account teacher does not exist");
                if (!linkedTeachers.insert(info.teacherId).second)
                    return duplicate("teacher already has an account");
                break;
        }
    }
    if (!hasEnabledAdmin)
        return Status::failure(ErrorCode::PermissionDenied, "must retain an enabled administrator");
    return Status::success();
}
// 先检查各类档案，再沿教师、班级、课程、学生的关联关系核对成绩。
Status validateState(const DatabaseState& state) {
    if (state.schemaVersion != 1) return invalid("unsupported state schema");
    std::set<Id> teacherIds, courseIds;
    std::map<Id, std::set<Id> > classCourses;
    std::map<Id, Id> studentClasses;
    for (const Teacher& teacher : state.teachers) {
        if (!validId(teacher.teacherId) || teacher.name.empty() || !validText(teacher.name) ||
            !validText(teacher.contact))
            return invalid("invalid teacher fields");
        if (!teacherIds.insert(teacher.teacherId).second) return duplicate("duplicate teacher ID");
    }
    for (const Course& course : state.courses) {
        if (!validId(course.courseId) || course.name.empty() || !validText(course.name) ||
            !std::isfinite(course.credits) || course.credits <= 0.0)
            return invalid("invalid course fields");
        if (!courseIds.insert(course.courseId).second) return duplicate("duplicate course ID");
    }
    for (const ClassInfo& group : state.classes) {
        if (!validId(group.classId) || !validId(group.teacherId) ||
            group.name.empty() || !validText(group.name))
            return invalid("invalid class fields");
        if (!teacherIds.count(group.teacherId)) return missing("class teacher does not exist");
        if (classCourses.count(group.classId)) return duplicate("duplicate class ID");
        std::set<Id>& courses = classCourses[group.classId];
        for (const Id& courseId : group.courseIds) {
            if (!validId(courseId)) return invalid("invalid class course ID");
            if (!courseIds.count(courseId)) return missing("class course does not exist");
            if (!courses.insert(courseId).second) return duplicate("duplicate class course");
        }
    }
    for (const Student& student : state.students) {
        if (!validId(student.studentId) || !validId(student.classId) || student.name.empty() ||
            !validText(student.name) || !validText(student.gender) || !validText(student.gradeLevel) ||
            !validText(student.contact))
            return invalid("invalid student fields");
        if (!classCourses.count(student.classId)) return missing("student class does not exist");
        if (!studentClasses.insert(std::make_pair(student.studentId, student.classId)).second)
            return duplicate("duplicate student ID");
    }
    std::set<std::pair<Id, Id> > gradeKeys;  // 同一学生的同一门课程只能有一条成绩。
    for (const GradeRecord& grade : state.grades) {
        if (!validId(grade.studentId) || !validId(grade.courseId) || !validId(grade.updatedBy) ||
            !validTimestamp(grade.updatedAt) || grade.scoreHundredths < 0 || grade.scoreHundredths > 10000)
            return invalid("invalid grade fields");
        const auto student = studentClasses.find(grade.studentId);
        if (student == studentClasses.end() || !classCourses.at(student->second).count(grade.courseId))
            return missing("grade must match a student and one of their class courses");
        if (!gradeKeys.insert(std::make_pair(grade.studentId, grade.courseId)).second)
            return duplicate("duplicate student/course grade");
    }
    const Status accounts = validateAccounts(state);
    if (!accounts.ok()) return accounts;
    for (const AccountRecord& record : state.accounts)
        if (!validPasswordRecord(record.password)) return invalid("invalid password record");
    return Status::success();
}

bool validAuditEvent(const AuditEvent& event) {
    const bool validActor = event.actorKnown
        ? validId(event.actorAccountId) && validUsername(event.actorUsername) && validRole(event.actorRole)
        : event.actorAccountId.empty() && event.actorUsername.empty();
    return validActor && !event.action.empty() && validText(event.action) &&
        validText(event.target) && validText(event.detail);
}

} }
