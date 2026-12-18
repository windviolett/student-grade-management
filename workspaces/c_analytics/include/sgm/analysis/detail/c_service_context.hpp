#ifndef SGM_ANALYSIS_DETAIL_SERVICE_CONTEXT_HPP
#define SGM_ANALYSIS_DETAIL_SERVICE_CONTEXT_HPP

// 每次分析请求独立保存操作人、数据快照和日志所需的上下文。
// 入口先说明动作和目标，再调用 begin 取得本次身份与快照。
#include <string>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {

class ServiceContext {
public:
    ServiceContext(const IDataStore& store, const IAccessControl& access, IAuditSink& audit);

    void setAction(const std::string& action, const std::string& target);

    // 校验会话及改密状态，读取本次使用的快照。
    Status begin(const SessionToken& token);

    // 由基础模块判断权限，拒绝时写日志并返回原错误。
    Status check(const SessionToken& token, Operation operation, const ResourceScope& scope);

    // 记录失败并返回同一错误。审计失败不覆盖原始业务错误。
    Status fail(ErrorCode code, const std::string& message);

    // 成功结果也需要写日志。写入失败时返回 AuditUnavailable。
    Status succeed(const std::string& detail);

    const DatabaseState& state() const { return state_; }
    const Principal& principal() const { return principal_; }

private:
    AuditEvent makeEvent(ErrorCode outcome, const std::string& detail) const;
    const IDataStore& store_;
    const IAccessControl& access_;
    IAuditSink& audit_;

    DatabaseState state_;
    Principal principal_;
    std::string username_;
    std::string action_;
    std::string target_;
    bool authenticated_;
};

}
}
}

#endif
