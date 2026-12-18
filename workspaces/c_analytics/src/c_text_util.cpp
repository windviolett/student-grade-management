#include "sgm/analysis/detail/c_text_util.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <locale>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace sgm {
namespace analysis {
namespace detail {
namespace {

#ifdef _WIN32
std::wstring widePath(const std::string& path) {
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (length < 2) return {};
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, &result[0], length)) {
        return {};
    }
    result.pop_back();
    return result;
}

bool nameOccupied(DWORD error) {
    return error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS;
}
#endif

bool makeOneDirectory(const std::string& path) {
#ifdef _WIN32
    const std::wstring wide = widePath(path);
    if (wide.empty()) return false;
    if (CreateDirectoryW(wide.c_str(), nullptr)) return true;
    const DWORD attributes = GetFileAttributesW(wide.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
    if (mkdir(path.c_str(), 0755) == 0) return true;
    struct stat info;
    return errno == EEXIST && stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
}

bool makeDirectories(const std::string& path) {
    if (makeOneDirectory(path)) return true;
#ifdef _WIN32
    const std::size_t separator = path.find_last_of("/\\");
#else
    const std::size_t separator = path.find_last_of('/');
#endif
    if (separator == std::string::npos || separator == 0) return false;

    std::size_t parentLength = separator;
#ifdef _WIN32
    if (separator == 2 && path[1] == ':') {
        parentLength = 3;
    }
#endif
    return parentLength < path.size() && makeDirectories(path.substr(0, parentLength)) &&
           makeOneDirectory(path);
}

}

std::string formatFixed(double value, int precision) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed << std::setprecision(precision) << value;
    return stream.str();
}
// 用整数拆出整分和小数部分，保证百分之一分能准确还原成两位小数。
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

std::string bandLabel(const ScoreBand& band) {
    return "[" + std::to_string(band.lowerHundredths / 100) + "," +
           std::to_string(band.upperHundredths / 100) + (band.includeUpper ? "]" : ")");
}
// 转义文本中的分隔符，让姓名或备注中的特殊字符不会改变表格布局。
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
// 图表标签按 XML 规则转义，课程名里的尖括号等字符仍作为文字显示。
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
    const std::time_t beijing = std::time(nullptr) + 8 * 60 * 60;
    std::tm time = std::tm();
#ifdef _WIN32
    const std::tm* converted = std::gmtime(&beijing);
    if (converted) time = *converted;
#else
    gmtime_r(&beijing, &time);
#endif

    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << (time.tm_year + 1900) << '-' << twoDigits(time.tm_mon + 1) << '-' << twoDigits(time.tm_mday)
           << 'T' << twoDigits(time.tm_hour) << ':' << twoDigits(time.tm_min) << ':' << twoDigits(time.tm_sec)
           << "+08:00";
    return stream.str();
}

std::string fileStamp(const std::string& timestamp) {
    return timestamp.substr(0, 4) + timestamp.substr(5, 2) + timestamp.substr(8, 2) + "_" +
           timestamp.substr(11, 2) + timestamp.substr(14, 2) + timestamp.substr(17, 2);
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
    if (path.empty() || path.find('\0') != std::string::npos) {
        error = "无效的输出目录";
        return false;
    }
    if (makeDirectories(path)) return true;
    error = "无法创建或访问输出目录 " + path;
    return false;
}

bool removeOutputFile(const std::string& path) {
#ifdef _WIN32
    return DeleteFileW(widePath(path).c_str()) != 0;
#else
    return unlink(path.c_str()) == 0;
#endif
}
// 创建新文件时独占目标名称，已有文件留给上层更换序号后重试。
FileWriteResult writeNewTextFile(const std::string& path, const std::string& content, std::string& error) {
    error.clear();
    const std::string temporary = path + ".tmp";
#ifdef _WIN32
    const std::wstring destination = widePath(path);
    const std::wstring pending = widePath(temporary);
    if (destination.empty() || pending.empty()) {
        error = "无效的输出路径 " + path;
        return FileWriteResult::Failed;
    }
    if (GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return FileWriteResult::Occupied;
    }
    const HANDLE file = CreateFileW(pending.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (nameOccupied(GetLastError())) return FileWriteResult::Occupied;
        error = "无法创建临时文件 " + temporary;
        return FileWriteResult::Failed;
    }
    std::size_t offset = 0;
    while (offset < content.size()) {
        const DWORD count = static_cast<DWORD>(std::min(content.size() - offset, std::size_t(65536)));
        DWORD written = 0;
        if (!WriteFile(file, content.data() + offset, count, &written, nullptr) || written == 0) break;
        offset += written;
    }
    const bool closed = CloseHandle(file) != 0;
    const bool complete = closed && offset == content.size();
#else
    struct stat info;
    if (lstat(path.c_str(), &info) == 0) return FileWriteResult::Occupied;
    const int file = open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (file < 0) {
        if (errno == EEXIST) return FileWriteResult::Occupied;
        error = "无法创建临时文件 " + temporary;
        return FileWriteResult::Failed;
    }
    bool complete = false;
    FILE* stream = fdopen(file, "wb");
    if (stream) {
        const bool written = std::fwrite(content.data(), 1, content.size(), stream) == content.size();
        const bool closed = std::fclose(stream) == 0;
        complete = written && closed;
    } else close(file);
#endif
    if (!complete) {
        error = "写入文件失败 " + path;
        if (!removeOutputFile(temporary)) error += "，临时文件仍在 " + temporary;
        return FileWriteResult::Failed;
    }

    // 同目录发布，目标名已被占用时保留原文件。
#ifdef _WIN32
    if (MoveFileW(pending.c_str(), destination.c_str())) return FileWriteResult::Saved;
    const bool published = false;
    const bool occupied = nameOccupied(GetLastError()) ||
                          GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES;
#else
    const bool published = link(temporary.c_str(), path.c_str()) == 0;
    const bool occupied = !published && errno == EEXIST;
#endif
    if (!removeOutputFile(temporary)) {
        error = "无法清理临时文件 " + temporary;
        if (published) error += "，已生成 " + path;
        return FileWriteResult::Failed;
    }
    if (published) return FileWriteResult::Saved;
    if (occupied) return FileWriteResult::Occupied;
    error = "无法保存报表 " + path;
    return FileWriteResult::Failed;
}
// 这里只处理文件名中的范围标识，报表正文仍显示原始编号。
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

}
}
}
