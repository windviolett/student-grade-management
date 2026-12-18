#ifndef SGM_FOUNDATION_FILE_STORE_HPP
#define SGM_FOUNDATION_FILE_STORE_HPP

#include "state_codec.hpp"

namespace sgm { namespace foundation {
// 同一个对象提供业务存储和日志写入接口，两者共用一份状态文件。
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
    // 内部只读视图随提交更新。需要独立修改数据时使用 snapshot 取得副本。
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
    // 初始化、日常提交、恢复备份都在这里完成校验和保存。
    Status persist(StateFile next, const std::vector<AuditEvent>& events);
    Status addAudit(StateFile& next, const std::vector<AuditEvent>& events) const;
};

} }
#endif
