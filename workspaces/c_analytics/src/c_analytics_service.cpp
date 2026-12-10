#include "sgm/analysis/c_module.hpp"

#include "sgm/analysis/detail/c_compute.hpp"
#include "sgm/analysis/detail/c_report.hpp"
#include "sgm/analysis/detail/c_service_context.hpp"
#include "sgm/analysis/detail/c_svg_chart.hpp"
#include "sgm/analysis/detail/c_text_util.hpp"

namespace sgm {
namespace analysis {
namespace {

class AnalyticsService : public IAnalyticsService {
public:
    explicit AnalyticsService(const AnalyticsDependencies& dependencies) : dependencies_(dependencies) {}

    Result<StudentSummary> summarizeStudent(const SessionToken& token, const Id& studentId) {
        detail::ServiceContext context(dependencies_.store, dependencies_.access, dependencies_.audit);
        context.setAction("analytics.summary", studentId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<StudentSummary>::failure(begin.code, begin.message);
        }
        if (context.principal().mustChangePassword) {
            const Status denied = context.fail(ErrorCode::PasswordChangeRequired, "初始或重置密码尚未修改");
            return Result<StudentSummary>::failure(denied.code, denied.message);
        }

        ResourceScope scope;
        scope.studentId = studentId;
        const Status checked = context.check(token, Operation::ReadGrades, scope);
        if (!checked.ok()) {
            return Result<StudentSummary>::failure(checked.code, checked.message);
        }

        const Student* student = detail::findStudent(context.state(), studentId);
        if (student == 0) {
            const Status missing = context.fail(ErrorCode::NotFound, "学生不存在：" + studentId);
            return Result<StudentSummary>::failure(missing.code, missing.message);
        }
        if (detail::findClass(context.state(), student->classId) == 0) {
            const Status missing = context.fail(ErrorCode::NotFound, "学生所在班级不存在：" + student->classId);
            return Result<StudentSummary>::failure(missing.code, missing.message);
        }

        const StudentSummary summary = detail::summarizeStudent(context.state(), *student);
        const Status recorded = context.succeed("analytics.summary");
        if (!recorded.ok()) {
            return Result<StudentSummary>::failure(recorded.code, recorded.message);
        }
        return Result<StudentSummary>::success(summary);
    }

    Result<std::vector<OwnRank> > studentRanks(const SessionToken& token, const Id& studentId) {
        detail::ServiceContext context(dependencies_.store, dependencies_.access, dependencies_.audit);
        context.setAction("analytics.rank", studentId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<std::vector<OwnRank> >::failure(begin.code, begin.message);
        }
        if (context.principal().mustChangePassword) {
            const Status denied = context.fail(ErrorCode::PasswordChangeRequired, "初始或重置密码尚未修改");
            return Result<std::vector<OwnRank> >::failure(denied.code, denied.message);
        }

        ResourceScope scope;
        scope.studentId = studentId;
        const Status checked = context.check(token, Operation::ReadOwnRank, scope);
        if (!checked.ok()) {
            return Result<std::vector<OwnRank> >::failure(checked.code, checked.message);
        }

        const Student* student = detail::findStudent(context.state(), studentId);
        if (student == 0) {
            const Status missing = context.fail(ErrorCode::NotFound, "学生不存在：" + studentId);
            return Result<std::vector<OwnRank> >::failure(missing.code, missing.message);
        }
        if (detail::findClass(context.state(), student->classId) == 0) {
            const Status missing = context.fail(ErrorCode::NotFound, "学生所在班级不存在：" + student->classId);
            return Result<std::vector<OwnRank> >::failure(missing.code, missing.message);
        }

        const std::vector<OwnRank> ranks = detail::ownRanks(context.state(), *student);
        const Status recorded = context.succeed("analytics.rank own");
        if (!recorded.ok()) {
            return Result<std::vector<OwnRank> >::failure(recorded.code, recorded.message);
        }
        return Result<std::vector<OwnRank> >::success(ranks);
    }

