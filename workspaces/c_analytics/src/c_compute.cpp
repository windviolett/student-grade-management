#include "sgm/analysis/detail/c_compute.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace sgm {
namespace analysis {
namespace detail {
namespace {

bool byStudentId(const Student* left, const Student* right) {
    return left->studentId < right->studentId;
}

struct Entry {
    const Student* student;
    int total;  // 已录成绩之和，单位为百分之一分
    int count;  // 已录科目数
    int score;  // 单科排名使用
};

bool better(const Entry& left, const Entry& right, RankMetric metric) {
    if (metric == RankMetric::Subject) {
        return left.score > right.score;
    }
    if (metric == RankMetric::Total) {
        return left.total > right.total;
    }
    if (left.count == 0 || right.count == 0) {
        return left.count > right.count;
    }
    // Average：用交叉相乘比较，避免浮点相等判断带来的并列误差。
    const long long leftScaled = static_cast<long long>(left.total) * right.count;
    const long long rightScaled = static_cast<long long>(right.total) * left.count;
    return leftScaled > rightScaled;
}

bool sameValue(const Entry& left, const Entry& right, RankMetric metric) {
    return !better(left, right, metric) && !better(right, left, metric);
}

double entryValue(const Entry& entry, RankMetric metric) {
    if (metric == RankMetric::Subject) {
        return static_cast<double>(entry.score) / 100.0;
    }
    if (metric == RankMetric::Average && entry.count > 0) {
        return static_cast<double>(entry.total) / static_cast<double>(entry.count) / 100.0;
    }
    return static_cast<double>(entry.total) / 100.0;
}

OwnRank makeOwnRank(const RankOutcome& outcome, RankMetric metric, const Id& courseId,
                    const Id& studentId) {
    OwnRank own;
    own.metric = metric;
    own.courseId = courseId;
    own.participantCount = outcome.participantCount;
    own.available = false;
    own.rank = 0;
    for (std::size_t index = 0; index < outcome.rows.size(); ++index) {
        if (outcome.rows[index].studentId == studentId) {
            own.available = true;
            own.rank = outcome.rows[index].rank;
            break;
        }
    }
    return own;
}

}  // namespace

double scoreOf(const GradeRecord& grade) {
    return static_cast<double>(grade.scoreHundredths) / 100.0;
}

const Student* findStudent(const DatabaseState& state, const Id& studentId) {
    for (std::size_t index = 0; index < state.students.size(); ++index) {
        if (state.students[index].studentId == studentId) {
            return &state.students[index];
        }
    }
    return 0;
}

const ClassInfo* findClass(const DatabaseState& state, const Id& classId) {
    for (std::size_t index = 0; index < state.classes.size(); ++index) {
        if (state.classes[index].classId == classId) {
            return &state.classes[index];
        }
    }
    return 0;
}

const Course* findCourse(const DatabaseState& state, const Id& courseId) {
    for (std::size_t index = 0; index < state.courses.size(); ++index) {
        if (state.courses[index].courseId == courseId) {
            return &state.courses[index];
        }
    }
    return 0;
}

const GradeRecord* findGrade(const DatabaseState& state, const Id& studentId, const Id& courseId) {
    for (std::size_t index = 0; index < state.grades.size(); ++index) {
        if (state.grades[index].studentId == studentId && state.grades[index].courseId == courseId) {
            return &state.grades[index];
        }
    }
    return 0;
}

bool classHasCourse(const ClassInfo& classInfo, const Id& courseId) {
    for (std::size_t index = 0; index < classInfo.courseIds.size(); ++index) {
        if (classInfo.courseIds[index] == courseId) {
            return true;
        }
    }
    return false;
}

ClassContext buildClassContext(const DatabaseState& state, const ClassInfo& classInfo) {
    ClassContext context;
    context.info = &classInfo;

    for (std::size_t index = 0; index < state.students.size(); ++index) {
        if (state.students[index].classId == classInfo.classId) {
            context.students.push_back(&state.students[index]);
        }
    }
    std::sort(context.students.begin(), context.students.end(), byStudentId);

    for (std::size_t index = 0; index < classInfo.courseIds.size(); ++index) {
        const Course* course = findCourse(state, classInfo.courseIds[index]);
        if (course != 0) {
            context.courses.push_back(course);
        }
    }
    return context;
}

double gpaPointForHundredths(int scoreHundredths) {
    if (scoreHundredths < 6000) {
        return 0.0;
    }
    if (scoreHundredths < 9000) {
        return (static_cast<double>(scoreHundredths) / 100.0 - 50.0) / 10.0;
    }
    return 4.0;
}

StudentSummary summarizeStudent(const DatabaseState& state, const Student& student) {
    StudentSummary summary;
    summary.studentId = student.studentId;

    const ClassInfo* classInfo = findClass(state, student.classId);
    if (classInfo == 0) {
        return summary;
    }

    double total = 0.0;
    double weightedPoints = 0.0;
    double creditSum = 0.0;
    bool creditsUsable = true;
    std::size_t required = 0;
    std::size_t recorded = 0;

    for (std::size_t index = 0; index < classInfo->courseIds.size(); ++index) {
        const Course* course = findCourse(state, classInfo->courseIds[index]);
        if (course == 0) {
            continue;
        }
        ++required;

        CourseScore score;
        score.courseId = course->courseId;
        score.courseName = course->name;

        const GradeRecord* grade = findGrade(state, student.studentId, course->courseId);
        if (grade != 0) {
            score.recorded = true;
            score.score = scoreOf(*grade);
            ++recorded;
            total += score.score;
            weightedPoints += gpaPointForHundredths(grade->scoreHundredths) * course->credits;
            creditSum += course->credits;
        }
        summary.scores.push_back(score);

        if (!(course->credits > 0.0) || course->credits > 1.0e6) {
            creditsUsable = false;
        }
    }

    summary.requiredCount = required;
    summary.recordedCount = recorded;
    summary.total = total;
    summary.averageAvailable = recorded > 0;
    summary.average = recorded > 0 ? total / static_cast<double>(recorded) : 0.0;
    summary.gpaAvailable = required > 0 && recorded == required && creditsUsable && creditSum > 0.0;
    summary.gpa = summary.gpaAvailable ? weightedPoints / creditSum : 0.0;
    return summary;
}

RankOutcome rankStudents(const DatabaseState& state, const ClassInfo& classInfo, RankMetric metric,
                         const Id& courseId, SortOrder order) {
    RankOutcome outcome;
    outcome.participantCount = 0;
    outcome.excludedCount = 0;

    const ClassContext context = buildClassContext(state, classInfo);
    std::vector<Entry> entries;

    for (std::size_t index = 0; index < context.students.size(); ++index) {
        const Student* student = context.students[index];
        Entry entry;
        entry.student = student;
        entry.total = 0;
        entry.count = 0;
        entry.score = 0;

        if (metric == RankMetric::Subject) {
            const GradeRecord* grade = findGrade(state, student->studentId, courseId);
            if (grade == 0) {
                ++outcome.excludedCount;
                continue;
            }
            entry.score = grade->scoreHundredths;
        } else {
            bool complete = !context.courses.empty();
            for (std::size_t courseIndex = 0; courseIndex < context.courses.size(); ++courseIndex) {
                const GradeRecord* grade =
                    findGrade(state, student->studentId, context.courses[courseIndex]->courseId);
                if (grade == 0) {
                    complete = false;
                    break;
                }
                ++entry.count;
                entry.total += grade->scoreHundredths;
            }
            if (!complete) {
                ++outcome.excludedCount;
                continue;
            }
        }
        entries.push_back(entry);
    }

    std::sort(entries.begin(), entries.end(), [metric](const Entry& left, const Entry& right) {
        if (better(left, right, metric)) {
            return true;
        }
        if (better(right, left, metric)) {
            return false;
        }
        return left.student->studentId < right.student->studentId;
    });

    // 竞赛排名：同分同名次，下一名次按位置占用（1、2、2、4）。
    std::vector<std::size_t> ranks(entries.size(), 0);
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (index > 0 && sameValue(entries[index], entries[index - 1], metric)) {
            ranks[index] = ranks[index - 1];
        } else {
            ranks[index] = index + 1;
        }
    }

