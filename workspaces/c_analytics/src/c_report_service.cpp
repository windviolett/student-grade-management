#include "sgm/analysis/c_module.hpp"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sgm/analysis/detail/c_compute.hpp"
#include "sgm/analysis/detail/c_report.hpp"
#include "sgm/analysis/detail/c_service_context.hpp"
#include "sgm/analysis/detail/c_svg_chart.hpp"
#include "sgm/analysis/detail/c_text_util.hpp"

namespace sgm {
namespace analysis {
namespace {

Result<ExportReceipt> receiptFailure(const Status& status) {
    return Result<ExportReceipt>::failure(status.code, status.message);
}

std::string requestScope(const ExportRequest& request) {
    if (!request.studentId.empty()) {
        return request.studentId;
    }
    if (!request.classId.empty()) {
        return request.classId;
    }
    return std::string("audit");
}

Status validateRequest(const ExportRequest& request) {
    if (request.outputDirectory.empty()) {
        return Status::failure(ErrorCode::InvalidArgument, "输出目录不能为空");
    }
    switch (request.kind) {
        case ReportKind::StudentGrades:
            if (request.studentId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "个人成绩导出必须指定学号");
            }
            if (!request.classId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "个人成绩导出不能指定班级");
            }
            break;
        case ReportKind::ClassStudents:
        case ReportKind::ClassGrades:
            if (request.classId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "班级报表必须指定班级");
            }
            if (!request.studentId.empty() || !request.courseId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "班级报表不能指定学号或科目");
            }
            break;
        case ReportKind::Ranking:
            if (request.classId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "排名报表必须指定班级");
            }
            if (!request.studentId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "排名报表不能指定学号");
            }
            if (request.rankMetric == RankMetric::Subject) {
                if (request.courseId.empty()) {
                    return Status::failure(ErrorCode::InvalidArgument, "单科排名必须指定科目");
                }
            } else if (!request.courseId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "总分或平均分排名不能指定科目");
            }
            break;
        case ReportKind::Statistics:
            if (request.classId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "统计报表必须指定班级");
            }
            if (!request.studentId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "统计报表不能指定学号");
            }
            break;
        case ReportKind::Audit:
            if (!request.studentId.empty() || !request.classId.empty() || !request.courseId.empty()) {
                return Status::failure(ErrorCode::InvalidArgument, "日志导出不能指定业务 ID");
            }
            break;
    }
    return Status::success();
}

class ReportService : public IReportService {
public:
    explicit ReportService(const AnalyticsDependencies& dependencies) : dependencies_(dependencies) {}

    Result<ExportReceipt> exportTxt(const SessionToken& token, const ExportRequest& request) {
        detail::ServiceContext context(dependencies_.store, dependencies_.access, dependencies_.audit);
        context.setAction("report.export", requestScope(request));

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return receiptFailure(begin);
        }
        if (context.principal().mustChangePassword) {
            return receiptFailure(context.fail(ErrorCode::PasswordChangeRequired, "初始或重置密码尚未修改"));
        }

        const Status valid = validateRequest(request);
        if (!valid.ok()) {
            return receiptFailure(context.fail(valid.code, valid.message));
        }

        Operation operation = Operation::ExportClassData;
        if (request.kind == ReportKind::StudentGrades) {
            operation = context.principal().role == Role::Student ? Operation::ExportOwnGrades
                                                                  : Operation::ExportClassData;
        } else if (request.kind == ReportKind::Audit) {
            operation = Operation::ReadAudit;
        }

        ResourceScope scope;
        if (request.kind == ReportKind::StudentGrades) {
            scope.studentId = request.studentId;
        } else if (request.kind != ReportKind::Audit) {
            scope.classId = request.classId;
        }

        const Status checked = context.check(token, operation, scope);
        if (!checked.ok()) {
            return receiptFailure(checked);
        }

        const DatabaseState& state = context.state();
        const std::string generatedAt = detail::nowTimestamp();
        const std::string stamp = detail::nowFileStamp();

        detail::ReportText text;
        std::string category;
        std::string typeName;
        std::string fileScope;

