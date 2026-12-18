#ifndef SGM_ANALYSIS_MODULE_HPP
#define SGM_ANALYSIS_MODULE_HPP

#include "sgm/contracts.hpp"
#include <memory>

namespace sgm {
namespace analysis {

// 分析与报表分别提供对外接口，内部共用排名、绩点和统计函数，保证结果一致。
std::unique_ptr<IAnalyticsService> createAnalyticsService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit);
std::unique_ptr<IReportService> createReportService(
    IDataStore& store, IAccessControl& access, IAuditService& auditQuery,
    IAuditSink& auditSink);
// 菜单按当前身份展示选项，服务层对每次查询和导出单独检查权限。
Status runAnalysisMenu(IAnalyticsService& analytics, IReportService& reports,
                       const SessionToken& token, const Principal& displayIdentity);

}
}
#endif
