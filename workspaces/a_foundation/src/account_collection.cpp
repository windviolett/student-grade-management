#include "account_collection.hpp"
#include "model_rules.hpp"
#include <algorithm>
#include <set>

namespace sgm { namespace foundation { namespace account_ops {

std::vector<AccountInfo> publicAccounts(const AccountList& accounts) {
    std::vector<AccountInfo> result;
    // reserve 只预留空间，push_back 逐项复制公开资料，修改副本不会影响原账号。
    result.reserve(accounts.size());
    for (std::size_t i = 0; i < accounts.size(); ++i)
        result.push_back(accounts[i].info);
    return result;
}
// 在公开资料中按账号编号精确查找，区分编号格式错误和账号不存在。
Result<AccountInfo> findAccount(const std::vector<AccountInfo>& accounts, const Id& id) {
    if (!validId(id))
        return Result<AccountInfo>::failure(ErrorCode::InvalidArgument, "invalid account ID");
    for (std::size_t i = 0; i < accounts.size(); ++i)
        if (accounts[i].accountId == id) return Result<AccountInfo>::success(accounts[i]);
    return Result<AccountInfo>::failure(ErrorCode::NotFound, "account does not exist");
}

Status setEnabled(AccountList& accounts, const Id& id, bool enabled) {
    // 将单个 ID 包装为列表，复用批量版本，避免两份校验逻辑产生差异。
    return setEnabled(accounts, std::vector<Id>(1, id), enabled);
}
// 先收集整批下标，再计算禁用后还剩几名可用管理员。
Status setEnabled(AccountList& accounts, const std::vector<Id>& ids, bool enabled) {
    const auto found = accountTargets(accounts, ids);
    if (!found.ok()) return found.status;
    const auto& targets = found.value;
    if (!enabled) {
        std::size_t remainingAdmins = 0;
        for (std::size_t i = 0; i < accounts.size(); ++i)
            if (accounts[i].info.role == Role::Admin && accounts[i].info.enabled &&
                std::find(targets.begin(), targets.end(), i) == targets.end()) ++remainingAdmins;
        if (remainingAdmins == 0)
            return Status::failure(ErrorCode::PermissionDenied, "must retain an enabled administrator");
    }
    // 所有目标都有效后才修改候选列表，正式保存由上层账号服务负责。
    for (std::size_t i = 0; i < targets.size(); ++i)
        accounts[targets[i]].info.enabled = enabled;
    return Status::success();
}
// 按传入编号的顺序返回下标，批量重置密码时可与每一项请求逐一对应。
Result<std::vector<std::size_t> > accountTargets(const AccountList& accounts, const std::vector<Id>& ids) {
    typedef Result<std::vector<std::size_t> > Targets;
    if (ids.empty()) return Targets::failure(ErrorCode::InvalidArgument, "empty account batch");
    std::set<Id> seen;
    for (const Id& id : ids) {
        if (!validId(id)) return Targets::failure(ErrorCode::InvalidArgument, "invalid account ID");
        if (!seen.insert(id).second) return Targets::failure(ErrorCode::InvalidArgument, "duplicate account ID");
    }
    std::vector<std::size_t> targets;
    targets.reserve(ids.size());  // 预留空间不会改变当前元素数。
    for (const Id& id : ids) {
        std::size_t index = 0;
        while (index < accounts.size() && accounts[index].info.accountId != id) ++index;
        if (index == accounts.size()) return Targets::failure(ErrorCode::NotFound, "account does not exist");
        targets.push_back(index);
    }
    return Targets::success(std::move(targets));
}

} } }
