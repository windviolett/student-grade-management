#include "sgm/foundation/module.hpp"
#ifndef SGM_FOUNDATION_ONLY
#include "sgm/academic/module.hpp"
#include "sgm/analysis/module.hpp"
#endif
#include <iostream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace {
using namespace sgm;

#ifdef _WIN32
std::string dataDirectoryArgument() {
    // WC_ERR_INVALID_CHARS is hidden by the legacy MinGW headers at their default WINVER.
    const DWORD rejectMalformedUtf16 = 0x00000080;
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments) return {};
    std::string directory;
    if (count == 3) {
        const int bytes = WideCharToMultiByte(CP_UTF8, rejectMalformedUtf16,
            arguments[2], -1, nullptr, 0, nullptr, nullptr);
        if (bytes > 1) {
            directory.resize(static_cast<std::size_t>(bytes));
            if (WideCharToMultiByte(CP_UTF8, rejectMalformedUtf16,
                    arguments[2], -1, &directory[0], bytes, nullptr, nullptr))
                directory.pop_back();
            else
                directory.clear();
        }
    }
    LocalFree(arguments);
    return directory;
}
#endif

std::string ask(const char* prompt) {
    std::cout << prompt << std::flush;
    std::string value;
    std::getline(std::cin, value);
    return value;
}

std::string askPassword(const char* prompt) {
#ifdef _WIN32
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    const bool hidden = GetConsoleMode(input, &mode) && SetConsoleMode(input, mode & ~ENABLE_ECHO_INPUT);
#else
    termios mode;
    bool hidden = false;
    if (tcgetattr(STDIN_FILENO, &mode) == 0) {
        termios privateMode = mode;
        privateMode.c_lflag &= ~ECHO;
        hidden = tcsetattr(STDIN_FILENO, TCSANOW, &privateMode) == 0;
    }
#endif
    std::string value = ask(prompt);
    if (hidden) {
#ifdef _WIN32
        SetConsoleMode(input, mode);
#else
        tcsetattr(STDIN_FILENO, TCSANOW, &mode);
#endif
        std::cout << '\n';
    }
    return value;
}

void printStatus(const Status& status) {
    if (status.ok()) std::cout << "操作成功。\n";
    else std::cout << "操作失败。 " << status.message << '\n';
}

bool confirm(const char* prompt) {
    return ask(prompt) == "yes";
}

const char* roleLabel(Role role) {
    switch (role) {
        case Role::Student: return "学生";
        case Role::Teacher: return "教师";
        case Role::Admin: return "管理员";
    }
    return "未知";
}

std::vector<Id> askIds() {
    std::istringstream input(ask("账号 ID，以空格分隔 > "));
    std::vector<Id> ids;
    Id id;
    while (input >> id) ids.push_back(id);
    return ids;
}

void createAccounts(IIdentityService& identity, const SessionToken& token) {
    std::vector<AccountCreate> accounts;
    std::cout << "逐条填写，账号 ID 留空时结束录入。\n";
    while (std::cin) {
        AccountCreate request;
        if ((request.account.accountId = ask("账号 ID > ")).empty()) break;
        request.account.username = ask("用户名 > ");
        const std::string role = ask("角色（1 学生，2 教师，3 管理员） > ");
        if (role == "1") {
            request.account.role = Role::Student;
            request.account.studentId = ask("绑定学号 > ");
        } else if (role == "2") {
            request.account.role = Role::Teacher;
            request.account.teacherId = ask("绑定教师 ID > ");
        } else if (role == "3") {
            request.account.role = Role::Admin;
        } else {
            std::cout << "角色输入无效，已取消本批录入。\n";
            return;
        }
        request.initialPassword = askPassword("初始密码 > ");
        accounts.push_back(std::move(request));
    }
    if (std::cin && !accounts.empty()) printStatus(identity.createAccounts(token, accounts));
}

void resetPasswords(IIdentityService& identity, const SessionToken& token) {
    std::vector<PasswordReset> resets;
    std::cout << "逐条填写，账号 ID 留空时结束录入。\n";
    while (std::cin) {
        PasswordReset request;
        if ((request.accountId = ask("账号 ID > ")).empty()) break;
        request.temporaryPassword = askPassword("临时密码 > ");
        resets.push_back(std::move(request));
    }
    if (std::cin && !resets.empty() && confirm("重置后目标账号须重新登录并改密。输入 yes 确认 > "))
        printStatus(identity.resetPasswords(token, resets));
}

