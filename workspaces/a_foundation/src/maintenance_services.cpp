#include "maintenance_services.hpp"
#include "file_io.hpp"
#include "file_store.hpp"
#include "model_rules.hpp"
#include "session_registry.hpp"
#include <algorithm>
#include <limits>

namespace sgm { namespace foundation {
namespace {

bool matchesAudit(const AuditRecord& row, const AuditQuery& filter) {
    const auto& event = row.event;
    if ((!filter.actorAccountId.empty() && filter.actorAccountId != event.actorAccountId) ||
        (!filter.action.empty() && filter.action != event.action) ||
        (!filter.fromInclusive.empty() && row.occurredAt < filter.fromInclusive) ||
        (!filter.toExclusive.empty() && row.occurredAt >= filter.toExclusive))
        return false;
    const std::string& keyword = filter.keyword;
    return keyword.empty() || event.actorAccountId.find(keyword) != std::string::npos ||
        event.actorUsername.find(keyword) != std::string::npos || event.action.find(keyword) != std::string::npos ||
        event.target.find(keyword) != std::string::npos || event.detail.find(keyword) != std::string::npos;
}

bool validFilter(const AuditQuery& filter) {
    return (filter.fromInclusive.empty() || validTimestamp(filter.fromInclusive)) &&
        (filter.toExclusive.empty() || validTimestamp(filter.toExclusive)) &&
        (filter.fromInclusive.empty() || filter.toExclusive.empty() || filter.fromInclusive <= filter.toExclusive) &&
        validText(filter.action) && validText(filter.keyword);
}

std::vector<AuditRecord>::const_iterator startOfHistory(const std::vector<AuditRecord>& rows, const Id& id) {
    // An ID may be issued again after deletion. Restrict self-service history
    // to this account's lifetime, starting after its most recent creation.
    const std::string key = ',' + id + ',';
    const auto created = std::find_if(rows.rbegin(), rows.rend(), [&key](const AuditRecord& row) {
        return row.event.action == "account.create" && row.event.outcome == ErrorCode::Ok &&
            (',' + row.event.target + ',').find(key) != std::string::npos;
    });
    return created.base();
}

std::string fileName(const std::string& path) {
    const auto separator = path.find_last_of("/\\");
    return separator == std::string::npos ? path : path.substr(separator + 1);
}

} // namespace

MaintenanceServices::MaintenanceServices(FileStore& store, const IAccessControl& access, SessionRegistry& sessions)
    : store_(store), access_(access), sessions_(sessions) {}

Status MaintenanceServices::authorize(const SessionToken& token, Operation operation, const ResourceScope& scope,
                                      AuditEvent& event) const {
    const auto actor = access_.principal(token);
    if (!actor.ok()) return actor.status;
    event.actorKnown = true;
    event.actorAccountId = actor.value.accountId;
    event.actorRole = actor.value.role;
    // FileStore fills the username from the current account record.
    return access_.check(token, operation, scope);
}

Status MaintenanceServices::record(AuditEvent event, const Status& result) {
    event.outcome = result.code;
    if (event.detail.empty()) event.detail = result.ok() ? "operation completed" : "operation rejected";
    const Status logged = store_.record(event);
    return logged.ok() ? result : logged;
}

Result<std::vector<AuditRecord> > MaintenanceServices::query(const SessionToken& token, const AuditQuery& filter) {
    typedef Result<std::vector<AuditRecord> > QueryResult;
    AuditEvent event;
    event.action = "audit.query";
    event.target = "audit";
    const auto reject = [&](const Status& reason) -> QueryResult {
        const auto status = record(event, reason);
        return QueryResult::failure(status.code, status.message);
    };
    ResourceScope scope;
    scope.accountId = filter.actorAccountId;
    const Status permission = authorize(token, Operation::ReadAudit, scope, event);
    if (!permission.ok()) return reject(permission);
    if (!validFilter(filter))
        return reject(Status::failure(ErrorCode::InvalidArgument, "invalid audit time interval or filter text"));

    const auto& rows = store_.current().audit;
    const bool isAdmin = event.actorRole == Role::Admin;
    auto first = isAdmin ? rows.begin() : startOfHistory(rows, event.actorAccountId);
    std::vector<AuditRecord> found;
    for (; first != rows.end(); ++first) {
        const AuditEvent& row = first->event;
        if (!isAdmin && (!row.actorKnown || row.actorAccountId != event.actorAccountId ||
                         row.actorRole != event.actorRole))
            continue;
        if (event.actorRole == Role::Student && row.action != "auth.login") continue;
        if (matchesAudit(*first, filter)) found.push_back(*first);
    }
    event.detail = "matched " + std::to_string(found.size()) + " records";
    const Status logged = record(event, Status::success());
    if (!logged.ok()) return QueryResult::failure(logged.code, logged.message);
    return QueryResult::success(std::move(found));
}

Status MaintenanceServices::clear(const SessionToken& token) {
    AuditEvent event;
    event.action = "audit.clear";
    event.target = "audit";
    const Status permission = authorize(token, Operation::ClearAudit, ResourceScope(), event);
    if (!permission.ok()) return record(event, permission);

    event.detail = "cleared " + std::to_string(store_.current().audit.size()) + " records";
    const Status saved = store_.clearAudit(event);
    if (saved.ok()) return saved;
    event.detail.clear();
    return record(event, saved);
}

Result<BackupReceipt> MaintenanceServices::createBackup(const SessionToken& token, const std::string& outputDirectory) {
    AuditEvent event;
    event.action = "backup.create";
    event.target = "backup";
    const auto reject = [&](const Status& reason) -> Result<BackupReceipt> {
        const auto status = record(event, reason);
        return Result<BackupReceipt>::failure(status.code, status.message);
    };
    const Status permission = authorize(token, Operation::CreateBackup, ResourceScope(), event);
    if (!permission.ok()) return reject(permission);
    const auto backup = store_.saveBackup(outputDirectory, "backup");
    if (!backup.ok()) return reject(backup.status);

    event.target = fileName(backup.value.filePath);
    const Status logged = record(event, Status::success());
    if (logged.ok()) return backup;
    if (!removeFile(backup.value.filePath).ok())
        return Result<BackupReceipt>::failure(logged.code,
            "backup audit failed; backup file remains at " + backup.value.filePath);
    return Result<BackupReceipt>::failure(logged.code, logged.message);
}

Status MaintenanceServices::restoreBackup(const SessionToken& token, const std::string& backupPath) {
    AuditEvent event;
    event.action = "backup.restore";
    event.target = "backup";
    const Status permission = authorize(token, Operation::RestoreBackup, ResourceScope(), event);
    if (!permission.ok()) return record(event, permission);
    if (backupPath.empty())
        return record(event, Status::failure(ErrorCode::InvalidArgument, "backup path is required"));
    auto backup = FileStore::loadBackup(backupPath);
    if (!backup.ok()) return record(event, backup.status);
    if (backup.value.data.revision == std::numeric_limits<std::uint64_t>::max() ||
        store_.current().data.revision == std::numeric_limits<std::uint64_t>::max())
        return record(event, Status::failure(ErrorCode::Conflict, "restored revision cannot advance"));

    const auto saved = store_.saveBackup(store_.recoveryDirectory(), "before-restore");
    if (!saved.ok()) return record(event, saved.status);
    event.detail = "restored state; previous state saved as " + fileName(saved.value.filePath);
    const Status restored = store_.saveRestored(std::move(backup.value), event);
    if (!restored.ok()) {
        event.detail.clear();
        const Status logged = record(event, restored);
        return Status::failure(logged.code, "restore failed; previous state backup: " + saved.value.filePath +
            " (" + logged.message + ')');
    }
    sessions_.revokeAll();
    return Status::success();
}

} }
