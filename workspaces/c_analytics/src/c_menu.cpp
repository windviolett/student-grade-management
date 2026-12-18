#include "sgm/analysis/module.hpp"

#include "sgm/analysis/detail/c_text_util.hpp"

#include <iostream>

namespace sgm {
namespace analysis {
namespace {

bool ask(const char* prompt, std::string& value) {
    std::cout << prompt;
    return static_cast<bool>(std::getline(std::cin, value));
}

bool invalidChoice() {
    std::cout << "请输入菜单中的编号。\n";
    return false;
}

void printError(const Status& status) {
    std::cout << "操作失败。 " << status.message << '\n';
}

std::string score(bool available, double value) {
    return available ? detail::formatFixed(value, 2) : "NA";
}

bool askStudent(const Principal& displayIdentity, Id& studentId) {
    if (displayIdentity.role == Role::Student) {
        studentId = displayIdentity.studentId;
        return true;
    }
    return ask("学生学号 > ", studentId);
}
// 总分和平均分只需选择排序方式，单科排名还要给出课程编号。
bool askRankSettings(RankMetric& metric, Id& courseId, SortOrder& order) {
    std::string choice;
    if (!ask("排名指标（1 总分，2 平均分，3 单科） > ", choice)) return false;
    if (choice == "1") metric = RankMetric::Total;
    else if (choice == "2") metric = RankMetric::Average;
    else if (choice == "3") {
        metric = RankMetric::Subject;
        if (!ask("课程编号 > ", courseId)) return false;
    } else return invalidChoice();

    if (!ask("显示顺序（1 降序，2 升序，留空为降序） > ", choice)) return false;
    if (choice == "1" || choice.empty()) order = SortOrder::Descending;
    else if (choice == "2") order = SortOrder::Ascending;
    else return invalidChoice();
    return true;
}

void printSummary(const Result<StudentSummary>& result) {
    if (!result.ok()) {
        printError(result.status);
        return;
    }
    const StudentSummary& summary = result.value;
    std::cout << "学号 " << summary.studentId << "  已录 " << summary.recordedCount
              << " / 应录 " << summary.requiredCount << "\n科目编号\t科目\t成绩\n";
    for (const CourseScore& course : summary.scores) {
        std::cout << course.courseId << '\t' << course.courseName << '\t'
                  << score(course.recorded, course.score) << '\n';
    }
    std::cout << "总分 " << score(summary.averageAvailable, summary.total)
              << "  平均分 " << score(summary.averageAvailable, summary.average)
              << "  绩点（项目约定） " << score(summary.gpaAvailable, summary.gpa) << '\n';
}

void printOwnRanks(const Result<std::vector<OwnRank> >& result) {
    if (!result.ok()) {
        printError(result.status);
        return;
    }
    for (const OwnRank& row : result.value) {
        if (row.metric == RankMetric::Total) std::cout << "总分";
        else if (row.metric == RankMetric::Average) std::cout << "平均分";
        else std::cout << "单科 " << row.courseId;
        if (row.available) std::cout << "  第 " << row.rank << " 名";
        else std::cout << "  未参与排名";
        std::cout << "  参与人数 " << row.participantCount << '\n';
    }
}

void printClassRanks(const Result<std::vector<RankRow> >& result) {
    if (!result.ok()) {
        printError(result.status);
        return;
    }
    if (result.value.empty()) {
        std::cout << "暂无符合条件的成绩。\n";
        return;
    }
    std::cout << "名次\t学号\t姓名\t成绩\n";
    for (const RankRow& row : result.value) {
        std::cout << row.rank << '\t' << row.studentId << '\t' << row.studentName
                  << '\t' << score(true, row.value) << '\n';
    }
}

void printStatistics(const Result<SubjectStatistics>& result) {
    if (!result.ok()) {
        printError(result.status);
        return;
    }
    const SubjectStatistics& s = result.value;
    const double coverage = s.studentCount ? 100.0 * s.recordedCount / s.studentCount : 0.0;
    std::cout << "班级 " << s.classId << "  科目 " << s.courseId
              << "\n已录 " << s.recordedCount << " / 总人数 " << s.studentCount
              << "  未录 " << s.missingCount;
    if (s.studentCount) std::cout << "  录入覆盖率 " << score(true, coverage) << '%';
    std::cout << "\n平均 " << score(s.valuesAvailable, s.average)
              << "  最高 " << score(s.valuesAvailable, s.highest)
              << "  最低 " << score(s.valuesAvailable, s.lowest)
              << "\n及格 " << s.passedCount << "  不及格 " << s.failedCount;
    if (s.passRateAvailable) std::cout << "  及格率 " << score(true, s.passRate * 100) << '%';
    else std::cout << "  及格率 NA";
    std::cout << '\n';
    for (const ScoreBand& band : s.bands) {
        std::cout << detail::bandLabel(band) << "  " << band.count << " 人\n";
    }
}

bool askOutputDirectory(std::string& directory) {
    if (!ask("输出目录（留空使用 exports） > ", directory)) return false;
    if (directory.empty()) directory = "exports";
    return true;
}
// 先决定班级报表种类，再收集该报表所需的课程与排名条件。
bool askClassReport(ExportRequest& request) {
    std::string choice;
    if (!ask("班级报表（1 学生资料，2 全科成绩，3 排名，4 统计） > ", choice)) return false;
    if (choice == "1") request.kind = ReportKind::ClassStudents;
    else if (choice == "2") request.kind = ReportKind::ClassGrades;
    else if (choice == "3") request.kind = ReportKind::Ranking;
    else if (choice == "4") request.kind = ReportKind::Statistics;
    else return invalidChoice();

    if (!ask("班级编号 > ", request.classId)) return false;
    if (request.kind == ReportKind::Ranking) {
        return askRankSettings(request.rankMetric, request.courseId, request.order);
    }
    return request.kind != ReportKind::Statistics ||
           ask("课程编号（留空导出全班各科） > ", request.courseId);
}

bool askAuditQuery(Role role, AuditQuery& query) {
    if (role == Role::Admin && !ask("账号 ID（可留空） > ", query.actorAccountId)) return false;
    if (role != Role::Student && !ask("动作（可留空） > ", query.action)) return false;
    std::cout << "时间可留空，格式 YYYY-MM-DDTHH:MM:SS+08:00。\n";
    return ask("起始时间（含） > ", query.fromInclusive) &&
           ask("结束时间（不含） > ", query.toExclusive) &&
           ask("关键词（可留空） > ", query.keyword);
}

void printReceipt(const Result<ExportReceipt>& result) {
    if (!result.ok()) {
        printError(result.status);
        return;
    }
    std::cout << "导出成功。数据行 " << result.value.rowCount
              << "  数据版本 " << result.value.sourceRevision << '\n';
    for (const std::string& path : result.value.filePaths) {
        std::cout << path << '\n';
    }
}
// 界面只选择图形类型和统计范围，文件由报表服务统一生成。
void exportChart(IReportService& reports, const SessionToken& token) {
    ChartRequest request;
    std::string choice;
    if (!ask("图表（1 饼图，2 柱状图） > ", choice)) return;
    if (choice == "1") request.kind = ChartKind::DistributionPie;
    else if (choice == "2") request.kind = ChartKind::ScoreBandsBar;
    else {
        invalidChoice();
        return;
    }
    if (ask("班级编号 > ", request.classId) && ask("课程编号 > ", request.courseId) &&
        askOutputDirectory(request.outputDirectory)) {
        printReceipt(reports.exportChart(token, request));
    }
}

}
// 学生入口仅提供本人结果，教师和管理员还可进入班级分析。
Status runAnalysisMenu(IAnalyticsService& analytics, IReportService& reports,
                       const SessionToken& token, const Principal& displayIdentity) {
    const bool staff = displayIdentity.role == Role::Teacher || displayIdentity.role == Role::Admin;
    RankQuery previousRank;
    while (std::cin) {
        std::cout << "\n分析与报表\n1 成绩汇总  2 个人名次\n";
        if (staff) {
            std::cout << "3 班级排名  4 单科统计  6 导出班级报表  8 导出成绩图表  9 刷新上次排名\n";
        }
        std::cout << "5 导出个人成绩  7 导出操作日志  0 返回\n";
        std::string choice;
        if (!ask("请选择 > ", choice) || choice == "0") return Status::success();

        if (choice == "1" || choice == "2") {
            Id studentId;
            if (!askStudent(displayIdentity, studentId)) break;
            if (choice == "1") printSummary(analytics.summarizeStudent(token, studentId));
            else printOwnRanks(analytics.studentRanks(token, studentId));
        } else if (staff && choice == "3") {
            RankQuery query;
            if (ask("班级编号 > ", query.classId) && askRankSettings(query.metric, query.courseId, query.order)) {
                const auto result = analytics.rankClass(token, query);
                printClassRanks(result);
                if (result.ok()) previousRank = query;  // 只记住上次成功的条件，下次查询会重新计算。
            }
        } else if (staff && choice == "9") {
            if (previousRank.classId.empty()) std::cout << "请先查询一次班级排名。\n";
            else printClassRanks(analytics.rankClass(token, previousRank));
        } else if (staff && choice == "4") {
            Id classId, courseId;
            if (ask("班级编号 > ", classId) && ask("课程编号 > ", courseId)) {
                printStatistics(analytics.summarizeSubject(token, classId, courseId));
            }
        } else if (choice == "5") {
            ExportRequest request;
            if (askStudent(displayIdentity, request.studentId) &&
                ask("课程编号（留空导出全部） > ", request.courseId) &&
                askOutputDirectory(request.outputDirectory)) {
                printReceipt(reports.exportTxt(token, request));
            }
        } else if (staff && choice == "6") {
            ExportRequest request;
            if (askClassReport(request) && askOutputDirectory(request.outputDirectory)) {
                printReceipt(reports.exportTxt(token, request));
            }
        } else if (choice == "7") {
            ExportRequest request;
            request.kind = ReportKind::Audit;
            if (askAuditQuery(displayIdentity.role, request.auditQuery) &&
                askOutputDirectory(request.outputDirectory)) {
                printReceipt(reports.exportTxt(token, request));
            }
        } else if (staff && choice == "8") {
            exportChart(reports, token);
        } else {
            invalidChoice();
        }
    }
    return Status::success();
}

}
}
