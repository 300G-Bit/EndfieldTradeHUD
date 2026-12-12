# EndfieldTradeHUD — 终末地风格 AI 辅助 OKX 量化模拟交易终端 (LoopUI C++20)

[English](./README.md) | **简体中文**

基于 **LoopUI**（原生 C++20 + `Direct3D 11` + `DirectWrite`）构建的硬件加速 AI 辅助加密资产模拟交易工作台。视觉设计严格遵循 **`D:\github\EndfieldHUD`**（《明日方舟：终末地》游戏内原生菜单基准）与 **`arkfield-design-atlas`** 工业编辑美学体系，默认提供**简体中文**界面并支持**中 / 英双语**与**墨黑（Ink）/ 纸白（Paper）**双主题实时切换。

---

## 核心特性与架构

### 1. 100% 物理级实盘交易隔离（`纯本地模拟 // 零实盘写入`）
- **OKX 只读账户桥接（`src/services/okx/`）**：
  仅通过编译期与运行期双重硬编码只读白名单调用本地 `okx` CLI（并在 `okx_cli_win32.cpp` 中托管于 Win32 Job Object 以支持应用退出时毫秒级清理），同步实盘资产估值、现货持仓、永续合约仓位及手续费等级，**物理杜绝任何实盘下单、撤单或资金划转指令**：
  - `okx auth status --json`
  - `okx account balance-all --json`
  - `okx account positions --json`
  - `okx account fees --instType SPOT --json`
  - `okx account fees --instType SWAP --json`
- **高频原生 WebSocket 实时行情流与历史分页（`WinHTTP WebSocket` + `Http::Start`）**：
  - 使用 Windows 原生 `WinHTTP` 双连接直连 OKX v5 公开实时通道（`wss://ws.okx.com:8443/ws/v5/public` 与 `/ws/v5/business`），推送全自选 `tickers`、毫秒级 `books5` 盘口、实时 K 线（`candle1m..1D`）、`mark-price`、`index-tickers`、`funding-rate`（含资金费率倒计时）与 `open-interest`（持仓量 OI），断线自动回退 REST 轮询并在顶栏显示 `WS 实时 / REST 轮询 / 模拟流` 状态徽章。
  - 支持最多 **2,048 根历史 K 线** 无感左滑自动分页加载（离线与自动化测试预置 **360 根** 多周期种子 K 线），并动态拉取最多 **512 个 OKX USDT 永续与现货标的目录**，支持搜索添加（如 `DOGE`、`PEPE`、`SUI`、`TRUMP`、`HYPE`）、星标收藏（`★ 自选`）与本地持久化。

### 2. 双轨本地模拟账本与盘口扫单撮合（`src/engine/`）
1. **`01 / OKX 实盘镜像`（`LedgerKind::Mirror`）**：
   一键将只读同步到的 OKX 真实资产与合约仓位克隆至本地影子账本，可在零实盘风险的前提下推演现货对冲、加减仓与止盈止损方案。
2. **`02 / 100K 独立沙盒`（`LedgerKind::Sandbox`）**：
   独立的 `100,000 USDT` 纯虚拟资金练习场，支持随时一键重置（`重置 100K`）。
- **盘口深度撮合与风控引擎**：
  - 支持 **现货（`SPOT`）** 与 **U 本位永续合约（`SWAP`，`1x–20x` 杠杆）**。
  - **市价单（`MARKET`）** 按实时 L2 盘口深度逐档吃单计算 VWAP 成交均价、真实滑点与 Taker 手续费；**限价单（`LIMIT`）** 进入挂单队列冻结对应保证金/资金，盘口触价自动按 Maker 费率撮合，撤单全额释放占资。
  - 内置自动 **止盈（`TP`）/ 止损（`SL`）** 触发平仓、预估强平价计算，以及原子化 JSON 状态持久化（`%LOCALAPPDATA%/EndfieldTradeHUD/endfield_paper_state.json`，包含当前账本、语言偏好 `"lang"`、挂单/持仓与 AI 配置）。

