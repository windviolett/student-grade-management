#ifndef SGM_FOUNDATION_STATE_CODEC_HPP
#define SGM_FOUNDATION_STATE_CODEC_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {

struct StateFile {
    DatabaseState data;
    std::vector<AuditRecord> audit;
};

const char* roleName(Role role);
const char* errorName(ErrorCode code);
Result<StateFile> decodeState(const std::string& bytes);
std::string encodeState(const StateFile& state);

} }
#endif
