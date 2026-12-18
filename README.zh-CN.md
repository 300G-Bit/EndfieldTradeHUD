# EndfieldTradeHUD

[English](./README.md) | **简体中文**

基于 C++20 与 **LoopUI**（`Direct3D 11` + `DirectWrite`）构建的 Windows 桌面 OKX 模拟交易终端。默认使用简体中文界面，支持运行期切换中 / 英双语（`中 / EN`）以及墨黑（`Ink`）/ 纸白（`Paper`）双主题。

---

## 下载与便携版快速上手（`v0.1.0`）

- **方式一：下载免安装便携版（推荐）**
  1. 前往 [GitHub Releases (`v0.1.0`)](https://github.com/300G-Bit/EndfieldTradeHUD/releases/tag/v0.1.0) 下载 **`EndfieldTradeHUD-v0.1.0-windows-x64.zip`**（可配合 `SHA256SUMS.txt` 校验完整性）。
  2. 解压至任意目录（保持 `assets/fonts/` 与 `EndfieldTradeHUD.exe` 同级即可获得完整的 `HarmonyOS Sans` + `Noto Sans SC` 工业排版字体），双击运行 **`EndfieldTradeHUD.exe`**。
  3. **运行环境要求**：Windows 10 / 11（`x64`）、支持 `Direct3D 11` + `DirectWrite` 的显卡驱动，以及 [Microsoft Visual C++ 2015–2022 Redistributable (`x64`)](https://learn.microsoft.com/zh-cn/cpp/windows/latest-supported-vc-redist)。
- **方式二：从源码构建**：需本地配置 **LoopUI** SDK（参见 `loopui.json`）、LLVM/Clang + MSVC 工具链、CMake `>= 3.25` 与 Ninja（详见下方[构建与运行](#构建与运行)）。

---

## 功能说明

### 1. 本地模拟与只读隔离（`SIM-ONLY // ZERO LIVE WRITE`）
- **OKX 只读账户连接（`src/services/okx/`）**：
  在「设置 → OKX 账户」提供两种只读认证方式，代码库中不包含任何实盘下单、撤单、改杠杆或资金划转调用：
  1. **应用内只读 API Key（`okx_api_win32.cpp`）**：不因长时间未登录过期；使用 Windows 原生 `BCrypt` HMAC-SHA256 与 `WinHTTP` 仅调用 6 个只读 `GET` 接口（`/api/v5/asset/asset-valuation`、`/api/v5/account/balance`、`/api/v5/asset/balances`、`/api/v5/account/positions`、`/api/v5/account/trade-fee` 现货/永续），支持选择 `Global / EEA / US / TR` 站点，凭证经 Windows DPAPI 加密落盘（`%LOCALAPPDATA%/EndfieldTradeHUD/okx_api_cred.bin`）。
  2. **应用内 OKX CLI 浏览器 OAuth 登录（`okx_cli_proc_win32.cpp`、`okx_cli_win32.cpp`）**：可直接在设置页发起 `okx auth login --manual --site <global|eea|us|tr>` 并打开浏览器确认设备码，通过只读白名单执行 `auth status`、`account balance-all`、`account positions`、`account fees` 查询；子进程托管在 Win32 Job Object 中，退出时统一清理。
- **公开行情、零闪烁冷启动与全量目录（`src/services/okx/`）**：
  - 使用 `WinHTTP WebSocket`（`okx_ws_win32.cpp`）连接 OKX v5 公开通道（`wss://ws.okx.com:8443/ws/v5/public` 与 `/ws/v5/business`），订阅 `tickers`、12 档 `books`、实时逐笔成交 `trades`、`candle1m..1D`、`mark-price`、`index-tickers`、`funding-rate`（含资金费率倒计时）与 `open-interest`，断线后自动回退至公开 REST 接口（`okx_rest_market.cpp`、`okx_rest_candles.cpp`），标的栏显示当前数据源状态。
  - **桌面 `.exe` 零闪烁/零回弹冷启动**：启动阶段在首个 300 根实时 K 线与盘口快照抵达前屏蔽种子数据被实时行情覆盖，首帧实时快照到达时通过 `HasLiveCandles`、`HasLiveBook` 与 `CandleResetRevision` 原子级 1:1 锁定坐标轴与盘口深度条，离线环境自动单帧切换至本地种子模式。
  - 解析 OKX 真实合约规格（`maxLever`、`minSz`、`ctVal`、`lotSz`、`tickSz`），支持左滑分页加载最多 2,048 根历史 K 线；拉取最多 2,048 个 OKX 在线 USDT 永续/现货标的（完整覆盖美股代币 `instCategory=3` 与金属等品类），支持分类筛选与中英文别名检索。

### 2. 双模式（自定义资金模拟盘 / 实盘只读自动同步）、撮合风控与盈亏分析（`src/engine/`、`src/ui/panels/`）
1. **模拟盘（`TradingMode::Sim`）**：支持在设置中输入任意正数 USDT 作为模拟初始本金并随时重置，本地完成 12 档盘口深度撮合。
2. **实盘模式（`TradingMode::Live`）**：只读展示已连接 OKX 账户的资产分布（含币种权重占比 %）、实盘持仓（含保证金收益率 ROE %）以及真实 VIP Maker/Taker 手续费等级（`okx_parser_account.cpp`），在实盘视图下每 15 秒自动后台只读刷新。
- **撮合、双单位下单、Post-Only 与风控（`paper_matching.cpp`、`paper_risk.cpp`）**：
  - 支持现货（`SPOT`）与 U 本位永续合约（`SWAP`，按标的真实 `maxLever` 动态限制杠杆上限，如美股永续上限 `10x`、主流加密永续 `20x`）。
  - 支持 `[<币种> | USDT]` 双单位下单（实时换算并校验最小下单量 `minSz` 与步长 `lotSz`）、市价单（`MARKET`）12 档盘口 VWAP 撮合与滑点计算、限价单（`LIMIT`）及 `Post-Only`（只做 Maker，穿过盘口自动拒单保护）。
  - 支持 UTC 每 8 小时（`00:00 / 08:00 / 16:00`）永续合约资金费率自动结算、方向校验的止盈（`TP`）/ 止损（`SL`）触发平仓、预估强平价（`EstLiqPrice`）自动强平，以及本地 JSON 状态持久化（`%LOCALAPPDATA%/EndfieldTradeHUD/endfield_paper_state.json`）。
- **Blotter v2 行内编辑与盈亏分析（`blotter_panel.cpp`、`blotter_analytics.cpp`）**：
  - **持仓 / 挂单行内操作**：持仓列表支持行内 `[止盈/止损]` 编辑、`[50%]` 一键半仓平仓、`[平仓]` 全平与点击标的快速切图；当前委托支持行内 `[改价]`（`AmendSimOrder`）、`[全部撤单]` 与 `POST` 标识。
  - **盈亏分析（第 4 标签页 `盈亏分析 / ANALYTICS`）**：实时汇总已实现盈亏、胜率、盈亏比（Profit Factor）、平均盈利/亏损、累计手续费、净盈亏以及按标的分组的盈亏明细。

### 3. 战术级 K 线图表、`[盘口 | 深度 | 逐笔]` 三态面板与图上交易（`src/ui/chart/`）
- **6 种图表模式、无损边缘滚轮缩放与底部锁定时间轴**：`蜡烛`（`CNDL`）、`空心`（`HLLW`）、`平均K`（`HA`）、`美国线`（`OHLC`）、`面积`（`AREA`，Fritsch-Carlson 单调三次样条）与 `基准`（`BASE`）；支持光标锚点鼠标滚轮丝滑缩放（`16..640` 根，严格保证左右边缘 K 线与成交量柱 100% 完整无半截裁切，配一键 `重置 / RESET` 按钮）、底部 K 线锁定的 UTC+8 时间刻度轴、十字准星时间胶囊、当前 K 线收线倒计时标签（`⏱ MM:SS` / `HH:MM:SS`）、可见区间最高/最低价标注以及 `扩大 / 还原` 视图切换，静止态严格保持 0% 空闲 CPU。
- **多色 `TextSpan` 指标图例与可拖拽副图分隔条**：主图叠加（`EMA 9/21/55`、`MA 20/60/120`、`BOLL 20,2`、`VWAP`、`SAR`）与同步副图（`VOL`、`MACD`、`RSI`、`KDJ`、`ATR`）采用与曲线颜色一一对应的多色 `Renderer::TextSpan` 读数；副图顶部支持鼠标拖拽无级调节高度权重及一键 `[×]` 关闭。
- **历史成交标记与战术价格/时间测距尺（`chart_tactical.cpp`）**：
  - **图上历史成交点（`成交点 / FILLS`）**：按毫秒级成交时间戳（`FilledTsMs`）在对应 K 线绘制买入 `▲` / 卖出 `▼` 战术标记与悬停成交明细（支持工具栏与设置页开关并持久化）。
  - **价格与时间测距尺（`测距 / RULER`、`R` 键或 `Shift + 拖拽`）**：框选测量区间涨跌额（`±Δ%`）、K 线根数与持续时长以及模拟仓位盈亏。
- **三态 `[盘口 | 深度 | 逐笔]` 面板与图上滚轮/拖拽定价**：深度面板支持 `盘口`（自适应 `3+3` 至扩大视图 `10+10` 档 L2）、`深度`（`ob_depth_canvas` 买卖累计深度山峰曲线与悬停读数）和 `逐笔`（最新 32 笔实时成交）切换；在主图右键/按 `Space` 或点击任意盘口档位、深度曲线位置、逐笔成交即可呼出悬浮委托卡。图上开单激活期间，直接在 K 线画布滚动鼠标滚轮或悬停于委托卡价格/数量/止盈止损行滚动滚轮即可按 `TickSize` 步进调价（按住 `Shift` 10 倍步进，市价自动转限价，且不触发底图缩放），亦支持直接拖拽价格线（`±11px` 宽容拾取带与右侧价格胶囊）及主图持仓线 `[+TP]`、`[+SL]`、`[×]` 快捷操作。

### 4. 全局 `Ctrl+K` 命令面板、自选排序、快捷键与全页四分区设置（`src/ui/panels/`、`src/ui/theme/`、`src/core/i18n*`）
- **全局 `Ctrl+K` / `/` 命令与全市场检索面板（`command_palette.cpp`）**：随时按 `Ctrl+K`、`/` 或点击顶栏 `搜索 · Ctrl+K` 即可在 2,048 个 OKX 标的（支持 `英伟`、`黄金`、`BTC` 等中英文别名）与 14 项 `>` 快捷命令间瞬时跳转执行；主工作区支持 `1`..`6` 切换周期、`R` 切换测距尺、`Space` 快捷开单、`Esc` 分层取消以及自选列表按 `默认 / 涨跌% / 成交额 / 价格` 排序。
- 独立全页设置视图分为「语言与外观」「模拟盘资金」「OKX 账户」「图表与交易」四个分区，集中管理墨黑（`Ink`）/ 纸白（`Paper`）主题、中 / 英双语、右侧下单栏与两项独立确认横幅开关、历史成交标记开关、自定义模拟资金与 OKX 只读认证。

---

## 目录结构（四层单向架构）

源码按 `app.cpp -> ui/ -> services/ -> engine/ -> core/` 四层单向组织，OS 头文件（`<windows.h>` / `<winhttp.h>`）仅限 `src/services/**/*_win32.cpp`，单个 `.cpp` 控制在 `<= 800` 行内（详见 [`AGENTS.md`](./AGENTS.md)）：

| 路径 | 职责说明 |
| :--- | :--- |
| `src/app.cpp` | 应用生命周期编排器（`Configure` / `Initialize` / `Begin` / `Build` / `End` / `Shutdown`） |
| `src/version.rc` | Windows 可执行文件 `VS_VERSION_INFO` 版本资源（`v0.1.0`） |
| `src/core/` | 核心 POD 类型与格式化工具（`trade_types.h`）及中英双语词典（`i18n.{h,cpp}`、`i18n_zh.cpp`、`i18n_en.cpp`、`i18n_format.cpp`） |
| `src/engine/` | 本地双轨模拟引擎：账本估值与资金费率结算（`paper_ledger.cpp`）、盘口撮合与 TP/SL（`paper_matching.cpp`）、合约规格与风控校验（`paper_risk.cpp`）、技术指标与种子数据（`paper_technicals.cpp`）、JSON 持久化（`paper_storage.cpp`）与主入口（`paper_engine.{h,cpp}`） |
| `src/services/okx/` | OKX 只读桥接：Win32 DPAPI + BCrypt 只读 API Key 客户端（`okx_api_win32.cpp`）、Win32 Job Object CLI / OAuth 执行器（`okx_cli_proc_win32.cpp`、`okx_cli_win32.cpp`）、WinHTTP WebSocket 行情（`okx_ws_win32.cpp`）、公开 REST 行情与历史分页（`okx_rest_market.cpp`、`okx_rest_candles.cpp`）、行情与账户费率 JSON 解析（`okx_parser.cpp`、`okx_parser_account.cpp`）与协调层（`okx_bridge.{h,cpp}`） |
| `src/ui/theme/` | 墨黑/纸白主题定义与便携相对路径字体加载（`theme_definitions.cpp`）、切角与卡片几何绘制（`theme_geometry.cpp`）与自定义控件（`theme_widgets.cpp`） |
| `src/ui/chart/` | K 线画布与战术图层（`chart_canvas.{h,cpp}`、`chart_series.cpp`、`chart_indicators.cpp`、`chart_subpanes.cpp`、`chart_order_lines.cpp`、`chart_render.cpp`、`chart_tactical.cpp`、`chart_interaction.cpp`）、净值迷你图（`equity_sparkline.cpp`）与 `[盘口 \| 深度 \| 逐笔]` 三态面板（`orderbook_panel.cpp`） |
| `src/ui/panels/` | 各工作区面板、全局命令面板、Blotter v2 盈亏分析与全页设置视图（`ui_state.h`、`app_bar.cpp`、`command_palette.cpp`、`kpi_strip.cpp`、`watchlist_panel.cpp`、`chart_stage.cpp`、`chart_order_card.cpp`、`blotter_panel.cpp`、`blotter_analytics.cpp`、`order_ticket.cpp`、`settings_page.cpp`、`settings_okx.cpp`、`overlays.cpp`、`panel_helpers.cpp`） |
| `scripts/package_release.ps1` | Release 独立构建、`VersionInfo` 与无测试桩校验、完整字体便携版 `.zip` 打包及 `SHA256SUMS.txt` 生成脚本 |
| `tests/app.test` | LoopUI 自动化回归测试脚本 |
| `CHANGELOG.md` / `LICENSE` | 版本更新日志（`v0.1.0`）与 MIT 开源许可证及模拟盘只读/非官方致敬免责声明 |

---

## 构建与运行

```powershell
# 编译（如尚未构建）并启动独立 Release 窗口：
.\run.ps1

# 启动离屏实例并打开 LoopUI 调试预览窗口：
.\run.ps1 -DebugView

# 运行 LoopUI 自动化回归测试：
loopui test

# 手动构建独立 Release 可执行文件（构建前先停止运行中的测试实例）：
loopui stop
loopui build --config Release

# 一键构建并打包便携版 Release .zip 与 SHA256SUMS.txt 至 dist/：
powershell -ExecutionPolicy Bypass -File .\scripts\package_release.ps1
```

### 可选配置（OKX 只读账户连接）

- **方式一（推荐，永不过期）**：打开应用内「设置 → OKX 账户」，选择「只读 API Key」，填入仅勾选「读取」权限的 OKX API Key、Secret Key 与 Passphrase 并加密保存。
- **方式二（CLI 浏览器登录）**：在「设置 → OKX 账户」切换至「CLI 浏览器登录」，点击「发起浏览器一键登录」并在浏览器中确认设备码后验证同步。

---

## 开源许可与免责声明

- 本项目基于 **[MIT License](./LICENSE)**（`Copyright (c) 2026 300G-Bit`）开源；便携发行包 `assets/fonts/` 中随附的 `HarmonyOS Sans` 与 `Noto Sans SC` 字体适用各自随包附带的字体许可证。
- **仅限本地模拟与非官方声明**：本软件严格为本地模拟交易（`SIM-ONLY // ZERO LIVE WRITE`）与只读行情可视化终端，不含任何实盘交易或资金划转功能，不构成任何投资或交易建议；界面视觉为受《明日方舟：终末地》启发的独立非官方工程致敬设计，与鹰角网络（Hypergryph）、Gryphline 及 OKX 无任何官方关联。