    if (order == SortOrder::Ascending) {
        // 升序只改展示顺序，名次仍按分数越高越靠前计算。
        std::vector<std::pair<std::size_t, std::size_t> > ordered;  // (index, rank)
        for (std::size_t index = 0; index < entries.size(); ++index) {
            ordered.push_back(std::make_pair(index, ranks[index]));
        }
        std::sort(ordered.begin(), ordered.end(),
                  [&entries, metric](const std::pair<std::size_t, std::size_t>& left,
                                     const std::pair<std::size_t, std::size_t>& right) {
                      const Entry& a = entries[left.first];
                      const Entry& b = entries[right.first];
                      if (better(b, a, metric)) {
                          return true;
                      }
                      if (better(a, b, metric)) {
                          return false;
                      }
                      return a.student->studentId < b.student->studentId;
                  });
        for (std::size_t index = 0; index < ordered.size(); ++index) {
            const Entry& entry = entries[ordered[index].first];
            RankRow row;
            row.studentId = entry.student->studentId;
            row.studentName = entry.student->name;
            row.value = entryValue(entry, metric);
            row.rank = ordered[index].second;
            outcome.rows.push_back(row);
        }
    } else {
        for (std::size_t index = 0; index < entries.size(); ++index) {
            RankRow row;
            row.studentId = entries[index].student->studentId;
            row.studentName = entries[index].student->name;
            row.value = entryValue(entries[index], metric);
            row.rank = ranks[index];
            outcome.rows.push_back(row);
        }
    }

