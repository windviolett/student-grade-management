#ifndef SGM_ACADEMIC_MODULE_HPP
#define SGM_ACADEMIC_MODULE_HPP

#include "sgm/contracts.hpp"
#include <memory>

namespace sgm {
namespace academic {

// Declarations only. Injected dependencies must outlive the returned service.
std::unique_ptr<IAcademicService> createAcademicService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit);

// Principal controls presentation only; every service call rechecks permissions.
Status runAcademicMenu(IAcademicService& service, const SessionToken& token,
                       const Principal& displayIdentity);

} // namespace academic
} // namespace sgm
#endif
