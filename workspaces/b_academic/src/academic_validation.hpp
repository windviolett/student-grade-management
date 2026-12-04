

#ifndef SGM_ACADEMIC_VALIDATION_HPP
#define SGM_ACADEMIC_VALIDATION_HPP

#include "sgm/contracts.hpp"
#include <string>
#include <vector>

namespace sgm {
namespace academic {
namespace detail {

Status validateId(const Id& id, const std::string& fieldName);

Status validateUniqueIds(
    const std::vector<Id>& ids,
    const std::string& fieldName,
    ErrorCode duplicateCode = ErrorCode::InvalidArgument
);

// 检查整个数据库中的 ID、唯一性和数据关联
Status validateDatabaseState(const DatabaseState& state);

} // namespace detail
} // namespace academic
} // namespace sgm

#endif
