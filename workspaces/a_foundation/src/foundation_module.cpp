#include "sgm/foundation/module.hpp"
#include "access_control.hpp"
#include "account_identity_service.hpp"
#include "file_store.hpp"
#include "maintenance_services.hpp"
#include "model_rules.hpp"
#include "password_hasher.hpp"
#include "session_registry.hpp"

namespace sgm { namespace foundation {
namespace {
// 在一个对象里装配存储、会话和权限服务。其他模块通过接口复用这些实例。
class FoundationModule final : public IFoundationModule {
public:
    explicit FoundationModule(const FoundationOptions& options)
        : store_(options.dataDirectory), access_(store_, sessions_),
          identity_(store_, access_, store_, sessions_, passwords_), maintenance_(store_, access_, sessions_) {}

    Status load() { return store_.load(); }                       // 返回状态文件的加载结果。
    IDataStore& store() override { return store_; }               // 读取快照、提交数据。
    IAccessControl& accessControl() override { return access_; }  // 解析身份、检查权限。
    IIdentityService& identity() override { return identity_; }   // 登录、改密和账号管理。
    IAuditSink& auditSink() override { return store_; }           // 由同一个存储对象追加日志。
    IAuditService& audit() override { return maintenance_; }      // 查询和清空日志。
    IBackupService& backup() override { return maintenance_; }    // 创建和恢复备份。
    bool needsAdminInitialization() const override { return !store_.initialized(); }  // 判断是否需要创建首位管理员。
    // 空库只能初始化一次。首个管理员与初始化事件一起写入，首次登录仍需改密。
    Status initializeAdmin(const std::string& username, const std::string& password) override {
        if (!needsAdminInitialization())
            return Status::failure(ErrorCode::Conflict, "administrator is already initialized");
        if (!validUsername(username))
            return Status::failure(ErrorCode::InvalidArgument, "username must contain 3 to 32 permitted ASCII characters");
        auto credential = passwords_.hash(password);
        if (!credential.ok()) return credential.status;
        AccountRecord admin;
        admin.info.accountId = "ADMIN";  // 内部编号固定，登录名由用户指定。
        admin.info.username = canonicalUsername(username);
        admin.info.role = Role::Admin;
        admin.password = std::move(credential.value);
        AuditEvent initialized;
        initialized.actorKnown = true;
        initialized.actorAccountId = admin.info.accountId;
        initialized.actorRole = Role::Admin;
        initialized.action = "account.initialize_admin";
        initialized.target = admin.info.accountId;
        initialized.detail = "first administrator initialized";
        return store_.initialize(admin, initialized);
    }
private:
    FileStore store_;                  // 数据存储、文件读写、日志写入
    SessionRegistry sessions_;         // 管理登录会话
    PasswordHasher passwords_;         // 密码哈希与验证
    AccessControl access_;             // 身份认证与权限检查
    AccountIdentityService identity_;  // 登录、退出、账号管理
    MaintenanceServices maintenance_;  // 日志查询、清空、备份与恢复
};

}
// 先构造再加载。加载失败时局部智能指针自动清理对象，成功才交给调用方。
Result<std::unique_ptr<IFoundationModule> > openFoundation(const FoundationOptions& options) {
    std::unique_ptr<FoundationModule> runtime(new FoundationModule(options));
    const Status status = runtime->load();
    typedef Result<std::unique_ptr<IFoundationModule> > OpenResult;
    if (!status.ok()) return OpenResult::failure(status.code, status.message);
    return OpenResult::success(std::move(runtime));
}

} }
