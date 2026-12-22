#pragma once
#include "loopui/loopui.h"
#include "ui/chart/chart_canvas.h"
#include "ui/theme/endfield_theme.h"
#include <cmath>
#include <cstdlib>

namespace Trade::Charts::Internal
{
    inline constexpr f32 kMinVisibleBarsF = 16.0f;
    inline constexpr f32 kMaxVisibleBarsF = 640.0f;
    inline constexpr f32 kPlotInnerPadLeft = 6.0f;
    inline constexpr f32 kPlotInnerPadRight = 8.0f;
    inline constexpr u32 kMaxInlineButtons = 64;
    inline constexpr u32 kMaxDraggableLines = 64;

    struct ScratchScope
    {
        SArenaTemp Temp;
        explicit ScratchScope(const SArena* avoid) : Temp(SArena_BeginScratch(avoid)) {}
        ~ScratchScope() { SArena_EndScratch(Temp); }
        SArena* Arena() const { return Temp.Arena; }
    };

    enum class SubPaneKind : u8
    {
        Vol = 0,
        Macd = 1,
        Rsi = 2,
        Kdj = 3,
        Atr = 4
    };

    struct SubPaneLayout
    {
        SubPaneKind Kind;
        Rect32 Bounds;
    };

    enum class LineDragKind : u8
    {
        None = 0,
        DraftEntry,
        DraftTp,
        DraftSl,
        OpenOrderLimit,
        PositionTp,
        PositionSl
    };

    struct LineDragState
    {
        LineDragKind Kind = LineDragKind::None;
        u32 InstIdx = 0xFFFFFFFFu;
        u64 TargetId = 0;
        f64 PreviewPx = 0.0;
    };

    enum class InlineBtnAction : u8
    {
        None = 0,
        DismissDraft,
        ClearDraftTp,
        ClearDraftSl,
        SpawnDraftTp,
        SpawnDraftSl,
        CancelOpenOrder,
        SpawnPositionTp,
        SpawnPositionSl,
        ClearPositionTp,
        ClearPositionSl,
        CloseSubPane
    };

    struct InlineBtnHit
    {
        InlineBtnAction Action = InlineBtnAction::None;
        u64 TargetId = 0;
        Rect32 Rect = {};
    };

    struct InlineHitTable
    {
        u32 InstIdx = 0xFFFFFFFFu;
        u32 Count = 0;
        InlineBtnHit Items[kMaxInlineButtons] = {};
    };

    struct DraggableLineHit
    {
        LineDragKind Kind = LineDragKind::None;
        u64 TargetId = 0;
        f64 Price = 0.0;
        i32 LineY = 0;
        Rect32 TagRect = {};
    };

    struct DraggableLineHitTable
    {
        u32 InstIdx = 0xFFFFFFFFu;
        u32 Count = 0;
        DraggableLineHit Items[kMaxDraggableLines] = {};
    };

    enum IndicatorMask : u32
    {
        IndMask_None = 0u,
        IndMask_Ema = 1u << 0,
        IndMask_Ma = 1u << 1,
        IndMask_Boll = 1u << 2,
        IndMask_Vwap = 1u << 3,
        IndMask_Sar = 1u << 4,
        IndMask_Ha = 1u << 5,
        IndMask_Vol = 1u << 6,
        IndMask_Macd = 1u << 7,
        IndMask_Rsi = 1u << 8,
        IndMask_Kdj = 1u << 9,
        IndMask_Atr = 1u << 10,
        IndMask_All = (1u << 11) - 1u
    };

    struct IndicatorBank
    {
        u32 InstIdx = 0xFFFFFFFFu;
        u32 BarIdx = 0xFFFFFFFFu;
        u32 TotalBars = 0;
        u32 CandleResetRev = 0xFFFFFFFFu;
        u32 ActiveMask = 0;
        u32 ComputedMask = 0;
        u64 FirstBarTs = 0;
        u64 LastBarTs = 0;
        f64 LastOpen = 0.0;
        f64 LastHigh = 0.0;
        f64 LastLow = 0.0;
        f64 LastClose = 0.0;
        f64 LastVolume = 0.0;

