#ifndef SGM_FOUNDATION_MODULE_HPP
#define SGM_FOUNDATION_MODULE_HPP

#include "sgm/contracts.hpp"
#include <memory>

namespace sgm {
namespace foundation {

struct FoundationOptions { std::string dataDirectory = "data/live"; };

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

// Declarations only. Loading errors must fail, not silently create an empty DB.
Result<std::unique_ptr<IFoundationModule> > openFoundation(const FoundationOptions& options);

} // namespace foundation
} // namespace sgm
#endif
