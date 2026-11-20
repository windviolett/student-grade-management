#ifndef SGM_FOUNDATION_FILE_STORE_HPP
#define SGM_FOUNDATION_FILE_STORE_HPP

#include "state_codec.hpp"

namespace sgm { namespace foundation {

class FileStore final : public IDataStore, public IAuditSink {
public:
    explicit FileStore(const std::string& directory);
    Status load();
    bool initialized() const { return initialized_; }
    Status initialize(const AccountRecord& admin, const AuditEvent& event);
    Result<DatabaseState> snapshot() const override;
    Status commit(std::uint64_t expectedRevision, const DatabaseState& nextState,
                  const std::vector<AuditEvent>& events) override;
    Status record(const AuditEvent& event) override;

    const StateFile& current() const { return current_; }
    Status clearAudit(const AuditEvent& event);
    Result<BackupReceipt> saveBackup(const std::string& directory, const std::string& prefix) const;
    static Result<StateFile> loadBackup(const std::string& path);
    Status saveRestored(StateFile restored, const AuditEvent& event);
    std::string recoveryDirectory() const;
private:
    std::string directory_, path_;
    StateFile current_;
    bool initialized_ = false;

    Status persist(StateFile next, const std::vector<AuditEvent>& events);
    Status addAudit(StateFile& next, const std::vector<AuditEvent>& events) const;
};

} }
#endif
