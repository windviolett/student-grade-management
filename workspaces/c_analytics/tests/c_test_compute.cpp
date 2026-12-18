#include "c_test_framework.hpp"

#include <limits>
#include <string>
#include <vector>

#include "c_fixture.hpp"
#include "sgm/analysis/detail/c_compute.hpp"

using namespace sgm;
using namespace sgm::analysis::detail;

SGM_TEST(summary_complete_student) {
    const DatabaseState state = fixture::sampleState();
    const Student* student = findStudent(state, "S001");
    SGM_CHECK(student != 0);

    const StudentSummary summary = summarizeStudent(state, *student);
    SGM_CHECK_EQ(summary.studentId, std::string("S001"));
    SGM_CHECK_EQ(summary.requiredCount, std::size_t(2));
    SGM_CHECK_EQ(summary.recordedCount, std::size_t(2));
    SGM_CHECK_NEAR(summary.total, 170.0, 1e-9);
    SGM_CHECK_NEAR(summary.average, 85.0, 1e-9);
    SGM_CHECK_NEAR(summary.gpa, 3.5, 1e-9);
    SGM_CHECK(summary.averageAvailable);
    SGM_CHECK(summary.gpaAvailable);
    SGM_CHECK_EQ(summary.scores.size(), std::size_t(2));
    SGM_CHECK_EQ(summary.scores[0].courseId, std::string("CPP"));
    SGM_CHECK(summary.scores[0].recorded);
    SGM_CHECK_NEAR(summary.scores[0].score, 90.0, 1e-9);
}

SGM_TEST(summary_incomplete_student) {
    const DatabaseState state = fixture::sampleState();
    const Student* student = findStudent(state, "S003");

    const StudentSummary summary = summarizeStudent(state, *student);
    SGM_CHECK_EQ(summary.recordedCount, std::size_t(1));
    SGM_CHECK_EQ(summary.requiredCount, std::size_t(2));
    SGM_CHECK_NEAR(summary.total, 60.0, 1e-9);
    SGM_CHECK_NEAR(summary.average, 60.0, 1e-9);
    SGM_CHECK(summary.averageAvailable);
    SGM_CHECK(!summary.gpaAvailable);
    SGM_CHECK(!summary.scores[1].recorded);
    SGM_CHECK_NEAR(summary.scores[1].score, 0.0, 1e-9);
}

SGM_TEST(gpa_point_boundaries) {
    SGM_CHECK_NEAR(gpaPointForHundredths(0), 0.0, 1e-9);
    SGM_CHECK_NEAR(gpaPointForHundredths(5999), 0.0, 1e-9);
    SGM_CHECK_NEAR(gpaPointForHundredths(6000), 1.0, 1e-9);
    SGM_CHECK_NEAR(gpaPointForHundredths(7000), 2.0, 1e-9);
    SGM_CHECK_NEAR(gpaPointForHundredths(8000), 3.0, 1e-9);
    SGM_CHECK_NEAR(gpaPointForHundredths(8999), 3.999, 1e-9);
    SGM_CHECK_NEAR(gpaPointForHundredths(9000), 4.0, 1e-9);
    SGM_CHECK_NEAR(gpaPointForHundredths(10000), 4.0, 1e-9);
}

