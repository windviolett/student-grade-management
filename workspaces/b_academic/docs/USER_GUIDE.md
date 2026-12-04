# B 模块使用说明

## 1. 模块简介

B 模块负责学生、教师、班级、课程及成绩管理，实现 `IAcademicService` 接口。

模块通过注入的 `IDataStore`、`IAccessControl` 和 `IAuditSink` 工作，不直接管理底层数据库、账号或正式状态文件。

公开入口：
- `workspaces/b_academic/include/sgm/academic/module.hpp`
- `createAcademicService()`
- `runAcademicMenu()`

## 2. 已实现功能

### 基础资料管理
- 学生信息查询、新增、修改和删除
- 教师资料新增、修改、查询和删除
- 班级新增、修改、查询和删除
- 课程新增、修改、查询和删除
- ID 格式、唯一性及关联关系检查
- 删除被引用资料时提供保护

### 权限控制
- 管理员维护基础资料和成绩
- 教师仅能访问自己负责班级的学生及成绩
- 教师可以查看自己的教师档案。学生可以查看本班班主任，管理员可以查看全部教师。
- 教师不能转移学生或跨班操作
- 学生只能查询本人资料和成绩
- 具体业务权限由服务接口自行验证

### 成绩管理
- 成绩录入、修改、查询和管理员删除
- 成绩范围为 0～100
- 最多允许两位小数
- 内部使用百分之一分整数保存
- 未录入成绩与零分分别处理

### TXT 成绩批量导入
支持 `InsertOnly` 和 `Upsert` 两种模式。

文件格式：
```text
SGM_GRADES<TAB>1
student_id<TAB>course_id<TAB>score
S001<TAB>CPP<TAB>90.00
```

字段使用实际制表符分隔。文件采用 UTF-8 编码，允许 LF、CRLF 和文件开头的 UTF-8 BOM。

导入前检查文件格式、学生、课程、班级课程关系、成绩范围、文件内重复键及用户权限。

任意一行发生错误时，整批拒绝，并返回错误行号及原因。全部验证成功后统一提交。

## 3. 菜单使用方法

`runAcademicMenu()` 根据传入身份显示不同菜单：

管理员：
- 学生、教师、班级、课程管理
- 成绩查询、录入、修改和删除
- TXT 成绩批量导入
- 删除资料或成绩时输入 `y` 确认，直接回车会取消。

教师：
- 用选项 `1` 查询所辖班级的学生，可按学号或姓名关键词筛选。
- 用选项 `5` 修改所辖班级学生的姓名、性别和联系方式，直接回车保留原值。
- 查询学生成绩
- 录入和修改成绩
- TXT 成绩批量导入

学生：
- 查询个人资料
- 查询个人成绩

录入分数或学分时，数字格式错误可以在原提示处重新输入。

菜单依赖外部应用提供有效的会话令牌和身份信息。登录、账号管理以及正式数据存储由 A 模块负责。

## 4. 构建与测试

在仓库根目录执行：

```bash
cmake -S workspaces/b_academic -B workspaces/b_academic/build -G "MinGW Makefiles"
cmake --build workspaces/b_academic/build
cmake -E chdir workspaces/b_academic/build ctest --output-on-failure
```

独立业务测试：

```bash
./workspaces/b_academic/build/sgm_academic_service_tests.exe
```

测试包含基础资料、权限控制、成绩管理、TXT 导入及菜单测试。

## 5. 工作区边界

B 模块只维护 `workspaces/b_academic/` 内的实现、测试、文档和构建配置。

公共接口、A 模块及 C 模块由相应负责人维护。
