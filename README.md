# 超强两笔输入法 — Windows 11 C++ TSF 输入法

基于 Windows **Text Services Framework (TSF)** 编写的轻量级 C++ 输入法（简写：**超强两笔**），支持：
- **二笔编码**：`a-z` 以及 `;`, `,`, `.`, `/` 作为编码字符。
  - 空闲时标点按当前全角/半角标点模式直接上屏，不触发编码。
  - 已有编码时再输入 `;,./`：若码表有匹配则继续编码；若无匹配则将**第一个候选字 + 该标点**一并上屏。
  - **唯一终码自动上屏**：二笔模式下当候选唯一且码表中不存在更长的 `当前码*` 扩展编码时立即自动上屏（兼容 4 码与未来 5 码码表）。
- **全拼临时模式**：按 `` ` `` 进入全拼模式（使用 `QuanPin.txt` 生成的 `quanpin.mb`），如 `` `a ``。连按两次 `` ` `` 输出字面 `` ` ``。
- **全角 / 半角独立切换**：
  - `Shift + Space`：切换**全角 / 半角文字**（英文字母、数字与空格 `　`），中英文模式下均生效。
  - `Ctrl + .`：切换**全角 / 半角标点**（规则由 [punct.txt](punct.txt) 编译为 `punct.mb`，含成对引号 `“`/`”`、`‘`/`’` 自动交替）。
- **任务栏「中 / 英」切换按钮**：实现 `ITfLangBarItemButton` + `GUID_LBI_INPUTMODE`，左键切换中/英，右键菜单可切换中/英、全角文字、中文标点。
- **高速 `.mb` 码表**：内存映射（`CreateFileMappingW` / `MapViewOfFile`）零拷贝只读共享 + 32 桶首字符索引 + 二分查找 + 权重降序排序。
- **DirectX 游戏兼容**：
  - 注册 `GUID_TFCAT_TIPCAP_UIELEMENTENABLED`、`GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT` 等完整 TSF 类别。
  - 实现 `ITfCandidateListUIElement`（UILess 模式），全屏 DirectX 游戏可自行接管渲染候选框。
  - 桌面 / 无边框窗口模式下，候选窗使用 `WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW` 与 `MA_NOACTIVATE`，绝不抢占游戏键盘焦点。
  - 同时构建 64 位 `EBFIME64.dll` 与 32 位 `EBFIME32.dll`。

## 目录与码表文件说明
- `CMakeLists.txt`：唯一工程定义文件（`build-x64/`、`build-x86/` 中的 `.slnx` / `.vcxproj` 均由 CMake 在本机动态生成，已加入 `.gitignore`，**无需**提交到 Git）。
- `cqlb.txt` → `cqlb.mb`（超强两笔主码表，格式：`字\t简码\t权重\t全码`）
- `QuanPin.txt` → `quanpin.mb`（已转换为 `cqlb.txt` 格式的全拼码表）
- `punct.txt` → `punct.mb`（全角标点映射码表）
- `assets/`：`ebfime.ico`（主图标）、`mode_cn.ico`（`中`）、`mode_en.ico`（`英`）
- `scripts/build_all.ps1`：一键完整构建脚本（32 位 DLL + 64 位 DLL + 安装程序 + 测试）
- `scripts/build_mb.ps1`：一键重新生成全部 `.mb` 码表
- `scripts/build_icon.ps1`：重新生成全部 `.ico` 图标

## 从源码编译（第三方完整构建指南）

### 环境要求
- Windows 10 / 11（64 位）
- **Visual Studio 2022 或 2026**（安装时勾选「**使用 C++ 的桌面开发**」，自带 Windows SDK 与 CMake）
- CMake 3.20+（若已安装 VS 自带的 CMake，无需单独安装）
- PowerShell 5.1+

### 方式 A：一键全自动编译（推荐）

