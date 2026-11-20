#ifndef SGM_FOUNDATION_MODEL_RULES_HPP
#define SGM_FOUNDATION_MODEL_RULES_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {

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

// Validate account metadata first, so a rejected batch does not derive any passwords.
Status validateAccounts(const DatabaseState& state);
Status validateState(const DatabaseState& state);
bool validAuditEvent(const AuditEvent& event);

} }
#endif
