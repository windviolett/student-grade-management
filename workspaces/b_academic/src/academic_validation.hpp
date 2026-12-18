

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

// 检查教务数据的编号、唯一性及档案关联，账号和密码由基础模块校验。
Status validateDatabaseState(const DatabaseState& state);

}
}
}

#endif