        if (request.kind == ReportKind::StudentGrades) {
            const Student* student = detail::findStudent(state, request.studentId);
            if (student == 0) {
                return receiptFailure(context.fail(ErrorCode::NotFound, "学生不存在：" + request.studentId));
            }
            const ClassInfo* classInfo = detail::findClass(state, student->classId);
            if (classInfo == 0) {
                return receiptFailure(context.fail(ErrorCode::NotFound, "学生所在班级不存在：" + student->classId));
            }
            if (!request.courseId.empty()) {
                if (detail::findCourse(state, request.courseId) == 0) {
                    return receiptFailure(context.fail(ErrorCode::NotFound, "科目不存在：" + request.courseId));
                }
                if (!detail::classHasCourse(*classInfo, request.courseId)) {
                    return receiptFailure(context.fail(ErrorCode::InvalidArgument,
                                                       "科目不属于该学生班级：" + request.courseId));
                }
            }
            text = detail::buildStudentGradesReport(state, *student, *classInfo, request.courseId, generatedAt);
            category = "student";
            typeName = "student_grades";
            fileScope = request.studentId;
        } else if (request.kind == ReportKind::Audit) {
            if (dependencies_.auditService == 0) {
                return receiptFailure(context.fail(ErrorCode::NotImplemented, "日志导出需要注入 IAuditService"));
            }
            Result<std::vector<AuditRecord> > records =
                dependencies_.auditService->query(token, request.auditQuery);
            if (!records.ok()) {
                return receiptFailure(context.fail(records.status.code, records.status.message));
            }
            text = detail::buildAuditReport(records.value, request.auditQuery, state.revision, generatedAt);
            category = "audit";
            typeName = "audit";
            fileScope = request.auditQuery.actorAccountId.empty() ? std::string("all")
                                                                  : request.auditQuery.actorAccountId;
        } else {
            const ClassInfo* classInfo = detail::findClass(state, request.classId);
            if (classInfo == 0) {
                return receiptFailure(context.fail(ErrorCode::NotFound, "班级不存在：" + request.classId));
            }
            if (!request.courseId.empty()) {
                if (detail::findCourse(state, request.courseId) == 0) {
                    return receiptFailure(context.fail(ErrorCode::NotFound, "科目不存在：" + request.courseId));
                }
                if (!detail::classHasCourse(*classInfo, request.courseId)) {
                    return receiptFailure(context.fail(ErrorCode::InvalidArgument,
                                                       "科目不属于该班级：" + request.courseId));
                }
            }

            if (request.kind == ReportKind::ClassStudents) {
                text = detail::buildClassStudentsReport(state, *classInfo, generatedAt);
                category = "class";
                typeName = "class_students";
            } else if (request.kind == ReportKind::ClassGrades) {
                text = detail::buildClassGradesReport(state, *classInfo, generatedAt);
                category = "class";
                typeName = "class_grades";
            } else if (request.kind == ReportKind::Ranking) {
                text = detail::buildRankingReport(state, *classInfo, request.rankMetric, request.courseId,
                                                  request.order, generatedAt);
                category = "ranking";
                typeName = "ranking";
            } else {
                text = detail::buildStatisticsReport(state, *classInfo, request.courseId, generatedAt);
                category = "statistics";
                typeName = "statistics";
            }
            fileScope = request.classId;
        }

        const std::string directory = detail::joinPath(request.outputDirectory, category);
        const detail::SavedFile saved =
            detail::saveReportFile(directory, typeName, fileScope, "txt", text.content, stamp);
        if (!saved.ok) {
            return receiptFailure(context.fail(ErrorCode::IoError, saved.error));
        }

        const Status audited = context.succeed("report.export " + saved.path);
        if (!audited.ok()) {
            return Result<ExportReceipt>::failure(
                audited.code, audited.message + "；文件已生成：" + saved.path);
        }