        f64 Ema9[MaxCandles] = {};
        f64 Ema21[MaxCandles] = {};
        f64 Ema55[MaxCandles] = {};
        f64 Ma20[MaxCandles] = {};
        f64 Ma60[MaxCandles] = {};
        f64 Ma120[MaxCandles] = {};
        f64 BollMid[MaxCandles] = {};
        f64 BollUpper[MaxCandles] = {};
        f64 BollLower[MaxCandles] = {};
        f64 Vwap[MaxCandles] = {};
        f64 SarVal[MaxCandles] = {};
        u8 SarBull[MaxCandles] = {};
        f64 HaOpen[MaxCandles] = {};
        f64 HaHigh[MaxCandles] = {};
        f64 HaLow[MaxCandles] = {};
        f64 HaClose[MaxCandles] = {};
        f64 VolMa5[MaxCandles] = {};
        f64 VolMa20[MaxCandles] = {};
        f64 MacdDif[MaxCandles] = {};
        f64 MacdDea[MaxCandles] = {};
        f64 MacdHist[MaxCandles] = {};
        f64 Rsi14[MaxCandles] = {};
        f64 KdjK[MaxCandles] = {};
        f64 KdjD[MaxCandles] = {};
        f64 KdjJ[MaxCandles] = {};
        f64 Atr14[MaxCandles] = {};
    };

    static_assert(std::is_trivially_destructible_v<IndicatorBank>, "IndicatorBank must remain trivially destructible");

    struct ChartPlotFrame
    {
        SArena* Scratch;
        const EngineState* Eng;
        const ViewState* Vs;
        const InstrumentSpec* Spec;
        const CandleBar* Bars;
        const IndicatorBank* Ind;
        u32 InstIdx;
        u32 TotalBars;

        Rect32 Box;
        Rect32 FullPlot;
        Rect32 PricePlot;
        Rect32 TimeGutter;
        i32 TopInfoH;
        i32 PlotW;
        i32 PriceH;

        f32 BarOriginX;
        f32 InnerW;
        f32 StartF;
        f32 StepX;
        u32 WholeStart;
        u32 WholeEnd;
        u32 VisStart;
        u32 VisEnd;
        u32 DrawStart;
        u32 DrawEnd;
        u32 InspectIdx;

        f64 MinPx;
        f64 MaxPx;
        f64 SpanPx;
        f64 BaselinePx;

        Color BgCol;
        Color GridCol;
        Color AxisTextCol;
        Color BullCol;
        Color BearCol;

        bool Dark;
        bool SubpixelHoriz;
        bool HoverVisible;
        bool HasHoverPriceBadge;
        i32 HoverBadgeY;
        bool HasOverlayStrip;
        bool HistoryLoading;
        i32 TopLeftReservedH;
        bool HasHoverCard;
        Rect32 HoverCardRect;
        f64 LivePxForAxis;
        bool HasLiveAxisBadge;
        i32 LiveAxisBadgeY;
        bool HasDraftAxisBadge;
        i32 DraftAxisBadgeY;
    };

    struct RulerState
    {
        bool HasBox = false;
        bool Dragging = false;
        u32 InstIdx = 0xFFFFFFFFu;
        u32 BarIdx = 0xFFFFFFFFu;
        i32 StartBar = 0;
        i32 EndBar = 0;
        f64 StartPx = 0.0;
        f64 EndPx = 0.0;
    };

    struct SubPaneSplitterState
    {
        u32 InstIdx = 0xFFFFFFFFu;
        u32 Count = 0;
        SubPaneKind Kinds[5] = {};
        Rect32 Bounds[5] = {};
        i32 FullPlotTop = 0;
        i32 FullPlotH = 0;
        i32 HoverIdx = -1;
        i32 DragIdx = -1;
        i32 DragStartY = 0;
        f32 DragStartWeights[5] = {};
    };

    struct ColoredTextBuf
    {
        SChar Chars[320] = {};
        u32 Len = 0;
        Renderer::TextSpan Spans[16] = {};
        u32 SpanCount = 0;