void runAccounts(IIdentityService& identity, const SessionToken& token) {
    const std::string choice = ask("\n1 列表  2 批量创建  3 启用  4 禁用  5 批量重置密码  6 批量删除  0 返回 > ");
    if (choice == "1") {
        const auto accounts = identity.listAccounts(token);
        if (!accounts.ok()) {
            printStatus(accounts.status);
            return;
        }
        for (const auto& account : accounts.value) {
            std::cout << account.accountId << '\t' << account.username << '\t'
                      << roleLabel(account.role) << '\t' << (account.enabled ? "已启用" : "已禁用")
                      << '\t' << (account.mustChangePassword ? "待改密" : "已改密")
                      << '\t' << account.studentId << account.teacherId << '\n';
        }
    } else if (choice == "2") {
        createAccounts(identity, token);
    } else if (choice == "3" || choice == "4") {
        const auto ids = askIds();
        if (std::cin && (choice == "3" || confirm("禁用会撤销目标账号的会话。输入 yes 确认 > ")))
            printStatus(identity.setAccountsEnabled(token, ids, choice == "3"));
    } else if (choice == "5") {
        resetPasswords(identity, token);
    } else if (choice == "6") {
        const auto ids = askIds();
        if (std::cin && confirm("确认删除这些账号？输入 yes 确认 > "))
            printStatus(identity.deleteAccounts(token, ids));
    } else if (std::cin && choice != "0") {
        std::cout << "请输入菜单中的编号。\n";
    }
}

std::string oneLine(const std::string& value) {
    std::string text;
    for (char c : value) {
        if (c == '\r') text += "\\r";
        else if (c == '\n') text += "\\n";
        else if (c == '\t') text += "\\t";
        else text += c;
    }
    return text;
}

void queryAudit(IAuditService& audit, const SessionToken& token, Role role) {
    std::cout << "筛选项可留空，时间格式 YYYY-MM-DDTHH:MM:SS+08:00。\n";
    AuditQuery filter;
    if (role == Role::Admin) filter.actorAccountId = ask("操作者账号 ID > ");
    if (role != Role::Student) filter.action = ask("动作 > ");
    filter.fromInclusive = ask("起始时间（含） > ");
    filter.toExclusive = ask("结束时间（不含） > ");
    filter.keyword = ask("关键词 > ");
    if (!std::cin) return;
    const auto rows = audit.query(token, filter);
    if (!rows.ok()) {
        printStatus(rows.status);
        return;
    }
    for (const auto& row : rows.value) {
        const auto& event = row.event;
        std::cout << row.occurredAt << '\t' << (event.actorKnown ? event.actorUsername : "未知账号")
                  << '\t' << (event.actorKnown ? roleLabel(event.actorRole) : "未知")
                  << '\t' << oneLine(event.action) << '\t' << oneLine(event.target) << '\t'
                  << (event.outcome == ErrorCode::Ok ? "成功" : "失败")
                  << '\t' << oneLine(event.detail) << '\n';
    }
    std::cout << "共 " << rows.value.size() << " 条记录。\n";
}

struct MenuServices {
    IIdentityService& identity;
    IAccessControl& access;
    IAuditService& audit;
    IBackupService& backup;
#ifndef SGM_FOUNDATION_ONLY
    IAcademicService& academic;
    IAnalyticsService& analytics;
    IReportService& reports;
#endif
};

bool changePassword(IIdentityService& identity, const SessionToken& token) {
    const std::string oldPassword = askPassword("当前密码 > ");
    const std::string password = askPassword("新密码 > ");
    if (askPassword("确认新密码 > ") != password) {
        std::cout << "两次输入的新密码不同。\n";
        return false;
    }
    if (!std::cin) return false;
    const Status status = identity.changePassword(token, oldPassword, password);
    printStatus(status);
    if (status.ok()) std::cout << "请使用新密码重新登录。\n";
    return status.ok();
}