    Result<std::vector<RankRow> > rankClass(const SessionToken& token, const RankQuery& query) {
        detail::ServiceContext context(dependencies_.store, dependencies_.access, dependencies_.audit);
        context.setAction("analytics.rank", query.classId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<std::vector<RankRow> >::failure(begin.code, begin.message);
        }
        if (context.principal().mustChangePassword) {
            const Status denied = context.fail(ErrorCode::PasswordChangeRequired, "初始或重置密码尚未修改");
            return Result<std::vector<RankRow> >::failure(denied.code, denied.message);
        }

        if (query.classId.empty()) {
            const Status invalid = context.fail(ErrorCode::InvalidArgument, "班级不能为空");
            return Result<std::vector<RankRow> >::failure(invalid.code, invalid.message);
        }
        if (query.metric == RankMetric::Subject && query.courseId.empty()) {
            const Status invalid = context.fail(ErrorCode::InvalidArgument, "单科排名必须指定科目");
            return Result<std::vector<RankRow> >::failure(invalid.code, invalid.message);
        }
        if (query.metric != RankMetric::Subject && !query.courseId.empty()) {
            const Status invalid =
                context.fail(ErrorCode::InvalidArgument, "总分或平均分排名不能指定科目");
            return Result<std::vector<RankRow> >::failure(invalid.code, invalid.message);
        }

        ResourceScope scope;
        scope.classId = query.classId;
        const Status checked = context.check(token, Operation::ReadClassRanking, scope);
        if (!checked.ok()) {
            return Result<std::vector<RankRow> >::failure(checked.code, checked.message);
        }

        const ClassInfo* classInfo = detail::findClass(context.state(), query.classId);
        if (classInfo == 0) {
            const Status missing = context.fail(ErrorCode::NotFound, "班级不存在：" + query.classId);
            return Result<std::vector<RankRow> >::failure(missing.code, missing.message);
        }
        if (query.metric == RankMetric::Subject) {
            if (detail::findCourse(context.state(), query.courseId) == 0) {
                const Status missing = context.fail(ErrorCode::NotFound, "科目不存在：" + query.courseId);
                return Result<std::vector<RankRow> >::failure(missing.code, missing.message);
            }
            if (!detail::classHasCourse(*classInfo, query.courseId)) {
                const Status invalid =
                    context.fail(ErrorCode::InvalidArgument, "科目不属于该班级：" + query.courseId);
                return Result<std::vector<RankRow> >::failure(invalid.code, invalid.message);
            }
        }

        const detail::RankOutcome outcome =
            detail::rankStudents(context.state(), *classInfo, query.metric, query.courseId, query.order);
        const Status recorded = context.succeed("analytics.rank class");
        if (!recorded.ok()) {
            return Result<std::vector<RankRow> >::failure(recorded.code, recorded.message);
        }
        return Result<std::vector<RankRow> >::success(outcome.rows);
    }

    Result<SubjectStatistics> summarizeSubject(const SessionToken& token, const Id& classId,
                                               const Id& courseId) {
        detail::ServiceContext context(dependencies_.store, dependencies_.access, dependencies_.audit);
        context.setAction("analytics.statistics", classId + "/" + courseId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<SubjectStatistics>::failure(begin.code, begin.message);
        }
        if (context.principal().mustChangePassword) {
            const Status denied = context.fail(ErrorCode::PasswordChangeRequired, "初始或重置密码尚未修改");
            return Result<SubjectStatistics>::failure(denied.code, denied.message);
        }

        if (classId.empty() || courseId.empty()) {
            const Status invalid = context.fail(ErrorCode::InvalidArgument, "班级和科目都不能为空");
            return Result<SubjectStatistics>::failure(invalid.code, invalid.message);
        }

        ResourceScope scope;
        scope.classId = classId;
        const Status checked = context.check(token, Operation::ReadClassStatistics, scope);
        if (!checked.ok()) {
            return Result<SubjectStatistics>::failure(checked.code, checked.message);
        }

        const ClassInfo* classInfo = detail::findClass(context.state(), classId);
        if (classInfo == 0) {
            const Status missing = context.fail(ErrorCode::NotFound, "班级不存在：" + classId);
            return Result<SubjectStatistics>::failure(missing.code, missing.message);
        }
        const Course* course = detail::findCourse(context.state(), courseId);
        if (course == 0) {
            const Status missing = context.fail(ErrorCode::NotFound, "科目不存在：" + courseId);
            return Result<SubjectStatistics>::failure(missing.code, missing.message);
        }
        if (!detail::classHasCourse(*classInfo, courseId)) {
            const Status invalid = context.fail(ErrorCode::InvalidArgument, "科目不属于该班级：" + courseId);
            return Result<SubjectStatistics>::failure(invalid.code, invalid.message);
        }

        const SubjectStatistics statistics = detail::summarizeSubject(context.state(), *classInfo, *course);
        const Status recorded = context.succeed("analytics.statistics class");
        if (!recorded.ok()) {
            return Result<SubjectStatistics>::failure(recorded.code, recorded.message);
        }
        return Result<SubjectStatistics>::success(statistics);
    }

private:
    AnalyticsDependencies dependencies_;
};

}  // namespace

std::unique_ptr<IAnalyticsService> createAnalyticsService(const AnalyticsDependencies& dependencies) {
    return std::unique_ptr<IAnalyticsService>(new AnalyticsService(dependencies));
}

}  // namespace analysis
}  // namespace sgm
