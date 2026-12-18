#include "state_codec.hpp"
#include "model_rules.hpp"
#include "password_hasher.hpp"
#include <initializer_list>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <set>
#include <sstream>

namespace sgm { namespace foundation {
namespace {

const std::pair<Role, const char*> roles[] = {
    {Role::Student, "STUDENT"}, {Role::Teacher, "TEACHER"}, {Role::Admin, "ADMIN"}
};

const std::pair<ErrorCode, const char*> errors[] = {
    {ErrorCode::Ok, "Ok"}, {ErrorCode::NotImplemented, "NotImplemented"},
    {ErrorCode::InvalidArgument, "InvalidArgument"}, {ErrorCode::Unauthenticated, "Unauthenticated"},
    {ErrorCode::PermissionDenied, "PermissionDenied"}, {ErrorCode::PasswordChangeRequired, "PasswordChangeRequired"},
    {ErrorCode::NotFound, "NotFound"}, {ErrorCode::AlreadyExists, "AlreadyExists"},
    {ErrorCode::Conflict, "Conflict"}, {ErrorCode::InUse, "InUse"},
    {ErrorCode::IoError, "IoError"}, {ErrorCode::FormatError, "FormatError"},
    {ErrorCode::AuditUnavailable, "AuditUnavailable"}
};
// 枚举按约定名称读写，调整枚举声明顺序不会改变文件中已有值的含义。
template <typename Enum, std::size_t Size>
const char* enumName(const std::pair<Enum, const char*> (&names)[Size], Enum value) {
    for (const auto& entry : names)
        if (entry.first == value) return entry.second;
    return nullptr;
}

template <typename Enum, std::size_t Size>
bool readEnum(const std::pair<Enum, const char*> (&names)[Size], const std::string& text, Enum& value) {
    for (const auto& entry : names) {
        if (entry.second == text) {
            value = entry.first;
            return true;
        }
    }
    return false;
}
// 逐位解析无符号整数，在乘十和加上下一位之前先检查是否溢出。
bool readInteger(const std::string& text, std::uint64_t& number) {
    if (text.empty()) return false;
    number = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const unsigned digit = c - '0';
        if (number > (std::numeric_limits<std::uint64_t>::max() - digit) / 10)
            return false;
        number = number * 10 + digit;
    }
    return true;
}

bool readFlag(const std::string& text, bool& value) {
    value = text == "1";
    return value || text == "0";
}

bool readCredits(const std::string& text, double& value) {
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    return (input >> std::noskipws >> value) && input.eof() && value > 0.0;
}
// 固定小数点格式并保留足够的有效位，使学分写回再读取后保持原值。
std::string writeCredits(double credits) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10) << credits;
    return output.str();
}

void trimCarriageReturn(std::string& line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
}

typedef std::vector<std::string> Fields;
// 只有未转义的制表符才分隔字段，字段中的转义字符在此还原。
bool splitFields(const std::string& line, Fields& fields) {
    fields.emplace_back();
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '\t') {
            fields.emplace_back();
        } else if (c == '\\') {
            if (++i == line.size()) return false;
            switch (line[i]) {
                case '\\': fields.back() += '\\'; break;
                case 't': fields.back() += '\t'; break;
                case 'n': fields.back() += '\n'; break;
                case 'r': fields.back() += '\r'; break;
                default: return false;
            }
        } else {
            if (c == '\r') return false;
            fields.back() += c;
        }
    }
    for (const auto& field : fields)
        if (!validText(field)) return false;
    return true;
}
// 与 splitFields 配对，字段中的特殊字符不能被当成分隔符。
void writeRow(std::ostream& output, std::initializer_list<std::string> fields) {
    bool first = true;
    for (const auto& field : fields) {
        if (!first) output << '\t';
        first = false;
        for (char c : field) {
            switch (c) {
                case '\\': output << "\\\\"; break;
                case '\t': output << "\\t"; break;
                case '\n': output << "\\n"; break;
                case '\r': output << "\\r"; break;
                default: output << c; break;
            }
        }
    }
    output << '\n';
}