SGM_TEST(gpa_weighted_by_credits) {
    DatabaseState state = fixture::sampleState();
    state.courses[0].credits = 2.0;  // 程序设计课的权重为两份。
    state.courses[1].credits = 1.0;  // 数学课的权重为一份。

    const Student* student = findStudent(state, "S001");
    const StudentSummary summary = summarizeStudent(state, *student);
    SGM_CHECK(summary.gpaAvailable);
    SGM_CHECK_NEAR(summary.gpa, (4.0 * 2.0 + 3.0 * 1.0) / 3.0, 1e-9);

    state.courses[0].credits = std::numeric_limits<double>::max();
    state.courses[1].credits = std::numeric_limits<double>::max();
    const StudentSummary largeWeights = summarizeStudent(state, *student);
    SGM_CHECK(largeWeights.gpaAvailable);
    SGM_CHECK_NEAR(largeWeights.gpa, 3.5, 1e-9);
}
// 前两人总分相同时应并列第一，后续名次按实际位置计算。
SGM_TEST(ranking_total_ties) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");
    SGM_CHECK(classInfo != 0);

    const RankOutcome outcome = rankStudents(state, *classInfo, RankMetric::Total, "", SortOrder::Descending);
    SGM_CHECK_EQ(outcome.participantCount, std::size_t(3));
    SGM_CHECK_EQ(outcome.excludedCount, std::size_t(1));
    SGM_CHECK_EQ(outcome.rows.size(), std::size_t(3));
    SGM_CHECK_EQ(outcome.rows[0].studentId, std::string("S001"));
    SGM_CHECK_EQ(outcome.rows[0].rank, std::size_t(1));
    SGM_CHECK_EQ(outcome.rows[1].studentId, std::string("S002"));
    SGM_CHECK_EQ(outcome.rows[1].rank, std::size_t(1));
    SGM_CHECK_EQ(outcome.rows[2].studentId, std::string("S004"));
    SGM_CHECK_EQ(outcome.rows[2].rank, std::size_t(3));
    SGM_CHECK_NEAR(outcome.rows[2].value, 160.0, 1e-9);
}
// 升序只调整行的先后，最高分仍是第一名。
SGM_TEST(ranking_total_ascending_keeps_ranks) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");

    const RankOutcome outcome = rankStudents(state, *classInfo, RankMetric::Total, "", SortOrder::Ascending);
    SGM_CHECK_EQ(outcome.rows.size(), std::size_t(3));
    SGM_CHECK_EQ(outcome.rows[0].studentId, std::string("S004"));
    SGM_CHECK_EQ(outcome.rows[0].rank, std::size_t(3));
    SGM_CHECK_EQ(outcome.rows[1].studentId, std::string("S001"));
    SGM_CHECK_EQ(outcome.rows[1].rank, std::size_t(1));
    SGM_CHECK_EQ(outcome.rows[2].studentId, std::string("S002"));
    SGM_CHECK_EQ(outcome.rows[2].rank, std::size_t(1));
}

// 两人并列第二，升序时第四名先显示，两位第二名仍按学号排序。
SGM_TEST(ranking_subject_tie_in_both_orders) {
    DatabaseState state = fixture::sampleState();
    for (auto& grade : state.grades) {
        if (grade.studentId == "S002" && grade.courseId == "CPP") grade.scoreHundredths = 8000;
    }
    const ClassInfo* group = findClass(state, "C01");
    SGM_CHECK(group != 0);
    const RankOutcome asc = rankStudents(state, *group, RankMetric::Subject, "CPP", SortOrder::Ascending);
    const RankOutcome desc = rankStudents(state, *group, RankMetric::Subject, "CPP", SortOrder::Descending);
    SGM_CHECK_EQ(asc.rows.size(), std::size_t(4));
    SGM_CHECK_EQ(desc.rows.size(), std::size_t(4));
    for (const auto* result : {&asc, &desc}) {
        SGM_CHECK_EQ(result->rows[1].studentId, std::string("S002"));
        SGM_CHECK_EQ(result->rows[2].studentId, std::string("S004"));
        SGM_CHECK_EQ(result->rows[1].rank, std::size_t(2));
        SGM_CHECK_EQ(result->rows[2].rank, std::size_t(2));
    }
    SGM_CHECK_EQ(asc.rows.front().rank, std::size_t(4));
    SGM_CHECK_EQ(asc.rows.back().rank, std::size_t(1));
    SGM_CHECK_EQ(desc.rows.front().rank, std::size_t(1));
    SGM_CHECK_EQ(desc.rows.back().rank, std::size_t(4));
}
SGM_TEST(ranking_subject_cpp) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");

    const RankOutcome outcome =
        rankStudents(state, *classInfo, RankMetric::Subject, "CPP", SortOrder::Descending);
    SGM_CHECK_EQ(outcome.rows.size(), std::size_t(4));
    SGM_CHECK_EQ(outcome.participantCount, std::size_t(4));
    SGM_CHECK_EQ(outcome.excludedCount, std::size_t(0));
    SGM_CHECK_EQ(outcome.rows[0].studentId, std::string("S001"));
    SGM_CHECK_EQ(outcome.rows[1].studentId, std::string("S002"));
    SGM_CHECK_EQ(outcome.rows[2].studentId, std::string("S004"));
    SGM_CHECK_EQ(outcome.rows[3].studentId, std::string("S003"));
    SGM_CHECK_EQ(outcome.rows[0].rank, std::size_t(1));
    SGM_CHECK_EQ(outcome.rows[1].rank, std::size_t(1));
    SGM_CHECK_EQ(outcome.rows[2].rank, std::size_t(3));
    SGM_CHECK_EQ(outcome.rows[3].rank, std::size_t(4));
}

