#ifndef SGM_ANALYSIS_MODULE_HPP
#define SGM_ANALYSIS_MODULE_HPP

#include "sgm/contracts.hpp"
#include <memory>

namespace sgm {
namespace analysis {

// Declarations only. Both implementations reuse the same private calculators.
std::unique_ptr<IAnalyticsService> createAnalyticsService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit);
std::unique_ptr<IReportService> createReportService(
    IDataStore& store, IAccessControl& access, IAuditService& auditQuery,
    IAuditSink& auditSink);

Status runAnalysisMenu(IAnalyticsService& analytics, IReportService& reports,
                       const SessionToken& token, const Principal& displayIdentity);

} // namespace analysis
} // namespace sgm
#endif