        void Append(const SChar* text, Opt<Color> color = {}, bool bold = false)
        {
            if (!text || text[0] == 0) return;
            const u32 segLen = (u32)SStr_Length(text);
            if (Len + segLen + 1u >= 320u) return;
            const u32 start = Len;
            for (u32 i = 0; i < segLen; i++)
                Chars[Len++] = text[i];
            Chars[Len] = 0;
            if ((color.Set || bold) && SpanCount < 16u)
            {
                Renderer::TextSpan& sp = Spans[SpanCount++];
                sp = {};
                sp.Start = start;
                sp.Length = segLen;
                sp.TextColor = color;
                if (bold) sp.FontStyle = (u8)Renderer::FontStyle_Bold;
            }
        }
    };

    struct ChartRuntimeState
    {
        EngineState* RenderEng = nullptr;
        ViewState* RenderVs = nullptr;
        u32 SyncedCandleResetRev = 0;
        f32 DraftWheelResiduePx = 0.0f;
        bool CanvasMouseOver = false;
        bool HorizMoving = false;
        bool SuppressPanUntilRelease = false;
        bool PrevRulerModeActive = false;
        u64 LastObservedServerEpochMs = 0;
        u64 LastServerTickFrameUs = 0;
        u32 PlacedAxisPillCount = 0;
        Rect32 PlacedAxisPills[8] = {};
        LineDragState LineDrag = {};
        InlineHitTable InlineHits = {};
        DraggableLineHitTable LineHits = {};
        RulerState Ruler = {};
        SubPaneSplitterState Splitters = {};
        IndicatorBank IndCache = {};
    };

    static_assert(std::is_trivially_destructible_v<ChartRuntimeState>, "ChartRuntimeState must remain trivially destructible");

    inline f64 MaxF(f64 a, f64 b)
    {
        return a > b ? a : b;
    }
    inline f64 MinF(f64 a, f64 b)
    {
        return a < b ? a : b;
    }
    inline f32 MaxF32(f32 a, f32 b)
    {
        return a > b ? a : b;
    }
    inline f32 MinF32(f32 a, f32 b)
    {
        return a < b ? a : b;
    }
    inline i32 MaxI32(i32 a, i32 b)
    {
        return a > b ? a : b;
    }
    inline i32 MinI32(i32 a, i32 b)
    {
        return a < b ? a : b;
    }

