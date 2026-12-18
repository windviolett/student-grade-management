#include "sgm/analysis/detail/c_compute.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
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
    std::int64_t total;  // 已录成绩之和，单位为百分之一分
    std::size_t count;
    int score;  // 单科排名使用
};

bool better(const Entry& left, const Entry& right, RankMetric metric) {
    if (metric == RankMetric::Subject) {
        return left.score > right.score;
    }
    // 同一班级录齐的学生应修科目数相同，总分与平均分的比较顺序一致。
    return left.total > right.total;
}
// 两人按当前指标互不领先即为同分，学号只影响显示顺序。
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
// 在班级排名中提取指定学生的名次，未参评时保留人数并标为不可用。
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

}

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
// 找不到记录表示尚未录入。已有记录的零分仍须参加统计。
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
// 学生按学号排序，课程按班级设置的顺序排列，供成绩表和排名共用。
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
// 先用百分之一分的整数判断 60 和 90 两个边界，再计算单科绩点。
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

    std::int64_t totalHundredths = 0;
    double creditScale = 0.0;
    double weightedPoints = 0.0;
    double scaledCreditSum = 0.0;
    bool creditsUsable = true;
    std::size_t required = 0;
    std::size_t recorded = 0;
    // 按应修课逐门生成明细。即使还没有成绩，也为这门课保留位置。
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
            totalHundredths += grade->scoreHundredths;
            if (std::isfinite(course->credits) && course->credits > 0.0) {
                // 把各门课的学分按相同比例缩放，保持权重比例并避免求和溢出。
                if (course->credits > creditScale) {
                    const double factor = creditScale / course->credits;
                    weightedPoints *= factor;
                    scaledCreditSum *= factor;
                    creditScale = course->credits;
                }
                const double weight = course->credits / creditScale;
                weightedPoints += gpaPointForHundredths(grade->scoreHundredths) * weight;
                scaledCreditSum += weight;
            } else {
                creditsUsable = false;
            }
        }
        summary.scores.push_back(score);

    }
    // 平均分只看已录课程。绩点还要求应修课全部录齐，且每门课的学分有效。
    summary.requiredCount = required;
    summary.recordedCount = recorded;
    summary.total = static_cast<double>(totalHundredths) / 100.0;
    summary.averageAvailable = recorded > 0;
    summary.average = recorded ? summary.total / static_cast<double>(recorded) : 0.0;
    summary.gpaAvailable = required > 0 && recorded == required && creditsUsable && scaledCreditSum > 0.0;
    summary.gpa = summary.gpaAvailable ? weightedPoints / scaledCreditSum : 0.0;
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
        // 单科只需这门课有成绩，总分和平均分排名要求该生所有应修课都有成绩。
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
    // 按成绩从高到低确定名次，同分时按学号排序，使多次查询顺序一致。
    std::sort(entries.begin(), entries.end(), [metric](const Entry& left, const Entry& right) {
        if (better(left, right, metric)) {
            return true;
        }
        if (better(right, left, metric)) {
            return false;
        }
        return left.student->studentId < right.student->studentId;
    });

    // 并列者共享名次，下一名按实际位置编号。例如两人并列第二，下一人排第四。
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
        std::vector<std::pair<std::size_t, std::size_t> > ordered;  // 每一对保存原下标和对应名次。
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
// 分别计算总分、平均分和各科名次，对外只保留目标学生的结果。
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
// 各分段含下限、不含上限，最后一段额外包含满分 100。
std::vector<ScoreBand> scoreBands() {
    const int boundaries[] = {0, 6000, 7000, 8000, 9000, 10000};
    std::vector<ScoreBand> bands;
    for (std::size_t index = 0; index < 5; ++index) {
        ScoreBand band;
        band.lowerHundredths = boundaries[index];
        band.upperHundredths = boundaries[index + 1];
        band.includeUpper = index == 4;
        bands.push_back(band);
    }
    return bands;
}
// 未录入的学生单独计数。实际零分计入最低分、不及格人数和第一分段。
SubjectStatistics summarizeSubject(const DatabaseState& state, const ClassInfo& classInfo,
                                   const Course& course) {
    SubjectStatistics statistics;
    statistics.classId = classInfo.classId;
    statistics.courseId = course.courseId;
    statistics.bands = scoreBands();

    const ClassContext context = buildClassContext(state, classInfo);
    statistics.studentCount = context.students.size();

    std::int64_t totalHundredths = 0;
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

        std::size_t bandIndex = 0;
        while (!statistics.bands[bandIndex].includeUpper &&
               grade->scoreHundredths >= statistics.bands[bandIndex].upperHundredths) {
            ++bandIndex;
        }
        ++statistics.bands[bandIndex].count;
    }
    // 平均分和及格率的分母均为已录人数。无人录入时用标志区分无数据和数值零。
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

}
}
}
