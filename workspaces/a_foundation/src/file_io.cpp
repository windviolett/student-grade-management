#include "file_io.hpp"
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace sgm { namespace foundation {
namespace {

#ifdef _WIN32
const char pathSeparators[] = "/\\";

std::wstring nativePath(const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (!count) return {};
    std::wstring wide(static_cast<std::size_t>(count), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, &wide[0], count))
        return {};
    wide.resize(static_cast<std::size_t>(count - 1));

    const DWORD capacity = GetFullPathNameW(wide.c_str(), 0, nullptr, nullptr);
    if (!capacity) return {};
    std::wstring absolute(capacity, L'\0');
    const DWORD length = GetFullPathNameW(wide.c_str(), capacity, &absolute[0], nullptr);
    if (!length || length >= capacity) return {};
    absolute.resize(length);
    // 在 Windows 上创建目录时还要为子文件名预留路径长度。
    if (absolute.size() < MAX_PATH - 12 || absolute.compare(0, 4, L"\\\\?\\") == 0)
        return absolute;
    if (absolute.compare(0, 2, L"\\\\") == 0)
        return L"\\\\?\\UNC\\" + absolute.substr(2);
    return L"\\\\?\\" + absolute;
}

bool makeDirectory(const std::string& path) {
    return CreateDirectoryW(nativePath(path).c_str(), nullptr) != 0;
}

bool publishFile(const std::string& temp, const std::string& path, bool replace) {
    const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    return MoveFileExW(nativePath(temp).c_str(), nativePath(path).c_str(), flags) != 0;
}
#else
const char pathSeparators[] = "/";

bool makeDirectory(const std::string& path) {
    return ::mkdir(path.c_str(), 0700) == 0;
}

bool publishFile(const std::string& temp, const std::string& path, bool replace) {
    if (replace) return std::rename(temp.c_str(), path.c_str()) == 0;
    // 用硬链接发布新文件，目标已存在时保留原文件并返回失败。
    if (::link(temp.c_str(), path.c_str()) != 0) return false;
    std::remove(temp.c_str());
    return true;
}
#endif

Status fileError(const char* message) {
    return Status::failure(ErrorCode::IoError, message);
}

std::string parentPath(const std::string& path) {
    const auto end = path.find_last_not_of(pathSeparators);
    const auto separator = path.find_last_of(pathSeparators, end);
    if (separator == std::string::npos) return ".";
    std::size_t length = separator;
    if (separator == 0) length = 1;
#ifdef _WIN32
    if (separator == 2 && path[1] == ':') length = 3;
#endif
    return path.substr(0, length);
}
// 排他创建临时文件，避免覆盖上一次中断写入留下的内容。
Status writeNewFile(const std::string& path, const std::string& bytes) {
#ifdef _WIN32
    const int fd = _wopen(nativePath(path).c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY,
                          _S_IREAD | _S_IWRITE);
#else
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
#endif
    if (fd < 0) return fileError("cannot create temporary file; check the directory for a pending .tmp file");
#ifdef _WIN32
    std::FILE* stream = _fdopen(fd, "wb");
#else
    std::FILE* stream = ::fdopen(fd, "wb");
#endif
    if (!stream) {
#ifdef _WIN32
        _close(fd);
#else
        ::close(fd);
#endif
        removeFile(path);
        return fileError("cannot open temporary file for writing");
    }
    // 写入后还要检查缓冲区刷新和关闭结果，磁盘错误可能在这两步才出现。
    bool success = std::fwrite(bytes.data(), 1, bytes.size(), stream) == bytes.size() &&
        std::fflush(stream) == 0;
#ifdef _WIN32
    success = success && _commit(fd) == 0;
#else
    success = success && ::fsync(fd) == 0;
#endif
    if (std::fclose(stream) != 0) success = false;
    if (!success) {
        removeFile(path);
        return fileError("cannot flush temporary file");
    }
    return Status::success();
}

}
// 区分路径不存在、文件类型不符和无法访问，只有确实缺失时才能初始化。
Result<PathKind> inspectPath(const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos)
        return Result<PathKind>::failure(ErrorCode::InvalidArgument, "empty or invalid file path");
#ifdef _WIN32
    const auto wide = nativePath(path);
    if (wide.empty()) return Result<PathKind>::failure(ErrorCode::InvalidArgument, "invalid UTF-8 file path");
    const DWORD attributes = GetFileAttributesW(wide.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            return Result<PathKind>::success(PathKind::Missing);
        return Result<PathKind>::failure(ErrorCode::IoError, "cannot inspect file or directory");
    }
    if (attributes & FILE_ATTRIBUTE_DIRECTORY)
        return Result<PathKind>::success(PathKind::Directory);
    return Result<PathKind>::success(attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)
        ? PathKind::Other : PathKind::File);
