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
        ClearPositionSl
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

    struct IndicatorBank
    {
        f64* Ema9;
        f64* Ema21;
        f64* Ema55;
        f64* Ma20;
        f64* Ma60;
        f64* Ma120;
        f64* BollMid;
        f64* BollUpper;
        f64* BollLower;
        f64* Vwap;
        f64* SarVal;
        u8* SarBull;
        f64* HaOpen;
        f64* HaHigh;
        f64* HaLow;
        f64* HaClose;
        f64* VolMa5;
        f64* VolMa20;
        f64* MacdDif;
        f64* MacdDea;
        f64* MacdHist;
        f64* Rsi14;
        f64* KdjK;
        f64* KdjD;
        f64* KdjJ;
        f64* Atr14;
    };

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
        i32 TopInfoH;
        i32 PlotW;
        i32 PriceH;

        f32 StartF;
        f32 StepX;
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

    struct ChartRuntimeState
    {
        EngineState* RenderEng = nullptr;
        ViewState* RenderVs = nullptr;
        bool CanvasMouseOver = false;
        bool HorizMoving = false;
        bool SuppressPanUntilRelease = false;
        LineDragState LineDrag = {};
        InlineHitTable InlineHits = {};
        DraggableLineHitTable LineHits = {};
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

    inline f32 PriceToY(const ChartPlotFrame& f, f64 px)
    {
        const f64 norm = (px - f.MinPx) / f.SpanPx;
        return (f32)f.PricePlot.Top + (f32)f.PriceH * (1.0f - (f32)norm);
    }

    inline Renderer::FontSpec TabularFont(Font::Family family, u16 size, u8 style = Renderer::FontStyle_None)
    {
        return {family, size, style, Renderer::FontWeight::Default, Renderer::FontFeature_TabularNums};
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
    void ComputeIndicators(SArena* arena, const CandleBar* bars, u32 totalBars, IndicatorBank* out);
    void DrawBollingerOverlay(const ChartPlotFrame& f, const f32* dxs, u32 dCount);
    void DrawMainIndicatorOverlays(const ChartPlotFrame& f, const f32* dxs, u32 dCount);
    void DrawOverlayReadoutStrip(const ChartPlotFrame& f);

    // Synchronized multi-pane sub-charts (chart_subpanes.cpp)
    u32 LayoutSubPanes(const ViewState* vs, Rect32 fullPlot, i32* outPriceH, SubPaneLayout outPanes[5]);
    void RenderSubChartPane(const ChartPlotFrame& f, const SubPaneLayout& pane, bool hoverInPane);

    // Interactive position, order & draft price lines (chart_order_lines.cpp)
    void DrawPositionAndOrderLines(const ChartPlotFrame& f);
    void DrawRightAxisPricePills(const ChartPlotFrame& f);
    bool FindNearestDraggablePriceLine(const EngineState* eng, const ViewState* vs, u32 instIdx, i32 plotTop, i32 priceH, Point32 mouse,
                                       LineDragKind* outKind, u64* outId, f64* outPx);

    // Order-line & inline-chip pointer input handling (chart_interaction.cpp)
    UI::Cursor ResolveCanvasCursor(const EngineState* eng, const ViewState* vs, u32 instIdx, Point32 mouse);
    void HandleCanvasOrderLineInput(EngineState* eng, ViewState* vs, u32 instIdx, const InstrumentSpec& spec, const UI::Element& canvas,
                                    const UI::ElementResult& canvasRes, Point32 mouse, i32 plotLeft, i32 plotTop, i32 plotW, i32 priceH);

    // Main canvas background renderer (chart_render.cpp)
    void RenderCandlestickCanvasBg(UI::Element* el);
} // namespace Trade::Charts::Internal