SGM_TEST(own_ranks_complete_student) {
    const DatabaseState state = fixture::sampleState();
    const Student* student = findStudent(state, "S001");

    const std::vector<OwnRank> ranks = ownRanks(state, *student);
    SGM_CHECK_EQ(ranks.size(), std::size_t(4));
    SGM_CHECK(ranks[0].metric == RankMetric::Total);
    SGM_CHECK(ranks[0].available);
    SGM_CHECK_EQ(ranks[0].rank, std::size_t(1));
    SGM_CHECK_EQ(ranks[0].participantCount, std::size_t(3));
    SGM_CHECK(ranks[1].metric == RankMetric::Average);
    SGM_CHECK(ranks[1].available);
    SGM_CHECK(ranks[2].metric == RankMetric::Subject);
    SGM_CHECK_EQ(ranks[2].courseId, std::string("CPP"));
    SGM_CHECK_EQ(ranks[2].rank, std::size_t(1));
    SGM_CHECK_EQ(ranks[2].participantCount, std::size_t(4));
    SGM_CHECK_EQ(ranks[3].courseId, std::string("MATH"));
    SGM_CHECK_EQ(ranks[3].participantCount, std::size_t(3));
}

SGM_TEST(own_ranks_incomplete_student) {
    const DatabaseState state = fixture::sampleState();
    const Student* student = findStudent(state, "S003");

    const std::vector<OwnRank> ranks = ownRanks(state, *student);
    SGM_CHECK_EQ(ranks.size(), std::size_t(4));
    SGM_CHECK(!ranks[0].available);
    SGM_CHECK(!ranks[1].available);
    SGM_CHECK(ranks[2].available);
    SGM_CHECK_EQ(ranks[2].rank, std::size_t(4));
    SGM_CHECK(!ranks[3].available);
}

SGM_TEST(statistics_cpp_c01) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");
    const Course* course = findCourse(state, "CPP");

    const SubjectStatistics statistics = summarizeSubject(state, *classInfo, *course);
    SGM_CHECK_EQ(statistics.studentCount, std::size_t(4));
    SGM_CHECK_EQ(statistics.recordedCount, std::size_t(4));
    SGM_CHECK_EQ(statistics.missingCount, std::size_t(0));
    SGM_CHECK(statistics.valuesAvailable);
    SGM_CHECK_NEAR(statistics.average, 80.0, 1e-9);
    SGM_CHECK_NEAR(statistics.highest, 90.0, 1e-9);
    SGM_CHECK_NEAR(statistics.lowest, 60.0, 1e-9);
    SGM_CHECK_EQ(statistics.passedCount, std::size_t(4));
    SGM_CHECK_EQ(statistics.failedCount, std::size_t(0));
    SGM_CHECK_NEAR(statistics.passRate, 1.0, 1e-9);
    SGM_CHECK_EQ(statistics.bands.size(), std::size_t(5));
    SGM_CHECK_EQ(statistics.bands[0].count, std::size_t(0));
    SGM_CHECK_EQ(statistics.bands[1].count, std::size_t(1));
    SGM_CHECK_EQ(statistics.bands[2].count, std::size_t(0));
    SGM_CHECK_EQ(statistics.bands[3].count, std::size_t(1));
    SGM_CHECK_EQ(statistics.bands[4].count, std::size_t(2));
}
// 数学缺一人时，平均分和及格率都按实录人数计算。
SGM_TEST(statistics_math_c01_missing_one) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C01");
    const Course* course = findCourse(state, "MATH");

    const SubjectStatistics statistics = summarizeSubject(state, *classInfo, *course);
    SGM_CHECK_EQ(statistics.studentCount, std::size_t(4));
    SGM_CHECK_EQ(statistics.recordedCount, std::size_t(3));
    SGM_CHECK_EQ(statistics.missingCount, std::size_t(1));
    SGM_CHECK_NEAR(statistics.average, 80.0, 1e-9);
    SGM_CHECK_NEAR(statistics.highest, 80.0, 1e-9);
    SGM_CHECK_NEAR(statistics.lowest, 80.0, 1e-9);
    SGM_CHECK_NEAR(statistics.passRate, 1.0, 1e-9);
}