#else
    struct stat info;
    if (::lstat(path.c_str(), &info) != 0) {
        if (errno == ENOENT) return Result<PathKind>::success(PathKind::Missing);
        return Result<PathKind>::failure(ErrorCode::IoError, "cannot inspect file or directory");
    }
    if (S_ISDIR(info.st_mode)) return Result<PathKind>::success(PathKind::Directory);
    return Result<PathKind>::success(S_ISREG(info.st_mode) ? PathKind::File : PathKind::Other);
#endif
}

Status ensureDirectory(const std::string& path) {
    const auto existing = inspectPath(path);
    if (!existing.ok()) return existing.status;
    if (existing.value == PathKind::Directory) return Status::success();
    if (existing.value != PathKind::Missing) return fileError("output path is not a directory");
    const std::string parent = parentPath(path);
    if (parent == path) return fileError("cannot find parent directory");
    const Status parentStatus = ensureDirectory(parent);
    if (!parentStatus.ok()) return parentStatus;
    if (makeDirectory(path)) return Status::success();
    const auto created = inspectPath(path);
    if (created.ok() && created.value == PathKind::Directory) return Status::success();
    return fileError("cannot create directory");
}

std::string joinPath(const std::string& directory, const std::string& name) {
    if (directory.empty() || directory.find_last_of(pathSeparators) == directory.size() - 1)
        return directory + name;
    return directory + '/' + name;
}

Result<std::string> readFile(const std::string& path) {
    const auto kind = inspectPath(path);
    if (!kind.ok()) return Result<std::string>::failure(kind.status.code, kind.status.message);
    if (kind.value != PathKind::File)
        return Result<std::string>::failure(ErrorCode::IoError, "expected a readable regular file");
#ifdef _WIN32
    std::FILE* stream = _wfopen(nativePath(path).c_str(), L"rb");
#else
    std::FILE* stream = std::fopen(path.c_str(), "rb");
#endif
    if (!stream) return Result<std::string>::failure(ErrorCode::IoError, "cannot open file");
    const std::unique_ptr<std::FILE, decltype(&std::fclose)> input(stream, &std::fclose);
    std::string bytes;
    char buffer[8192];
    std::size_t count;
    while ((count = std::fread(buffer, 1, sizeof(buffer), stream)) != 0)
        bytes.append(buffer, count);
    if (std::ferror(stream))
        return Result<std::string>::failure(ErrorCode::IoError, "cannot read entire file");
    return Result<std::string>::success(std::move(bytes));
}

Status removeFile(const std::string& path) {
#ifdef _WIN32
    const bool removed = DeleteFileW(nativePath(path).c_str()) != 0;
#else
    const bool removed = ::unlink(path.c_str()) == 0;
#endif
    return removed ? Status::success() : fileError("cannot remove file");
}
// 先写入同目录的临时文件，逐字节回读一致后再替换目标。
Status installFile(const std::string& path, const std::string& bytes, bool replace) {
    const std::string temp = path + ".tmp";
    const Status written = writeNewFile(temp, bytes);
    if (!written.ok()) return written;
    const auto copy = readFile(temp);
    if (copy.ok() && copy.value == bytes && publishFile(temp, path, replace))
        return Status::success();
    removeFile(temp);
    return fileError("cannot verify or publish temporary file");
}

} }
