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

class FoundationModule final : public IFoundationModule {
public:
    explicit FoundationModule(const FoundationOptions& options)
        : store_(options.dataDirectory), access_(store_, sessions_),
          identity_(store_, access_, store_, sessions_, passwords_), maintenance_(store_, access_, sessions_) {}

    Status load() { return store_.load(); }
    IDataStore& store() override { return store_; }
    IAccessControl& accessControl() override { return access_; }
    IIdentityService& identity() override { return identity_; }
    IAuditSink& auditSink() override { return store_; }
    IAuditService& audit() override { return maintenance_; }
    IBackupService& backup() override { return maintenance_; }
    bool needsAdminInitialization() const override { return !store_.initialized(); }

    Status initializeAdmin(const std::string& username, const std::string& password) override {
        if (!needsAdminInitialization())
            return Status::failure(ErrorCode::Conflict, "administrator is already initialized");
        if (!validUsername(username))
            return Status::failure(ErrorCode::InvalidArgument, "username must contain 3 to 32 permitted ASCII characters");
        auto credential = passwords_.hash(password);
        if (!credential.ok()) return credential.status;
        AccountRecord admin;
        admin.info.accountId = "ADMIN";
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
    FileStore store_;
    SessionRegistry sessions_;
    PasswordHasher passwords_;
    AccessControl access_;
    AccountIdentityService identity_;
    MaintenanceServices maintenance_;
};

} // namespace

Result<std::unique_ptr<IFoundationModule> > openFoundation(const FoundationOptions& options) {
    std::unique_ptr<FoundationModule> runtime(new FoundationModule(options));
    const Status status = runtime->load();
    typedef Result<std::unique_ptr<IFoundationModule> > OpenResult;
    if (!status.ok()) return OpenResult::failure(status.code, status.message);
    return OpenResult::success(std::move(runtime));
}

} }
