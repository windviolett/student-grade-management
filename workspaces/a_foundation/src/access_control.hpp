#ifndef SGM_FOUNDATION_ACCESS_CONTROL_HPP
#define SGM_FOUNDATION_ACCESS_CONTROL_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {

class FileStore;
class SessionRegistry;
// 权限判断同时依赖当前会话和最新档案。两个引用都由基础模块提供。
class AccessControl final : public IAccessControl {
public:
    AccessControl(const FileStore& store, const SessionRegistry& sessions);
    Result<Principal> principal(const SessionToken& token) const override;
    Status check(const SessionToken& token, Operation operation, const ResourceScope& scope) const override;
private:
    const FileStore& store_;
    const SessionRegistry& sessions_;
};

} }
#endif
