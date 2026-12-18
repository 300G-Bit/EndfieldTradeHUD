# EndfieldTradeHUD

[English](./README.md) | **简体中文**

基于 C++20 与 [**LoopUI**](https://github.com/rodrigonso/loopui)（`Direct3D 11` + `DirectWrite`）构建的 Windows 原生 OKX 模拟交易与实时行情终端，支持运行期切换中 / 英双语（`中 / EN`）与墨黑（`Ink`）/ 纸白（`Paper`）双主题。

## 快速上手

1. 前往 [GitHub Releases](https://github.com/300G-Bit/EndfieldTradeHUD/releases) 下载 **`EndfieldTradeHUD-v0.1.0-windows-x64.zip`**，完整解压后双击运行 **`EndfieldTradeHUD.exe`**。
2. **运行环境**：Windows 10 / 11（`x64`）、支持 `Direct3D 11` 的显卡，以及 [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/zh-cn/cpp/windows/latest-supported-vc-redist)。

## 核心特性

- **只读安全与实时行情（`SIM-ONLY`）**：零实盘下单或划转接口；接入 OKX 实时 K 线、12 档盘口与逐笔成交（覆盖 2,048+ 加密货币、美股代币与金属），支持通过只读 API Key（Windows DPAPI 本地加密）或 OKX CLI 浏览器登录只读查看实盘资产与持仓。
- **本地深度撮合与盈亏复盘**：支持自定义模拟本金、现货与永续合约（动态适配标的最高杠杆）、`币种 / USDT` 双单位下单、12 档 VWAP 滑点撮合、`Post-Only`、8 小时资金费率结算、止盈止损与强平，提供行内改价、一键半仓平仓与盈亏统计看板。
- **战术图表与图上交易**：6 种图表模式、10 项主副图技术指标、`[盘口 | 深度 | 逐笔]` 三态面板、历史成交打点与价格/时间测距尺；支持鼠标滚轮丝滑缩放及右键图上快捷开单（滚轮微调价格、直接拖拽委托与止盈止损线）。
- **快捷检索与双主题**：`Ctrl+K` / `/` 全局命令面板与中英文别名秒搜、自选列表多维排序、单键快捷操作（`1..6` 切换周期、`R` 测距、`Space` 开单）以及墨黑 / 纸白双主题。

## 源码构建

需本地配置 [**LoopUI**](https://github.com/rodrigonso/loopui) SDK（`loopui.json`）、LLVM/Clang + MSVC 工具链、CMake `>= 3.25` 与 Ninja：

```powershell
.\run.ps1                                                       # 构建（如未编译）并启动 Release 终端
loopui test                                                     # 运行自动化回归测试
powershell -ExecutionPolicy Bypass -File .\scripts\package_release.ps1  # 打包便携版 Release .zip
```

## 许可与免责声明

- 基于 **[MIT License](./LICENSE)**（`Copyright (c) 2026 300G-Bit`）开源；便携包 `assets/fonts/` 内置的 `HarmonyOS Sans` 与 `Noto Sans SC` 字体适用各自随包附带的字体许可证。
- **免责声明**：本软件仅作本地模拟交易与只读行情展示（`SIM-ONLY`），不构成任何投资或交易建议；界面视觉为受《明日方舟：终末地》启发的非官方工程致敬设计，与鹰角网络（Hypergryph）、Gryphline 及 OKX 无任何官方关联。
