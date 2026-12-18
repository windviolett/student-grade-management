#ifndef SGM_ANALYSIS_DETAIL_SVG_CHART_HPP
#define SGM_ANALYSIS_DETAIL_SVG_CHART_HPP

// 图表以独立的 SVG 文本生成，标签与图形都包含在文件内，可用浏览器打开。
#include <string>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {

std::string buildPieChartSvg(const SubjectStatistics& statistics, const std::string& className,
                             const std::string& courseName, const std::string& generatedAt);

std::string buildBarChartSvg(const SubjectStatistics& statistics, const std::string& className,
                             const std::string& courseName, const std::string& generatedAt);

}
}
}

#endif
