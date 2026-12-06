#ifndef SGM_FOUNDATION_MODULE_HPP
#define SGM_FOUNDATION_MODULE_HPP

#include "sgm/contracts.hpp"
#include <memory>

namespace sgm {
namespace foundation {

struct FoundationOptions { std::string dataDirectory = "data/live"; };

// Trusted A runtime hook. It must invalidate the SAME sessions that the injected
// IAccessControl resolves. No token contents or concrete session table are public.
class IAccountSessionInvalidator {
public:
    virtual ~IAccountSessionInvalidator() {}
    virtual void revokeAccounts(const std::vector<Id>& accountIds) noexcept = 0;
};

// Composable A3 slice: listAccounts and setAccountsEnabled are implemented.
// Other IIdentityService methods explicitly return NotImplemented. Dependencies
// must outlive the returned service; no login, fixtures or disk store is created.
std::unique_ptr<IIdentityService> createAccountIdentityService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit,
    IAccountSessionInvalidator& sessions);

// Owns every referenced service and its private dependencies. Keep this object
// alive until all academic/report services and menus have been destroyed.
class IFoundationModule {
public:
    virtual ~IFoundationModule() {}
    virtual IDataStore& store() = 0;
    virtual IAccessControl& accessControl() = 0;
    virtual IIdentityService& identity() = 0;
    virtual IAuditSink& auditSink() = 0;
    virtual IAuditService& audit() = 0;
    virtual IBackupService& backup() = 0;
    virtual bool needsAdminInitialization() const = 0;
    // Only valid on a confirmed new, uninitialized store, never on a corrupt one.
    virtual Status initializeAdmin(const std::string& username,
                                   const std::string& password) = 0;
};

// Opens the single-process TXT store in dataDirectory (UTF-8 path).
// A missing state may be initialized. Corrupt or pending files return an error.
Result<std::unique_ptr<IFoundationModule> > openFoundation(const FoundationOptions& options);

} // namespace foundation
} // namespace sgm
#endif