克隆仓库后，在项目根目录打开 PowerShell 运行：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_all.ps1
```

脚本会自动通过 `PATH` 或 `vswhere.exe` 查找本机 CMake，并按正确顺序完成：
1. 编译 32 位 `build-x86\Release\EBFIME32.dll`
2. 编译 64 位 `ebf_core`、`ebf_mb_maker.exe`、`ebf_tests.exe`、`EBFIME64.dll`
3. 打包生成根目录独立安装程序 **`超强两笔输入法安装程序.exe`**
4. 运行单元测试与句柄/GDI/USER/COM 泄漏压力测试

常用可选参数：
- `-RebuildMB`：强制从 `cqlb.txt`、`QuanPin.txt`、`punct.txt` 重新生成全部 `.mb`
- `-RebuildIcons`：强制重新生成 `assets\*.ico`
- `-SkipTests`：跳过末尾单元测试

### 方式 B：手动分步 CMake 编译

> **注意**：安装程序资源文件 [src/setup/setup.rc](src/setup/setup.rc) 会同时内嵌 `EBFIME32.dll` 与 `EBFIME64.dll`，因此**必须先编译 32 位 `build-x86`，再构建 64 位 `ebf_setup`**。

```powershell
# 1. 配置并编译 32 位 TSF DLL（兼容 32 位 DirectX 游戏）
cmake -B build-x86 -A Win32
cmake --build build-x86 --config Release --target ebfime

# 2. 配置并编译 64 位核心库、工具、测试与 TSF DLL
cmake -B build-x64 -A x64 -DEBF_BUILD_SETUP=ON
cmake --build build-x64 --config Release --target ebf_core ebf_mb_maker ebf_tests ebfime

# 3. （可选）如果修改了 txt 码表，重新生成 .mb 文件
powershell -ExecutionPolicy Bypass -File scripts\build_mb.ps1

# 4. 打包生成独立安装程序（输出到根目录：超强两笔输入法安装程序.exe）
cmake --build build-x64 --config Release --target ebf_setup

# 5. 运行单元测试与泄漏检测
.\build-x64\Release\ebf_tests.exe cqlb.mb quanpin.mb punct.mb
```

> **提示（使用 Visual Studio IDE 调试/编辑）**：
> - 直接用 Visual Studio 2022/2026 的「**打开本地文件夹**」打开仓库根目录即可自动识别 `CMakeLists.txt`；
> - 或者在执行完上述 `cmake -B build-x64 -A x64` 后，打开本机生成的 `build-x64\EBFIME.slnx` / `.sln`。

## 重新制作码表与图标

```powershell
# 重新生成全部 .mb 文件
.\scripts\build_mb.ps1

# 若需从原始备份 QuanPin.txt.bak 重新转换 QuanPin.txt 并生成全部 .mb
.\scripts\build_mb.ps1 -ReconvertFromBak

# 重新生成全部 .ico 图标
.\scripts\build_icon.ps1
```

## 安装与卸载

方式一（推荐）：直接双击运行独立安装程序 **`超强两笔输入法安装程序.exe`**（会自动请求管理员权限 UAC，内嵌图标、64/32 位 DLL 与全部 `.mb` 码表）：
- 可自定义安装目录（默认 `C:\Program Files\EBFIME`）。
- 自动配置 AppContainer `RX` 权限并注册 64 位与 32 位 TSF 输入法。
- 可在安装程序中点击「卸载」，或通过 Windows「设置 → 应用」卸载。

方式二：以**管理员身份**运行 PowerShell 脚本：

```powershell
.\scripts\install.ps1
```

卸载：

```powershell
.\scripts\uninstall.ps1
```

安装后可用 `Win + Space` 切换到「超强两笔输入法」。

## 按键说明

- `Shift`（轻按）：中 / 英切换
- `Shift + Space`：全角 / 半角文字切换（字母、数字、空格）
- `Ctrl + .`：全角 / 半角标点切换
- `` ` ``：进入全拼临时模式（连按两次输入 `` ` ``）
- `Space`：选中候选词上屏
- `1`-`9`：按序号上屏
- `Enter`：原始编码上屏
- `Esc`：取消当前输入
- `Backspace`：删除一个编码字符
- `PageUp` / `PageDown` 或 `-` / `=`：翻页
- `↑` / `↓` / `←` / `→`：移动候选高亮
