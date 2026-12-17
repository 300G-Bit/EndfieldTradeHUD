# EndfieldTradeHUD

[English](./README.md) | **简体中文**

基于 C++20 与 **LoopUI**（`Direct3D 11` + `DirectWrite`）构建的 Windows 桌面 OKX 模拟交易终端。默认使用简体中文界面，支持运行期切换中 / 英双语（`中 / EN`）以及墨黑（`Ink`）/ 纸白（`Paper`）双主题。

---

## 功能说明

### 1. 本地模拟与只读隔离（`SIM-ONLY // ZERO LIVE WRITE`）
- **OKX 只读账户连接（`src/services/okx/`）**：
  在「设置 → OKX 账户」提供两种只读认证方式，代码库中不包含任何实盘下单、撤单、改杠杆或资金划转调用：
  1. **应用内只读 API Key（`okx_api_win32.cpp`）**：不因长时间未登录过期；使用 Windows 原生 `BCrypt` HMAC-SHA256 与 `WinHTTP` 仅调用 6 个只读 `GET` 接口（`/api/v5/asset/asset-valuation`、`/api/v5/account/balance`、`/api/v5/asset/balances`、`/api/v5/account/positions`、`/api/v5/account/trade-fee` 现货/永续），支持选择 `Global / EEA / US / TR` 站点，凭证经 Windows DPAPI 加密落盘（`%LOCALAPPDATA%/EndfieldTradeHUD/okx_api_cred.bin`）。
  2. **应用内 OKX CLI 浏览器 OAuth 登录（`okx_cli_proc_win32.cpp`、`okx_cli_win32.cpp`）**：可直接在设置页发起 `okx auth login --manual --site <global|eea|us|tr>` 并打开浏览器确认设备码，通过只读白名单执行 `auth status`、`account balance-all`、`account positions`、`account fees` 查询；子进程托管在 Win32 Job Object 中，退出时统一清理。
- **公开行情与全量目录（`src/services/okx/`）**：
  - 使用 `WinHTTP WebSocket`（`okx_ws_win32.cpp`）连接 OKX v5 公开通道（`wss://ws.okx.com:8443/ws/v5/public` 与 `/ws/v5/business`），订阅 `tickers`、12 档 `books`、实时逐笔成交 `trades`、`candle1m..1D`、`mark-price`、`index-tickers`、`funding-rate`（含资金费率倒计时）与 `open-interest`，断线后自动回退至公开 REST 接口（`okx_rest_market.cpp`、`okx_rest_candles.cpp`），标的栏显示当前数据源状态。
  - 解析 OKX 真实合约规格（`maxLever`、`minSz`、`ctVal`、`lotSz`、`tickSz`），支持左滑分页加载最多 2,048 根历史 K 线（离线与测试环境内置 360 根种子 K 线）；拉取最多 2,048 个 OKX 在线 USDT 永续/现货标的（完整覆盖美股代币 `instCategory=3` 与金属等品类），通过虚拟化 `UI::ListView` 目录抽屉流畅检索，支持「美股 / 永续 / 现货」分类筛选与中英文别名搜索（如 `NVDA` / `英伟达` / `特斯拉` / `美股`）。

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

### 3. K 线图表、`[盘口 | 逐笔]` 面板与图上快捷交易（`src/ui/chart/`）
- **6 种图表模式**：`蜡烛`（`CNDL`）、`空心`（`HLLW`）、`平均K`（`HA`）、`美国线`（`OHLC`）、`面积`（`AREA`，Fritsch-Carlson 单调三次样条）与 `基准`（`BASE`）。
- **视口高低点标注与重绘控制**：随时间尺度（`1m / 5m / 15m / 1H / 4H / 1D`）与缩放/平移实时在对应 K 线处标注当前可见区间最高价与最低价；支持以光标为锚点的连续缩放（`16..640` 根）、拖拽平移与惯性滑行、Y 轴阻尼过渡、十字准星悬浮读数以及 `扩大 / 还原` 视图切换。过渡收敛后停止请求重绘帧，并适配系统 `ReducedMotion` 设置。
- **主图叠加与副图**：
  - 主图叠加：`EMA`（9/21/55）、`MA`（20/60/120）、`布林`（BOLL 20,2）、`VWAP`、`SAR`。
  - 同步副图：`成交量`（VOL + MAVOL5/20）、`MACD(12,26,9)`、`RSI(14)`、`KDJ(9,3,3)` 与 `ATR(14)`。