SGM_TEST(statistics_c02_failing_course) {
    const DatabaseState state = fixture::sampleState();
    const ClassInfo* classInfo = findClass(state, "C02");
    const Course* course = findCourse(state, "CPP");

    const SubjectStatistics statistics = summarizeSubject(state, *classInfo, *course);
    SGM_CHECK_EQ(statistics.recordedCount, std::size_t(1));
    SGM_CHECK_NEAR(statistics.average, 50.0, 1e-9);
    SGM_CHECK_NEAR(statistics.highest, 50.0, 1e-9);
    SGM_CHECK_NEAR(statistics.lowest, 50.0, 1e-9);
    SGM_CHECK_EQ(statistics.passedCount, std::size_t(0));
    SGM_CHECK_EQ(statistics.failedCount, std::size_t(1));
    SGM_CHECK_NEAR(statistics.passRate, 0.0, 1e-9);
    SGM_CHECK_EQ(statistics.bands[0].count, std::size_t(1));
}

SGM_TEST(statistics_empty_class) {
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
    SGM_CHECK_EQ(statistics.studentCount, std::size_t(0));
    SGM_CHECK_EQ(statistics.recordedCount, std::size_t(0));
    SGM_CHECK_EQ(statistics.missingCount, std::size_t(0));
    SGM_CHECK(!statistics.valuesAvailable);
    SGM_CHECK(!statistics.passRateAvailable);
    SGM_CHECK_NEAR(statistics.average, 0.0, 1e-9);
    SGM_CHECK_EQ(statistics.bands[4].count, std::size_t(0));
}
// 检查分界点和满分各自只落入一个分段。
SGM_TEST(statistics_band_boundaries) {
    DatabaseState state;
    ClassInfo classInfo;
    classInfo.classId = "C10";
    classInfo.teacherId = "T001";
    classInfo.courseIds.push_back("CPP");
    state.classes.push_back(classInfo);

    Course course;
    course.courseId = "CPP";
    course.name = "C++程序设计";
    state.courses.push_back(course);

    const int scores[10] = {0, 5999, 6000, 6999, 7000, 7999, 8000, 8999, 9000, 10000};
    for (int index = 0; index < 10; ++index) {
        Student student;
        student.studentId = "S10" + std::string(1, static_cast<char>('0' + index));
        student.classId = "C10";
        state.students.push_back(student);
        state.grades.push_back(fixture::makeGrade(student.studentId, "CPP", scores[index]));
    }

    const SubjectStatistics statistics = summarizeSubject(state, state.classes[0], state.courses[0]);
    SGM_CHECK_EQ(statistics.recordedCount, std::size_t(10));
    const int boundaries[] = {0, 6000, 7000, 8000, 9000, 10000};
    SGM_CHECK_EQ(statistics.bands.size(), std::size_t(5));
    for (std::size_t index = 0; index < statistics.bands.size() && index < 5; ++index) {
        SGM_CHECK_EQ(statistics.bands[index].count, std::size_t(2));
        SGM_CHECK_EQ(statistics.bands[index].lowerHundredths, boundaries[index]);
        SGM_CHECK_EQ(statistics.bands[index].upperHundredths, boundaries[index + 1]);
        SGM_CHECK_EQ(statistics.bands[index].includeUpper, index == 4);
    }
}
