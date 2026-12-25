#pragma once
#include "engine/paper_engine.h"
#include <type_traits>

namespace Trade::Charts
{
    enum class ChartMode : u8
    {
        Candlestick = 0,  // 实心蜡烛 / CNDL
        HollowCandle = 1, // 空心蜡烛 / HLLW (Prototype v3 default: hollow #8CE03C wireframe up-candles)
        HeikinAshi = 2,   // 平均K线 / HA
        OhlcBar = 3,      // 美国线 / OHLC
        SmoothArea = 4,   // 平滑面积 / AREA (Fritsch-Carlson monotonic cubic Bezier + layered gradient fill)
        Baseline = 5,     // 基准分界 / BASE (window VWAP baseline: green stroke+fill above, red stroke+fill below)
        Count = 6
    };

    struct ChartDraftOrder
    {
        bool Active;
        OrderSide Side;
        OrderType Type;
        TimeInForce Tif;
        TriggerPriceBasis TriggerBasis;
        TriggerPriceBasis TpSlBasis;
        bool IsStopOrder;
        bool ReduceOnly;
        f64 Price;
        f64 TriggerPrice;
        f64 Quantity;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        u32 Revision;
        i32 SpawnScreenX;
        i32 SpawnScreenY;
        u32 SpawnSeq;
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

        // All 10 stackable & detachable sub-chart indicators (bits 0..9)
        bool SubVol;
        bool SubMacd;
        bool SubRsi;
        bool SubKdj;
        bool SubAtr;
        bool SubObv;
        bool SubCci;
        bool SubWr;
        bool SubCvd;
        bool SubRoc;
        bool ChartMaximized;

        u32 SubActiveMask;
        u32 DetachedSubMask;
        u32 LastSyncedBoolSubMask;

        // Sub-pane detach request (populated by [↗] click or >20px header drag-out gesture)
        bool PendingDetachRequest;
        u8 PendingDetachIndIdx;
        bool PendingDetachAtCursor;

        // Cross-window synchronized crosshair telemetry (Master <-> Satellite OS windows)
        u32 RemoteHoverInspectIdx;
        bool RemoteHoverActive;

        // Tactical overlays, interactive ruler & resizable sub-pane weights (all 10 sub-indicators)
        bool ShowFillMarkers;
        bool RulerModeActive;
        f32 SubPaneWeights[MaxSubIndicators];

        // Default-on chart-direct order entry & live pointer price telemetry
        ChartDraftOrder Draft;
        f64 LastHoveredPrice;
        bool IsMouseInPricePlot;

        // Continuous fractional zoom, pan & flick inertia
        f32 VisibleBarsF;
        f32 TargetVisibleBarsF;
        f32 PanBarsF;
        f32 TargetPanBarsF;
        f32 PanVelocityF;

        // Vertical price scale, deadband latch, instant live price tip & directional tick state (+1 bull / -1 bear)
        f64 AnimMinPx;
        f64 AnimMaxPx;
        f64 AnimLastPx;
        u64 AnimTipBarTs;
        f64 AnimTipHigh;
        f64 AnimTipLow;
        f64 PrevObservedLastPx;
        f64 LatchedMinPx;
        f64 LatchedMaxPx;
        u32 LatchedVisStart;
        u32 LatchedVisEnd;
        u32 LatchedModeKey;
        i8 LastTickDir;
        bool ScaleInitialized;
        u32 BoundInstIdx;
        u32 BoundBarIdx;

        // Chart mode crossfade transition
        ChartMode PrevMode;
        ChartMode ActiveMode;
        f32 ModeBlendT;

        // Instant zero-lag crosshair & close dot coordinates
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

        u32 ComputeBoolSubMask() const noexcept
        {
            return (SubVol ? (1u << 0) : 0u) | (SubMacd ? (1u << 1) : 0u) | (SubRsi ? (1u << 2) : 0u) | (SubKdj ? (1u << 3) : 0u) |
                   (SubAtr ? (1u << 4) : 0u) | (SubObv ? (1u << 5) : 0u) | (SubCci ? (1u << 6) : 0u) | (SubWr ? (1u << 7) : 0u) |
                   (SubCvd ? (1u << 8) : 0u) | (SubRoc ? (1u << 9) : 0u);
        }

        void SyncSubBoolsFromMask() noexcept
        {
            SubActiveMask &= AllSubIndicatorsMask;
            DetachedSubMask &= SubActiveMask;
            SubVol = (SubActiveMask & (1u << 0)) != 0;
            SubMacd = (SubActiveMask & (1u << 1)) != 0;
            SubRsi = (SubActiveMask & (1u << 2)) != 0;
            SubKdj = (SubActiveMask & (1u << 3)) != 0;
            SubAtr = (SubActiveMask & (1u << 4)) != 0;
            SubObv = (SubActiveMask & (1u << 5)) != 0;
            SubCci = (SubActiveMask & (1u << 6)) != 0;
            SubWr = (SubActiveMask & (1u << 7)) != 0;
            SubCvd = (SubActiveMask & (1u << 8)) != 0;
            SubRoc = (SubActiveMask & (1u << 9)) != 0;
            LastSyncedBoolSubMask = SubActiveMask;
        }

        void SyncSubMaskFromBools() noexcept
        {
            SubActiveMask = ComputeBoolSubMask() & AllSubIndicatorsMask;
            DetachedSubMask &= SubActiveMask;
            LastSyncedBoolSubMask = SubActiveMask;
        }

        void ReconcileSubMask() noexcept
        {
            const u32 boolMask = ComputeBoolSubMask();
            if (boolMask != LastSyncedBoolSubMask)
            {
                const u32 changed = boolMask ^ LastSyncedBoolSubMask;
                SubActiveMask = ((SubActiveMask & ~changed) | (boolMask & changed)) & AllSubIndicatorsMask;
            }
            SyncSubBoolsFromMask();
        }

        bool IsSubActive(u32 idx) const noexcept { return idx < MaxSubIndicators && ((SubActiveMask & (1u << idx)) != 0); }

        void SetSubActive(u32 idx, bool on) noexcept
        {
            if (idx >= MaxSubIndicators) return;
            if (on)
            {
                SubActiveMask |= (1u << idx);
            }
            else
            {
                SubActiveMask &= ~(1u << idx);
                DetachedSubMask &= ~(1u << idx);
            }
            SyncSubBoolsFromMask();
        }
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

    // Renders the Obsidian GPU 6-mode K-line + multi-overlays + 10 stackable/detachable sub-charts + interactive order lines
    void BuildCandlestickCanvas(const SChar* id, EngineState* eng, ViewState* vs);

    // Renders full-bleed high-density CAD indicator oscilloscope canvas inside detached native OS satellite windows
    void BuildDetachedIndicatorCanvas(const SChar* id, u8 indicatorIdx, const InstrumentSpec& spec, const CandleBar* bars, u32 candleCount,
                                      u32 barIntervalIdx, u32 candleResetRev, ViewState* vs, u32* outLocalHoverIdx = nullptr,
                                      bool* outLocalHoverActive = nullptr);

    // Renders ObsidianDraft ActivityGraph-style monotonic cubic dual-trace equity telemetry sparkline
    void BuildEquitySparkline(const SChar* id, const PaperLedger& ledger);

    // Renders Style-A Bid/Ask depth ladder + 24-cell PWM OBI barcode + recessed #0D0F0E trade tape. Returns > 0 price when clicked.
    f64 BuildOrderBookPanel(const SChar* id, const EngineState* eng, bool useChinese = true);
} // namespace Trade::Charts