### 3. Argus 级丝滑 6 模式 K 线与形态识别（`src/ui/chart/`）
- **亚像素阻尼交互与零空闲 CPU 占用**：
  - 支持鼠标滚轮与触控板锚定光标位置的连续缩放（Fractional Zoom）、拖拽平移与惯性滑行（Flick Inertia）、Y 轴价格区间指数阻尼过渡、实时最新价平滑游标以及亚像素十字准星悬浮详情卡。
  - 动画收敛后立即停止请求重绘帧（`RequestNextFrame`），静止状态下保持 **0% 空闲 CPU 占用**，并自动适配系统 `ReducedMotion` 无障碍设置。
- **6 种专业图表模式**：
  - `蜡烛`（`CNDL`，实心 K 线）
  - `空心`（`HLLW`，阳线空心 / 阴线实心）
  - `平均K`（`HA`，Heikin-Ashi 平滑趋势 K 线）
  - `美国线`（`OHLC` 竹节线）
  - `面积`（`AREA`，Fritsch-Carlson 单调三次贝塞尔平滑曲线 + 渐变面积层）
  - `基准`（`BASE`，基于视口开盘/VWAP 基准线的多空双色分界图）
- **主图叠加、同步多副图与经典 K 线形态识别**：
  - 主图支持多选叠加：**`EMA`（9/21/55）**、**`MA`（20/60/120）**、**`布林`（BOLL 20,2）**、**`VWAP`**、**`SAR`（抛物线转向）** 与 **`形态`（PAT）**，支持 `[ - ] [ + ] [ 重置 ]` 缩放（`16..640` 根）与 **`扩大 / 还原`** 一键全屏覆盖副图和底部工作台。
  - 底部同步多面板副图（共享亚像素时间轴与联动十字准星）：**`成交量`（VOL + MAVOL5/20）**、**`MACD(12,26,9)`**、**`RSI(14)`**、**`KDJ(9,3,3)`** 与 **`ATR(14)`**。
  - 自动扫描并标注高优先级经典形态：**看涨/看跌吞没**、**锤子线 / 流星线**、**十字星**、**早晨之星 / 黄昏之星**、**红三兵 / 三只乌鸦**。
- **默认开启的图上快捷开单与拖拽改单（右键 / `Space`）**：
  - 无需切换任何模式，在主图任意价位**点击鼠标右键**或按下 **`Space` 空格键**即可呼出悬浮图上委托卡，实时在 K 线上绘制入场虚线及止盈（`TP`）/ 止损（`SL`）盈亏比预览线；支持鼠标直接上下拖拽草稿线、已有挂单线（`AmendSimOrder`，严格保持资金与保证金守恒）及持仓止盈止损线（`UpdatePositionTpSl`）。

### 4. OpenAI / Gemini 双协议 AI 战术副驾（`src/services/ai/`）
- **多协议云端与本地大模型接入**：
  - 支持 **OpenAI 兼容协议**（`/chat/completions`，兼容 OpenAI、DeepSeek、OpenRouter 及本地 Ollama / vLLM / Qwen 等端点）与 **Google Gemini 原生协议**（`:generateContent`）。
  - 启动时自动探测环境变量 `GEMINI_API_KEY` 或 `OPENAI_API_KEY`（及 `OPENAI_BASE_URL`），也可在应用顶部点击 **`AI 配置`** 随时在线修改协议、Base URL、模型名称与密钥。
- **零延迟本地多因子量化兜底**：
  - 离线、未配置密钥或自动化测试环境下，内置量化战术引擎基于 `EMA9/21` 趋势排列、`RSI14` 超买超卖、`ATR14` 波动率定仓、盘口失衡度（`OBI`）及当前账本净敞口（自动检测现货底仓并生成永续合约 Delta 对冲方案），即时生成终末地风格**矿物策略卡（Mineral Action Cards）**。
  - 每张策略卡支持一键 **`填入委托`** 或 **`模拟执行`**（配合全宽斜纹 **`二次确认横幅 ConfirmBand`**）。

### 5. 终末地工业视觉与中英双语系统（`src/ui/theme/`、`src/core/i18n*`）
- **标志性视觉语言**：信号黄（`#FFFA00`）高对比焦点、矿物灰渐变策略卡（`#E4E5E0 → #D3D4CF`）、单角 `45°` 切角面板、`-45°` 警示斜纹确认横幅，以及 `Noto Sans SC` + `HarmonyOS Sans` + `Consolas` 等宽数字排版。
- **双语与双主题即时切换**：默认启动为**简体中文（`UiLang::ZhCN`）**，点击顶栏 `中 / EN`（或 `EN` / `中文`）即可零延迟切换全界面文案、状态提示与本地 AI 策略卡语言；点击 `纸白 / 墨黑` 可在深色终端与矿物纸白主题间无缝切换。

