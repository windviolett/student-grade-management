#include "sgm/analysis/module.hpp"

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
// 按报表种类验证参数组合，防止把个人、班级或日志的筛选条件混用。
Status validateRequest(const ExportRequest& request) {
    if (request.outputDirectory.empty()) {
        return Status::failure(ErrorCode::InvalidArgument, "输出目录不能为空");
    }
    if (request.kind != ReportKind::Ranking &&
        (request.rankMetric != RankMetric::Total || request.order != SortOrder::Descending)) {
        return Status::failure(ErrorCode::InvalidArgument, "只有排名报表可以设置排名指标和排序方向");
    }
    const AuditQuery& audit = request.auditQuery;
    if (request.kind != ReportKind::Audit &&
        (!audit.actorAccountId.empty() || !audit.action.empty() || !audit.fromInclusive.empty() ||
         !audit.toExclusive.empty() || !audit.keyword.empty())) {
        return Status::failure(ErrorCode::InvalidArgument, "只有日志报表可以设置日志筛选条件");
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
        default:
            return Status::failure(ErrorCode::InvalidArgument, "未知报表类型");
    }
    return Status::success();
}

class ReportService : public IReportService {
public:
    ReportService(IDataStore& store, IAccessControl& access, IAuditService& auditQuery, IAuditSink& auditSink)
        : store_(store), access_(access), auditQuery_(auditQuery), auditSink_(auditSink) {}

    Result<ExportReceipt> exportTxt(const SessionToken& token, const ExportRequest& request) override {
        detail::ServiceContext context(store_, access_, auditSink_);
        context.setAction("report.export", requestScope(request));

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return receiptFailure(begin);
        }
        const Status valid = validateRequest(request);
        if (!valid.ok()) {
            return receiptFailure(context.fail(valid.code, valid.message));
        }
        // 将导出类型映射为权限动作，再根据目标填写学号、班级或账号范围。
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
        } else if (request.kind == ReportKind::Audit) {
            scope.accountId = request.auditQuery.actorAccountId;
        } else {
            scope.classId = request.classId;
        }

        const Status checked = context.check(token, operation, scope);
        if (!checked.ok()) {
            return receiptFailure(checked);
        }

        const DatabaseState& state = context.state();
        const std::string generatedAt = detail::nowTimestamp();
        const std::string stamp = detail::fileStamp(generatedAt);

        detail::ReportText text;
        std::string category;
        std::string typeName;
        std::string fileScope;
        // 先确认个人档案和选课范围，再生成指定学生的成绩单。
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
        } else if (request.kind == ReportKind::Audit) {  // 日志导出沿用查询服务的可见范围。
            Result<std::vector<AuditRecord> > records =
                auditQuery_.query(token, request.auditQuery);
            if (!records.ok()) {
                return receiptFailure(context.fail(records.status.code, records.status.message));
            }
            text = detail::buildAuditReport(records.value, request.auditQuery, state.revision, generatedAt);
            category = "audit";
            typeName = "audit";
            fileScope = request.auditQuery.actorAccountId.empty()
                ? (context.principal().role == Role::Admin ? "all" : context.principal().accountId)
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
            // 同一班级可生成名单、全科成绩、排名和统计四种文本。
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
        // 文件已写入。若记录日志失败，保留文件并在错误信息中附上路径。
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

    Result<ExportReceipt> exportChart(const SessionToken& token, const ChartRequest& request) override {
        detail::ServiceContext context(store_, access_, auditSink_);
        context.setAction("chart.export", request.classId + "/" + request.courseId);

        const Status begin = context.begin(token);
        if (!begin.ok()) {
            return receiptFailure(begin);
        }
        if (request.outputDirectory.empty()) {
            return receiptFailure(context.fail(ErrorCode::InvalidArgument, "输出目录不能为空"));
        }
        if (request.classId.empty() || request.courseId.empty()) {
            return receiptFailure(context.fail(ErrorCode::InvalidArgument, "图表必须指定班级和科目"));
        }
        if (request.kind != ChartKind::DistributionPie && request.kind != ChartKind::ScoreBandsBar) {
            return receiptFailure(context.fail(ErrorCode::InvalidArgument, "未知图表类型"));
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
        // 图表与配套统计文本使用同一份数据快照和生成时间。
        const SubjectStatistics statistics = detail::summarizeSubject(state, *classInfo, *course);
        const std::string generatedAt = detail::nowTimestamp();
        const std::string stamp = detail::fileStamp(generatedAt);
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
        // 第二个文件保存失败时尝试移除刚写入的图表，避免留下不完整的导出结果。
        const detail::SavedFile txtFile = detail::saveReportFile(
            detail::joinPath(request.outputDirectory, "statistics"), "statistics", scopeToken, "txt",
            text.content, stamp);
        if (!txtFile.ok) {
            std::string message = txtFile.error;
            if (!detail::removeOutputFile(svgFile.path)) message += "，图表文件仍在 " + svgFile.path;
            return receiptFailure(context.fail(ErrorCode::IoError, message));
        }
        // 两份文件都保存后再记录导出动作，回执附带数据版本和文件路径。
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
    IDataStore& store_;
    IAccessControl& access_;
    IAuditService& auditQuery_;
    IAuditSink& auditSink_;
};

}

std::unique_ptr<IReportService> createReportService(
    IDataStore& store, IAccessControl& access, IAuditService& auditQuery, IAuditSink& auditSink) {
    return std::unique_ptr<IReportService>(new ReportService(store, access, auditQuery, auditSink));
}

}
}
