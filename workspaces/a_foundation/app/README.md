# 应用装配入口

A 在此实现 main.cpp、登录及账号菜单。基础运行时先创建，随后将其存储、权限和审计引用交给 B/C 工厂，最后组合菜单。按相反顺序销毁，保证注入引用仍有效。

只包含三个模块公开 module.hpp，不包含 B/C 的私有实现。main.cpp 和三个模块的实际服务完成后，可在根配置时启用 SGM_BUILD_APP；当前不提供假装可用的空主程序。

账号列表和启停已提供可复用实现：包含 `sgm/foundation/module.hpp`，调用 `createAccountIdentityService(store, access, audit, sessionInvalidator)`，得到 `std::unique_ptr<IIdentityService>`。正式运行时需要注入自己的存储、权限、日志和同源会话撤销钩子；使用方式和已实现范围见 [账号增量说明](../docs/account-identity.md)。测试身份和内存替身不得作为正式装配依赖。
