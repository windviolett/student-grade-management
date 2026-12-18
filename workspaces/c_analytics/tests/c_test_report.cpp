#include "c_test_framework.hpp"

#include <cstdio>
#include <fstream>
#include <string>

#include "c_harness.hpp"
#include "sgm/analysis/detail/c_compute.hpp"
#include "sgm/analysis/detail/c_report.hpp"

using namespace sgm;
using namespace sgm::analysis::detail;

namespace {

std::string firstLine(const std::string& text) {
    const std::string::size_type end = text.find('\n');
    return end == std::string::npos ? text : text.substr(0, end);
}

}

SGM_TEST(report_student_grades_layout) {
    const DatabaseState state = fixture::sampleState();
    const Student* student = findStudent(state, "S001");
    const ClassInfo* classInfo = findClass(state, "C01");

    const ReportText report =
        buildStudentGradesReport(state, *student, *classInfo, "", "2026-11-01T15:00:01+08:00");
    SGM_CHECK_EQ(report.rowCount, std::size_t(2));
    SGM_CHECK_EQ(firstLine(report.content), std::string("SGM_REPORT\t1"));
    SGM_CHECK_CONTAINS(report.content, "META\tkind\tStudentGrades");
    SGM_CHECK_CONTAINS(report.content, "META\tsource_revision\t7");
    SGM_CHECK_CONTAINS(report.content, "META\tstudent_id\tS001");
    SGM_CHECK_CONTAINS(report.content, "COLUMNS\tcourse_id\tcourse_name\tcredits\trecorded\tscore");
    SGM_CHECK_CONTAINS(report.content, "ROW\tCPP\tC++程序设计\t1.00\t1\t90.00");
    SGM_CHECK_CONTAINS(report.content, "ROW\tMATH\t数学\t1.00\t1\t80.00");
    SGM_CHECK_CONTAINS(report.content, "SUMMARY\trecorded_count\t2");
    SGM_CHECK_CONTAINS(report.content, "SUMMARY\ttotal\t170.00");
    SGM_CHECK_CONTAINS(report.content, "SUMMARY\taverage\t85.00");
    SGM_CHECK_CONTAINS(report.content, "SUMMARY\tgpa\t3.50");
}
// 只导出一门课的明细时，成绩单仍须保留全科汇总。
SGM_TEST(report_student_single_course_keeps_full_summary) {
    const DatabaseState state = fixture::sampleState();
    const Student* student = findStudent(state, "S001");
    const ClassInfo* classInfo = findClass(state, "C01");

    const ReportText report =
        buildStudentGradesReport(state, *student, *classInfo, "CPP", "2026-11-01T15:00:01+08:00");
    SGM_CHECK_EQ(report.rowCount, std::size_t(1));
    SGM_CHECK_CONTAINS(report.content, "META\tscore_scope\tcourse:CPP");
    SGM_CHECK_CONTAINS(report.content, "META\tsummary_scope\tall_required_courses");
    SGM_CHECK_CONTAINS(report.content, "ROW\tCPP\tC++程序设计");
    SGM_CHECK(report.content.find("ROW\tMATH") == std::string::npos);
    SGM_CHECK_CONTAINS(report.content, "SUMMARY\ttotal\t170.00");
}
// 缺分应显示为 NA，不能自动填成零分。
SGM_TEST(report_class_grades_marks_missing_as_na) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");

    const ReportText report = buildClassGradesReport(state, *classInfo, "2026-11-01T15:00:01+08:00");
    SGM_CHECK_EQ(report.rowCount, std::size_t(4));
    SGM_CHECK_CONTAINS(report.content, "COLUMNS\tstudent_id\tname\tclass_id\tCPP\tMATH");
    SGM_CHECK_CONTAINS(report.content, "ROW\tS003\t示例丙\tC01\t60.00\tNA\t1\t2\t60.00\t60.00\tNA");
}

SGM_TEST(report_ranking_ascending_order) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");

    const ReportText report =
        buildRankingReport(state, *classInfo, RankMetric::Total, "", SortOrder::Ascending,
                           "2026-11-01T15:00:01+08:00");
    SGM_CHECK_EQ(report.rowCount, std::size_t(3));
    SGM_CHECK_CONTAINS(report.content, "META\torder\tAscending");
    SGM_CHECK_CONTAINS(report.content, "META\texcluded_count\t1");
    SGM_CHECK_CONTAINS(report.content, "COLUMNS\trank\tstudent_id\tname\tmetric\tcourse_id\tvalue");
    SGM_CHECK_CONTAINS(report.content, "ROW\t3\tS004\t示例丁\tTotal\tNA\t160.00");
}

SGM_TEST(report_statistics_band_values) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");

    const ReportText report = buildStatisticsReport(state, *classInfo, "", "2026-11-01T15:00:01+08:00");
    SGM_CHECK_EQ(report.rowCount, std::size_t(2));
    SGM_CHECK_CONTAINS(report.content, "META\tband_ranges\t[0,60) [60,70) [70,80) [80,90) [90,100]");
    SGM_CHECK_CONTAINS(report.content,
                       "ROW\tC01\tCPP\t4\t4\t0\t80.00\t90.00\t60.00\t4\t0\t1.0000\t0\t1\t0\t1\t2");
    SGM_CHECK_CONTAINS(report.content,
                       "ROW\tC01\tMATH\t4\t3\t1\t80.00\t80.00\t80.00\t3\t0\t1.0000\t0\t0\t0\t3\t0");
}