    inline f32 ClampF32(f32 v, f32 lo, f32 hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }
    inline f64 ClampF64(f64 v, f64 lo, f64 hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }
    inline i32 ClampI32(i32 v, i32 lo, i32 hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    inline bool PointInRect32(Point32 p, Rect32 r)
    {
        return p.X >= r.Left && p.X < r.Right && p.Y >= r.Top && p.Y < r.Bottom;
    }
    inline bool RectsIntersect(Rect32 a, Rect32 b)
    {
        return a.Left < b.Right && a.Right > b.Left && a.Top < b.Bottom && a.Bottom > b.Top;
    }

    inline f32 MaxZoomBarsForCount(u32 totalBars)
    {
        if (totalBars <= 2u) return kMinVisibleBarsF;
        const f32 cap = (f32)totalBars < kMaxVisibleBarsF ? (f32)totalBars : kMaxVisibleBarsF;
        return cap < 2.0f ? 2.0f : cap;
    }

    inline f32 MinZoomBarsForCount(u32 totalBars)
    {
        if (totalBars < 16u) return (f32)(totalBars > 2u ? totalBars : 2u);
        return kMinVisibleBarsF;
    }

    inline f32 SampleFrameDt()
    {
        const f32 rawSec = UI::GetFrameDeltaMs() * 0.001f;
        return ClampF32(rawSec, 0.001f, 0.05f);
    }

    inline bool IsMotionReduced()
    {
        return UI::GetEnvironment().ReducedMotion || UI::Settings::IsMotionReduced();
    }

    inline f32 PlotInnerWidth(i32 plotW)
    {
        return MaxF32(32.0f, (f32)plotW - kPlotInnerPadLeft - kPlotInnerPadRight);
    }

    inline f32 PlotBarOriginX(i32 plotLeft)
    {
        return (f32)plotLeft + kPlotInnerPadLeft;
    }

    inline f32 BarIndexToCenterX(f32 barOriginX, f32 startF, f32 stepX, u32 barIdx, bool subpixel)
    {
        const f32 rawX = barOriginX + (((f32)barIdx + 0.5f) - startF) * stepX;
        return subpixel ? rawX : (floorf(rawX) + 0.5f);
    }

    inline bool IsBarGlyphIntact(f32 cx, f32 halfW, i32 plotLeft, i32 plotRight)
    {
        return (cx - halfW >= (f32)plotLeft + 1.0f) && (cx + halfW <= (f32)plotRight - 1.0f);
    }

    inline f32 PriceToY(const ChartPlotFrame& f, f64 px)
    {
        const f64 norm = (px - f.MinPx) / f.SpanPx;
        return (f32)f.PricePlot.Top + (f32)f.PriceH * (1.0f - (f32)norm);
    }

    inline Renderer::FontSpec TabularFont(Font::Family family, u16 size, u8 style = Renderer::FontStyle_None)
    {
        return {family, size, style, Renderer::FontWeight::Default, Renderer::FontFeature_TabularNums};
    }

    inline constexpr u64 BarDurationMsForIndex(u32 barIdx)
    {
        return Trade::BarDurationMs((i32)barIdx);
    }

    inline void DrawColoredSpans(const ColoredTextBuf& buf, Rect32 rect, Color defaultCol, const Renderer::FontSpec& font,
                                 Renderer::TextAlign align = Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow overflow = Renderer::TextOverflow::Ellipsis)
    {
        if (buf.Len == 0) return;
        const SString sTxt = FrameText(buf.Chars);
        if (buf.SpanCount == 0)
        {
            Renderer::DrawString(sTxt, rect, defaultCol, font, align, overflow);
            return;
        }
        const Renderer::TextSpan* arenaSpans = SArena_PushCopy<Renderer::TextSpan>(UI::GetArena(), buf.Spans, buf.SpanCount);
        Renderer::DrawString(sTxt, rect, defaultCol, arenaSpans, buf.SpanCount, font, align, overflow);
    }

    // Shared runtime state (defined in chart_canvas.cpp)
    ChartRuntimeState& RuntimeState();

    // Shared damping, spline geometry, fills, grid & 6-mode series (chart_series.cpp)
    void DampF32(f32& cur, f32 target, f32 rate, f32 dt, f32 eps, bool reduced, bool& outMoving);
    void DampF64(f64& cur, f64 target, f64 rate, f32 dt, f64 eps, bool reduced, bool& outMoving);
    void ComputeMonotoneTangents(SArena* scratchArena, const f32* xs, const f32* ys, u32 count, f32* outTangents);
    void AppendMonotoneCubicForward(Renderer::PathBuilder& pb, const f32* xs, const f32* ys, const f32* tangents, u32 count,
                                    bool moveToFirst);
    void AppendMonotoneCubicReverse(Renderer::PathBuilder& pb, const f32* xs, const f32* ys, const f32* tangents, u32 count);
    void DrawSmoothSeriesLine(SArena* scratchArena, const f32* xs, const f32* ys, u32 count, Color color, f32 width);
    Renderer::PathView BuildFlattenedMonotoneAreaPoly(SArena* arena, const f32* xs, const f32* ys, const f32* tangents, u32 count,
                                                      f32 baselineY);
    void DrawLayeredAreaFill(Renderer::PathView closedPoly, Rect32 bandBounds, Color color, f32 denseAlpha, f32 faintAlpha, bool denseAtTop,
                             i32 stripCount = 10);
    void DrawDashedHorizRule(i32 x0, i32 x1, i32 y, Color col, i32 dashLen = 6, i32 gapLen = 4);
    void FormatTimestampShort(SChar* out, u32 cap, u64 tsMs);
    void FormatCompactVolume(SChar* out, u32 cap, f64 vol);
    void DrawChartGridAndAxis(const ChartPlotFrame& f);
    void DrawPriceSeriesWithCrossfade(const ChartPlotFrame& f);

    // Technical indicators & main-chart overlays (chart_indicators.cpp)
    void EnsureIndicatorsCached(IndicatorBank* cache, u32 instIdx, u32 barIdx, u32 candleResetRev, u32 activeMask, const CandleBar* bars,
                                u32 totalBars);
    void DrawBollingerOverlay(const ChartPlotFrame& f, const f32* dxs, u32 dCount);
    void DrawMainIndicatorOverlays(const ChartPlotFrame& f, const f32* dxs, u32 dCount);
    void DrawOverlayReadoutStrip(const ChartPlotFrame& f);

    // Synchronized multi-pane sub-charts (chart_subpanes.cpp)
    u32 LayoutSubPanes(const ViewState* vs, Rect32 fullPlot, i32* outPriceH, SubPaneLayout outPanes[5]);
    void RenderSubChartPane(const ChartPlotFrame& f, const SubPaneLayout& pane, bool hoverInPane);

    // Interactive position, order & draft price lines (chart_order_lines.cpp)
    void RegisterInlineHitAction(InlineBtnAction action, u64 targetId, Rect32 rect);
    void DrawPositionAndOrderLines(const ChartPlotFrame& f);
    void DrawRightAxisPricePills(const ChartPlotFrame& f);
    bool FindNearestDraggablePriceLine(const EngineState* eng, const ViewState* vs, u32 instIdx, i32 plotLeft, i32 plotTop, i32 plotW,
                                       i32 priceH, Point32 mouse, LineDragKind* outKind, u64* outId, f64* outPx);

    // Tactical overlays: syncing plate, bar-locked time axis, live countdown & depth curve (chart_tactical.cpp)
    void DrawSyncingCandlesStatusPlate(Rect32 box, Rect32 fullPlot, Color gridCol, bool dark, bool useChinese);
    void DrawBarLockedTimeGridAndAxis(const ChartPlotFrame& f);
    void DrawCrosshairTimePill(const ChartPlotFrame& f);
    void DrawLiveCandleCountdownBadge(const ChartPlotFrame& f);
    f64 BuildOrderBookDepthView(const InstrumentSpec& spec, const OrderBookSnapshot& book, bool awaitingLiveBook, bool useChinese);

    // Historical trade fill markers & tactical price/time ruler (chart_ruler_fills.cpp)
    void DrawHistoricalFillMarkers(const ChartPlotFrame& f);
    void DrawTacticalPriceRuler(const ChartPlotFrame& f);

    // Main-chart HUD overlays: crosshair, hover OHLCV card, High/Low callouts & top telemetry strip (chart_hud.cpp)
    void DrawCrosshairAndHoverCard(const ChartPlotFrame& f);
    void DrawVisibleHighLowCallouts(const ChartPlotFrame& f);
    void DrawTopTelemetryStrip(const ChartPlotFrame& f);

    // Order-line, draft-wheel & inline-chip pointer input handling (chart_interaction.cpp)
    UI::Cursor ResolveCanvasCursor(const EngineState* eng, const ViewState* vs, u32 instIdx, Point32 mouse);
    bool HandleCanvasDraftWheelEvent(const EngineState* eng, ViewState* vs, u32 instIdx, const InstrumentSpec& spec, i32 plotTop,
                                     i32 priceH, const UI::Event& evt, UI::WheelDelta delta);
    void HandleCanvasOrderLineInput(EngineState* eng, ViewState* vs, u32 instIdx, const InstrumentSpec& spec, const UI::Element& canvas,
                                    const UI::ElementResult& canvasRes, Point32 mouse, i32 plotLeft, i32 plotTop, i32 plotW, i32 priceH);

    // Main canvas background renderer (chart_render.cpp)
    void RenderCandlestickCanvasBg(UI::Element* el);
} // namespace Trade::Charts::Internal
