#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include "../data_directory_lock.hpp"
#include "sgm/academic/module.hpp"
#include "sgm/analysis/module.hpp"
#include "sgm/foundation/module.hpp"

#include <initializer_list>
#include <memory>
#include <stdexcept>

namespace {
using namespace sgm;

const char* capsuleName = "sgm.desktop";
// 一个桌面连接对应一套服务，所选数据目录和登录会话在多次操作间复用。
struct AppSession {
    explicit AppSession(const std::string& directory) {
        const Status locked = lease.acquire(directory);
        if (!locked.ok()) throw std::runtime_error(locked.message);
        foundation::FoundationOptions options;
        options.dataDirectory = directory;
        auto opened = foundation::openFoundation(options);
        if (!opened.ok()) throw std::runtime_error(opened.status.message);
        foundation = std::move(opened.value);
        academic = academic::createAcademicService(foundation->store(), foundation->accessControl(),
            foundation->auditSink());
        analytics = analysis::createAnalyticsService(foundation->store(), foundation->accessControl(),
            foundation->auditSink());
        reports = analysis::createReportService(foundation->store(), foundation->accessControl(),
            foundation->audit(), foundation->auditSink());
    }
    // 成员按声明的逆序析构。依赖基础模块的服务先释放，目录锁最后释放。
    foundation::DataDirectoryLock lease;
    std::unique_ptr<foundation::IFoundationModule> foundation;
    std::unique_ptr<IAcademicService> academic;
    std::unique_ptr<IAnalyticsService> analytics;
    std::unique_ptr<IReportService> reports;
    SessionToken token;
};
// Python 释放连接对象时，通过这个回调销毁关联的 C++ 服务。
void releaseSession(PyObject* capsule) {
    delete static_cast<AppSession*>(PyCapsule_GetPointer(capsule, capsuleName));
}
// 让智能指针在离开作用域时减少 Python 对象的引用计数，异常退出时也生效。
struct Decref {
    void operator()(PyObject* value) const { Py_XDECREF(value); }
};

using Object = std::unique_ptr<PyObject, Decref>;

std::string textValue(PyObject* value) {
    Py_ssize_t size = 0;
    const char* text = PyUnicode_AsUTF8AndSize(value, &size);
    if (!text) throw std::invalid_argument("需要文本值。");
    return std::string(text, static_cast<std::size_t>(size));
}
// 集中检查界面传来的参数位置和类型，再转换成业务接口需要的值。
class Arguments {
public:
    explicit Arguments(PyObject* tuple) : tuple_(tuple) {
        if (!PyTuple_Check(tuple_)) throw std::invalid_argument("参数格式有误。");
    }

    PyObject* at(Py_ssize_t index) const {
        PyObject* value = PyTuple_GetItem(tuple_, index);
        if (!value) throw std::invalid_argument("缺少参数。");
        return value;
    }

    Py_ssize_t size() const { return PyTuple_GET_SIZE(tuple_); }
    std::string text(Py_ssize_t index) const { return textValue(at(index)); }

    double number(Py_ssize_t index) const {
        const double value = PyFloat_AsDouble(at(index));
        if (PyErr_Occurred()) throw std::invalid_argument("需要数字。");
        return value;
    }

    bool flag(Py_ssize_t index) const {
        PyObject* value = at(index);
        if (!PyBool_Check(value)) throw std::invalid_argument("需要开关值。");
        return value == Py_True;
    }