SGM_TEST(report_escapes_tabs_and_backslashes) {
    DatabaseState state = fixture::sampleState();
    state.students[0].name = "示例\t甲\\";

    const ClassInfo* classInfo = findClass(state, "C01");
    const ReportText report = buildClassStudentsReport(state, *classInfo, "2026-11-01T15:00:01+08:00");
    SGM_CHECK_CONTAINS(report.content, "示例\\t甲\\\\");
}

SGM_TEST(export_txt_writes_file_and_receipt) {
    Harness harness;
    harness.loginAdmin("tok-admin");

    ExportRequest request;
    request.kind = ReportKind::ClassGrades;
    request.classId = "C01";
    request.outputDirectory = "runtime/export_class_grades";

    const Result<ExportReceipt> receipt = harness.reports->exportTxt("tok-admin", request);
    SGM_CHECK(receipt.ok());
    SGM_CHECK_EQ(receipt.value.rowCount, std::size_t(4));
    SGM_CHECK_EQ(receipt.value.sourceRevision, std::uint64_t(7));
    SGM_CHECK_EQ(receipt.value.filePaths.size(), std::size_t(1));

    const std::string content = readAllText(receipt.value.filePaths[0]);
    SGM_CHECK_EQ(firstLine(content), std::string("SGM_REPORT\t1"));
    SGM_CHECK_CONTAINS(content, "+08:00\n");
    SGM_CHECK_CONTAINS(receipt.value.filePaths[0], "/class/class_grades_C01_");
    SGM_CHECK_EQ(harness.audit.countOf("report.export"), std::size_t(1));
}
// 连续导出两次要得到两个文件，第一份内容应原样保留。
SGM_TEST(export_txt_second_file_does_not_overwrite) {
    Harness harness;
    harness.loginAdmin("tok-admin");

    ExportRequest request;
    request.kind = ReportKind::ClassStudents;
    request.classId = "C01";
    request.outputDirectory = "runtime/export_sequence";

    const Result<ExportReceipt> first = harness.reports->exportTxt("tok-admin", request);
    SGM_CHECK(first.ok());
    if (!first.ok()) return;
    const std::string original = readAllText(first.value.filePaths[0]);
    const Result<ExportReceipt> second = harness.reports->exportTxt("tok-admin", request);
    SGM_CHECK(second.ok());
    if (!second.ok()) return;
    SGM_CHECK(first.value.filePaths[0] != second.value.filePaths[0]);
    SGM_CHECK(!original.empty());
    SGM_CHECK_EQ(readAllText(first.value.filePaths[0]), original);
    SGM_CHECK(!readAllText(second.value.filePaths[0]).empty());
}

SGM_TEST(export_txt_rejects_incomplete_request) {
    Harness harness;
    harness.loginAdmin("tok-admin");

    ExportRequest request;
    request.kind = ReportKind::ClassStudents;
    request.outputDirectory = "runtime/export_invalid";

    const Result<ExportReceipt> receipt = harness.reports->exportTxt("tok-admin", request);
    SGM_CHECK(!receipt.ok());
    SGM_CHECK(receipt.status.code == ErrorCode::InvalidArgument);
}

SGM_TEST(export_txt_student_cannot_export_other) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");

    ExportRequest request;
    request.kind = ReportKind::StudentGrades;
    request.studentId = "S002";
    request.outputDirectory = "runtime/export_denied";

    const Result<ExportReceipt> receipt = harness.reports->exportTxt("tok-s1", request);
    SGM_CHECK(!receipt.ok());
    SGM_CHECK(receipt.status.code == ErrorCode::PermissionDenied);
}

SGM_TEST(export_txt_reports_io_error) {
    Harness harness;
    harness.loginAdmin("tok-admin");

    std::ofstream blocker("runtime/blocked_file", std::ios::out | std::ios::binary);
    blocker << "x";
    blocker.close();

    ExportRequest request;
    request.kind = ReportKind::Statistics;
    request.classId = "C01";
    request.outputDirectory = "runtime/blocked_file/sub";

    const Result<ExportReceipt> receipt = harness.reports->exportTxt("tok-admin", request);
    SGM_CHECK(!receipt.ok());
    SGM_CHECK(receipt.status.code == ErrorCode::IoError);
}
// 日志导出必须经过日志查询服务，保留角色与筛选范围的约束。
SGM_TEST(export_audit_uses_audit_service) {
    Harness harness;
    harness.loginAdmin("tok-admin");

    AuditRecord record;
    record.logId = "L001";
    record.occurredAt = "2026-11-01T15:00:00+08:00";
    record.event.actorKnown = true;
    record.event.actorAccountId = "A001";
    record.event.actorUsername = "admin";
    record.event.actorRole = Role::Admin;
    record.event.action = "auth.login";
    record.event.target = "A001";
    record.event.outcome = ErrorCode::Ok;
    AuditRecord laterId = record;
    laterId.logId = "L002";
    harness.auditService.records.push_back(laterId);
    harness.auditService.records.push_back(record);

    ExportRequest request;
    request.kind = ReportKind::Audit;
    request.outputDirectory = "runtime/export_audit";

    const Result<ExportReceipt> receipt = harness.reports->exportTxt("tok-admin", request);
    SGM_CHECK(receipt.ok());
    SGM_CHECK_EQ(receipt.value.rowCount, std::size_t(2));
    SGM_CHECK_EQ(harness.auditService.queryCount, 1);
    const std::string content = readAllText(receipt.value.filePaths[0]);
    SGM_CHECK_CONTAINS(content, "ROW\tL001\t2026-11-01T15:00:00+08:00");
    SGM_CHECK_CONTAINS(content, "ROW\tL002\t2026-11-01T15:00:00+08:00");
    SGM_CHECK(content.find("ROW\tL001\t") < content.find("ROW\tL002\t"));
}
