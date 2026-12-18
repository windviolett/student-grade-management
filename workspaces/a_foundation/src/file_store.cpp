#include "file_store.hpp"
#include "file_io.hpp"
#include "model_rules.hpp"
#include "password_hasher.hpp"
#include <algorithm>
#include <limits>
#include <set>

namespace sgm { namespace foundation {
namespace {

Status missingState() {
    return Status::failure(ErrorCode::NotFound, "initialize the administrator first");
}

Status auditUnavailable() {
    return Status::failure(ErrorCode::AuditUnavailable, "could not persist the audit event");
}
// 正式文件与备份共用解码规则，损坏的数据不能直接进入内存。
Result<StateFile> readStateFile(const std::string& path) {
    const auto text = readFile(path);
    if (!text.ok()) return Result<StateFile>::failure(text.status.code, text.status.message);
    return decodeState(text.value);
}

}

FileStore::FileStore(const std::string& directory)
    : directory_(directory), path_(joinPath(directory, "state.txt")) {}

Status FileStore::load() {
    const auto directory = inspectPath(directory_);
    if (!directory.ok()) return directory.status;
    if (directory.value != PathKind::Missing && directory.value != PathKind::Directory)
        return Status::failure(ErrorCode::IoError, "data directory must be a directory");
    // 遗留的临时文件表示上次保存可能中断，先报告异常，防止误建空库。
    const auto pending = inspectPath(path_ + ".tmp");
    if (!pending.ok()) return pending.status;
    if (pending.value != PathKind::Missing)
        return Status::failure(ErrorCode::IoError,
            "state.txt.tmp exists; check the live file and recover the pending state before opening");
    const auto live = inspectPath(path_);
    if (!live.ok()) return live.status;
    if (live.value == PathKind::Missing) return Status::success();
    auto loaded = readStateFile(path_);
    if (!loaded.ok()) return loaded.status;

    current_ = std::move(loaded.value);
    initialized_ = true;
    return Status::success();
}
// 将首位管理员和初始化日志作为第一份完整状态写入。
Status FileStore::initialize(const AccountRecord& admin, const AuditEvent& event) {
    if (initialized_)
        return Status::failure(ErrorCode::Conflict, "administrator is already initialized");
    const Status directory = ensureDirectory(directory_);
    if (!directory.ok()) return directory;
    StateFile next;
    next.data.accounts.push_back(admin);
    return persist(std::move(next), {event});
}
// 只复制业务数据供调用方编辑，历史日志由存储层维护。
Result<DatabaseState> FileStore::snapshot() const {
    if (!initialized_) {
        const Status status = missingState();
        return Result<DatabaseState>::failure(status.code, status.message);
    }
    return Result<DatabaseState>::success(current_.data);
}
// 旧快照不能覆盖新版本。调用方遇到版本冲突时需要重新读取数据。
Status FileStore::commit(std::uint64_t expectedRevision, const DatabaseState& nextState,
                         const std::vector<AuditEvent>& events) {
    if (!initialized_) return missingState();
    if (expectedRevision != current_.data.revision)
        return Status::failure(ErrorCode::Conflict, "state revision has changed");
    if (events.empty())
        return Status::failure(ErrorCode::InvalidArgument, "write requires at least one audit event");
    StateFile next;
    next.data = nextState;
    next.data.revision = expectedRevision;
    next.audit = current_.audit;
    return persist(std::move(next), events);
}
// 单独写日志也会推进版本号，之前取出的业务快照随之过期。
Status FileStore::record(const AuditEvent& event) {
    if (!initialized_) return auditUnavailable();
    return persist(current_, {event}).ok() ? Status::success() : auditUnavailable();
}
// 保留业务数据，新的日志列表只记录这次清空操作。
Status FileStore::clearAudit(const AuditEvent& event) {
    if (!initialized_) return missingState();
    StateFile next;
    next.data = current_.data;
    return persist(std::move(next), {event});
}

Status FileStore::addAudit(StateFile& next, const std::vector<AuditEvent>& events) const {
    const std::string time = currentTimestamp();
    if (!validTimestamp(time)) return auditUnavailable();
    std::set<Id> ids;
    for (const auto& record : next.audit) ids.insert(record.logId);
    // 从操作发生时的账号资料补全角色和用户名，同一批事件共用时间戳。
    for (const auto& event : events) {
        AuditRecord record;
        record.occurredAt = time;
        record.event = event;
        if (record.event.actorKnown) {
            const DatabaseState& actors = initialized_ ? current_.data : next.data;
            const AccountRecord* actor = findAccountRecord(actors, event.actorAccountId);
            if (actor) {
                record.event.actorUsername = actor->info.username;
                record.event.actorRole = actor->info.role;
            }
        }
        if (!validAuditEvent(record.event) || !errorName(record.event.outcome))
            return auditUnavailable();
        const auto id = secureRandomHex(16);
        if (!id.ok() || !ids.insert(id.value).second) return auditUnavailable();
        record.logId = id.value;
        next.audit.push_back(std::move(record));
    }
    return Status::success();
}
// 在传入的副本上检查状态、补写日志并增加版本号。
Status FileStore::persist(StateFile next, const std::vector<AuditEvent>& events) {
    const auto live = inspectPath(path_);
    if (!live.ok()) return live.status;
    if (!initialized_ && live.value != PathKind::Missing)
        return Status::failure(ErrorCode::Conflict, "state file already exists");
    if (initialized_ && live.value != PathKind::File)
        return Status::failure(ErrorCode::IoError, "live state file is unavailable");
    if (next.data.revision == std::numeric_limits<std::uint64_t>::max())
        return Status::failure(ErrorCode::Conflict, "state revision cannot advance");
    const Status valid = validateState(next.data);
    if (!valid.ok()) return valid;
    const Status logged = addAudit(next, events);
    if (!logged.ok()) return logged;
    ++next.data.revision;
    // 文件替换成功后才切换内存状态，写入失败时仍可读到原数据。
    const Status installed = installFile(path_, encodeState(next), initialized_);
    if (!installed.ok()) return installed;
    current_ = std::move(next);
    initialized_ = true;
    return Status::success();
}
// 备份包含业务数据和已有日志，使用独立文件名保存。
Result<BackupReceipt> FileStore::saveBackup(const std::string& directory, const std::string& prefix) const {
    const Status ready = ensureDirectory(directory);
    if (!ready.ok()) return Result<BackupReceipt>::failure(ready.code, ready.message);
    const auto suffix = secureRandomHex(8);
    if (!suffix.ok()) return Result<BackupReceipt>::failure(suffix.status.code, suffix.status.message);
    BackupReceipt backup;
    backup.sourceRevision = current_.data.revision;
    backup.filePath = joinPath(directory,
        prefix + "-r" + std::to_string(backup.sourceRevision) + "-" + suffix.value + ".txt");
    const Status saved = installFile(backup.filePath, encodeState(current_), false);
    if (!saved.ok()) return Result<BackupReceipt>::failure(saved.code, saved.message);
    return Result<BackupReceipt>::success(std::move(backup));
}

Result<StateFile> FileStore::loadBackup(const std::string& path) {
    return readStateFile(path);
}
// 在当前版本与备份版本中取较大值，保存时再递增，防止恢复后旧快照重新生效。
Status FileStore::saveRestored(StateFile restored, const AuditEvent& event) {
    restored.data.revision = std::max(current_.data.revision, restored.data.revision);
    return persist(std::move(restored), {event});
}

std::string FileStore::recoveryDirectory() const {
    return joinPath(directory_, "backups");
}

} }
