#include "session_registry.hpp"
#include "password_hasher.hpp"
#include <algorithm>

namespace sgm { namespace foundation {
// 每次登录单独分配会话标识。只有随机值重复时才重试，其他错误直接返回。
Result<SessionToken> SessionRegistry::issue(const Id& accountId) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        auto token = secureRandomHex(32);
        if (!token.ok()) return token;
        const Status status = add(token.value, accountId);
        if (status.ok()) return token;
        if (status.code != ErrorCode::AlreadyExists)
            return Result<SessionToken>::failure(status.code, status.message);
    }
    return Result<SessionToken>::failure(ErrorCode::IoError, "could not allocate a unique session token");
}

Status SessionRegistry::add(const SessionToken& token, const Id& accountId) {
    if (token.empty() || accountId.empty())
        return Status::failure(ErrorCode::InvalidArgument, "empty session token or account ID");
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].token == token)
            return Status::failure(ErrorCode::AlreadyExists, "session token already registered");
    Entry entry; entry.token = token; entry.accountId = accountId;
    entries_.push_back(entry);
    return Status::success();
}
// 会话表只保存标识与账号编号的对应关系，角色和班级仍从当前档案读取。
Result<Id> SessionRegistry::accountFor(const SessionToken& token) const {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (!token.empty() && entries_[i].token == token)
            return Result<Id>::success(entries_[i].accountId);
    return Result<Id>::failure(ErrorCode::Unauthenticated, "session is not active");
}

void SessionRegistry::revoke(const SessionToken& token) noexcept {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
        [&token](const Entry& entry) { return entry.token == token; }), entries_.end());
}
// 同一账号可能登录多次。先筛出应保留的会话，再一次删除容器尾部的失效项。
void SessionRegistry::revokeAccounts(const std::vector<Id>& accountIds) noexcept {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
        [&accountIds](const Entry& entry) {
            return std::find(accountIds.begin(), accountIds.end(), entry.accountId) != accountIds.end();
        }), entries_.end());
}

void SessionRegistry::revokeAll() noexcept {
    entries_.clear();
}

} }