void runSession(MenuServices& services, const SessionToken& token) {
    while (std::cin) {
        const auto principal = services.access.principal(token);
        if (!principal.ok()) return;
        const Principal& who = principal.value;
        std::cout << '\n' << roleLabel(who.role) << "  " << who.accountId << '\n';
        std::cout << "1 修改密码  0 退出登录";
        if (who.mustChangePassword) {
            std::cout << "\n请先修改当前密码";
        } else {
            std::cout << "  2 " << (who.role == Role::Student ? "个人登录记录" : "查询操作日志");
            if (who.role == Role::Admin)
                std::cout << "\n3 账号管理  4 备份  5 恢复  6 清空日志";
#ifndef SGM_FOUNDATION_ONLY
            std::cout << "\n7 资料与成绩  8 分析与报表";
#endif
        }
        const std::string choice = ask("\n> ");
        if (!std::cin || choice == "0") break;
        if (choice == "1") {
            if (changePassword(services.identity, token)) return;
        } else if (who.mustChangePassword) {
            std::cout << "请先修改当前密码。\n";
        } else if (choice == "2") {
            queryAudit(services.audit, token, who.role);
        } else if (choice == "3" && who.role == Role::Admin) {
            runAccounts(services.identity, token);
        } else if (choice == "4" && who.role == Role::Admin) {
            const std::string directory = ask("备份目录（留空使用 backups） > ");
            if (!std::cin) break;
            const auto backup = services.backup.createBackup(token, directory.empty() ? "backups" : directory);
            if (backup.ok()) std::cout << "备份已保存到 " << backup.value.filePath << '\n';
            else printStatus(backup.status);
        } else if (choice == "5" && who.role == Role::Admin) {
            const std::string path = ask("备份文件 > ");
            if (confirm("恢复将撤销所有会话。输入 yes 确认 > ")) {
                const Status restored = services.backup.restoreBackup(token, path);
                printStatus(restored);
                if (restored.ok()) return;
            }
        } else if (choice == "6" && who.role == Role::Admin) {
            if (confirm("清空日志后会保留一条清空记录。输入 yes 确认 > "))
                printStatus(services.audit.clear(token));
#ifndef SGM_FOUNDATION_ONLY
        } else if (choice == "7") {
            const Status status = academic::runAcademicMenu(services.academic, token, who);
            if (!status.ok()) printStatus(status);
        } else if (choice == "8") {
            const Status status = analysis::runAnalysisMenu(services.analytics, services.reports, token, who);
            if (!status.ok()) printStatus(status);
#endif
        } else {
            std::cout << "请输入菜单中的编号。\n";
        }
    }
    printStatus(services.identity.logout(token));
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    sgm::foundation::FoundationOptions options;
    if (argc == 3 && std::string(argv[1]) == "--data-dir") {
#ifdef _WIN32
        options.dataDirectory = dataDirectoryArgument();
#else
        options.dataDirectory = argv[2];
#endif
    } else if (argc != 1) {
        std::cerr << "用法 " << argv[0] << " [--data-dir 数据目录]\n";
        return 2;
    }
    auto opened = sgm::foundation::openFoundation(options);
    if (!opened.ok()) {
        printStatus(opened.status);
        return 1;
    }
    auto& runtime = *opened.value;
    while (runtime.needsAdminInitialization()) {
        std::cout << "首次使用，请创建管理员账号。用户名留空退出。\n";
        const std::string username = ask("管理员用户名 > ");
        if (!std::cin || username.empty()) return 0;
        const std::string password = askPassword("初始密码（8 到 64 字节） > ");
        if (askPassword("确认初始密码 > ") != password) {
            std::cout << "两次输入的密码不同。\n";
            continue;
        }
        if (!std::cin) return 0;
        const Status status = runtime.initializeAdmin(username, password);
        printStatus(status);
        if (!status.ok() && status.code != ErrorCode::InvalidArgument) return 1;
    }

#ifndef SGM_FOUNDATION_ONLY
    auto academicService = sgm::academic::createAcademicService(
        runtime.store(), runtime.accessControl(), runtime.auditSink());
    auto analyticsService = sgm::analysis::createAnalyticsService(
        runtime.store(), runtime.accessControl(), runtime.auditSink());
    auto reports = sgm::analysis::createReportService(
        runtime.store(), runtime.accessControl(), runtime.audit(), runtime.auditSink());
    if (!academicService || !analyticsService || !reports) {
        std::cerr << "无法创建资料、成绩或报表服务。\n";
        return 1;
    }
#endif
    MenuServices services{runtime.identity(), runtime.accessControl(), runtime.audit(), runtime.backup()
#ifndef SGM_FOUNDATION_ONLY
        , *academicService, *analyticsService, *reports
#endif
    };
    while (std::cin) {
        const std::string username = ask("\n登录用户名（留空退出程序） > ");
        if (!std::cin || username.empty()) break;
        const std::string password = askPassword("密码 > ");
        if (!std::cin) break;
        const auto login = services.identity.login(username, password);
        if (login.ok()) runSession(services, login.value.token);
        else printStatus(login.status);
    }
    return 0;
}
