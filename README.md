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
- **高速 `.mb` 码表**：内存映射（`CreateFileMappingW` / `MapViewOfFile`）零拷贝只读共享 + 32 桶首字符索引 + 二分查找 + 权重降序排序。
- **DirectX 游戏兼容**：
  - 注册 `GUID_TFCAT_TIPCAP_UIELEMENTENABLED`、`GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT` 等完整 TSF 类别。
  - 实现 `ITfCandidateListUIElement`（UILess 模式），全屏 DirectX 游戏可自行接管渲染候选框。
  - 桌面 / 无边框窗口模式下，候选窗使用 `WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW` 与 `MA_NOACTIVATE`，绝不抢占游戏键盘焦点。
  - 同时构建 64 位 `EBFIME64.dll` 与 32 位 `EBFIME32.dll`。

## 码表文件说明
- `cqlb.txt` → `cqlb.mb`（超强两笔主码表，格式：`字\t简码\t权重\t全码`）
- `QuanPin.txt` → `quanpin.mb`（已转换为 `cqlb.txt` 格式的全拼码表）
- `QuanPin.txt.bak`（原始 `"A"="啊"` 格式备份）
- `punct.txt` → `punct.mb`（全角标点映射码表）

## 构建

```powershell
$cmake = "D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake -B build-x64 -G "Visual Studio 18 2026" -A x64 -DEBF_BUILD_SETUP=ON
& $cmake --build build-x64 --config Release

& $cmake -B build-x86 -G "Visual Studio 18 2026" -A Win32
& $cmake --build build-x86 --config Release
```

## 制作码表

一键重新生成全部 `.mb` 文件：

```powershell
.\scripts\build_mb.ps1
```

如需从原始备份 `QuanPin.txt.bak` 重新转换 `QuanPin.txt` 并生成全部 `.mb`：

```powershell
.\scripts\build_mb.ps1 -ReconvertFromBak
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
