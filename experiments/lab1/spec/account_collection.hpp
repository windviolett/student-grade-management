#ifndef SGM_LAB1_ACCOUNT_COLLECTION_HPP
#define SGM_LAB1_ACCOUNT_COLLECTION_HPP

// Assignment specification only: implement once in the AI version and once
// in the student's simplified version. No account service is implemented here.
#include "sgm/contracts.hpp"

namespace sgm {
namespace lab1 {

typedef std::vector<AccountInfo> AccountList;

// Experiment 1: vector insertion, lookup, erasure, and traversal.
Status addAccount(AccountList& accounts, const AccountInfo& account);
Result<AccountInfo> findAccount(const AccountList& accounts, const Id& accountId);
Status removeAccount(AccountList& accounts, const Id& accountId);
void printAccounts(const AccountList& accounts);

// Experiment 2: overload by ID / ID-list parameter type, with references.
// Batch changes must validate every ID before changing the caller's vector.
Status setEnabled(AccountList& accounts, const Id& accountId, bool enabled);
Status setEnabled(AccountList& accounts, const std::vector<Id>& accountIds,
                  bool enabled);

} // namespace lab1
} // namespace sgm
#endif
