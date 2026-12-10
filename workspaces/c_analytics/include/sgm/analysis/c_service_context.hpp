#ifndef SGM_ANALYSIS_DETAIL_SERVICE_CONTEXT_HPP
#define SGM_ANALYSIS_DETAIL_SERVICE_CONTEXT_HPP

// 公开服务入口的公共流程：取快照、解析身份、鉴权、写审计。
// 每个业务函数开头只需设置 action/target，再调用 begin()，失败路径统一走 fail()。
#include <string>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {

std::string usernameOfAccount(const DatabaseState& state, const Id& accountId);

class ServiceContext {
public:
    ServiceContext(const IDataStore* store, const IAccessControl* access, IAuditSink* audit);

    void setAction(const std::string& action, const std::string& target);

    // 读取快照并解析当前身份；失败时已写入一条失败审计。
    Status begin(const SessionToken& token);

    // 调用 A 的权限策略；失败时记录审计并返回原错误。
    Status check(const SessionToken& token, Operation operation, const ResourceScope& scope);

    // 记录失败并返回同一错误。审计失败不覆盖原始业务错误。
    Status fail(ErrorCode code, const std::string& message);

    // 记录成功；审计写入失败时返回 AuditUnavailable，避免把未记账的操作报告为成功。
    Status succeed(const std::string& detail);

    const DatabaseState& state() const { return state_; }
    const Principal& principal() const { return principal_; }
    bool authenticated() const { return authenticated_; }

private:
    AuditEvent makeEvent(ErrorCode outcome, const std::string& detail) const;
    void recordQuietly(const AuditEvent& event);

    const IDataStore* store_;
    const IAccessControl* access_;
    IAuditSink* audit_;

    DatabaseState state_;
    Principal principal_;
    std::string username_;
    std::string action_;
    std::string target_;
    bool authenticated_;
};

}  // namespace detail
}  // namespace analysis
}  // namespace sgm

#endif
