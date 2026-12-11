#ifndef SGM_APP_DATA_DIRECTORY_LOCK_HPP
#define SGM_APP_DATA_DIRECTORY_LOCK_HPP

#include "../src/file_io.hpp"

#ifdef __linux__
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace sgm { namespace foundation {

class DataDirectoryLock {
public:
    DataDirectoryLock() = default;
    DataDirectoryLock(const DataDirectoryLock&) = delete;
    DataDirectoryLock& operator=(const DataDirectoryLock&) = delete;

    ~DataDirectoryLock() {
#ifdef __linux__
        if (descriptor_ != -1) ::close(descriptor_);
#endif
    }

    Status acquire(const std::string& directory) {
#ifdef __linux__
        const Status ready = ensureDirectory(directory);
        if (!ready.ok()) return ready;
        const int descriptor = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (descriptor < 0) return Status::failure(ErrorCode::IoError, "无法打开数据目录。");
        if (::flock(descriptor, LOCK_EX | LOCK_NB) != 0) {
            const bool busy = errno == EWOULDBLOCK || errno == EAGAIN;
            ::close(descriptor);
            return busy ? Status::failure(ErrorCode::Conflict, "数据目录已在另一个程序窗口中打开。")
                        : Status::failure(ErrorCode::IoError, "无法锁定数据目录。");
        }
        descriptor_ = descriptor;
#else
        (void)directory;
#endif
        return Status::success();
    }

private:
#ifdef __linux__
    int descriptor_ = -1;
#endif
};

} }
#endif
