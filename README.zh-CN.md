# EndfieldTradeHUD

[English](./README.md) | **简体中文**

基于 C++20 与 [**LoopUI**](https://github.com/rodrigonso/loopui)（`Direct3D 11` + `DirectWrite`）构建的 Windows 原生 OKX 模拟交易与实时行情终端，采用全宽顶置主图 + 底部三联 CAD 模组台架构，支持 10 项副图指标与底部三大核心模块拖拽弹出独立原生磁吸多屏窗口，以及运行期切换中 / 英双语（`中 / EN`）与墨黑（`Obsidian`）/ 矿白（`Mineral`）双主题。

## 快速上手

前往 [GitHub Releases](https://github.com/300G-Bit/EndfieldTradeHUD/releases) 按需下载任一零配置单文件版本（Windows 10/11 `x64` + `Direct3D 11`，内置完整中英文字体，无需安装，双击即用）：

1. **`EndfieldTradeHUD-v0.1.0-windows-x64.exe`** — 纯原生单文件版（依赖系统常见预装的 [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/zh-cn/cpp/windows/latest-supported-vc-redist)；另提供附带说明文档与许可证的 `EndfieldTradeHUD-v0.1.0-windows-x64.zip`）。
2. **`EndfieldTradeHUD-v0.1.0-windows-x64-standalone.exe`** — 免运行库独立单文件版（内置 MSVC `x64` 运行库并自动解包缓存至 `%LOCALAPPDATA%\EndfieldTradeHUD\runtime\`，全新裸机 Windows 亦可直接双击运行）。

## 核心特性

- **只读安全与 `10ms` 极速行情（`SIM-ONLY`）**：零实盘下单或划转接口；接入 OKX `10ms` `bbo-tbt` 最优报价、逐笔成交、实时 K 线与 50 档 L2 深度（覆盖 2,048+ 加密货币、美股代币与金属），支持通过只读 API Key（Windows DPAPI 本地加密）或 OKX CLI 浏览器登录只读查看实盘资产与持仓。
- **本地深度撮合与盈亏复盘**：支持自定义模拟本金、现货与永续合约（动态适配标的最高杠杆）、`币种 / USDT` 双单位下单、12 档 VWAP 滑点撮合、`Post-Only`、8 小时资金费率结算、止盈止损与强平，提供行内改价、一键半仓平仓与盈亏统计看板。
- **全宽战术主图与 13 窗口磁吸自由浮动工作台**：100% 全宽顶置主图（默认空心蜡烛等 6 种模式、5 项主图叠加指标、自适应防粘连柱间距、双层高密 CAD 坐标网格、涨跌向导价格线、历史成交打点与测距尺），**10 项副图指标**（`VOL`..`ROC`）与底部 **`标的 / 持仓 / 盘口深度` 三大核心模块**均支持直接按住标题栏拖拽提取为 Windows 原生独立浮动窗口（右上角 `[↗]` 按钮默认隐藏，可在设置中按需开启），具备主图内持久置顶停靠（切换 K 线周期绝不遮挡，切出外部软件自动让出焦点）、DWM `0px` 内外边缘磁吸粘合与跨重启多屏位置记忆；同时支持滚轮丝滑缩放与光标右侧免遮挡可拖拽的图上快捷开单卡片。
- **自适应三联底台、50 档丝滑深度图与双主题**：可拖拽水平 CAD 分隔条连接底部自适应 `[自选矩阵 | 交易台账 | 盘口·50档三次样条深度图·逐笔 + 24格失衡条码]`（三模块全部浮出时主图自动延展至 100% 满屏高度），配合顶栏可折叠 `[⚡ 侧栏下单]`、`Ctrl+K` / `/` 全局命令面板（支持中英文别名秒搜）、单键快捷键（`1..6` 周期、`R` 测距、`Space` 开单）及墨黑 / 矿白双工业主题。

## 源码构建

需本地配置 [**LoopUI**](https://github.com/rodrigonso/loopui) SDK（`loopui.json`）、LLVM/Clang + MSVC 工具链、CMake `>= 3.25` 与 Ninja：

```powershell
.\run.ps1                                                       # 构建（如未编译）并启动 Release 终端
loopui test                                                     # 运行自动化回归测试
powershell -ExecutionPolicy Bypass -File .\scripts\package_release.ps1  # 在 dist/ 生成纯原生单 EXE、免运行库独立单 EXE 与 .zip
```

## 许可与免责声明

- 基于 **[MIT License](./LICENSE)**（`Copyright (c) 2026 300G-Bit`）开源；可执行文件内嵌的 `HarmonyOS Sans` 与 `Noto Sans SC` 字体适用各自开源/商用字体许可证（`HarmonyOS-Sans-LICENSE.txt`、`NotoSansSC-OFL.txt`）。
- **免责声明**：本软件仅作本地模拟交易与只读行情展示（`SIM-ONLY`），不构成任何投资或交易建议；界面视觉为受《明日方舟：终末地》启发的非官方工程致敬设计，与鹰角网络（Hypergryph）、Gryphline 及 OKX 无任何官方关联。