---

## 目录结构（四层单向架构）

严格遵循 `app.cpp -> ui/ -> services/ -> engine/ -> core/` 四层单向依赖，OS 头文件（`<windows.h>` / `<winhttp.h>`）仅限 `src/services/**/*_win32.cpp`，所有 `.cpp` 控制在 `<= 800` 行内（详见 [`AGENTS.md`](./AGENTS.md)）：

| 路径 | 职责说明 |
| :--- | :--- |
| `src/app.cpp` | 薄应用生命周期编排器（`Configure` / `Initialize` / `Begin` / `Build` / `End` / `Shutdown`） |
| `src/core/` | 核心 POD 类型与格式化工具（`trade_types.h`）及双语词典模块（`i18n.{h,cpp}`、`i18n_zh.cpp`、`i18n_en.cpp`、`i18n_format.cpp`） |
| `src/engine/` | 纯本地双轨模拟交易引擎：账本与估值（`paper_ledger.cpp`）、盘口扫单撮合与 TP/SL（`paper_matching.cpp`）、技术指标种子（`paper_technicals.cpp`）、JSON 持久化（`paper_storage.cpp`）与核心编排（`paper_engine.{h,cpp}`） |
| `src/services/okx/` | OKX 只读桥接：Win32 Job Object CLI 只读白名单（`okx_cli_win32.cpp`）、WinHTTP WebSocket 实时行情（`okx_ws_win32.cpp`）、公开 REST 行情/历史分页（`okx_rest_market.cpp`、`okx_rest_candles.cpp`）、纯解析器（`okx_parser.cpp`）与服务协调（`okx_bridge.{h,cpp}`） |
| `src/services/ai/` | AI 战术副驾：OpenAI / Gemini 双协议异步客户端（`ai_llm_client.cpp`）与本地多因子量化策略引擎（`ai_quant_local.cpp`） |
| `src/ui/theme/` | 终末地墨黑/纸白双主题定义（`theme_definitions.cpp`）、切角与矿物几何绘制（`theme_geometry.cpp`）及定制控件原语（`theme_widgets.cpp`） |
| `src/ui/chart/` | 6 模式丝滑 K 线画布（`chart_canvas.{h,cpp}`、`chart_series.cpp`、`chart_indicators.cpp`、`chart_patterns.cpp`、`chart_subpanes.cpp`、`chart_order_lines.cpp`、`chart_render.cpp`、`chart_interaction.cpp`）、净值迷你图（`equity_sparkline.cpp`）与盘口深度阶梯（`orderbook_panel.cpp`） |
| `src/ui/panels/` | 各工作区面板与共享状态（`ui_state.h`、`app_bar.cpp`、`kpi_strip.cpp`、`watchlist_panel.cpp`、`chart_stage.cpp`、`chart_order_card.cpp`、`blotter_panel.cpp`、`order_ticket.cpp`、`ai_panel.cpp`、`overlays.cpp`、`panel_helpers.cpp`） |
| `tests/app.test` | LoopUI 自动化端到端回归测试脚本（双账本净值守恒、K 线模式切换、模拟成交、中英与主题切换） |

---

## 快速启动与命令行操作

```powershell
# 编译（如尚未构建）并启动原生 Release 独立窗口：
.\run.ps1

# 启动离屏实例并打开 Agent 实时调试预览窗口（LoopUI DebugView）：
.\run.ps1 -DebugView

# 运行 LoopUI 自动化端到端回归测试：
loopui test

# 手动构建独立 Release 可执行文件（构建前请确保未锁定正在运行的实例）：
loopui stop
loopui build --config Release
```

### 可选：配置 OKX CLI 只读同步与 AI 密钥

```powershell
# 1. 登录本地 OKX CLI（仅供终端读取实盘资产/持仓快照，绝不执行实盘写入）：
okx auth login

# 2. （可选）通过环境变量预置 Gemini 或 OpenAI 兼容 API Key：
$env:GEMINI_API_KEY = "AIza..."
# 或：
$env:OPENAI_API_KEY = "sk-..."
$env:OPENAI_BASE_URL = "https://api.openai.com/v1"
.\run.ps1
```
