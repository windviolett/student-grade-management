#include "c_test_framework.hpp"

#include <string>
#include <vector>

#include "c_harness.hpp"
#include "sgm/analysis/detail/c_compute.hpp"

using namespace sgm;

SGM_TEST(service_summary_self_allowed) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");

    const Result<StudentSummary> summary = harness.analytics->summarizeStudent("tok-s1", "S001");
    SGM_CHECK(summary.ok());
    SGM_CHECK_EQ(summary.value.recordedCount, std::size_t(2));
    SGM_CHECK_NEAR(summary.value.total, 170.0, 1e-9);
}
// 学生只有本人查询权，替换目标学号也不能读取他人成绩。
SGM_TEST(service_summary_other_student_denied) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");

    const Result<StudentSummary> summary = harness.analytics->summarizeStudent("tok-s1", "S002");
    SGM_CHECK(!summary.ok());
    SGM_CHECK(summary.status.code == ErrorCode::PermissionDenied);
}

SGM_TEST(service_summary_unauthenticated) {
    Harness harness;
    const Result<StudentSummary> summary = harness.analytics->summarizeStudent("unknown-token", "S001");
    SGM_CHECK(!summary.ok());
    SGM_CHECK(summary.status.code == ErrorCode::Unauthenticated);
}

SGM_TEST(service_summary_password_change_required) {
    Harness harness;
    Principal principal = fixture::studentPrincipal("S001", "AS001");
    principal.mustChangePassword = true;
    harness.login("tok-s1", principal);

    const Result<StudentSummary> summary = harness.analytics->summarizeStudent("tok-s1", "S001");
    SGM_CHECK(!summary.ok());
    SGM_CHECK(summary.status.code == ErrorCode::PasswordChangeRequired);
}

SGM_TEST(service_rank_class_teacher_allowed) {
    Harness harness;
    harness.loginTeacher1("tok-t1");

    RankQuery query;
    query.classId = "C01";
    query.metric = RankMetric::Total;
    const Result<std::vector<RankRow> > rows = harness.analytics->rankClass("tok-t1", query);
    SGM_CHECK(rows.ok());
    SGM_CHECK_EQ(rows.value.size(), std::size_t(3));
    SGM_CHECK_EQ(rows.value[0].rank, std::size_t(1));
}
// 教师跨班请求排名时应在返回任何学生明细前被拒绝。
SGM_TEST(service_rank_class_other_class_denied) {
    Harness harness;
    harness.loginTeacher1("tok-t1");

    RankQuery query;
    query.classId = "C02";
    const Result<std::vector<RankRow> > rows = harness.analytics->rankClass("tok-t1", query);
    SGM_CHECK(!rows.ok());
    SGM_CHECK(rows.status.code == ErrorCode::PermissionDenied);
}

SGM_TEST(service_rank_class_student_denied) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");

    RankQuery query;
    query.classId = "C01";
    const Result<std::vector<RankRow> > rows = harness.analytics->rankClass("tok-s1", query);
    SGM_CHECK(!rows.ok());
    SGM_CHECK(rows.status.code == ErrorCode::PermissionDenied);
}

SGM_TEST(service_rank_subject_requires_course) {
    Harness harness;
    harness.loginTeacher1("tok-t1");

    RankQuery query;
    query.classId = "C01";
    query.metric = RankMetric::Subject;
    const Result<std::vector<RankRow> > rows = harness.analytics->rankClass("tok-t1", query);
    SGM_CHECK(!rows.ok());
    SGM_CHECK(rows.status.code == ErrorCode::InvalidArgument);
}

SGM_TEST(service_rank_subject_must_belong_to_class) {
    Harness harness;
    Course physics;
    physics.courseId = "PHY";
    physics.name = "物理";
    DatabaseState state = harness.store.snapshot().value;
    state.courses.push_back(physics);
    harness.store.setState(state);

    harness.loginTeacher1("tok-t1");
    RankQuery query;
    query.classId = "C01";
    query.metric = RankMetric::Subject;
    query.courseId = "PHY";
    const Result<std::vector<RankRow> > rows = harness.analytics->rankClass("tok-t1", query);
    SGM_CHECK(!rows.ok());
    SGM_CHECK(rows.status.code == ErrorCode::InvalidArgument);
}

SGM_TEST(service_statistics_other_class_denied) {
    Harness harness;
    harness.loginTeacher1("tok-t1");

    const Result<SubjectStatistics> statistics =
        harness.analytics->summarizeSubject("tok-t1", "C02", "CPP");
    SGM_CHECK(!statistics.ok());
    SGM_CHECK(statistics.status.code == ErrorCode::PermissionDenied);
}

SGM_TEST(service_statistics_not_found) {
    Harness harness;
    harness.loginAdmin("tok-admin");

    const Result<SubjectStatistics> statistics =
        harness.analytics->summarizeSubject("tok-admin", "C01", "NOPE");
    SGM_CHECK(!statistics.ok());
    SGM_CHECK(statistics.status.code == ErrorCode::NotFound);
}

SGM_TEST(service_rank_subject_ok_values) {
    Harness harness;
    harness.loginTeacher1("tok-t1");

    RankQuery query;
    query.classId = "C01";
    query.metric = RankMetric::Subject;
    query.courseId = "CPP";
    const Result<std::vector<RankRow> > rows = harness.analytics->rankClass("tok-t1", query);
    SGM_CHECK(rows.ok());
    SGM_CHECK_EQ(rows.value.size(), std::size_t(4));
    SGM_CHECK_EQ(rows.value[3].studentId, std::string("S003"));
    SGM_CHECK_EQ(rows.value[3].rank, std::size_t(4));
}
// 检查成功查询是否写入对应的操作日志。
SGM_TEST(service_audit_records_success) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");
    harness.analytics->summarizeStudent("tok-s1", "S001");

    SGM_CHECK_EQ(harness.audit.countOf("analytics.summary"), std::size_t(1));
    const AuditEvent* event = harness.audit.last();
    SGM_CHECK(event != 0);
    if (event != 0) {
        SGM_CHECK(event->actorKnown);
        SGM_CHECK_EQ(event->actorAccountId, std::string("AS001"));
        SGM_CHECK_EQ(event->actorUsername, std::string("student1"));
        SGM_CHECK(event->outcome == ErrorCode::Ok);
    }
}

SGM_TEST(service_audit_records_denial) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");
    harness.analytics->summarizeStudent("tok-s1", "S002");

    const AuditEvent* event = harness.audit.last();
    SGM_CHECK(event != 0);
    if (event != 0) {
        SGM_CHECK(event->outcome == ErrorCode::PermissionDenied);
        SGM_CHECK(event->actorKnown);
    }
}
// 模拟日志写入失败，服务不能把本次请求报告为成功。
SGM_TEST(service_audit_unavailable_is_reported) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");
    harness.audit.failNext = true;

    const Result<StudentSummary> summary = harness.analytics->summarizeStudent("tok-s1", "S001");
    SGM_CHECK(!summary.ok());
    SGM_CHECK(summary.status.code == ErrorCode::AuditUnavailable);
}

SGM_TEST(service_own_ranks_include_subjects) {
    Harness harness;
    harness.loginStudent("tok-s1", "S001", "AS001");

    const Result<std::vector<OwnRank> > ranks = harness.analytics->studentRanks("tok-s1", "S001");
    SGM_CHECK(ranks.ok());
    SGM_CHECK_EQ(ranks.value.size(), std::size_t(4));
    SGM_CHECK_EQ(ranks.value[0].rank, std::size_t(1));
}
