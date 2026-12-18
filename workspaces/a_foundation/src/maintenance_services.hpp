#ifndef SGM_FOUNDATION_MAINTENANCE_SERVICES_HPP
#define SGM_FOUNDATION_MAINTENANCE_SERVICES_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {

class FileStore;
class SessionRegistry;
// 日志与备份共用身份校验。恢复备份还需要通知会话表清除旧身份。
class MaintenanceServices final : public IAuditService, public IBackupService {
public:
    MaintenanceServices(FileStore& store, const IAccessControl& access, SessionRegistry& sessions);
    Result<std::vector<AuditRecord> > query(const SessionToken& token, const AuditQuery& query) override;
    Status clear(const SessionToken& token) override;
    Result<BackupReceipt> createBackup(const SessionToken& token, const std::string& outputDirectory) override;
    Status restoreBackup(const SessionToken& token, const std::string& backupPath) override;
private:
    FileStore& store_;
    const IAccessControl& access_;
    SessionRegistry& sessions_;

    Status authorize(const SessionToken& token, Operation op, const ResourceScope& scope, AuditEvent& event) const;
    Status record(AuditEvent event, const Status& result);
};

} }
#endif
