#ifndef SGM_FOUNDATION_FILE_IO_HPP
#define SGM_FOUNDATION_FILE_IO_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {

enum class PathKind { Missing, File, Directory, Other };
Result<PathKind> inspectPath(const std::string& path);
Status ensureDirectory(const std::string& path);
std::string joinPath(const std::string& directory, const std::string& name);
Result<std::string> readFile(const std::string& path);
Status removeFile(const std::string& path);

// Create, flush and verify a sibling temporary file before publishing it.
Status installFile(const std::string& path, const std::string& bytes, bool replace);

} }
#endif