- **图上持仓快捷标签、`[盘口 | 逐笔]` 点击填价与 24h 遥测**：默认隐藏右侧下单栏（可在设置中开启）；右侧深度面板支持 `[盘口 | 逐笔]` 一键切换（自适应展示 `3+3` 至扩大视图 `10+10` 档 L2 深度或最新 32 笔逐笔成交），点击任意盘口档位或逐笔成交即可呼出悬浮委托卡并自动填入限价。主图持仓均价线附带行内 `[+TP]`、`[+SL]` 与 `[×]` 快捷操作标签，并支持直接拖拽草稿线、挂单线与止盈止损线。24h 高低价区间、成交额、标记/指数价、资金费率与持仓量排布于盘口/逐笔面板下方。

### 4. 极简顶栏、全页四分区设置与双语双主题（`src/ui/panels/settings_page.cpp`、`settings_okx.cpp`、`src/ui/theme/`、`src/core/i18n*`）
- 顶栏仅保留品牌标识、`模拟盘 / 实盘` 切换与 `设置 / 返回终端` 入口。
- 独立全页设置视图采用左侧分类导航 + 右侧卡片列表布局，分为「语言与外观」「模拟盘资金」「OKX 账户」「图表与交易」四个分区，集中管理墨黑（`Ink`）/ 纸白（`Paper`）主题、中 / 英双语、右侧下单栏开关、右侧下单与图上快捷下单两项独立确认横幅开关、自定义模拟资金、OKX 认证与图表显示偏好。

---

## 目录结构（四层单向架构）

源码按 `app.cpp -> ui/ -> services/ -> engine/ -> core/` 四层单向组织，OS 头文件（`<windows.h>` / `<winhttp.h>`）仅限 `src/services/**/*_win32.cpp`，单个 `.cpp` 控制在 `<= 800` 行内（详见 [`AGENTS.md`](./AGENTS.md)）：

| 路径 | 职责说明 |
| :--- | :--- |
| `src/app.cpp` | 应用生命周期编排器（`Configure` / `Initialize` / `Begin` / `Build` / `End` / `Shutdown`） |
| `src/core/` | 核心 POD 类型与格式化工具（`trade_types.h`）及中英双语词典（`i18n.{h,cpp}`、`i18n_zh.cpp`、`i18n_en.cpp`、`i18n_format.cpp`） |
| `src/engine/` | 本地双轨模拟引擎：账本估值与资金费率结算（`paper_ledger.cpp`）、盘口撮合与 TP/SL（`paper_matching.cpp`）、合约规格与风控校验（`paper_risk.cpp`）、技术指标与种子数据（`paper_technicals.cpp`）、JSON 持久化（`paper_storage.cpp`）与主入口（`paper_engine.{h,cpp}`） |
| `src/services/okx/` | OKX 只读桥接：Win32 DPAPI + BCrypt 只读 API Key 客户端（`okx_api_win32.cpp`）、Win32 Job Object CLI / OAuth 执行器（`okx_cli_proc_win32.cpp`、`okx_cli_win32.cpp`）、WinHTTP WebSocket 行情（`okx_ws_win32.cpp`）、公开 REST 行情与历史分页（`okx_rest_market.cpp`、`okx_rest_candles.cpp`）、行情与账户费率 JSON 解析（`okx_parser.cpp`、`okx_parser_account.cpp`）与协调层（`okx_bridge.{h,cpp}`） |
| `src/ui/theme/` | 墨黑/纸白主题定义（`theme_definitions.cpp`）、切角与卡片几何绘制（`theme_geometry.cpp`）与自定义控件（`theme_widgets.cpp`） |
| `src/ui/chart/` | K 线画布（`chart_canvas.{h,cpp}`、`chart_series.cpp`、`chart_indicators.cpp`、`chart_subpanes.cpp`、`chart_order_lines.cpp`、`chart_render.cpp`、`chart_interaction.cpp`）、净值迷你图（`equity_sparkline.cpp`）与 12 档盘口深度 + 实时逐笔面板（`orderbook_panel.cpp`） |
| `src/ui/panels/` | 各工作区面板、Blotter v2 盈亏分析与全页设置视图（`ui_state.h`、`app_bar.cpp`、`kpi_strip.cpp`、`watchlist_panel.cpp`、`chart_stage.cpp`、`chart_order_card.cpp`、`blotter_panel.cpp`、`blotter_analytics.cpp`、`order_ticket.cpp`、`settings_page.cpp`、`settings_okx.cpp`、`overlays.cpp`、`panel_helpers.cpp`） |
| `tests/app.test` | LoopUI 自动化回归测试脚本 |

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
```

### 可选配置（OKX 只读账户连接）

- **方式一（推荐，永不过期）**：打开应用内「设置 → OKX 账户」，选择「只读 API Key」，填入仅勾选「读取」权限的 OKX API Key、Secret Key 与 Passphrase 并加密保存。
- **方式二（CLI 浏览器登录）**：在「设置 → OKX 账户」切换至「CLI 浏览器登录」，点击「发起浏览器一键登录」并在浏览器中确认设备码后验证同步。
