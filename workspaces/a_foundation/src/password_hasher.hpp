#ifndef SGM_FOUNDATION_PASSWORD_HASHER_HPP
#define SGM_FOUNDATION_PASSWORD_HASHER_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {

bool validPassword(const std::string& password);
bool validPasswordRecord(const PasswordRecord& record);
Result<std::string> secureRandomHex(std::size_t bytes);

class PasswordHasher final : public IPasswordHasher {
public:
    Result<PasswordRecord> hash(const std::string& password) const override;
    Result<bool> verify(const std::string& password, const PasswordRecord& stored) const override;
};

} }
#endif
