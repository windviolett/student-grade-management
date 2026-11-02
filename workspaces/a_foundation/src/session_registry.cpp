#include "session_registry.hpp"
#include <algorithm>

namespace sgm { namespace foundation {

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

Result<Id> SessionRegistry::accountFor(const SessionToken& token) const {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (!token.empty() && entries_[i].token == token)
            return Result<Id>::success(entries_[i].accountId);
    return Result<Id>::failure(ErrorCode::Unauthenticated, "session is not active");
}

void SessionRegistry::revokeAccounts(const std::vector<Id>& accountIds) noexcept {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
        [&accountIds](const Entry& entry) {
            return std::find(accountIds.begin(), accountIds.end(), entry.accountId) != accountIds.end();
        }), entries_.end());
}

} }