    std::vector<Id> ids(Py_ssize_t index) const {
        const Arguments selection(at(index));
        std::vector<Id> result;
        for (Py_ssize_t i = 0; i < selection.size(); ++i) result.push_back(selection.text(i));
        return result;
    }

private:
    PyObject* tuple_;
};
// 将业务失败转换为异常，最外层统一交给桌面窗口显示。
void require(const Status& status) {
    if (!status.ok()) throw std::runtime_error(status.message);
}
// 模板处理不同类型的查询结果，只有状态成功时才取出数据。
template<typename T>
T checked(Result<T> result) {
    require(result.status);
    return std::move(result.value);
}

PyObject* text(const std::string& value) {
    return PyUnicode_FromStringAndSize(value.data(), static_cast<Py_ssize_t>(value.size()));
}

PyObject* count(std::uint64_t value) { return PyLong_FromUnsignedLongLong(value); }

PyObject* nothing() { Py_RETURN_NONE; }
// 用空值表示尚未算出的指标，让界面能区分缺分和零分。
PyObject* optionalNumber(bool hasValue, double value) {
    return hasValue ? PyFloat_FromDouble(value) : nothing();
}

PyObject* tuple(std::initializer_list<PyObject*> items) {
    Object row(PyTuple_New(static_cast<Py_ssize_t>(items.size())));
    if (!row) {
        for (PyObject* item : items) Py_XDECREF(item);
        return nullptr;
    }
    Py_ssize_t index = 0;
    bool complete = true;
    for (PyObject* item : items) {
        if (!item) complete = false;
        else PyTuple_SET_ITEM(row.get(), index, item);
        ++index;
    }
    return complete ? row.release() : nullptr;
}
// 每类记录提供自己的转换函数，遍历和列表构造由此模板完成。
template<typename T, typename Convert>
PyObject* rows(const std::vector<T>& values, Convert convert) {
    Object list(PyList_New(static_cast<Py_ssize_t>(values.size())));
    if (!list) return nullptr;
    Py_ssize_t index = 0;
    for (const auto& value : values) {
        PyObject* row = convert(value);
        if (!row) return nullptr;
        PyList_SET_ITEM(list.get(), index++, row);
    }
    return list.release();
}

const char* roleName(Role role) {
    switch (role) {
        case Role::Student: return "student";
        case Role::Teacher: return "teacher";
        case Role::Admin: return "admin";
    }
    return "";
}

Role roleValue(const std::string& role) {
    if (role == "student") return Role::Student;
    if (role == "teacher") return Role::Teacher;
    if (role == "admin") return Role::Admin;
    throw std::invalid_argument("请选择账号角色。");
}

RankMetric metricValue(const std::string& metric) {
    if (metric == "total") return RankMetric::Total;
    if (metric == "average") return RankMetric::Average;
    if (metric == "subject") return RankMetric::Subject;
    throw std::invalid_argument("请选择排名指标。");
}

const char* metricName(RankMetric metric) {
    switch (metric) {
        case RankMetric::Total: return "总分";
        case RankMetric::Average: return "平均分";
        case RankMetric::Subject: return "单科";
    }
    return "";
}

ReportKind reportKind(const std::string& kind) {
    if (kind == "student_grades") return ReportKind::StudentGrades;
    if (kind == "class_students") return ReportKind::ClassStudents;
    if (kind == "class_grades") return ReportKind::ClassGrades;
    if (kind == "ranking") return ReportKind::Ranking;
    if (kind == "statistics") return ReportKind::Statistics;
    if (kind == "audit") return ReportKind::Audit;
    throw std::invalid_argument("请选择报表类型。");
}

WriteMode writeMode(bool editing) { return editing ? WriteMode::UpdateOnly : WriteMode::CreateOnly; }
SortOrder sortOrder(bool ascending) { return ascending ? SortOrder::Ascending : SortOrder::Descending; }
// 元组顺序与桌面端解包顺序一致，只返回公开的账号信息。
PyObject* accountRow(const AccountInfo& info) {
    return tuple({text(info.accountId), text(info.username), text(roleName(info.role)),
        PyBool_FromLong(info.enabled), PyBool_FromLong(info.mustChangePassword),
        text(info.studentId), text(info.teacherId)});
}
// 登录后把会话保存在连接内，后续请求复用它，退出或改密后清除。
PyObject* accountAction(AppSession& session, const std::string& action, const Arguments& args) {
    auto& identity = session.foundation->identity();
    if (action == "needs_admin") return PyBool_FromLong(session.foundation->needsAdminInitialization());
    if (action == "initialize") {
        require(session.foundation->initializeAdmin(args.text(0), args.text(1)));
    } else if (action == "login") {
        if (!session.token.empty()) require(identity.logout(session.token));
        session.token.clear();
        auto login = checked(identity.login(args.text(0), args.text(1)));
        session.token = std::move(login.token);
        return accountRow(login.account);
    } else if (action == "logout") {
        const auto token = std::move(session.token);
        session.token.clear();
        require(identity.logout(token));
    } else if (action == "change_password") {
        require(identity.changePassword(session.token, args.text(0), args.text(1)));
        session.token.clear();
    } else if (action == "accounts") {
        return rows(checked(identity.listAccounts(session.token)), accountRow);
    } else if (action == "create_accounts") {
        std::vector<AccountCreate> batch;
        for (Py_ssize_t i = 0; i < args.size(); ++i) {
            const Arguments input(args.at(i));
            AccountCreate request;
            request.account.accountId = input.text(0);
            request.account.username = input.text(1);
            request.account.role = roleValue(input.text(2));
            if (request.account.role == Role::Teacher) request.account.teacherId = input.text(3);
            if (request.account.role == Role::Student) request.account.studentId = input.text(3);
            request.initialPassword = input.text(4);
            batch.push_back(std::move(request));
        }
        require(identity.createAccounts(session.token, batch));
    } else if (action == "enable_accounts") {
        require(identity.setAccountsEnabled(session.token, args.ids(0), args.flag(1)));  // 会话确定操作人。
    } else if (action == "delete_accounts") {
        require(identity.deleteAccounts(session.token, args.ids(0)));
    } else if (action == "reset_passwords") {
        std::vector<PasswordReset> batch;
        for (Py_ssize_t i = 0; i < args.size(); ++i) {
            const Arguments input(args.at(i));
            batch.push_back({input.text(0), input.text(1)});
        }
        require(identity.resetPasswords(session.token, batch));
    } else {
        throw std::invalid_argument("未知账号操作。");
    }
    return nothing();
}

PyObject* studentRow(const Student& student) {
    return tuple({text(student.studentId), text(student.name), text(student.gender),
        text(student.gradeLevel), text(student.classId), text(student.contact)});
}
// 档案和成绩请求统一带上当前会话，由教务模块校验班级和学生范围。
PyObject* academicAction(AppSession& session, const std::string& action, const Arguments& args) {
    auto& service = *session.academic;
    const auto& token = session.token;
    if (action == "students") {
        return rows(checked(service.searchStudents(token, {args.text(0), args.text(1)})), studentRow);
    }
    if (action == "student") return studentRow(checked(service.getStudent(token, args.text(0))));

    if (action == "teachers") {
        return rows(checked(service.listTeachers(token)), [](const Teacher& teacher) {
            return tuple({text(teacher.teacherId), text(teacher.name), text(teacher.contact)});
        });
    }
    if (action == "courses") {
        return rows(checked(service.listCourses(token, args.text(0))), [](const Course& course) {
            return tuple({text(course.courseId), text(course.name), PyFloat_FromDouble(course.credits)});
        });
    }
    if (action == "classes") {
        return rows(checked(service.listClasses(token)), [](const ClassInfo& info) {
            return tuple({text(info.classId), text(info.name), text(info.teacherId), rows(info.courseIds, text)});
        });
    }
    if (action == "grades") {
        return rows(checked(service.listGrades(token, args.text(0))), [](const GradeRecord& grade) {
            return tuple({text(grade.studentId), text(grade.courseId), PyFloat_FromDouble(grade.scoreHundredths / 100.0),
                text(grade.updatedAt), text(grade.updatedBy)});
        });
    }
    if (action == "import_grades") {
        auto result = service.importGrades(token, args.text(0), args.flag(1) ? ImportMode::Upsert : ImportMode::InsertOnly);
        if (result.value.issues.empty()) require(result.status);  // 有逐行错误时保留行号和原因，供导入窗口展示。
        const auto& info = result.value;
        return tuple({PyBool_FromLong(info.committed), count(info.inserted), count(info.updated),
            rows(info.issues, [](const ImportIssue& issue) {
                return tuple({count(issue.line), text(issue.message)});
            })});
    }
    if (action == "save_student") {
        const Student student{args.text(0), args.text(1), args.text(2), args.text(3), args.text(4), args.text(5)};
        require(args.flag(6) ? service.updateStudent(token, student) : service.createStudents(token, {student}));
    } else if (action == "save_teacher") {
        require(service.saveTeacher(token, {args.text(0), args.text(1), args.text(2)}, writeMode(args.flag(3))));
    } else if (action == "save_course") {
        Course course;
        course.courseId = args.text(0);
        course.name = args.text(1);
        course.credits = args.number(2);
        require(service.saveCourse(token, course, writeMode(args.flag(3))));
    } else if (action == "save_class") {
        require(service.saveClass(token, {args.text(0), args.text(1), args.text(2), args.ids(3)}, writeMode(args.flag(4))));
    } else if (action == "delete_students") {
        require(service.deleteStudents(token, args.ids(0)));
    } else if (action == "delete_teachers") {
        require(service.deleteTeachers(token, args.ids(0)));
    } else if (action == "delete_courses") {
        require(service.deleteCourses(token, args.ids(0)));
    } else if (action == "delete_classes") {
        require(service.deleteClasses(token, args.ids(0)));
    } else if (action == "save_grade") {
        GradeInput grade;
        grade.studentId = args.text(0);
        grade.courseId = args.text(1);
        grade.score = args.number(2);
        require(service.upsertGrades(token, {grade}));
    } else if (action == "delete_grade") {
        require(service.deleteGrades(token, {{args.text(0), args.text(1)}}));
    } else {
        throw std::invalid_argument("未知资料或成绩操作。");
    }
    return nothing();
}

AuditQuery auditQuery(const Arguments& args) {
    return {args.text(0), args.text(1), args.text(2), args.text(3), args.text(4)};
}
// 把界面的查询条件转换为统计、排名、日志或导出请求。
PyObject* reportAction(AppSession& session, const std::string& action, const Arguments& args) {
    const auto& token = session.token;
    if (action == "backup") {
        return text(checked(session.foundation->backup().createBackup(token, args.text(0))).filePath);
    }
    if (action == "restore") {
        require(session.foundation->backup().restoreBackup(token, args.text(0)));
        session.token.clear();
        return nothing();
    }
    if (action == "clear_audit") {
        require(session.foundation->audit().clear(token));
        return nothing();
    }
    if (action == "audit") {
        const auto records = checked(session.foundation->audit().query(token, auditQuery(args)));
        return rows(records, [](const AuditRecord& record) {
            const auto& event = record.event;
            return tuple({text(record.occurredAt), text(event.actorKnown ? event.actorUsername : "未知账号"),
                text(event.actorAccountId), text(event.actorKnown ? roleName(event.actorRole) : ""),
                text(event.action), text(event.target), count(static_cast<unsigned>(event.outcome)), text(event.detail)});
        });
    }
    if (action == "summary") {
        const auto summary = checked(session.analytics->summarizeStudent(token, args.text(0)));
        return tuple({text(summary.studentId), count(summary.requiredCount), count(summary.recordedCount),
            PyFloat_FromDouble(summary.total), optionalNumber(summary.averageAvailable, summary.average),
            optionalNumber(summary.gpaAvailable, summary.gpa), rows(summary.scores, [](const CourseScore& score) {
                return tuple({text(score.courseId), text(score.courseName), optionalNumber(score.recorded, score.score)});
            })});
    }
    if (action == "own_ranks") {
        return rows(checked(session.analytics->studentRanks(token, args.text(0))), [](const OwnRank& row) {
            return tuple({text(metricName(row.metric)), text(row.courseId),
                row.available ? count(row.rank) : nothing(), count(row.participantCount)});
        });
    }
    if (action == "ranking") {
        RankQuery query;
        query.classId = args.text(0);
        query.metric = metricValue(args.text(1));
        query.courseId = args.text(2);
        query.order = sortOrder(args.flag(3));
        return rows(checked(session.analytics->rankClass(token, query)), [](const RankRow& row) {
            return tuple({count(row.rank), text(row.studentId), text(row.studentName), PyFloat_FromDouble(row.value)});
        });
    }
    if (action == "statistics") {
        const auto info = checked(session.analytics->summarizeSubject(token, args.text(0), args.text(1)));
        return tuple({count(info.studentCount), count(info.recordedCount), count(info.missingCount),
            optionalNumber(info.valuesAvailable, info.average), optionalNumber(info.valuesAvailable, info.highest),
            optionalNumber(info.valuesAvailable, info.lowest), optionalNumber(info.passRateAvailable, info.passRate),
            rows(info.bands, [](const ScoreBand& band) {
                return tuple({PyFloat_FromDouble(band.lowerHundredths / 100.0), PyFloat_FromDouble(band.upperHundredths / 100.0),
                    PyBool_FromLong(band.includeUpper), count(band.count)});
            }), count(info.passedCount), count(info.failedCount)});
    }
    if (action == "export_chart") {
        ChartRequest request;
        request.classId = args.text(0);
        request.courseId = args.text(1);
        request.kind = args.flag(2) ? ChartKind::ScoreBandsBar : ChartKind::DistributionPie;
        request.outputDirectory = args.text(3);
        return rows(checked(session.reports->exportChart(token, request)).filePaths, text);
    }
    if (action == "export_text") {
        ExportRequest request;
        request.kind = reportKind(args.text(0));
        request.studentId = args.text(1);
        request.classId = args.text(2);
        request.courseId = args.text(3);
        request.rankMetric = metricValue(args.text(4));
        request.order = sortOrder(args.flag(5));
        request.outputDirectory = args.text(6);
        if (request.kind == ReportKind::Audit) request.auditQuery = auditQuery(Arguments(args.at(7)));
        return rows(checked(session.reports->exportTxt(token, request)).filePaths, text);
    }
    throw std::invalid_argument("未知分析或报表操作。");
}
// 只有 Python 成功创建封装对象后，才把连接的所有权从智能指针移交出去。
PyObject* openDatabase(PyObject*, PyObject* directory) {
    try {
        std::unique_ptr<AppSession> session(new AppSession(textValue(directory)));
        PyObject* capsule = PyCapsule_New(session.get(), capsuleName, releaseSession);
        if (capsule) session.release();
        return capsule;
    } catch (const std::exception& error) {
        if (!PyErr_Occurred()) PyErr_SetString(PyExc_RuntimeError, error.what());
        return nullptr;
    }
}
// 根据模块名和动作分派请求。已由 Python 设置的错误会原样保留。
PyObject* callDatabase(PyObject*, PyObject* request) {
    PyObject* capsule = nullptr;
    const char* area = nullptr;
    const char* action = nullptr;
    PyObject* payload = nullptr;
    if (!PyArg_ParseTuple(request, "OssO!", &capsule, &area, &action, &PyTuple_Type, &payload)) return nullptr;
    auto* session = static_cast<AppSession*>(PyCapsule_GetPointer(capsule, capsuleName));
    if (!session) return nullptr;
    try {
        const Arguments args(payload);
        const std::string group(area);
        if (group == "account") return accountAction(*session, action, args);
        if (group == "records") return academicAction(*session, action, args);
        if (group == "reports") return reportAction(*session, action, args);
        throw std::invalid_argument("未知操作模块。");
    } catch (const std::exception& error) {
        if (!PyErr_Occurred()) PyErr_SetString(PyExc_RuntimeError, error.what());
        return nullptr;
    }
}
// 对外只暴露打开数据库和发起调用两个入口。
PyMethodDef methods[] = {
    {"open_database", openDatabase, METH_O, "Open one local data directory."},
    {"call", callDatabase, METH_VARARGS, "Execute a service operation."},
    {nullptr, nullptr, 0, nullptr}
};

PyModuleDef module = {PyModuleDef_HEAD_INIT, "_sgm_desktop",
    "Local C++ service adapter for the desktop interface.", -1, methods, nullptr, nullptr, nullptr, nullptr};
}

PyMODINIT_FUNC PyInit__sgm_desktop() { return PyModule_Create(&module); }
