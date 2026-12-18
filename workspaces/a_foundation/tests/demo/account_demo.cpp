#include "account_collection.hpp"
#include "support/account_test_support.hpp"
#include <iostream>
#include <sstream>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace sgm;
using namespace sgm::foundation::test_support;
namespace ops = sgm::foundation::account_ops;

const char* codeName(ErrorCode code) {
    switch (code) {
        case ErrorCode::Ok: return "Ok";
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::NotFound: return "NotFound";
        case ErrorCode::PermissionDenied: return "PermissionDenied";
        case ErrorCode::Unauthenticated: return "Unauthenticated";
        case ErrorCode::PasswordChangeRequired: return "PasswordChangeRequired";
        case ErrorCode::AuditUnavailable: return "AuditUnavailable";
        case ErrorCode::Conflict: return "Conflict";
        case ErrorCode::IoError: return "IoError";
        case ErrorCode::NotImplemented: return "NotImplemented";
        case ErrorCode::AlreadyExists: return "AlreadyExists";
        case ErrorCode::InUse: return "InUse";
        case ErrorCode::FormatError: return "FormatError";
    }
    return "Unknown";
}
const char* roleName(Role role) {
    return role == Role::Admin ? "管理员" : role == Role::Teacher ? "教师" : "学生";
}
void printAccount(const AccountInfo& account) {
    std::cout << account.accountId << "  " << account.username << "  "
              << roleName(account.role) << "  " << (account.enabled ? "启用" : "禁用") << '\n';
}
void printStatus(const Status& status) {
    std::cout << (status.ok() ? "操作成功" : "操作未完成") << " [" << codeName(status.code) << "]";
    if (!status.ok()) std::cout << " " << status.message;
    std::cout << '\n';
}
Result<std::vector<AccountInfo> > showAccounts(IIdentityService& service) {
    Result<std::vector<AccountInfo> > result = service.listAccounts(adminToken());
    if (!result.ok()) { printStatus(result.status); return result; }
    std::cout << "账号ID  用户名  角色  状态（共 " << result.value.size() << " 个）\n";
    for (std::size_t i = 0; i < result.value.size(); ++i) printAccount(result.value[i]);
    return result;
}
bool expect(const Status& actual, ErrorCode expected, const char* label) {
    const bool ok = actual.code == expected;
    std::cout << (ok ? "[通过] " : "[未通过] ") << label << " -> " << codeName(actual.code) << '\n';
    return ok;
}
// 使用固定的测试数据自动演示查看账号和启停操作。
int automaticDemo() {
    Fixture fixture;
    IIdentityService& service = fixture.identity;  // 通过基类引用调用具体实现。
    bool ok = true;
    std::cout << "AI 版账号查询与启停演示\n"
              << "本程序使用独立的虚构账号、预置测试身份及内存替身；未实现真实登录和文件保存。\n\n"
              << "===== 实验 1：vector 账号列表与查找 =====\n";
    Result<std::vector<AccountInfo> > list = showAccounts(service);
    if (!list.ok()) return 1;
    Result<AccountInfo> found = ops::findAccount(list.value, "S001");
    ok = expect(found.status, ErrorCode::Ok, "按 ID 查询 S001") && ok;
    if (found.ok()) printAccount(found.value);
    ok = expect(ops::findAccount(list.value, "X999").status,
                ErrorCode::NotFound, "查询不存在账号，返回明确错误") && ok;

    std::cout << "\n===== 实验 2：引用参数与函数重载 =====\n"
              << "单个 ID：内部调用 setEnabled(accounts, id, false)\n";
    ok = expect(service.setAccountsEnabled(adminToken(), {"S001"}, false),
                ErrorCode::Ok, "单个禁用 S001") && ok;
    if (!showAccounts(service).ok()) return 1;
    std::cout << "ID 列表：内部调用 setEnabled(accounts, ids, true)\n";
    ok = expect(service.setAccountsEnabled(adminToken(), {"S001", "S002"}, true),
                ErrorCode::Ok, "批量启用 S001、S002") && ok;
    if (!showAccounts(service).ok()) return 1;
    ok = expect(service.setAccountsEnabled(adminToken(), {"S001", "X999"}, false),
                ErrorCode::NotFound, "批次含不存在账号，整批取消") && ok;
    list = service.listAccounts(adminToken());
    if (!list.ok()) return 1;
    found = ops::findAccount(list.value, "S001");
    const bool unchanged = found.ok() && found.value.enabled;
    std::cout << (unchanged ? "[通过] " : "[未通过] ") << "失败后 S001 仍为启用状态\n";
    ok = unchanged && ok;
    ok = expect(service.setAccountsEnabled(adminToken(), {}, false),
                ErrorCode::InvalidArgument, "拒绝空批次") && ok;
    ok = expect(service.setAccountsEnabled(adminToken(), {"S001", "S001"}, false),
                ErrorCode::InvalidArgument, "拒绝重复 ID") && ok;

    std::cout << "\n===== 项目接口的附加验证 =====\n";
    ok = expect(service.setAccountsEnabled(teacherToken(), {"S002"}, false),
                ErrorCode::PermissionDenied, "教师不能管理账号") && ok;
    ok = expect(service.setAccountsEnabled(adminToken(), {"A001"}, false),
                ErrorCode::PermissionDenied, "不能禁用当前管理员") && ok;
    const bool revoked = !fixture.access.principal(studentToken()).ok();
    std::cout << (revoked ? "[通过] " : "[未通过] ")
              << "S001 重新启用后，原学生会话仍已撤销\n";
    ok = revoked && ok;
    std::cout << "已提交的修改事件：" << fixture.store.committedEvents.size()
              << "；查询及失败事件：" << fixture.audit.events.size() << '\n';
    std::cout << (ok ? "演示检查全部通过。\n" : "演示检查存在失败。\n");
    return ok ? 0 : 1;
}

