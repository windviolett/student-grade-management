#ifndef SGM_FOUNDATION_ACCOUNT_COLLECTION_HPP
#define SGM_FOUNDATION_ACCOUNT_COLLECTION_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation { namespace account_ops {

typedef std::vector<AccountRecord> AccountList;

// 只读引用避免复制整个容器。返回公开资料副本，内部的口令校验记录不随列表传出。
std::vector<AccountInfo> publicAccounts(const AccountList& accounts);
Result<AccountInfo> findAccount(const std::vector<AccountInfo>& accounts, const Id& id);
Result<std::vector<std::size_t> > accountTargets(const AccountList& accounts, const std::vector<Id>& ids);

// 第二个参数区分单个账号和一批账号，首个参数引用本次操作的候选列表。
// 单个版本调用批量版本，共用查重和保留管理员的规则。
Status setEnabled(AccountList& accounts, const Id& id, bool enabled);
Status setEnabled(AccountList& accounts, const std::vector<Id>& ids, bool enabled);

} } }
#endif
