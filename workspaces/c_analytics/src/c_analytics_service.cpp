#include "sgm/analysis/module.hpp"

#include "sgm/analysis/detail/c_compute.hpp"
#include "sgm/analysis/detail/c_service_context.hpp"

namespace sgm {
namespace analysis {
namespace {

class AnalyticsService : public IAnalyticsService {
public:
    AnalyticsService(IDataStore& store, IAccessControl& access, IAuditSink& audit)
        : store_(store), access_(access), audit_(audit) {}
    // 先检查对目标学生的成绩读取权限，再从本次快照计算个人汇总。
    Result<StudentSummary> summarizeStudent(const SessionToken& token, const Id& studentId) override {
        detail::ServiceContext context(store_, access_, audit_);
        context.setAction("analytics.summary", studentId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<StudentSummary>::failure(begin.code, begin.message);
        }
        if (studentId.empty()) {
            const Status invalid = context.fail(ErrorCode::InvalidArgument, "学号不能为空");
            return Result<StudentSummary>::failure(invalid.code, invalid.message);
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
    // 个人名次单独授权，查询者无需取得整班排名表。
    Result<std::vector<OwnRank> > studentRanks(const SessionToken& token, const Id& studentId) override {
        detail::ServiceContext context(store_, access_, audit_);
        context.setAction("analytics.rank", studentId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<std::vector<OwnRank> >::failure(begin.code, begin.message);
        }
        if (studentId.empty()) {
            const Status invalid = context.fail(ErrorCode::InvalidArgument, "学号不能为空");
            return Result<std::vector<OwnRank> >::failure(invalid.code, invalid.message);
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
    // 只有单科排名接收课程编号，且课程必须在目标班级开设。
    Result<std::vector<RankRow> > rankClass(const SessionToken& token, const RankQuery& query) override {
        detail::ServiceContext context(store_, access_, audit_);
        context.setAction("analytics.rank", query.classId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<std::vector<RankRow> >::failure(begin.code, begin.message);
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
    // 依次确认班级权限和开课关系，再计算单科均分、及格率及分段人数。
    Result<SubjectStatistics> summarizeSubject(const SessionToken& token, const Id& classId,
                                               const Id& courseId) override {
        detail::ServiceContext context(store_, access_, audit_);
        context.setAction("analytics.statistics", classId + "/" + courseId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return Result<SubjectStatistics>::failure(begin.code, begin.message);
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
    IDataStore& store_;
    IAccessControl& access_;
    IAuditSink& audit_;
};

}

std::unique_ptr<IAnalyticsService> createAnalyticsService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit) {
    return std::unique_ptr<IAnalyticsService>(new AnalyticsService(store, access, audit));
}

}
}