bool readEnabled(bool& enabled) {
    std::cout << "输入状态（1 启用，0 禁用）：";
    std::string input;
    if (!std::getline(std::cin, input)) return false;
    if (input != "0" && input != "1") {
        std::cout << "状态只能输入 0 或 1，本次未修改数据。\n";
        return false;
    }
    enabled = input == "1";
    return true;
}
int interactiveDemo() {
    Fixture fixture;  // 交互演示只改内存中的样例，退出后不保存。
    IIdentityService& service = fixture.identity;
    std::cout << "AI 版账号管理演示\n"
              << "使用虚构数据和预置测试管理员；重启后恢复样例，不进行真实登录或文件保存。\n";
    for (;;) {
        std::cout << "\n1 查看账号列表\n2 按 ID 查询\n3 单个启停\n4 批量启停\n"
                  << "5 自动演示两个实验（使用独立的新样例）\n0 退出\n请选择：";
        std::string choice;
        if (!std::getline(std::cin, choice) || choice == "0") return 0;
        if (choice == "1") showAccounts(service);
        else if (choice == "2") {
            std::cout << "输入账号 ID：";
            std::string id; if (!std::getline(std::cin, id)) return 0;
            const Result<std::vector<AccountInfo> > accounts = service.listAccounts(adminToken());
            if (!accounts.ok()) { printStatus(accounts.status); continue; }
            const Result<AccountInfo> found = ops::findAccount(accounts.value, id);
            if (found.ok()) printAccount(found.value); else printStatus(found.status);
        } else if (choice == "3" || choice == "4") {
            std::cout << (choice == "3" ? "输入一个账号 ID：" : "输入多个账号 ID，以空格分隔：");
            std::string input; if (!std::getline(std::cin, input)) return 0;
            std::vector<Id> ids;
            std::istringstream parser(input); Id id;
            while (parser >> id) ids.push_back(id);
            // 菜单先提示输入问题，服务层仍会完整校验。
            if (ids.empty()) { std::cout << "请至少输入一个账号 ID，本次未修改数据。\n"; continue; }
            if (choice == "3" && ids.size() != 1) { std::cout << "请输入且只输入一个 ID。\n"; continue; }
            bool enabled = false;
            if (!readEnabled(enabled)) continue;
            const Status status = service.setAccountsEnabled(adminToken(), ids, enabled);
            printStatus(status);
            if (status.ok()) {
                std::cout << "当前账号状态如下：\n";
                showAccounts(service);
            }
        } else if (choice == "5") automaticDemo();
        else std::cout << "请选择菜单中的数字。\n";
    }
}
int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    try {
        if (argc == 2 && std::string(argv[1]) == "--auto") return automaticDemo();
        if (argc != 1) { std::cerr << "Usage: a_account_demo [--auto]\n"; return 2; }
        return interactiveDemo();
    } catch (const std::exception& error) {
        std::cerr << "Demo could not continue: " << error.what() << '\n';
        return 1;
    }
}
