#ifndef SGM_ANALYSIS_DETAIL_COMPUTE_HPP
#define SGM_ANALYSIS_DETAIL_COMPUTE_HPP

// 计算函数只读传入的业务快照。权限检查、文件写入和操作日志由服务层处理。
// 分析和报表共用这些函数，确保屏幕与导出文件采用同一套计算规则。
#include <cstddef>
#include <string>
#include <vector>

#include "sgm/contracts.hpp"

namespace sgm {
namespace analysis {
namespace detail {
// 这里的指针借用快照中的对象，只能在对应快照及班级资料仍有效时使用。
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

// 低于 60 分记 0，满 60 分且低于 90 分按（分数 − 50）÷ 10 计算，90 分起记 4。
double gpaPointForHundredths(int scoreHundredths);

StudentSummary summarizeStudent(const DatabaseState& state, const Student& student);

struct RankOutcome {
    std::vector<RankRow> rows;          // 按请求的显示顺序
    std::size_t participantCount;
    std::size_t excludedCount;
};

RankOutcome rankStudents(const DatabaseState& state, const ClassInfo& classInfo, RankMetric metric,
                         const Id& courseId, SortOrder order);
// 只返回指定学生各项名次和参评人数，不带出同班同学的明细。
std::vector<OwnRank> ownRanks(const DatabaseState& state, const Student& student);

SubjectStatistics summarizeSubject(const DatabaseState& state, const ClassInfo& classInfo,
                                   const Course& course);

std::vector<ScoreBand> scoreBands();

double scoreOf(const GradeRecord& grade);

}
}
}

#endif
