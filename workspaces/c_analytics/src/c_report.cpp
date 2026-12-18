#include "sgm/analysis/detail/c_report.hpp"

#include <algorithm>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#include "sgm/analysis/detail/c_compute.hpp"
#include "sgm/analysis/detail/c_text_util.hpp"

namespace sgm {
namespace analysis {
namespace detail {
namespace {

std::string numberText(std::uint64_t value) {
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

std::string countText(std::size_t value) {
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

std::string metaLine(const std::string& key, const std::string& value) {
    std::vector<std::string> fields;
    fields.push_back("META");
    fields.push_back(escapeField(key));
    fields.push_back(escapeField(value));
    return joinTabs(fields);
}

std::string columnsLine(const std::vector<std::string>& columns) {
    std::vector<std::string> fields;
    fields.push_back("COLUMNS");
    for (std::size_t index = 0; index < columns.size(); ++index) {
        fields.push_back(escapeField(columns[index]));
    }
    return joinTabs(fields);
}

std::string rowLine(const std::vector<std::string>& cells) {
    std::vector<std::string> fields;
    fields.push_back("ROW");
    for (std::size_t index = 0; index < cells.size(); ++index) {
        fields.push_back(escapeField(cells[index]));
    }
    return joinTabs(fields);
}

std::string summaryLine(const std::string& key, const std::string& value) {
    std::vector<std::string> fields;
    fields.push_back("SUMMARY");
    fields.push_back(escapeField(key));
    fields.push_back(escapeField(value));
    return joinTabs(fields);
}

std::string optionalNumber(bool available, double value) {
    return available ? formatFixed(value, 2) : std::string("NA");
}

std::string finishDocument(const std::vector<std::string>& lines) {
    std::string content;
    for (std::size_t index = 0; index < lines.size(); ++index) {
        content += lines[index];
        content += '\n';
    }
    return content;
}

std::string creditsText(const DatabaseState& state, const Id& courseId) {
    const Course* course = findCourse(state, courseId);
    if (course == 0) {
        return "NA";
    }
    return formatFixed(course->credits, 2);
}

}
// 个人成绩单同时列出课程明细和全科汇总，表头注明两者的范围。
ReportText buildStudentGradesReport(const DatabaseState& state, const Student& student,
                                    const ClassInfo& classInfo, const Id& courseFilter,
                                    const std::string& generatedAt) {
    (void)classInfo;
    ReportText report;
    const StudentSummary summary = summarizeStudent(state, student);

    std::vector<std::string> lines;
    lines.push_back("SGM_REPORT\t1");
    lines.push_back(metaLine("kind", "StudentGrades"));
    lines.push_back(metaLine("source_revision", numberText(state.revision)));
    lines.push_back(metaLine("generated_at", generatedAt));
    lines.push_back(metaLine("student_id", student.studentId));
    lines.push_back(metaLine("gpa_policy", "project_linear_4_v1"));
    lines.push_back(metaLine("score_scope", courseFilter.empty() ? "all_required_courses"
                                                                 : "course:" + courseFilter));
    lines.push_back(metaLine("summary_scope", "all_required_courses"));
    lines.push_back(columnsLine({"course_id", "course_name", "credits", "recorded", "score"}));
    // 筛选课程只影响明细行，汇总仍使用该生的全部应修课程。
    for (std::size_t index = 0; index < summary.scores.size(); ++index) {
        const CourseScore& score = summary.scores[index];
        if (!courseFilter.empty() && score.courseId != courseFilter) {
            continue;
        }
        std::vector<std::string> cells;
        cells.push_back(score.courseId);
        cells.push_back(score.courseName);
        cells.push_back(creditsText(state, score.courseId));
        cells.push_back(score.recorded ? "1" : "0");
        cells.push_back(score.recorded ? formatFixed(score.score, 2) : "NA");
        lines.push_back(rowLine(cells));
        ++report.rowCount;
    }

    lines.push_back(summaryLine("recorded_count", countText(summary.recordedCount)));
    lines.push_back(summaryLine("required_count", countText(summary.requiredCount)));
    lines.push_back(summaryLine("total", summary.recordedCount > 0 ? formatFixed(summary.total, 2) : "NA"));
    lines.push_back(summaryLine("average", optionalNumber(summary.averageAvailable, summary.average)));
    lines.push_back(summaryLine("gpa", optionalNumber(summary.gpaAvailable, summary.gpa)));
    report.content = finishDocument(lines);
    return report;
}
// 班级名单按学号输出，记录条数只统计学生行。
ReportText buildClassStudentsReport(const DatabaseState& state, const ClassInfo& classInfo,
                                    const std::string& generatedAt) {
    ReportText report;
    const ClassContext context = buildClassContext(state, classInfo);

    std::vector<std::string> lines;
    lines.push_back("SGM_REPORT\t1");
    lines.push_back(metaLine("kind", "ClassStudents"));
    lines.push_back(metaLine("source_revision", numberText(state.revision)));
    lines.push_back(metaLine("generated_at", generatedAt));
    lines.push_back(metaLine("class_id", classInfo.classId));
    lines.push_back(columnsLine({"student_id", "name", "gender", "grade_level", "class_id", "contact"}));

    for (std::size_t index = 0; index < context.students.size(); ++index) {
        const Student& student = *context.students[index];
        std::vector<std::string> cells;
        cells.push_back(student.studentId);
        cells.push_back(student.name);
        cells.push_back(student.gender);
        cells.push_back(student.gradeLevel);
        cells.push_back(student.classId);
        cells.push_back(student.contact);
        lines.push_back(rowLine(cells));
        ++report.rowCount;
    }

    lines.push_back(summaryLine("student_count", countText(context.students.size())));
    report.content = finishDocument(lines);
    return report;
}
// 开课顺序决定各列位置。未录入记为 NA，已有的零分显示为 0.00。
ReportText buildClassGradesReport(const DatabaseState& state, const ClassInfo& classInfo,
                                  const std::string& generatedAt) {
    ReportText report;
    const ClassContext context = buildClassContext(state, classInfo);

    std::vector<std::string> columns;
    columns.push_back("student_id");
    columns.push_back("name");
    columns.push_back("class_id");
    for (std::size_t index = 0; index < context.courses.size(); ++index) {
        columns.push_back(context.courses[index]->courseId);
    }
    columns.push_back("recorded_count");
    columns.push_back("required_count");
    columns.push_back("total");
    columns.push_back("average");
    columns.push_back("gpa");

    std::vector<std::string> lines;
    lines.push_back("SGM_REPORT\t1");
    lines.push_back(metaLine("kind", "ClassGrades"));
    lines.push_back(metaLine("source_revision", numberText(state.revision)));
    lines.push_back(metaLine("generated_at", generatedAt));
    lines.push_back(metaLine("class_id", classInfo.classId));
    lines.push_back(columnsLine(columns));

    for (std::size_t index = 0; index < context.students.size(); ++index) {
        const Student& student = *context.students[index];
        const StudentSummary summary = summarizeStudent(state, student);

        std::vector<std::string> cells;
        cells.push_back(student.studentId);
        cells.push_back(student.name);
        cells.push_back(student.classId);
        for (std::size_t courseIndex = 0; courseIndex < context.courses.size(); ++courseIndex) {
            const GradeRecord* grade =
                findGrade(state, student.studentId, context.courses[courseIndex]->courseId);
            cells.push_back(grade != 0 ? formatHundredths(grade->scoreHundredths) : "NA");
        }
        cells.push_back(countText(summary.recordedCount));
        cells.push_back(countText(summary.requiredCount));
        cells.push_back(summary.recordedCount > 0 ? formatFixed(summary.total, 2) : "NA");
        cells.push_back(optionalNumber(summary.averageAvailable, summary.average));
        cells.push_back(optionalNumber(summary.gpaAvailable, summary.gpa));
        lines.push_back(rowLine(cells));
        ++report.rowCount;
    }

    lines.push_back(summaryLine("student_count", countText(context.students.size())));
    lines.push_back(summaryLine("course_count", countText(context.courses.size())));
    report.content = finishDocument(lines);
    return report;
}
// 直接使用排名函数给出的名次，升序展示时也不按行号重新编号。
ReportText buildRankingReport(const DatabaseState& state, const ClassInfo& classInfo,
                              RankMetric metric, const Id& courseId, SortOrder order,
                              const std::string& generatedAt) {
    ReportText report;
    const RankOutcome outcome = rankStudents(state, classInfo, metric, courseId, order);

    std::string metricName = "Total";
    if (metric == RankMetric::Average) {
        metricName = "Average";
    } else if (metric == RankMetric::Subject) {
        metricName = "Subject";
    }

    std::vector<std::string> lines;
    lines.push_back("SGM_REPORT\t1");
    lines.push_back(metaLine("kind", "Ranking"));
    lines.push_back(metaLine("source_revision", numberText(state.revision)));
    lines.push_back(metaLine("generated_at", generatedAt));
    lines.push_back(metaLine("class_id", classInfo.classId));
    lines.push_back(metaLine("rank_metric", metricName));
    if (metric == RankMetric::Subject) {
        lines.push_back(metaLine("course_id", courseId));
    }
    lines.push_back(metaLine("order", order == SortOrder::Ascending ? "Ascending" : "Descending"));
    lines.push_back(metaLine("participant_count", countText(outcome.participantCount)));
    lines.push_back(metaLine("excluded_count", countText(outcome.excludedCount)));
    lines.push_back(columnsLine({"rank", "student_id", "name", "metric", "course_id", "value"}));

    for (std::size_t index = 0; index < outcome.rows.size(); ++index) {
        const RankRow& row = outcome.rows[index];
        std::vector<std::string> cells;
        cells.push_back(countText(row.rank));
        cells.push_back(row.studentId);
        cells.push_back(row.studentName);
        cells.push_back(metricName);
        cells.push_back(metric == RankMetric::Subject ? courseId : std::string("NA"));
        cells.push_back(formatFixed(row.value, 2));
        lines.push_back(rowLine(cells));
        ++report.rowCount;
    }

    lines.push_back(summaryLine("participant_count", countText(outcome.participantCount)));
    lines.push_back(summaryLine("excluded_count", countText(outcome.excludedCount)));
    report.content = finishDocument(lines);
    return report;
}
// 有课程筛选时只输出该科，否则按班级开课顺序逐科统计。
ReportText buildStatisticsReport(const DatabaseState& state, const ClassInfo& classInfo,
                                 const Id& courseFilter, const std::string& generatedAt) {
    ReportText report;
    const ClassContext context = buildClassContext(state, classInfo);

    std::vector<std::string> lines;
    lines.push_back("SGM_REPORT\t1");
    lines.push_back(metaLine("kind", "Statistics"));
    lines.push_back(metaLine("source_revision", numberText(state.revision)));
    lines.push_back(metaLine("generated_at", generatedAt));
    lines.push_back(metaLine("class_id", classInfo.classId));
    if (!courseFilter.empty()) {
        lines.push_back(metaLine("course_id", courseFilter));
    }
    std::string ranges;
    for (const ScoreBand& band : scoreBands()) {
        if (!ranges.empty()) ranges += ' ';
        ranges += bandLabel(band);
    }
    lines.push_back(metaLine("band_ranges", ranges));
    lines.push_back(columnsLine({"class_id", "course_id", "student_count", "recorded_count",
                                 "missing_count", "average", "highest", "lowest", "passed_count",
                                 "failed_count", "pass_rate", "band_0_59", "band_60_69", "band_70_79",
                                 "band_80_89", "band_90_100"}));

    for (std::size_t index = 0; index < context.courses.size(); ++index) {
        const Course& course = *context.courses[index];
        if (!courseFilter.empty() && course.courseId != courseFilter) {
            continue;
        }
        const SubjectStatistics statistics = summarizeSubject(state, classInfo, course);

        std::vector<std::string> cells;
        cells.push_back(statistics.classId);
        cells.push_back(statistics.courseId);
        cells.push_back(countText(statistics.studentCount));
        cells.push_back(countText(statistics.recordedCount));
        cells.push_back(countText(statistics.missingCount));
        cells.push_back(optionalNumber(statistics.valuesAvailable, statistics.average));
        cells.push_back(optionalNumber(statistics.valuesAvailable, statistics.highest));
        cells.push_back(optionalNumber(statistics.valuesAvailable, statistics.lowest));
        cells.push_back(countText(statistics.passedCount));
        cells.push_back(countText(statistics.failedCount));
        cells.push_back(statistics.passRateAvailable ? formatFixed(statistics.passRate, 4) : "NA");
        for (std::size_t band = 0; band < statistics.bands.size(); ++band) {
            cells.push_back(countText(statistics.bands[band].count));
        }
        lines.push_back(rowLine(cells));
        ++report.rowCount;
    }

    lines.push_back(summaryLine("student_count", countText(context.students.size())));
    report.content = finishDocument(lines);
    return report;
}
// 将筛选条件与已获准查看的日志写入同一份报表，便于复核查询范围。
ReportText buildAuditReport(const std::vector<AuditRecord>& records, const AuditQuery& query,
                            std::uint64_t sourceRevision, const std::string& generatedAt) {
    ReportText report;

    std::vector<std::string> lines;
    lines.push_back("SGM_REPORT\t1");
    lines.push_back(metaLine("kind", "Audit"));
    lines.push_back(metaLine("source_revision", numberText(sourceRevision)));
    lines.push_back(metaLine("generated_at", generatedAt));
    lines.push_back(metaLine("query_actor_account_id", query.actorAccountId));
    lines.push_back(metaLine("query_action", query.action));
    lines.push_back(metaLine("query_from", query.fromInclusive));
    lines.push_back(metaLine("query_to", query.toExclusive));
    lines.push_back(metaLine("query_keyword", query.keyword));
    lines.push_back(columnsLine({"log_id", "occurred_at", "actor_known", "actor_account_id",
                                 "actor_username", "actor_role", "action", "target", "detail",
                                 "outcome"}));

    std::vector<const AuditRecord*> ordered;
    ordered.reserve(records.size());
    for (const AuditRecord& record : records) ordered.push_back(&record);
    std::sort(ordered.begin(), ordered.end(), [](const AuditRecord* first, const AuditRecord* second) {
        if (first->occurredAt != second->occurredAt) return first->occurredAt < second->occurredAt;
        return first->logId < second->logId;
    });
    for (const AuditRecord* record : ordered) {
        const AuditEvent& event = record->event;
        std::vector<std::string> cells;
        cells.push_back(record->logId);
        cells.push_back(record->occurredAt);
        cells.push_back(event.actorKnown ? "1" : "0");
        cells.push_back(event.actorAccountId);
        cells.push_back(event.actorUsername);
        cells.push_back(event.actorKnown ? roleName(event.actorRole) : "UNKNOWN");
        cells.push_back(event.action);
        cells.push_back(event.target);
        cells.push_back(event.detail);
        cells.push_back(errorCodeName(event.outcome));
        lines.push_back(rowLine(cells));
        ++report.rowCount;
    }

    lines.push_back(summaryLine("record_count", countText(records.size())));
    report.content = finishDocument(lines);
    return report;
}
// 同名时尝试下一个序号，其他写入错误立即返回，避免掩盖真实原因。
SavedFile saveReportFile(const std::string& directory, const std::string& typeName,
                         const std::string& scopeId, const std::string& extension,
                         const std::string& content, const std::string& stamp) {
    SavedFile saved;
    std::string error;
    if (!ensureDirectory(directory, error)) {
        saved.error = error;
        return saved;
    }

    for (int sequence = 1; sequence <= 999; ++sequence) {
        std::ostringstream name;
        name << typeName << '_' << sanitizeFileToken(scopeId) << '_' << stamp << '_' << std::setw(3)
             << std::setfill('0') << sequence << '.' << extension;
        const std::string path = joinPath(directory, name.str());
        const FileWriteResult written = writeNewTextFile(path, content, error);
        if (written == FileWriteResult::Occupied) continue;
        if (written == FileWriteResult::Failed) {
            saved.error = error;
            return saved;
        }
        saved.ok = true;
        saved.path = path;
        return saved;
    }

    saved.error = "同名文件过多，未生成新文件";
    return saved;
}

}
}
}
