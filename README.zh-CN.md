# ObsidianDraft（黑曜石图纸）

[English](./README.md) | **简体中文**

基于 C++20 与 [**LoopUI**](https://github.com/rodrigonso/loopui)（`Direct3D 11` + `DirectWrite`）构建的 Windows 原生 OKX 模拟交易与实时行情终端，采用全宽顶置主图 + 底部三联 CAD 模组台架构，支持 10 项副图指标与底部三大核心模块拖拽弹出独立原生磁吸多屏窗口，统一采用高对比度墨黑工业制图（`Obsidian Draft CAD`）暗色界面，并支持运行期切换中 / 英双语（`中 / EN`）。

## 快速上手

前往 [GitHub Releases](https://github.com/1bpx/ObsidianDraft/releases) 按需下载任一零配置单文件版本（Windows 10/11 `x64` + `Direct3D 11`，内置完整中英文字体，无需安装，双击即用）：

1. **`ObsidianDraft-v*-windows-x64.exe`** — 纯原生单文件版（依赖系统常见预装的 [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/zh-cn/cpp/windows/latest-supported-vc-redist)；另提供附带说明文档与许可证的 `ObsidianDraft-v*-windows-x64.zip`）。
2. **`ObsidianDraft-v*-windows-x64-standalone.exe`** — 免运行库独立单文件版（内置 MSVC `x64` 运行库并自动解包缓存至 `%LOCALAPPDATA%\ObsidianDraft\runtime\`，全新裸机 Windows 亦可直接双击运行）。

## 核心特性

- **只读安全、无损 `10ms` L2 叠加与 `trades-all` 极速行情（`SIM-ONLY`）**：零实盘下单或划转接口；将 OKX `10ms` `bbo-tbt` 无损叠加于基于 `seqId` 校验的 50 档 `books` 权威盘口（价格回撤零空档），并订阅全量未聚合 `trades-all` 逐笔成交与全部 6 个周期 `candle*` 流（覆盖 2,048+ 加密货币、美股代币与金属），支持按区域路由 REST 接口及通过只读 API Key（Windows DPAPI 本地加密）或 OKX CLI 浏览器登录只读查看实盘资产与持仓。
- **交易所级模拟撮合、盘前预演与持久复盘**：支持自定义模拟本金、现货与永续合约（5 档名义价值 MMR、动态杠杆上限与闭式精确强平价 `EstLiqPrice`）、`币种 / USDT` 双单位下单、价格-时间优先（`FIFO`）挂单排队估算与部分成交、可成交限价单 Taker/Maker 拆分、`GTC / IOC / FOK / Post-Only`、零冻结 `计划市价 / 计划限价` 条件单与原生 OCO 清理、`800ms` 本地流动性消耗回补（实时显影于盘口与阶梯墙深度图并标出自身限价/计划挂单锚点）、零副作用盘前执行预演（VWAP、滑点 bps、拆单比例、分档杠杆警告与开仓后强平价）、批次内极值影线/标记包络、多标的真实 OKX `tickers` 盘口与后台 `10ms` `bbo-tbt`、手动逐仓 `[±保证金]` 调整、`最新价 / 标记价` 止盈止损触发基准、8 小时资金费率结算、行内改价与一键半仓平仓，以及抗环形缓冲覆盖的按标的累计盈亏统计（`SymbolStats`、`256` 笔成交历史）、通过 IPC `v8` 跨进程同步至浮动窗口的 `ToastRing` 通知和 `1.5s` 节流状态落盘。
- **瞬时多周期 `.obk` K 线库与 13 窗口磁吸自由浮动工作台**：内置 8,192 根 × 6 周期 LRU 热金字塔缓存与带 FNV-1a 校验的 `.obk` 二进制磁盘库（`内存 -> .obk -> 小周期聚合` 同帧零黑屏秒切、UTC+8 OKX 周期对齐、缺口愈合合并、速度感知前瞻预取与后台串行预热）。100% 全宽顶置主图（默认空心蜡烛等 6 种模式、120Hz 亚像素阻尼实时 K 线与虚线现价线、`O(1)` 增量尖端指标、5 项主图叠加指标、自适应防粘连柱间距、双层高密 CAD 坐标网格、历史成交打点与测距尺），**10 项副图指标**（`VOL`..`ROC`）与底部 **`标的 / 持仓 / 盘口深度` 三大核心模块**均支持直接按住标题栏拖拽提取为 Windows 原生独立浮动窗口（右上角 `[↗]` 按钮默认隐藏，可在设置中按需开启），具备主图内持久置顶停靠（切换 K 线周期绝不遮挡，切出外部软件自动让出焦点）、DWM `0px` 内外边缘磁吸粘合与跨重启多屏位置记忆；同时支持滚轮丝滑缩放与光标右侧免遮挡可拖拽的图上快捷开单卡片。
- **自适应三联底台、ClearType 多字体回退链与丝滑 Fluent 动效**：可拖拽水平 CAD 分隔条连接底部自适应 `[自选矩阵 | 交易台账 | 盘口·50档阶梯墙深度图·逐笔 + 24格失衡条码]`（三模块全部浮出时主图自动延展至 100% 满屏高度），配合顶栏可折叠 `[⚡ 侧栏下单]`、`Ctrl+K` / `/` 全局命令面板（支持中英文别名秒搜）、单键快捷键（`1..6` 周期、`R` 测距、`Space` 开单）及统一高对比度墨黑工业制图暗色主题。默认采用 Windows 原生 ClearType 栅格对齐多字体回退链（`Segoe UI Variable Text` / `Cascadia Mono` + `Microsoft YaHei UI`，可在设置中切换回内置 `HarmonyOS Sans` + `Noto Sans SC`），全面执行中文 `>= 11px` / 等宽 `>= 10px` 与小字 `500 Medium` 字重规范，并内置零分配 Fluent 亚像素动效（对数价格 Y 轴阻尼、浮点深度条、选项卡平滑过渡与保持 ClearType 锐度的纯位移动效）。

## 源码构建

需本地配置 [**LoopUI**](https://github.com/rodrigonso/loopui) SDK（`loopui.json`）、LLVM/Clang + MSVC 工具链、CMake `>= 3.25` 与 Ninja：

```powershell
.\run.ps1                                                       # 构建（如未编译）并启动 Release 终端
loopui test                                                     # 运行自动化回归测试
powershell -ExecutionPolicy Bypass -File .\scripts\package_release.ps1  # 在 dist/ 生成纯原生单 EXE、免运行库独立单 EXE 与 .zip
```

## 许可与免责声明

- 基于 **[MIT License](./LICENSE)**（`Copyright (c) 2026 1bpx`）开源；可执行文件内嵌的 `HarmonyOS Sans` 与 `Noto Sans SC` 字体适用各自开放字体许可证（`assets/fonts/HarmonyOS-Sans-LICENSE.txt`、`assets/fonts/NotoSansSC-OFL.txt`）。
- **免责声明**：本软件仅作本地模拟交易与只读行情展示（`SIM-ONLY`），不构成任何投资或交易建议；本项目为独立开源工程，与 OKX 无任何官方关联。
