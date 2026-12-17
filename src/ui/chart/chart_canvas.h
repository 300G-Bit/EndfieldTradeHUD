#pragma once
#include "engine/paper_engine.h"
#include <type_traits>

namespace Trade::Charts
{
    enum class ChartMode : u8
    {
        Candlestick = 0,  // 实心蜡烛 / CNDL
        HollowCandle = 1, // 空心蜡烛 / HLLW (hollow up-candles, filled down-candles)
        HeikinAshi = 2,   // 平均K线 / HA
        OhlcBar = 3,      // 美国线 / OHLC
        SmoothArea = 4,   // 平滑面积 / AREA (Argus-style Fritsch-Carlson monotonic cubic Bezier + layered gradient fill)
        Baseline = 5,     // 基准分界 / BASE (window VWAP baseline: green stroke+fill above, red stroke+fill below)
        Count = 6
    };

    struct ChartDraftOrder
    {
        bool Active;
        OrderSide Side;
        OrderType Type;
        f64 Price;
        f64 Quantity;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        u32 Revision;
    };

    struct ViewState
    {
        // Discrete synced window state (backward-compatible with external callers)
        u32 VisibleBars;
        i32 PanBars;
        bool ShowEma;
        bool ShowCrosshair;
        bool ShowPositionLines;

        // Chart mode, classic main-chart overlays & bilingual switch
        ChartMode Mode;
        bool ShowMa;
        bool ShowBollinger;
        bool ShowVwap;
        bool ShowSar;
        bool ShowExtremes;
        bool UseChinese;

        // Synchronized multi-pane sub-chart toggles & full-height maximize mode
        bool SubVol;
        bool SubMacd;
        bool SubRsi;
        bool SubKdj;
        bool SubAtr;
        bool ChartMaximized;

        // Tactical Sprint 3 overlays, interactive ruler & resizable sub-pane weights
        bool ShowFillMarkers;
        bool RulerModeActive;
        f32 SubPaneWeights[5];

        // Default-on chart-direct order entry & live pointer price telemetry
        ChartDraftOrder Draft;
        f64 LastHoveredPrice;
        bool IsMouseInPricePlot;

        // Argus-grade continuous fractional zoom, pan & flick inertia
        f32 VisibleBarsF;
        f32 TargetVisibleBarsF;
        f32 PanBarsF;
        f32 TargetPanBarsF;
        f32 PanVelocityF;

        // Damped vertical price scale & live price tip
        f64 AnimMinPx;
        f64 AnimMaxPx;
        f64 AnimLastPx;
        bool ScaleInitialized;
        u32 BoundInstIdx;
        u32 BoundBarIdx;

        // Chart mode crossfade transition
        ChartMode PrevMode;
        ChartMode ActiveMode;
        f32 ModeBlendT;

        // Subpixel crosshair & hover dot glide
        f32 AnimCrossX;
        f32 AnimCrossY;
        f32 AnimDotX;
        f32 AnimDotY;
        f32 CrosshairAlpha;
        bool HoverInitialized;

        // Internal POD bookkeeping for bidirectional sync, plot hit-testing & drag velocity
        u32 SyncedVisibleBars;
        i32 SyncedPanBars;
        i32 LastDragMouseX;
        i32 LastKnownPlotLeft;
        i32 LastKnownPlotTop;
        i32 LastKnownPlotWidth;
        i32 LastKnownPriceH;
        bool WasDragging;
    };

    static_assert(std::is_trivially_destructible_v<ChartDraftOrder>, "ChartDraftOrder must remain trivially destructible");
    static_assert(std::is_trivially_destructible_v<ViewState>,
                  "ViewState is stored inside SArena_Push<AppState> and must remain trivially destructible");

    const SChar* ChartModeShortName(ChartMode mode, bool zh = true);
    const SChar* ChartModeFullName(ChartMode mode, bool zh = true);

    void InitViewState(ViewState* vs);

    // Programmatic zoom ([16 .. 640] bars), viewport reset & 2048-bar history pagination trigger
    void ZoomChart(ViewState* vs, f32 factor, u32 totalBars);
    void ResetChartViewport(ViewState* vs);
    bool NeedsMoreHistory(const EngineState* eng, const ViewState* vs);

    // Default-on chart-direct order entry (Right-Click in price plot or Space key)
    void OpenChartOrderAtPrice(EngineState* eng, ViewState* vs, f64 rawPrice);
    void OpenChartOrderFromSpaceKey(EngineState* eng, ViewState* vs);
    void DismissChartOrder(ViewState* vs);

    // Renders the Endfield GPU 6-mode K-line + multi-overlays + synchronized sub-charts + interactive order lines
    void BuildCandlestickCanvas(const SChar* id, EngineState* eng, ViewState* vs);

    // Renders EndfieldHUD ActivityGraph-style Argus monotonic cubic dual-trace equity telemetry sparkline
    void BuildEquitySparkline(const SChar* id, const PaperLedger& ledger);

    // Renders interactive Bid/Ask depth ladder + OBI cell bar with damped depth bars. Returns > 0 price when clicked.
    f64 BuildOrderBookPanel(const SChar* id, const EngineState* eng, bool useChinese = true);
} // namespace Trade::Charts
