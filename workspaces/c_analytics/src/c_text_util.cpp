#include "sgm/analysis/detail/c_text_util.hpp"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace sgm {
namespace analysis {
namespace detail {
namespace {

bool makeOneDirectory(const std::string& path) {
#ifdef _WIN32
    const int status = _mkdir(path.c_str());
#else
    const int status = mkdir(path.c_str(), 0755);
#endif
    if (status == 0) {
        return true;
    }
    return errno == EEXIST;
}

std::tm localTime(std::time_t moment) {
    std::tm result;
    std::tm* converted = std::localtime(&moment);
    if (converted != 0) {
        result = *converted;
    } else {
        std::tm empty = std::tm();
        result = empty;
    }
    return result;
}

int utcOffsetSeconds(std::time_t moment) {
    std::tm local = localTime(moment);
    std::tm utc = std::tm();
    std::tm* converted = std::gmtime(&moment);
    if (converted != 0) {
        utc = *converted;
    }
    const std::time_t localAsLocal = std::mktime(&local);
    const std::time_t utcAsLocal = std::mktime(&utc);
    return static_cast<int>(std::difftime(localAsLocal, utcAsLocal));
}

}  // namespace

std::string formatFixed(double value, int precision) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(precision) << value;
    return stream.str();
}

std::string formatHundredths(int hundredths) {
    const bool negative = hundredths < 0;
    const int absolute = negative ? -hundredths : hundredths;
    std::ostringstream stream;
    if (negative) {
        stream << '-';
    }
    stream << (absolute / 100) << '.' << std::setw(2) << std::setfill('0') << (absolute % 100);
    return stream.str();
}

std::string escapeField(const std::string& field) {
    std::string result;
    result.reserve(field.size() + 8);
    for (std::size_t index = 0; index < field.size(); ++index) {
        const char character = field[index];
        switch (character) {
            case '\\': result += "\\\\"; break;
            case '\t': result += "\\t"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            default: result += character; break;
        }
    }
    return result;
}

std::string escapeXml(const std::string& text) {
    std::string result;
    result.reserve(text.size() + 8);
    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        switch (character) {
            case '&': result += "&amp;"; break;
            case '<': result += "&lt;"; break;
            case '>': result += "&gt;"; break;
            case '"': result += "&quot;"; break;
            case '\'': result += "&apos;"; break;
            default: result += character; break;
        }
    }
    return result;
}

std::string joinTabs(const std::vector<std::string>& fields) {
    std::string line;
    for (std::size_t index = 0; index < fields.size(); ++index) {
        if (index > 0) {
            line += '\t';
        }
        line += fields[index];
    }
    return line;
}

std::string twoDigits(int value) {
    std::ostringstream stream;
    stream << std::setw(2) << std::setfill('0') << value;
    return stream.str();
}

std::string nowTimestamp() {
    const std::time_t moment = std::time(0);
    const std::tm local = localTime(moment);

    std::ostringstream stream;
    stream << (local.tm_year + 1900) << '-' << twoDigits(local.tm_mon + 1) << '-' << twoDigits(local.tm_mday)
           << 'T' << twoDigits(local.tm_hour) << ':' << twoDigits(local.tm_min) << ':' << twoDigits(local.tm_sec);

    int offset = utcOffsetSeconds(moment);
    const char sign = offset < 0 ? '-' : '+';
    if (offset < 0) {
        offset = -offset;
    }
    stream << sign << twoDigits(offset / 3600) << ':' << twoDigits((offset % 3600) / 60);
    return stream.str();
}

std::string nowFileStamp() {
    const std::tm local = localTime(std::time(0));
    std::ostringstream stream;
    stream << (local.tm_year + 1900) << twoDigits(local.tm_mon + 1) << twoDigits(local.tm_mday) << '_'
           << twoDigits(local.tm_hour) << twoDigits(local.tm_min) << twoDigits(local.tm_sec);
    return stream.str();
}

std::string roleName(Role role) {
    switch (role) {
        case Role::Student: return "STUDENT";
        case Role::Teacher: return "TEACHER";
        case Role::Admin: return "ADMIN";
    }
    return "UNKNOWN";
}

std::string errorCodeName(ErrorCode code) {
    switch (code) {
        case ErrorCode::Ok: return "Ok";
        case ErrorCode::NotImplemented: return "NotImplemented";
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::Unauthenticated: return "Unauthenticated";
        case ErrorCode::PermissionDenied: return "PermissionDenied";
        case ErrorCode::PasswordChangeRequired: return "PasswordChangeRequired";
        case ErrorCode::NotFound: return "NotFound";
        case ErrorCode::AlreadyExists: return "AlreadyExists";
        case ErrorCode::Conflict: return "Conflict";
        case ErrorCode::InUse: return "InUse";
        case ErrorCode::IoError: return "IoError";
        case ErrorCode::FormatError: return "FormatError";
        case ErrorCode::AuditUnavailable: return "AuditUnavailable";
    }
    return "Unknown";
}

std::string joinPath(const std::string& directory, const std::string& name) {
    if (directory.empty()) {
        return name;
    }
    const char last = directory[directory.size() - 1];
    if (last == '/' || last == '\\') {
        return directory + name;
    }
    return directory + "/" + name;
}

bool ensureDirectory(const std::string& path, std::string& error) {
    error.clear();
    if (path.empty()) {
        error = "目录为空";
        return false;
    }

    std::string current;
    std::size_t index = 0;
    if (path.size() >= 2 && path[1] == ':') {
        current = path.substr(0, 2);
        index = 2;
    } else if (path[0] == '/' || path[0] == '\\') {
        current = path.substr(0, 1);
        index = 1;
    }

    while (index <= path.size()) {
        std::size_t end = index;
        while (end < path.size() && path[end] != '/' && path[end] != '\\') {
            ++end;
        }
        const std::string part = path.substr(index, end - index);
        if (!part.empty() && part != ".") {
            if (!current.empty()) {
                const char last = current[current.size() - 1];
                if (last != '/' && last != '\\') {
                    current += '/';
                }
            }
            current += part;
            if (!makeOneDirectory(current)) {
                error = "无法创建目录：" + current;
                return false;
            }
        }
        if (end >= path.size()) {
            break;
        }
        index = end + 1;
    }
    return true;
}

bool fileExists(const std::string& path) {
    std::ifstream probe(path.c_str(), std::ios::in | std::ios::binary);
    return probe.good();
}

bool writeTextFile(const std::string& path, const std::string& content, std::string& error) {
    error.clear();
    std::ofstream file(path.c_str(), std::ios::out | std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "无法写入文件：" + path;
        return false;
    }
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    file.close();
    if (!file) {
        error = "写入文件失败：" + path;
        return false;
    }
    return true;
}

std::string sanitizeFileToken(const std::string& token) {
    std::string result;
    result.reserve(token.size());
    for (std::size_t index = 0; index < token.size(); ++index) {
        const char character = token[index];
        const bool allowed = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
                             (character >= '0' && character <= '9') || character == '_' || character == '-';
        result += allowed ? character : '_';
    }
    if (result.empty()) {
        result = "NA";
    }
    return result;
}

}  // namespace detail
}  // namespace analysis
}  // namespace sgm
