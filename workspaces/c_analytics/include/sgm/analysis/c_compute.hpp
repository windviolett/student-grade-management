#ifndef SGM_ANALYSIS_DETAIL_COMPUTE_HPP
#define SGM_ANALYSIS_DETAIL_COMPUTE_HPP

// 纯计算内核：输入 DatabaseState，不鉴权、不做文件 I/O、不写日志。
// 分析服务与报表服务共用这里的函数，保证同一份数据只有一套口径。
#include <cstddef>
#include <string>
#include <vector>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {

struct ClassContext {
    const ClassInfo* info;
    std::vector<const Student*> students;  // 按学号升序
    std::vector<const Course*> courses;    // 按班级 courseIds 顺序
};

const Student* findStudent(const DatabaseState& state, const Id& studentId);
const ClassInfo* findClass(const DatabaseState& state, const Id& classId);
const Course* findCourse(const DatabaseState& state, const Id& courseId);
const GradeRecord* findGrade(const DatabaseState& state, const Id& studentId, const Id& courseId);
bool classHasCourse(const ClassInfo& classInfo, const Id& courseId);

ClassContext buildClassContext(const DatabaseState& state, const ClassInfo& classInfo);

// 项目约定公式：60 以下 0；60-90 为 (分数-50)/10；90 及以上 4.0。
double gpaPointForHundredths(int scoreHundredths);

StudentSummary summarizeStudent(const DatabaseState& state, const Student& student);

struct RankOutcome {
    std::vector<RankRow> rows;          // 按请求的显示顺序
    std::size_t participantCount;
    std::size_t excludedCount;
};

RankOutcome rankStudents(const DatabaseState& state, const ClassInfo& classInfo, RankMetric metric,
                         const Id& courseId, SortOrder order);

std::vector<OwnRank> ownRanks(const DatabaseState& state, const Student& student);

SubjectStatistics summarizeSubject(const DatabaseState& state, const ClassInfo& classInfo,
                                   const Course& course);

std::vector<ScoreBand> scoreBands();

double scoreOf(const GradeRecord& grade);

}  // namespace detail
}  // namespace analysis
}  // namespace sgm

#endif
