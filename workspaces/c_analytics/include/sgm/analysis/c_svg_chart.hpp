#ifndef SGM_ANALYSIS_DETAIL_SVG_CHART_HPP
#define SGM_ANALYSIS_DETAIL_SVG_CHART_HPP

// 本地 SVG 图表：不依赖 Qt、不加载远程资源，浏览器直接打开即可。
#include <string>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {

std::string buildPieChartSvg(const SubjectStatistics& statistics, const std::string& className,
                             const std::string& courseName, const std::string& generatedAt);

std::string buildBarChartSvg(const SubjectStatistics& statistics, const std::string& className,
                             const std::string& courseName, const std::string& generatedAt);

std::string bandLabel(std::size_t index);

}  // namespace detail
}  // namespace analysis
}  // namespace sgm

#endif
