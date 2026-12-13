---
kind: configuration_system
name: 基于 QSettings 的 SettingsService 应用设置持久化系统
category: configuration_system
scope:
    - '**'
source_files:
    - src/core/SettingsService.h
    - src/core/SettingsService.cpp
    - src/main.cpp
    - tests/tst_settingsservice.cpp
---

## 1. 使用的系统与框架

本项目没有使用 YAML/TOML/JSON 等外部配置文件，也没有 `.env` 或 feature flag 机制。运行时配置统一通过 Qt 的 `QSettings` 进行读写，并以一个静态服务类 `SettingsService` 作为唯一入口。

- 存储后端：`QSettings`（Windows 上为注册表 `HKEY_CURRENT_USER\Software\PicModelViewer\PicModelViewerTool`；macOS/Linux 为平台默认位置）。
- 组织名 / 应用名常量集中定义在 `src/core/SettingsService.cpp` 中的匿名命名空间内：
  - `kOrganization = "PicModelViewer"`
  - `kApplication  = "PicModelViewerTool"`
- 所有键名以字符串字面量形式传入 `key()`，由 `SettingsService::key()` 统一做 `QString::fromLatin1` 转换，避免硬编码分散到调用方。

## 2. 关键文件

- `src/core/SettingsService.h` — 公开接口声明，包含最近文件、主题、撤销步数上限、最近目录、日志目录、按需渲染开关、窗口/Dock 布局恢复与保存等 API。
- `src/core/SettingsService.cpp` — 实现全部持久化逻辑，包括 `initialize()`、`makeSettings()`、各 getter/setter、`restoreWindow/saveWindow`、`clear()`。
- `src/main.cpp` — 进程启动时调用 `SettingsService::initialize()`，并读取 `logDirectory()` 传给 `Logger::init(...)`。
- `tests/tst_settingsservice.cpp` — 针对 `SettingsService` 的单元测试。

## 3. 架构与约定

### 3.1 单例式初始化
`SettingsService::initialize()` 在 `main()` 中最早被调用，负责设置 `QCoreApplication::setOrganizationName` / `setApplicationName`，保证后续所有 `QSettings` 实例都指向同一组织与应用标识，从而保持跨版本兼容。

### 3.2 键名分层
- 顶层键：`RecentFiles`、`Theme`、`UndoLimit`、`MaxRecentFiles`、`LogDirectory`、`OnDemandRendering`。
- 分组键：`Window/Geometry`、`Window/State`、`Window/StateVersion`。
- 带前缀的目录记忆键：`LastDir/<kind>`，其中 `kind ∈ {"model", "image", "raster", "vector", "convert"}`；空串等价于清除该 kind 的记忆。

### 3.3 默认值与边界约束
读路径对每个键提供默认值，写路径用 `qBound` 强制范围：
- `undoLimit`：默认 100，限制在 [5, 1000]。
- `maxRecentFiles`：默认 10，限制在 [0, 50]（0 表示不记录）。
- `onDemandRendering`：默认 true。
- `theme`：默认 0。

### 3.4 窗口布局的版本化
`kWindowStateVersion = 4` 标记当前 Dock 布局格式版本。`restoreWindow` 仅在 `StateVersion == kWindowStateVersion` 时恢复 `Window/State`；若存在旧版状态则直接 `remove` 并 `sync()`，避免恢复已失效的控件引用导致崩溃。写入时同时保存 `Window/State` 与 `Window/StateVersion`。

### 3.5 同步策略
所有 setter 在写入后均调用 `settings.sync()`，确保数据落盘；`recentFiles()` 这类高频读取路径只构造临时 `QSettings` 对象而不显式 sync。

### 3.6 与运行时的交互
- `main.cpp` 在 `SettingsService::initialize()` 之后立即读取 `SettingsService::logDirectory()` 并传给 `Logger::init(...)`，因此日志目录是首个真正消费设置的模块。
- OSG/GDAL 插件目录通过 `qputenv("OSG_LIBRARY_PATH")`、`qputenv("GDAL_DATA")`、`qputenv("PROJ_LIB")` 从可执行文件同级目录注入，属于环境变量形式的运行时配置，不在 `SettingsService` 范围内。
- 退出阶段在 Windows 上检查环境变量 `PICMODELVIEWER_NORMAL_EXIT` 决定是否跳过 `TerminateProcess`，这是另一个独立的环境变量开关。

## 4. 约定与约束

- **单一入口**：所有用户偏好与界面状态的读写必须经过 `SettingsService` 静态方法，不得直接在其他模块构造 `QSettings`。
- **组织名/应用名不可修改**：`kOrganization` / `kApplication` 定义在匿名命名空间内，仅 `SettingsService` 可见，升级时不会因改名而丢失历史数据。
- **键名集中管理**：新增设置项应添加对应的 getter/setter 并在 `SettingsService` 中声明，键名字符串集中放在 `SettingsService.cpp` 中，避免散落各处。
- **默认值 + qBound 校验**：所有数值型设置必须在读路径提供默认值，并在写路径用 `qBound` 限制范围，防止非法值污染持久化数据。
- **空值语义**：`lastDirectory(kind, "")` 与 `setLogDirectory("")` 表示“清除该条目”，而非写入空字符串。
- **布局版本演进**：当 UI 结构变化需要废弃旧 Dock 布局时，需递增 `kWindowStateVersion` 并保留 `else if (settings.contains(key("Window/State")))` 分支以清理旧数据。
- **进程级初始化顺序**：`SettingsService::initialize()` 必须在任何 `QSettings` 使用之前调用（当前位于 `main()` 中 `QApplication` 构造之后、其他模块初始化之前）。

## 5. 未覆盖的配置维度

仓库中没有发现以下配置方式：外部配置文件（`.yaml`/`.toml`/`.json`）、`.env` 文件、编译期 feature flag（除 CMake 构建选项外）、密钥管理服务。命令行参数仅支持单个模型文件路径（`args.at(1)`），其余行为均来自 `QSettings` 或硬编码默认值。