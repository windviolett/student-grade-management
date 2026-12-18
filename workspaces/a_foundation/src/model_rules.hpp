#ifndef SGM_FOUNDATION_MODEL_RULES_HPP
#define SGM_FOUNDATION_MODEL_RULES_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {
// 账号编号与登录名采用不同的格式规则，登录名还允许使用点号。
bool validId(const Id& id);
bool validRole(Role role);
bool validUsername(const std::string& username);
std::string canonicalUsername(std::string username);
bool validText(const std::string& text);
bool validTimestamp(const std::string& timestamp);
std::string currentTimestamp();

const AccountRecord* findAccountRecord(const DatabaseState& state, const Id& id);
const Student* findStudent(const DatabaseState& state, const Id& id);
const ClassInfo* findClass(const DatabaseState& state, const Id& id);

// 先检查整批账号及其绑定关系，批次不合法时不计算密码摘要。
Status validateAccounts(const DatabaseState& state);
Status validateState(const DatabaseState& state);
bool validAuditEvent(const AuditEvent& event);

} }
#endif
