#include "c_test_framework.hpp"

#include <string>

#include "c_harness.hpp"
#include "sgm/analysis/detail/c_compute.hpp"
#include "sgm/analysis/detail/c_svg_chart.hpp"

using namespace sgm;
using namespace sgm::analysis::detail;

SGM_TEST(chart_pie_contains_bands_and_counts) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");
    const Course* course = findCourse(state, "CPP");
    const SubjectStatistics statistics = summarizeSubject(state, *classInfo, *course);

    const std::string svg =
        buildPieChartSvg(statistics, "示例一班", "C++程序设计", "2026-11-01T15:00:01+08:00");
    SGM_CHECK_CONTAINS(svg, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>");
    SGM_CHECK_CONTAINS(svg, "<svg");
    SGM_CHECK_CONTAINS(svg, "示例一班");
    SGM_CHECK_CONTAINS(svg, "C++程序设计");
    SGM_CHECK_CONTAINS(svg, "[90,100]");
    SGM_CHECK_CONTAINS(svg, "50.0%");
    SGM_CHECK_CONTAINS(svg, "</svg>");
}
// 空数据要显示提示，避免把缺失成绩画成零分。
SGM_TEST(chart_pie_empty_data_message) {
    DatabaseState state = fixture::sampleState();
    ClassInfo empty;
    empty.classId = "C03";
    empty.name = "空班";
    empty.teacherId = "T001";
    empty.courseIds.push_back("CPP");
    state.classes.push_back(empty);

    const ClassInfo* classInfo = findClass(state, "C03");
    const Course* course = findCourse(state, "CPP");
    const SubjectStatistics statistics = summarizeSubject(state, *classInfo, *course);

    const std::string svg = buildPieChartSvg(statistics, "空班", "C++程序设计", "2026-11-01T15:00:01+08:00");
    SGM_CHECK_CONTAINS(svg, "暂无已录入成绩");
}

SGM_TEST(chart_bar_contains_all_bands) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");
    const Course* course = findCourse(state, "CPP");
    const SubjectStatistics statistics = summarizeSubject(state, *classInfo, *course);

    const std::string svg =
        buildBarChartSvg(statistics, "示例一班", "C++程序设计", "2026-11-01T15:00:01+08:00");
    SGM_CHECK_CONTAINS(svg, "[0,60)");
    SGM_CHECK_CONTAINS(svg, "[60,70)");
    SGM_CHECK_CONTAINS(svg, "[70,80)");
    SGM_CHECK_CONTAINS(svg, "[80,90)");
    SGM_CHECK_CONTAINS(svg, "[90,100]");
    SGM_CHECK_CONTAINS(svg, "未录");
}
// 用带特殊字符的名称检验 SVG 文本转义。
SGM_TEST(chart_escapes_special_characters) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");
    const Course* course = findCourse(state, "CPP");
    const SubjectStatistics statistics = summarizeSubject(state, *classInfo, *course);

    const std::string svg = buildPieChartSvg(statistics, "A&B<C>", "C++程序设计", "2026-11-01T15:00:01+08:00");
    SGM_CHECK_CONTAINS(svg, "A&amp;B&lt;C&gt;");
    SGM_CHECK(svg.find("A&B<C>") == std::string::npos);
}
// 一次图表导出应同时生成图形文件和可复核的统计文本。
SGM_TEST(chart_export_writes_svg_and_txt) {
    Harness harness;
    harness.loginTeacher1("tok-t1");

    ChartRequest request;
    request.classId = "C01";
    request.courseId = "CPP";
    request.kind = ChartKind::ScoreBandsBar;
    request.outputDirectory = "runtime/export_chart";

    const Result<ExportReceipt> receipt = harness.reports->exportChart("tok-t1", request);
    SGM_CHECK(receipt.ok());
    SGM_CHECK_EQ(receipt.value.filePaths.size(), std::size_t(2));
    SGM_CHECK_EQ(receipt.value.rowCount, std::size_t(1));
    SGM_CHECK_CONTAINS(receipt.value.filePaths[0], "/charts/chart_bar_C01_CPP_");
    SGM_CHECK_CONTAINS(receipt.value.filePaths[1], "/statistics/statistics_C01_CPP_");
    SGM_CHECK_CONTAINS(readAllText(receipt.value.filePaths[0]), "<svg");
    SGM_CHECK_CONTAINS(readAllText(receipt.value.filePaths[1]), "SGM_REPORT\t1");
    SGM_CHECK_EQ(harness.audit.countOf("chart.export"), std::size_t(1));
}

SGM_TEST(chart_export_requires_course) {
    Harness harness;
    harness.loginTeacher1("tok-t1");

    ChartRequest request;
    request.classId = "C01";
    request.outputDirectory = "runtime/export_chart_invalid";

    const Result<ExportReceipt> receipt = harness.reports->exportChart("tok-t1", request);
    SGM_CHECK(!receipt.ok());
    SGM_CHECK(receipt.status.code == ErrorCode::InvalidArgument);
}
