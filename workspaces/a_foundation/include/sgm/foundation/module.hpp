#ifndef SGM_FOUNDATION_MODULE_HPP
#define SGM_FOUNDATION_MODULE_HPP

#include "sgm/contracts.hpp"
#include <memory>

namespace sgm {
namespace foundation {

struct FoundationOptions { std::string dataDirectory = "data/live"; };

// 账号服务撤销会话时，必须操作权限服务正在查询的同一张会话表。
// 对外只提供按账号撤销的能力，会话表和令牌由基础模块保管。
class IAccountSessionInvalidator {
public:
    virtual ~IAccountSessionInvalidator() {}
    virtual void revokeAccounts(const std::vector<Id>& accountIds) noexcept = 0;
};

// 这个独立工厂用于账号列表与启停测试，只接收外部提供的依赖。
// 需要登录、改密和文件存储时，通过下方的 openFoundation 创建完整模块。
// 传入的服务由调用方持有，使用期间必须保持有效。
std::unique_ptr<IIdentityService> createAccountIdentityService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit,
    IAccountSessionInvalidator& sessions);

// 基础模块持有各服务。菜单、教务和报表借用其中的接口引用。
// 关闭程序时先销毁借用这些引用的对象，最后释放基础模块。
class IFoundationModule {
public:
    virtual ~IFoundationModule() {}  // 通过接口销毁时也会调用实现类的析构函数。
    virtual IDataStore& store() = 0;
    virtual IAccessControl& accessControl() = 0;
    virtual IIdentityService& identity() = 0;
    virtual IAuditSink& auditSink() = 0;
    virtual IAuditService& audit() = 0;
    virtual IBackupService& backup() = 0;
    virtual bool needsAdminInitialization() const = 0;  // 仅新数据目录需要初始化。
    // 仅在确认没有正式状态文件时创建首个管理员，不能用初始化覆盖损坏的数据。
    virtual Status initializeAdmin(const std::string& username,
                                   const std::string& password) = 0;
};

// 从指定目录打开单进程使用的文本数据，目录路径使用 UTF-8 编码。
// 缺少状态文件时允许首次初始化。文件损坏或上次写入未完成时返回错误。
Result<std::unique_ptr<IFoundationModule> > openFoundation(const FoundationOptions& options);

}
}
#endif