        ExportReceipt receipt;
        receipt.filePaths.push_back(saved.path);
        receipt.rowCount = text.rowCount;
        receipt.sourceRevision = state.revision;
        return Result<ExportReceipt>::success(receipt);
    }

    Result<ExportReceipt> exportChart(const SessionToken& token, const ChartRequest& request) {
        detail::ServiceContext context(dependencies_.store, dependencies_.access, dependencies_.audit);
        context.setAction("chart.export", request.classId + "/" + request.courseId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return receiptFailure(begin);
        }
        if (context.principal().mustChangePassword) {
            return receiptFailure(context.fail(ErrorCode::PasswordChangeRequired, "初始或重置密码尚未修改"));
        }
        if (request.outputDirectory.empty()) {
            return receiptFailure(context.fail(ErrorCode::InvalidArgument, "输出目录不能为空"));
        }
        if (request.classId.empty() || request.courseId.empty()) {
            return receiptFailure(context.fail(ErrorCode::InvalidArgument, "图表必须指定班级和科目"));
        }

        ResourceScope scope;
        scope.classId = request.classId;
        const Status checked = context.check(token, Operation::ExportClassData, scope);
        if (!checked.ok()) {
            return receiptFailure(checked);
        }

        const DatabaseState& state = context.state();
        const ClassInfo* classInfo = detail::findClass(state, request.classId);
        if (classInfo == 0) {
            return receiptFailure(context.fail(ErrorCode::NotFound, "班级不存在：" + request.classId));
        }
        const Course* course = detail::findCourse(state, request.courseId);
        if (course == 0) {
            return receiptFailure(context.fail(ErrorCode::NotFound, "科目不存在：" + request.courseId));
        }
        if (!detail::classHasCourse(*classInfo, request.courseId)) {
            return receiptFailure(
                context.fail(ErrorCode::InvalidArgument, "科目不属于该班级：" + request.courseId));
        }

        const SubjectStatistics statistics = detail::summarizeSubject(state, *classInfo, *course);
        const std::string generatedAt = detail::nowTimestamp();
        const std::string stamp = detail::nowFileStamp();
        const std::string scopeToken = request.classId + "_" + request.courseId;

        const std::string svg =
            request.kind == ChartKind::DistributionPie
                ? detail::buildPieChartSvg(statistics, classInfo->name, course->name, generatedAt)
                : detail::buildBarChartSvg(statistics, classInfo->name, course->name, generatedAt);
        const detail::ReportText text =
            detail::buildStatisticsReport(state, *classInfo, request.courseId, generatedAt);

        const detail::SavedFile svgFile = detail::saveReportFile(
            detail::joinPath(request.outputDirectory, "charts"),
            request.kind == ChartKind::DistributionPie ? "chart_pie" : "chart_bar", scopeToken, "svg", svg,
            stamp);
        if (!svgFile.ok) {
            return receiptFailure(context.fail(ErrorCode::IoError, svgFile.error));
        }

        const detail::SavedFile txtFile = detail::saveReportFile(
            detail::joinPath(request.outputDirectory, "statistics"), "statistics", scopeToken, "txt",
            text.content, stamp);
        if (!txtFile.ok) {
            std::remove(svgFile.path.c_str());
            return receiptFailure(context.fail(ErrorCode::IoError, txtFile.error));
        }

        const Status audited = context.succeed("chart.export " + svgFile.path + " " + txtFile.path);
        if (!audited.ok()) {
            return Result<ExportReceipt>::failure(
                audited.code, audited.message + "；文件已生成：" + svgFile.path + " " + txtFile.path);
        }

        ExportReceipt receipt;
        receipt.filePaths.push_back(svgFile.path);
        receipt.filePaths.push_back(txtFile.path);
        receipt.rowCount = text.rowCount;
        receipt.sourceRevision = state.revision;
        return Result<ExportReceipt>::success(receipt);
    }

private:
    AnalyticsDependencies dependencies_;
};

}  // namespace

std::unique_ptr<IReportService> createReportService(const AnalyticsDependencies& dependencies) {
    return std::unique_ptr<IReportService>(new ReportService(dependencies));
}

}  // namespace analysis
}  // namespace sgm