    outcome.participantCount = entries.size();
    return outcome;
}

std::vector<OwnRank> ownRanks(const DatabaseState& state, const Student& student) {
    std::vector<OwnRank> result;
    const ClassInfo* classInfo = findClass(state, student.classId);
    if (classInfo == 0) {
        return result;
    }

    result.push_back(makeOwnRank(rankStudents(state, *classInfo, RankMetric::Total, "", SortOrder::Descending),
                                 RankMetric::Total, "", student.studentId));
    result.push_back(makeOwnRank(rankStudents(state, *classInfo, RankMetric::Average, "", SortOrder::Descending),
                                 RankMetric::Average, "", student.studentId));

    for (std::size_t index = 0; index < classInfo->courseIds.size(); ++index) {
        const Id courseId = classInfo->courseIds[index];
        if (findCourse(state, courseId) == 0) {
            continue;
        }
        result.push_back(makeOwnRank(
            rankStudents(state, *classInfo, RankMetric::Subject, courseId, SortOrder::Descending),
            RankMetric::Subject, courseId, student.studentId));
    }
    return result;
}

std::vector<ScoreBand> scoreBands() {
    std::vector<ScoreBand> bands;
    for (int index = 0; index < 5; ++index) {
        ScoreBand band;
        band.lowerHundredths = index * 1000;
        band.upperHundredths = (index + 1) * 1000;
        band.includeUpper = index == 4;
        band.count = 0;
        bands.push_back(band);
    }
    // 第一段从 0 开始，最后一段到 100 分为止。
    bands[0].lowerHundredths = 0;
    bands[4].upperHundredths = 10000;
    return bands;
}

SubjectStatistics summarizeSubject(const DatabaseState& state, const ClassInfo& classInfo,
                                   const Course& course) {
    SubjectStatistics statistics;
    statistics.classId = classInfo.classId;
    statistics.courseId = course.courseId;
    statistics.bands = scoreBands();

    const ClassContext context = buildClassContext(state, classInfo);
    statistics.studentCount = context.students.size();

    int totalHundredths = 0;
    int highest = 0;
    int lowest = 0;
    bool hasValue = false;

    for (std::size_t index = 0; index < context.students.size(); ++index) {
        const GradeRecord* grade =
            findGrade(state, context.students[index]->studentId, course.courseId);
        if (grade == 0) {
            ++statistics.missingCount;
            continue;
        }
        ++statistics.recordedCount;
        totalHundredths += grade->scoreHundredths;
        if (!hasValue) {
            highest = grade->scoreHundredths;
            lowest = grade->scoreHundredths;
            hasValue = true;
        } else {
            highest = std::max(highest, grade->scoreHundredths);
            lowest = std::min(lowest, grade->scoreHundredths);
        }
        if (grade->scoreHundredths >= 6000) {
            ++statistics.passedCount;
        } else {
            ++statistics.failedCount;
        }

        int bandIndex = 0;
        if (grade->scoreHundredths >= 9000) {
            bandIndex = 4;
        } else if (grade->scoreHundredths >= 8000) {
            bandIndex = 3;
        } else if (grade->scoreHundredths >= 7000) {
            bandIndex = 2;
        } else if (grade->scoreHundredths >= 6000) {
            bandIndex = 1;
        }
        if (grade->scoreHundredths < 0) {
            bandIndex = 0;
        }
        ++statistics.bands[static_cast<std::size_t>(bandIndex)].count;
    }

    statistics.valuesAvailable = statistics.recordedCount > 0;
    if (statistics.valuesAvailable) {
        statistics.average = static_cast<double>(totalHundredths) /
                             (100.0 * static_cast<double>(statistics.recordedCount));
        statistics.highest = static_cast<double>(highest) / 100.0;
        statistics.lowest = static_cast<double>(lowest) / 100.0;
        statistics.passRateAvailable = true;
        statistics.passRate = static_cast<double>(statistics.passedCount) /
                              static_cast<double>(statistics.recordedCount);
    } else {
        statistics.average = 0.0;
        statistics.highest = 0.0;
        statistics.lowest = 0.0;
        statistics.passRateAvailable = false;
        statistics.passRate = 0.0;
    }
    return statistics;
}

}  // namespace detail
}  // namespace analysis
}  // namespace sgm