typedef std::map<Id, std::map<std::uint64_t, Id> > ClassCourseOrder;
// 账号行同时包含公开资料和密码校验字段，读入时分别保存。
bool readAccount(const Fields& row, AccountRecord& record) {
    if (row.size() != 12) return false;
    auto& info = record.info;
    auto& password = record.password;
    info.accountId = row[1];
    info.username = row[2];
    info.studentId = row[6];
    info.teacherId = row[7];
    password.algorithm = row[8];
    password.salt = row[10];
    password.digest = row[11];
    std::uint64_t factor;
    if (!validId(info.accountId) || !validUsername(info.username) ||
        !readEnum(roles, row[3], info.role) || !readFlag(row[4], info.enabled) ||
        !readFlag(row[5], info.mustChangePassword) ||
        !readInteger(row[9], factor) || factor > std::numeric_limits<std::uint32_t>::max())
        return false;
    password.workFactor = static_cast<std::uint32_t>(factor);
    return validPasswordRecord(password);
}

bool readAudit(const Fields& row, AuditRecord& record) {
    if (row.size() != 11) return false;
    record.logId = row[1];
    record.occurredAt = row[2];
    auto& event = record.event;
    if (!readFlag(row[3], event.actorKnown) || !readEnum(errors, row[10], event.outcome)) return false;
    if (event.actorKnown ? !readEnum(roles, row[6], event.actorRole) : row[6] != "UNKNOWN")
        return false;
    event.actorAccountId = row[4];
    event.actorUsername = row[5];
    event.action = row[7];
    event.target = row[8];
    event.detail = row[9];
    return validId(record.logId) && validTimestamp(record.occurredAt) && validAuditEvent(event);
}
// 按行首标记分派记录，先收集班级的课程顺序，等班级全部读完再关联。
bool readRecord(const Fields& row, StateFile& state, ClassCourseOrder& courseOrder, std::set<Id>& logIds) {
    const std::string& tag = row.front();
    auto& data = state.data;
    if (tag == "TEACHER" && row.size() == 4) {
        if (!validId(row[1]) || row[2].empty()) return false;
        data.teachers.push_back(Teacher{row[1], row[2], row[3]});
    } else if (tag == "COURSE" && row.size() == 4) {
        Course course;
        course.courseId = row[1];
        course.name = row[2];
        if (!validId(course.courseId) || course.name.empty() || !readCredits(row[3], course.credits))
            return false;
        data.courses.push_back(course);
    } else if (tag == "CLASS" && row.size() == 4) {
        if (!validId(row[1]) || row[2].empty() || !validId(row[3])) return false;
        data.classes.push_back(ClassInfo{row[1], row[2], row[3], {}});
    } else if (tag == "CLASS_COURSE" && row.size() == 4) {
        std::uint64_t position;
        if (!validId(row[1]) || !validId(row[2]) || !readInteger(row[3], position)) return false;
        return courseOrder[row[1]].emplace(position, row[2]).second;
    } else if (tag == "STUDENT" && row.size() == 7) {
        if (!validId(row[1]) || row[2].empty() || !validId(row[5])) return false;
        data.students.push_back(Student{row[1], row[2], row[3], row[4], row[5], row[6]});
    } else if (tag == "ACCOUNT") {
        AccountRecord record;
        if (!readAccount(row, record)) return false;
        data.accounts.push_back(std::move(record));
    } else if (tag == "GRADE" && row.size() == 6) {
        std::uint64_t score;
        if (!validId(row[1]) || !validId(row[2]) || !readInteger(row[3], score) || score > 10000 ||
            !validTimestamp(row[4]) || !validId(row[5]))
            return false;
        GradeRecord grade;
        grade.studentId = row[1];
        grade.courseId = row[2];
        grade.scoreHundredths = static_cast<int>(score);
        grade.updatedAt = row[4];
        grade.updatedBy = row[5];
        data.grades.push_back(grade);
    } else if (tag == "AUDIT") {
        AuditRecord record;
        if (!readAudit(row, record) || !logIds.insert(record.logId).second) return false;
        state.audit.push_back(std::move(record));
    } else {
        return false;
    }
    return true;
}

Result<StateFile> badLine(std::size_t line, const std::string& reason) {
    return Result<StateFile>::failure(ErrorCode::FormatError, "line " + std::to_string(line) + ": " + reason);
}

}

