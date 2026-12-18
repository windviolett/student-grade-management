#ifndef SGM_ANALYSIS_DETAIL_TEXT_UTIL_HPP
#define SGM_ANALYSIS_DETAIL_TEXT_UTIL_HPP

#include <string>
#include <vector>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {

// 固定小数位，用于报表数值列。
std::string formatFixed(double value, int precision);

// 百分之一分整数转 "90.00" 文本，避免浮点误差影响显示。
std::string formatHundredths(int hundredths);
std::string bandLabel(const ScoreBand& band);

// 文本报表以制表符分列，字段内的反斜线、制表符、换行和回车需要转义。
std::string escapeField(const std::string& field);
// 写入图表前转义名称中的特殊符号，防止破坏 XML 结构。
std::string escapeXml(const std::string& text);

std::string joinTabs(const std::vector<std::string>& fields);

std::string twoDigits(int value);

// 带时区的时间：2026-11-01T15:00:01+08:00。
std::string nowTimestamp();

// 文件名用时间戳：20261101_150001。
std::string fileStamp(const std::string& timestamp);

std::string roleName(Role role);

std::string errorCodeName(ErrorCode code);

std::string joinPath(const std::string& directory, const std::string& name);

// 逐级创建输出目录，失败时通过 error 传回原因。
bool ensureDirectory(const std::string& path, std::string& error);

enum class FileWriteResult { Saved, Occupied, Failed };
// 区分文件已存在与写入失败，调用方只在重名时重试。
FileWriteResult writeNewTextFile(const std::string& path, const std::string& content, std::string& error);
bool removeOutputFile(const std::string& path);

// 文件名只允许 ID 字符集，防止把非法字符带进路径。
std::string sanitizeFileToken(const std::string& token);

}
}
}

#endif
