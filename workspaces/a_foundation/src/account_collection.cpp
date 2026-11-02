#include "account_collection.hpp"
#include <algorithm>

namespace sgm { namespace foundation { namespace account_ops {
namespace {
bool validId(const Id& id) {
    if (id.empty() || id.size() > 32) return false;
    for (std::size_t i = 0; i < id.size(); ++i) {
        const char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return true;
}
}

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
    if (ids.empty()) return Status::failure(ErrorCode::InvalidArgument, "empty account batch");
    // Validate the whole request shape before target lookup or business guards.
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (!validId(ids[i])) return Status::failure(ErrorCode::InvalidArgument, "invalid account ID");
        for (std::size_t j = 0; j < i; ++j)
            if (ids[j] == ids[i]) return Status::failure(ErrorCode::InvalidArgument, "duplicate account ID");
    }
    std::vector<std::size_t> targets;
    targets.reserve(ids.size());
    // 先收集并校验所有目标的位置，任一目标无效就返回，不改变原容器。
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::size_t index = 0;
        while (index < accounts.size() && accounts[index].info.accountId != ids[i]) ++index;
        if (index == accounts.size()) return Status::failure(ErrorCode::NotFound, "account does not exist");
        targets.push_back(index);
    }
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

} } }