const char* roleName(Role role) { return enumName(roles, role); }
const char* errorName(ErrorCode code) { return enumName(errors, code); }
// 先核对文件标识和版本，再将各行读到一份独立的状态中。
Result<StateFile> decodeState(const std::string& bytes) {
    std::istringstream input(bytes);
    std::string line;
    if (!std::getline(input, line)) return badLine(1, "missing SGM_STATE header");
    trimCarriageReturn(line);
    if (line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
    if (line != "SGM_STATE\t1") return badLine(1, "invalid state type or schema version");

    StateFile state;
    Fields meta;
    if (!std::getline(input, line)) return badLine(2, "missing META revision");
    trimCarriageReturn(line);
    if (!splitFields(line, meta) || meta.size() != 2 || meta[0] != "META" ||
        !readInteger(meta[1], state.data.revision))
        return badLine(2, "invalid META revision");
    // 按文件实际行号报告格式错误，方便定位损坏的记录。
    std::size_t lineNumber = 2;
    ClassCourseOrder courseOrder;
    std::set<Id> logIds;
    while (std::getline(input, line)) {
        ++lineNumber;
        trimCarriageReturn(line);
        if (line.empty() && input.peek() == std::char_traits<char>::eof()) break;
        Fields row;
        if (!splitFields(line, row) || !readRecord(row, state, courseOrder, logIds))
            return badLine(lineNumber, "invalid state record");
    }
    // 每班的课程序号从零连续排列，缺号或指向未知班级都不能接受。
    for (auto& group : state.data.classes) {
        auto order = courseOrder.find(group.classId);
        if (order == courseOrder.end()) continue;
        std::uint64_t expected = 0;
        for (const auto& placement : order->second) {
            if (placement.first != expected++)
                return Result<StateFile>::failure(ErrorCode::FormatError, "non-contiguous CLASS_COURSE sequence");
            group.courseIds.push_back(placement.second);
        }
        courseOrder.erase(order);
    }
    if (!courseOrder.empty())
        return Result<StateFile>::failure(ErrorCode::FormatError, "CLASS_COURSE references unknown class");
    const Status status = validateState(state.data);
    if (!status.ok()) return Result<StateFile>::failure(ErrorCode::FormatError, status.message);
    return Result<StateFile>::success(std::move(state));
}
// 按固定顺序写出各类记录，课程在班内的位置单独保存。
std::string encodeState(const StateFile& state) {
    std::ostringstream output;
    const DatabaseState& data = state.data;
    writeRow(output, {"SGM_STATE", "1"});
    writeRow(output, {"META", std::to_string(data.revision)});
    for (const auto& teacher : data.teachers)
        writeRow(output, {"TEACHER", teacher.teacherId, teacher.name, teacher.contact});
    for (const auto& course : data.courses)
        writeRow(output, {"COURSE", course.courseId, course.name, writeCredits(course.credits)});
    for (const auto& group : data.classes) {
        writeRow(output, {"CLASS", group.classId, group.name, group.teacherId});
        for (std::size_t i = 0; i < group.courseIds.size(); ++i)
            writeRow(output, {"CLASS_COURSE", group.classId, group.courseIds[i], std::to_string(i)});
    }
    for (const auto& student : data.students)
        writeRow(output, {"STUDENT", student.studentId, student.name, student.gender,
                          student.gradeLevel, student.classId, student.contact});
    for (const auto& record : data.accounts) {
        const auto& info = record.info;
        const auto& password = record.password;
        writeRow(output, {"ACCOUNT", info.accountId, info.username, roleName(info.role),
            info.enabled ? "1" : "0", info.mustChangePassword ? "1" : "0", info.studentId, info.teacherId,
            password.algorithm, std::to_string(password.workFactor), password.salt, password.digest});
    }
    for (const auto& grade : data.grades)
        writeRow(output, {"GRADE", grade.studentId, grade.courseId, std::to_string(grade.scoreHundredths),
            grade.updatedAt, grade.updatedBy});
    for (const auto& record : state.audit) {
        const auto& event = record.event;
        writeRow(output, {"AUDIT", record.logId, record.occurredAt, event.actorKnown ? "1" : "0",
            event.actorAccountId, event.actorUsername, event.actorKnown ? roleName(event.actorRole) : "UNKNOWN",
            event.action, event.target, event.detail, errorName(event.outcome)});
    }
    return output.str();
}

} }
