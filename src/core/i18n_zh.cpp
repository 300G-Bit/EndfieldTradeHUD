#include "core/i18n_internal.h"

namespace Trade::I18nDetail
{
    const StringTable g_zhStrings = {
        // 1. Top Industrial AppBar
        .BrandTitle = S("终末地 // 量化模拟终端"),
        .SimGuardBadge = S("纯本地模拟 // 零实盘写入"),
        .LedgerMirror = S("01 / OKX 实盘镜像"),
        .LedgerSandbox = S("02 / 100K 独立沙盒"),
        .SyncOkxSyncing = S("同步 OKX 中..."),
        .SyncOkxIdle = S("同步 OKX"),
        .CloneMirrorBtn = S("克隆 -> 镜像"),
        .ResetSandboxBtn = S("重置 100K"),
        .AiConfigBtn = S("AI 配置"),
        .ThemeTogglePaper = S("纸白"),
        .ThemeToggleInk = S("墨黑"),
        .LangToggleBtn = S("中 / EN"),
        .LangSwitchTarget = S("EN"),
        .QuantMirrorNote = S("量化引擎 // 实盘镜像账本"),
        .QuantSandboxNote = S("量化引擎 // 100K 独立沙盒"),

        // 2. Top KPI Telemetry StatPlates
        .KpiEquityTitle = S("01 // 账户净值"),
        .KpiCashTitle = S("02 // 可用资金与保证金"),
        .KpiUpnlTitle = S("03 // 浮动盈亏"),
        .KpiRpnlTitle = S("04 // 已实现盈亏与费用"),

        // 3. Left Rail: Watchlist & Read-Only OKX Bridge Status
        .WatchLead = S("// 行情 / 数据源"),
        .WatchTitle = S("自选标的"),
        .WatchFilterAll = S("全部"),
        .WatchFilterSwap = S("永续"),
        .WatchFilterSpot = S("现货"),
        .InstPerp = S("永续"),
        .InstSwap = S("永续"),
        .InstSpot = S("现货"),
        .OkxStatusSynced = S("OKX CLI // 实盘只读"),
        .OkxStatusSeed = S("OKX CLI // 本地种子行情"),

        // 4. Chart Toolbar (6 Modes + Overlays)
        .ChartModes = {S("蜡烛"), S("空心"), S("平均K"), S("美国线"), S("面积"), S("基准")},
        .ChartOverlayEma = S("均线"),
        .ChartOverlayBoll = S("布林"),
        .ChartOverlayPat = S("形态"),
        .ChartModeGroup = S("图形"),
        .ChartIndGroup = S("指标"),
        .ChartTfGroup = S("周期"),

        // 5. OrderBook Panel Labels
        .OrderBookLead = S("// 盘口 / 深度"),
        .OrderBookTitle = S("盘口深度"),
        .OrderBookPriceCol = S("价格 (USDT)"),
        .OrderBookSizeCol = S("数量 / 深度"),
        .OrderBookSpread = S("点差"),
        .OrderBookImbalance = S("盘口失衡"),

        // 6. Blotter Tabs, Empty States & Row Labels
        .EmptyPositions = S("[ 暂无活跃模拟持仓 // 可使用右侧委托单或 AI 策略卡开仓 ]"),
        .EmptyOrders = S("[ 暂无挂单中的限价委托 ]"),
        .EmptyFills = S("[ 暂无模拟成交记录 ]"),
        .EmptyRealOkxHint = S("[ 点击顶部 `同步 OKX` 获取实盘账户只读快照 ]"),
        .PosDirSpot = S("现货"),
        .PosDirLong = S("做多"),
        .PosDirShort = S("做空"),
        .SideBuy = S("买入"),
        .SideSell = S("卖出"),
        .OrdTypeMarketShort = S("市价"),
        .OrdTypeLimitShort = S("限价"),
        .OrdTypeMarketFull = S("市价"),
        .OrdTypeLimitFull = S("限价"),
        .OrderSourceTpSl = S("止盈止损"),
        .OrderSourceManual = S("手动"),
        .MirrorSuffix = S("  [镜像]"),
        .MktCloseBtn = S("市价平仓"),
        .CancelOrderBtn = S("撤单"),

        // 7. Right Rail: Simulated Order Ticket
        .TicketLead = S("// 交易执行 / 本地模拟"),
        .TicketTitle = S("模拟委托单"),
        .TicketBuySwap = S("买入 / 做多"),
        .TicketBuySpot = S("买入现货"),
        .TicketSellSwap = S("卖出 / 做空"),
        .TicketSellSpot = S("卖出现货"),
        .TicketMarketBtn = S("市价"),
        .TicketLimitBtn = S("限价"),
        .TicketLimitPxLabel = S("委托限价"),
        .TicketMaxBtn = S("满仓"),
        .TicketTpLabel = S("止盈价 (0=关闭)"),
        .TicketSlLabel = S("止损价 (0=关闭)"),
        .TicketConfirmBandChk = S("二次确认横幅"),

        // 8. Right Rail: AI Tactical Copilot
        .AiLead = S("// AI / 战术投研顾问"),
        .AiTitle = S("AI 战术副驾"),
        .AiProtocolQuant = S("本地量化"),
        .AiPromptPlaceholder = S("输入战术需求（如：对冲 ETH 现货，1% 风险）..."),
        .AiAnalyzeIdle = S("战术分析"),
        .AiFillTicketBtn = S("填入委托"),
        .AiSimExecuteBtn = S("模拟执行"),

        // 9. Endfield ConfirmBand Overlay
        .ConfirmCancelBtn = S("ESC // 取消"),
        .ConfirmAcceptBtn = S("确认模拟执行"),

        // 10. AI Config Modal
        .AiModalTitle = S("AI 战术副驾 // 协议与端点配置"),
        .AiModalProtoLabel = S("接口协议"),
        .AiModalProtoOpenAi = S("OpenAI 兼容"),
        .AiModalProtoGemini = S("Gemini 原生"),
        .AiModalProtoLocalQuant = S("纯本地量化"),
        .AiModalBaseUrlLabel = S("接口地址 (BASE URL)"),
        .AiModalModelLabel = S("模型名称 (MODEL)"),
        .AiModalApiKeyLabel = S("API 密钥（本地端点可留空）"),
        .AiModalCancelBtn = S("取消"),
        .AiModalSaveBtn = S("保存配置"),

        // 11. v3 Main Overlays, Multi-Pane Sub-Charts, Zoom & Expand Controls
        .SubChartGroup = S("副图"),
        .SubChartVol = S("成交量"),
        .ZoomResetBtn = S("重置"),
        .ChartExpandRestore = S("还原"),
        .ChartExpandMax = S("扩大"),
        .HistoryLoadingPill = S("◄ 加载历史K线..."),

        // 12. v3 Live Stream Badge & Rich 24h / Derivatives Telemetry
        .StreamModeWsLive = S("WS 实时"),
        .StreamModeRestPoll = S("REST 轮询"),
        .StreamModeSimFeed = S("模拟流"),
        .TelemetryHigh24h = S("24h高"),
        .TelemetryLow24h = S("24h低"),
        .TelemetryVolBase24h = S("24h量"),
        .TelemetryVolUsd24h = S("24h额"),
        .TelemetryFunding = S("资金费率"),
        .TelemetryCountdown = S("倒计时"),
        .TelemetryOpenInterest = S("持仓量 OI"),
        .TelemetryMarkIndex = S("标记/指数"),

        // 13. v3 Watchlist Favorites, Search & Catalog Add Modal
        .WatchFilterFav = S("★ 自选"),
        .WatchAddBtn = S("+ 添加"),
        .WatchSearchPlaceholder = S("搜索标的 (DOGE / PEPE / SUI)..."),
        .WatchAddModalTitle = S("添加交易标的 // OKX 永续与现货目录"),
        .WatchRemoveBtn = S("移除"),
        .WatchAddedBadge = S("已添加"),
        .WatchAddActionBtn = S("+ 自选"),
        .WatchEmptyFavHint = S("[ 暂无星标自选 // 点击 ☆ 或 `+ 添加` 收藏标的 ]"),

        // 14. v3 Chart-Direct Order Entry Card (Right-Click / Space) & Handles
        .ChartOrderCardTitle = S("图上开单 (右键/空格)"),
        .ChartOrderHintTag = S("右键/空格 图上开单"),
        .ChartOrderBuySwap = S("做多/买入"),
        .ChartOrderBuySpot = S("买入现货"),
        .ChartOrderSellSwap = S("做空/卖出"),
        .ChartOrderSellSpot = S("卖出现货"),
        .ChartOrderLimit = S("限价"),
        .ChartOrderMarket = S("市价"),
        .ChartOrderPrice = S("价格"),
        .ChartOrderQty = S("数量"),
        .ChartOrderTp = S("止盈 TP"),
        .ChartOrderSl = S("止损 SL"),
        .ChartOrderRr = S("盈亏比 R:R"),
        .ChartOrderSubmit = S("确认下单"),
        .ChartOrderCancel = S("取消"),
    };
}
