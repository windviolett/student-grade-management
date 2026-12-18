#ifndef SGM_ACADEMIC_MODULE_HPP
#define SGM_ACADEMIC_MODULE_HPP

#include "sgm/contracts.hpp"
#include <memory>

namespace sgm {
namespace academic {

// 服务只借用存储、权限和日志接口，调用方应保证它们在服务销毁前始终有效。
std::unique_ptr<IAcademicService> createAcademicService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit);

// 菜单根据当前身份选择展示项，每次业务调用仍会重新检查权限。
Status runAcademicMenu(IAcademicService& service, const SessionToken& token,
                       const Principal& displayIdentity);

}
}
#endif
