#ifndef SGM_FOUNDATION_ACCOUNT_COLLECTION_HPP
#define SGM_FOUNDATION_ACCOUNT_COLLECTION_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation { namespace account_ops {

typedef std::vector<AccountRecord> AccountList;

// const 引用避免为只读查询复制输入容器；返回公开资料的副本，不暴露凭据。
std::vector<AccountInfo> publicAccounts(const AccountList& accounts);
Result<AccountInfo> findAccount(const std::vector<AccountInfo>& accounts, const Id& id);
Result<std::vector<std::size_t> > accountTargets(const AccountList& accounts, const std::vector<Id>& ids);

// 第二参数的类型决定重载选择；AccountList& 用于修改调用者的原容器。
// 单个版本复用批量版本，统一输入校验与管理员保护规则。
Status setEnabled(AccountList& accounts, const Id& id, bool enabled);
Status setEnabled(AccountList& accounts, const std::vector<Id>& ids, bool enabled);

} } } // namespace sgm::foundation::account_ops
#endif
