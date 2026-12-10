#include "sgm/analysis/c_module.hpp"

namespace sgm {
namespace analysis {

AnalyticsModule createAnalyticsModule(const AnalyticsDependencies& dependencies) {
    AnalyticsModule module;
    module.analytics = createAnalyticsService(dependencies);
    module.reports = createReportService(dependencies);
    return module;
}

}  // namespace analysis
}  // namespace sgm
