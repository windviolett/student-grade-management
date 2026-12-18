#ifndef SGM_ANALYSIS_DETAIL_REPORT_HPP
#define SGM_ANALYSIS_DETAIL_REPORT_HPP

// 报表生成函数只组织文本，文件名选择和实际写入由 saveReportFile 负责。
#include <cstddef>
#include <string>
#include <vector>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {

struct ReportText {
    std::string content;
    std::size_t rowCount;

    ReportText() : rowCount(0) {}
};

ReportText buildStudentGradesReport(const DatabaseState& state, const Student& student,
                                    const ClassInfo& classInfo, const Id& courseFilter,
                                    const std::string& generatedAt);

ReportText buildClassStudentsReport(const DatabaseState& state, const ClassInfo& classInfo,
                                    const std::string& generatedAt);

ReportText buildClassGradesReport(const DatabaseState& state, const ClassInfo& classInfo,
                                  const std::string& generatedAt);

ReportText buildRankingReport(const DatabaseState& state, const ClassInfo& classInfo,
                              RankMetric metric, const Id& courseId, SortOrder order,
                              const std::string& generatedAt);

ReportText buildStatisticsReport(const DatabaseState& state, const ClassInfo& classInfo,
                                 const Id& courseFilter, const std::string& generatedAt);

ReportText buildAuditReport(const std::vector<AuditRecord>& records, const AuditQuery& query,
                            std::uint64_t sourceRevision, const std::string& generatedAt);

struct SavedFile {
    bool ok;
    std::string path;
    std::string error;

    SavedFile() : ok(false) {}
};

// 同一目录下按报表类型、范围、时间和序号命名。同秒导出时递增序号避免覆盖。
SavedFile saveReportFile(const std::string& directory, const std::string& typeName,
                         const std::string& scopeId, const std::string& extension,
                         const std::string& content, const std::string& stamp);

}
}
}

#endif
