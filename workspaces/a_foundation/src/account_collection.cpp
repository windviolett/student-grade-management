#include "account_collection.hpp"
#include "model_rules.hpp"
#include <algorithm>
#include <set>

namespace sgm { namespace foundation { namespace account_ops {

std::vector<AccountInfo> publicAccounts(const AccountList& accounts) {
    std::vector<AccountInfo> result;
    // reserve 只预留容量，不增加 size；每次 push_back 才加入一项公开资料。
    result.reserve(accounts.size());
    for (std::size_t i = 0; i < accounts.size(); ++i)
        result.push_back(accounts[i].info);
    return result;
}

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
    // 全部校验通过后，再通过引用统一修改原容器中的状态。
    for (std::size_t i = 0; i < targets.size(); ++i)
        accounts[targets[i]].info.enabled = enabled;
    return Status::success();
}

Result<std::vector<std::size_t> > accountTargets(const AccountList& accounts, const std::vector<Id>& ids) {
    typedef Result<std::vector<std::size_t> > Targets;
    if (ids.empty()) return Targets::failure(ErrorCode::InvalidArgument, "empty account batch");
    std::set<Id> seen;
    for (const Id& id : ids) {
        if (!validId(id)) return Targets::failure(ErrorCode::InvalidArgument, "invalid account ID");
        if (!seen.insert(id).second) return Targets::failure(ErrorCode::InvalidArgument, "duplicate account ID");
    }
    std::vector<std::size_t> targets;
    targets.reserve(ids.size());
    for (const Id& id : ids) {
        std::size_t index = 0;
        while (index < accounts.size() && accounts[index].info.accountId != id) ++index;
        if (index == accounts.size()) return Targets::failure(ErrorCode::NotFound, "account does not exist");
        targets.push_back(index);
    }
    return Targets::success(std::move(targets));
}

} } }
