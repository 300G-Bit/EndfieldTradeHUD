#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    void RenderCandlestickCanvasBg(UI::Element* el)
    {
        ChartRuntimeState& rt = RuntimeState();
        if (!rt.RenderEng || !rt.RenderVs) return;

        EngineState* eng = rt.RenderEng;
        ViewState* vs = rt.RenderVs;
        const Rect32 box = el->Geometry.BorderRect;
        const i32 w = box.Right - box.Left;
        const i32 h = box.Bottom - box.Top;
        if (w < 80 || h < 80) return;

        ScratchScope scratch(UI::GetArena());

        const f32 dt = SampleFrameDt();
        const bool reduced = IsMotionReduced();
        bool needAnim = false;

        // Prototype v3 Oscilloscope Well (#0B0D0C recessed dark default, optional #E2E1E2 mineral drafting paper, zero CRT scanlines)
        const bool darkWell = Obsidian::IsChartWellDark();
        const Color bg = Obsidian::ChartBg();
        const Color gridCol = darkWell ? Color(155, 164, 160, 29) : Color(72, 78, 76, 42);
        const Color minorGridCol = darkWell ? Color(155, 164, 160, 14) : Color(72, 78, 76, 20);
        const Color sepCol = darkWell ? Color(0x262B29) : Color(0xAEB4B2);
        const Color axisTextCol = darkWell ? Color(0x8E9591) : Color(0x484D4A);

        Renderer::FillRect(box, bg);
        Renderer::DrawRect(box, sepCol, 1);
        Obsidian::DrawLCorner({box.Left + 2, box.Top + 2, box.Right - 2, box.Bottom - 2}, Color(0x5A625E), 7, true);

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        rt.PlacedAxisPillCount = 0;
        rt.InlineHits.InstIdx = instIdx;
        rt.InlineHits.Count = 0;
        rt.LineHits.InstIdx = instIdx;
        rt.LineHits.Count = 0;

        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const u32 totalBars = eng->CandleCounts[instIdx];
        const i32 axisRightW = 76;
        const i32 topInfoH = 18;
        const i32 timeAxisH = 18;
        const Rect32 fullPlot = {box.Left + 8, box.Top + topInfoH, box.Right - axisRightW, box.Bottom - 6 - timeAxisH};
        const Rect32 timeGutter = {fullPlot.Left, fullPlot.Bottom, fullPlot.Right, fullPlot.Bottom + timeAxisH};
        const i32 plotW = fullPlot.Right - fullPlot.Left;
        const i32 fullPlotH = fullPlot.Bottom - fullPlot.Top;
        if (plotW < 40 || fullPlotH < 60) return;

        const bool awaitingLiveCandles =
            (!UI::IsAutomated() && eng->MarketStreamMode != StreamMode::OfflineSim && !eng->HasLiveCandles[instIdx]);
        if (awaitingLiveCandles || totalBars < 2)
        {
            vs->ScaleInitialized = false;
            rt.Splitters.InstIdx = instIdx;
            rt.Splitters.Count = 0;
            if (awaitingLiveCandles) DrawSyncingCandlesStatusPlate(box, fullPlot, gridCol, darkWell, vs->UseChinese);
            return;
        }

        const CandleBar* bars = eng->Candles[instIdx];

        // Partition fullPlot vertically into Main Price Plot + up to 10 Stacked Docked Sub-Chart Panes
        i32 priceH = fullPlotH;
        SubPaneLayout subPanes[MaxSubIndicators] = {};
        const u32 subCount = LayoutSubPanes(vs, fullPlot, &priceH, subPanes);
        rt.Splitters.InstIdx = instIdx;
        rt.Splitters.Count = subCount;
        rt.Splitters.FullPlotTop = fullPlot.Top;
        rt.Splitters.FullPlotH = fullPlotH;
        for (u32 s = 0; s < subCount; s++)
        {
            rt.Splitters.Kinds[s] = subPanes[s].Kind;
            rt.Splitters.Bounds[s] = subPanes[s].Bounds;
        }

        const Rect32 pricePlot = {fullPlot.Left, fullPlot.Top, fullPlot.Right, fullPlot.Top + priceH};
        vs->LastKnownPlotLeft = fullPlot.Left;
        vs->LastKnownPlotTop = fullPlot.Top;
        vs->LastKnownPlotWidth = plotW;
        vs->LastKnownPriceH = priceH;

        u32 activeMask = IndMask_None;
        if (vs->ShowEma) activeMask |= IndMask_Ema;
        if (vs->ShowMa) activeMask |= IndMask_Ma;
        if (vs->ShowBollinger) activeMask |= IndMask_Boll;
        const bool modeCrossfade = (vs->ModeBlendT < 1.0f && vs->PrevMode != vs->ActiveMode);
        if (vs->ShowVwap || vs->ActiveMode == ChartMode::Baseline || (modeCrossfade && vs->PrevMode == ChartMode::Baseline))
            activeMask |= IndMask_Vwap;
        if (vs->ShowSar) activeMask |= IndMask_Sar;
        if (vs->ActiveMode == ChartMode::HeikinAshi || (modeCrossfade && vs->PrevMode == ChartMode::HeikinAshi)) activeMask |= IndMask_Ha;
        for (u32 s = 0; s < subCount; s++)
            activeMask |= IndMaskForSubIndex((u32)subPanes[s].Kind);

        EnsureIndicatorsCached(&rt.IndCache, instIdx, eng->SelectedBarIndex, eng->CandleResetRevision[instIdx], activeMask, bars,
                               totalBars);
        const IndicatorBank& ind = rt.IndCache;

        const f32 barOriginX = PlotBarOriginX(fullPlot.Left);
        const f32 innerW = PlotInnerWidth(plotW);
        const f32 minVisF = MinZoomBarsForCount(totalBars);
        const f32 maxVisF = MaxZoomBarsForCount(totalBars);
        const f32 visF = ClampF32(vs->VisibleBarsF, minVisF, maxVisF);
        const f32 maxPanF = MaxF32(0.0f, (f32)totalBars - visF);
        const f32 panF = ClampF32(vs->PanBarsF, 0.0f, maxPanF);
        const f32 endF = (f32)totalBars - panF;
        const f32 startF = MaxF32(0.0f, endF - visF);
        const f32 stepX = innerW / MaxF32(1.0f, visF);

        const u32 visStart = (u32)ClampI32((i32)floorf(startF), 0, (i32)totalBars - 1);
        const u32 visEnd = (u32)ClampI32((i32)ceilf(endF), (i32)visStart + 1, (i32)totalBars);
        const u32 drawStart = visStart > 0 ? (visStart - 1u) : 0u;
        const u32 drawEnd = visEnd < totalBars ? (visEnd + 1u) : totalBars;

        const AdaptiveBarMetrics barMetrics = ComputeAdaptiveBarMetrics(stepX);
        f32 modeGlyphHalfW = barMetrics.HalfWidth;
        if (vs->ActiveMode == ChartMode::OhlcBar) modeGlyphHalfW = MaxF32(1.2f, barMetrics.HalfWidth);

        u32 wholeStart = totalBars;
        u32 wholeEnd = 0u;
        for (u32 i = drawStart; i < drawEnd; i++)
        {
            const f32 rawCx = barOriginX + (((f32)i + 0.5f) - startF) * stepX;
            const BarHorizontalSpan span = ComputeBarHorizontalSpanFromCenter(rawCx, stepX, modeGlyphHalfW, rt.HorizMoving);
            if (span.Left >= (f32)fullPlot.Left + 1.0f && span.Right <= (f32)fullPlot.Right - 1.0f)
            {
                if (wholeStart == totalBars) wholeStart = i;
                wholeEnd = i + 1u;
            }
        }
        if (wholeStart >= wholeEnd)
        {
            wholeStart = visStart;
            wholeEnd = visEnd;
        }

        const bool isCurveMode = (vs->ActiveMode == ChartMode::SmoothArea || vs->ActiveMode == ChartMode::Baseline);
        const u32 scaleStart = (!isCurveMode && wholeEnd > wholeStart) ? wholeStart : visStart;
        const u32 scaleEnd = (!isCurveMode && wholeEnd > wholeStart) ? wholeEnd : visEnd;

        f64 targetMinPx = bars[scaleStart].Low;
        f64 targetMaxPx = bars[scaleStart].High;
        f64 vwapPV = 0.0;
        f64 vwapV = 0.0;

        for (u32 i = scaleStart; i < scaleEnd; i++)
        {
            f64 lo = bars[i].Low;
            f64 hi = bars[i].High;
            if (vs->ActiveMode == ChartMode::HeikinAshi)
            {
                lo = MinF(lo, ind.HaLow[i]);
                hi = MaxF(hi, ind.HaHigh[i]);
            }
            if (vs->ShowBollinger)
            {
                lo = MinF(lo, ind.BollLower[i]);
                hi = MaxF(hi, ind.BollUpper[i]);
            }
            if (vs->ShowSar)
            {
                lo = MinF(lo, ind.SarVal[i]);
                hi = MaxF(hi, ind.SarVal[i]);
            }
            if (lo < targetMinPx) targetMinPx = lo;
            if (hi > targetMaxPx) targetMaxPx = hi;

            const f64 typ = (bars[i].High + bars[i].Low + bars[i].Close) / 3.0;
            vwapPV += typ * bars[i].Volume;
            vwapV += bars[i].Volume;
        }

        {
            const f64 rawSpan = MaxF(spec.TickSize * 10.0, targetMaxPx - targetMinPx);
            const f64 guardMargin = rawSpan * 0.22;
            const f64 guardLo = targetMinPx - guardMargin;
            const f64 guardHi = targetMaxPx + guardMargin;
            auto includeWithBounds = [&](f64 px, f64 loBound, f64 hiBound)
            {
                if (px > 0.0 && px >= loBound && px <= hiBound)
                {
                    if (px < targetMinPx) targetMinPx = px;
                    if (px > targetMaxPx) targetMaxPx = px;
                }
            };
            if (eng->Mode == TradingMode::Sim && vs->Draft.Active)
            {
                const f64 draftMargin = rawSpan * 0.35;
                const f64 draftLo = MaxF(spec.TickSize, targetMinPx - draftMargin);
                const f64 draftHi = targetMaxPx + draftMargin;
                const bool allowDraftTpSl = !(spec.Type == InstType::Spot && vs->Draft.Side == OrderSide::Sell);
                if (vs->Draft.Type == OrderType::Limit && vs->Draft.Price > 0.0)
                {
                    includeWithBounds(vs->Draft.Price, draftLo, draftHi);
                }
                if (allowDraftTpSl)
                {
                    includeWithBounds(vs->Draft.TpPrice, draftLo, draftHi);
                    includeWithBounds(vs->Draft.SlPrice, draftLo, draftHi);
                }
            }
            if (vs->ShowPositionLines && eng->Mode == TradingMode::Sim)
            {
                const PaperLedger& ledger = ActiveLedger(eng);
                for (u32 i = 0; i < ledger.PositionCount; i++)
                {
                    const PaperPosition& p = ledger.Positions[i];
                    if (SStr_Compare(p.InstId, spec.InstId) != 0) continue;
                    includeWithBounds(p.AvgEntry, guardLo, guardHi);
                    includeWithBounds(p.TpPrice, guardLo, guardHi);
                    includeWithBounds(p.SlPrice, guardLo, guardHi);
                    if (p.Type == InstType::Swap && p.EstLiqPrice > 0.0) includeWithBounds(p.EstLiqPrice, guardLo, guardHi);
                }
            }
        }

        const f64 baselinePx = vwapV > 1e-9 ? (vwapPV / vwapV) : bars[scaleStart].Open;
        const f64 rawLo = targetMinPx;
        const f64 rawHi = targetMaxPx;
        const f64 padPx = MaxF(spec.TickSize * 2.0, (rawHi - rawLo) * 0.055);
        const f64 paddedLo = rawLo - padPx;
        const f64 paddedHi = rawHi + padPx;

        u32 modeKey = (u32)vs->ActiveMode | ((activeMask & 0x3FFu) << 4) | (vs->ShowPositionLines ? (1u << 16) : 0u);
        if (eng->Mode == TradingMode::Sim)
        {
            modeKey ^= (eng->SimLedger.PositionCount * 0x9E3779B1u);
            if (vs->Draft.Active)
            {
                const bool hasDraftBounds =
                    (vs->Draft.Type == OrderType::Limit && vs->Draft.Price > 0.0) || vs->Draft.TpPrice > 0.0 || vs->Draft.SlPrice > 0.0;
                if (hasDraftBounds) modeKey ^= ((1u << 18) ^ (vs->Draft.Revision * 2654435761u));
            }
        }

        const bool sameScaleWindow = vs->ScaleInitialized && !rt.HorizMoving && (scaleStart == vs->LatchedVisStart) &&
                                     (scaleEnd == vs->LatchedVisEnd) && (modeKey == vs->LatchedModeKey) &&
                                     (vs->LatchedMaxPx > vs->LatchedMinPx);
        if (sameScaleWindow)
        {
            const f64 latchedSpan = vs->LatchedMaxPx - vs->LatchedMinPx;
            const f64 edgeGuard = latchedSpan * 0.022;
            const bool nearEdge = (rawLo < vs->LatchedMinPx + edgeGuard) || (rawHi > vs->LatchedMaxPx - edgeGuard);
            const bool overExpanded = (rawHi - rawLo) < (latchedSpan * 0.89 * 0.78);
            if (nearEdge || overExpanded)
            {
                vs->LatchedMinPx = paddedLo;
                vs->LatchedMaxPx = paddedHi;
            }
        }
        else
        {
            vs->LatchedMinPx = paddedLo;
            vs->LatchedMaxPx = paddedHi;
            vs->LatchedVisStart = scaleStart;
            vs->LatchedVisEnd = scaleEnd;
            vs->LatchedModeKey = modeKey;
        }
        targetMinPx = vs->LatchedMinPx;
        targetMaxPx = vs->LatchedMaxPx;
        const f64 targetSpan = MaxF(1e-12, targetMaxPx - targetMinPx);

        // Instantaneous live price tip + quarter-tick hysteresis directional tracking (+1 bull / -1 bear)
        const f64 tickDirEps = MaxF(1e-12, spec.TickSize * 0.25);
        if (vs->PrevObservedLastPx <= 0.0)
        {
            vs->LastTickDir = spec.LastTickDir != 0 ? spec.LastTickDir : ((spec.LastPrice >= bars[totalBars - 1].Open) ? 1 : -1);
            vs->PrevObservedLastPx = spec.LastPrice;
        }
        else if (fabs(spec.LastPrice - vs->PrevObservedLastPx) > tickDirEps)
        {
            vs->LastTickDir = (spec.LastPrice > vs->PrevObservedLastPx) ? 1 : -1;
            vs->PrevObservedLastPx = spec.LastPrice;
        }
        else if (spec.LastTickDir != 0)
        {
            vs->LastTickDir = spec.LastTickDir;
        }
        // Subpixel 120Hz smooth live tip K-line close/high/low + instantaneous right-axis pill text (spec.LastPrice)
        const CandleBar& rawTip = bars[totalBars - 1u];
        const f64 targetTipPx = spec.LastPrice > 0.0 ? spec.LastPrice : rawTip.Close;
        const bool snapTip = (!vs->ScaleInitialized || reduced || UI::IsAutomated() || vs->AnimLastPx <= 0.0 ||
                              vs->AnimTipBarTs != rawTip.TimestampMs || fabs(targetTipPx - vs->AnimLastPx) > targetSpan * 0.35);
        if (snapTip)
        {
            vs->AnimTipBarTs = rawTip.TimestampMs;
            vs->AnimLastPx = targetTipPx;
            vs->AnimTipHigh = MaxF(rawTip.High, targetTipPx);
            vs->AnimTipLow = rawTip.Low > 0.0 ? MinF(rawTip.Low, targetTipPx) : targetTipPx;
        }
        else
        {
            const f64 tipEps = MaxF(1e-13, targetSpan / MaxF(5000.0, (f64)priceH * 25.0));
            DampF64(vs->AnimLastPx, targetTipPx, 30.0, dt, tipEps, reduced, needAnim);
            const f64 targetTipHi = MaxF(rawTip.High, vs->AnimLastPx);
            const f64 targetTipLo = rawTip.Low > 0.0 ? MinF(rawTip.Low, vs->AnimLastPx) : vs->AnimLastPx;
            DampF64(vs->AnimTipHigh, targetTipHi, 34.0, dt, tipEps, reduced, needAnim);
            DampF64(vs->AnimTipLow, targetTipLo, 34.0, dt, tipEps, reduced, needAnim);
        }

        if (!vs->ScaleInitialized || reduced)
        {
            vs->AnimMinPx = targetMinPx;
            vs->AnimMaxPx = targetMaxPx;
            vs->ScaleInitialized = true;
        }
        else
        {
            // Argus-inspired 18.0 geometric (log-price) Y-axis scale damping with <= 0.1px settle epsilon
            const f64 scaleEps = MaxF(1e-13, targetSpan / MaxF(2500.0, (f64)priceH * 10.0));
            const f64 alpha = 1.0 - exp(-18.0 * (f64)dt);
            auto dampLogScale = [&](f64& cur, f64 target)
            {
                if (fabs(target - cur) <= scaleEps)
                {
                    cur = target;
                    return;
                }
                if (cur > 1e-9 && target > 1e-9)
                    cur = exp(log(cur) + (log(target) - log(cur)) * alpha);
                else
                    cur += (target - cur) * alpha;
                if (fabs(target - cur) <= scaleEps)
                    cur = target;
                else
                    needAnim = true;
            };
            dampLogScale(vs->AnimMinPx, targetMinPx);
            dampLogScale(vs->AnimMaxPx, targetMaxPx);
        }

        const f64 minPx = vs->AnimMinPx;
        const f64 maxPx = MaxF(minPx + 1e-12, vs->AnimMaxPx);
        const f64 spanPx = MaxF(1e-12, maxPx - minPx);

        auto priceToY = [&](f64 px) -> f32
        {
            const f64 norm = (px - minPx) / spanPx;
            return (f32)pricePlot.Top + (f32)priceH * (1.0f - (f32)norm);
        };

        // Zero-Lag 0.0ms Hardware Crosshair & Cross-Window Satellite Hover Sync
        const Point32 mouse = UI::GetMousePosition();
        const bool insidePlot = vs->ShowCrosshair && rt.CanvasMouseOver && PointInRect32(mouse, fullPlot);

        const u32 inspLo = wholeEnd > wholeStart ? wholeStart : visStart;
        const u32 inspHi = wholeEnd > wholeStart ? (wholeEnd - 1u) : (visEnd > 0 ? visEnd - 1u : totalBars - 1u);
        u32 inspectIdx = inspHi;
        if (insidePlot)
        {
            const f32 relFrac = ClampF32(((f32)mouse.X - barOriginX) / innerW, 0.0f, 0.9999f);
            const i32 rawBar = (i32)floorf(startF + relFrac * visF);
            inspectIdx = (u32)ClampI32(rawBar, (i32)inspLo, (i32)inspHi);

            const f32 targetBarX = barOriginX + (((f32)inspectIdx + 0.5f) - startF) * stepX;
            const f64 dotPrice = vs->ActiveMode == ChartMode::HeikinAshi ? ind.HaClose[inspectIdx] : bars[inspectIdx].Close;
            const f32 targetDotY = ClampF32(priceToY(dotPrice), (f32)pricePlot.Top + 2.0f, (f32)pricePlot.Bottom - 2.0f);

            vs->AnimCrossX = targetBarX;
            vs->AnimCrossY = (f32)mouse.Y;
            vs->AnimDotX = targetBarX;
            vs->AnimDotY = targetDotY;
            vs->CrosshairAlpha = 1.0f;
            vs->HoverInitialized = true;
        }
        else if (vs->ShowCrosshair && vs->RemoteHoverActive)
        {
            inspectIdx = (u32)ClampI32((i32)vs->RemoteHoverInspectIdx, (i32)inspLo, (i32)inspHi);
            const f32 remoteBarX = barOriginX + (((f32)inspectIdx + 0.5f) - startF) * stepX;
            const f64 dotPrice = vs->ActiveMode == ChartMode::HeikinAshi ? ind.HaClose[inspectIdx] : bars[inspectIdx].Close;
            const f32 targetDotY = ClampF32(priceToY(dotPrice), (f32)pricePlot.Top + 2.0f, (f32)pricePlot.Bottom - 2.0f);

            vs->AnimCrossX = remoteBarX;
            vs->AnimCrossY = -1000.0f;
            vs->AnimDotX = remoteBarX;
            vs->AnimDotY = targetDotY;
            vs->CrosshairAlpha = 1.0f;
            vs->HoverInitialized = true;
        }
        else
        {
            vs->CrosshairAlpha = 0.0f;
        }

        const bool hoverVisible = (vs->CrosshairAlpha > 0.01f && vs->HoverInitialized);
        const bool hasHoverPriceBadge = hoverVisible && vs->AnimCrossY >= (f32)pricePlot.Top && vs->AnimCrossY <= (f32)pricePlot.Bottom;
        const i32 hoverBadgeY = hasHoverPriceBadge ? (i32)roundf(vs->AnimCrossY) : -10000;

        const bool hasOverlayStrip = (vs->ShowEma || vs->ShowMa || vs->ShowBollinger || vs->ShowVwap || vs->ShowSar);
        const bool historyLoading = eng->CandleHistoryLoading[instIdx];
        const i32 topLeftReservedH = 0;

        const bool hasHoverCard = insidePlot && (plotW >= 250 && priceH >= 112);
        Rect32 hoverCardRect = {};
        if (hasHoverCard)
        {
            const i32 cardW = MinI32(238, plotW - 16);
            const i32 cardH = MinI32(92, priceH - 12);
            if (vs->AnimCrossX > (f32)pricePlot.Left + (f32)plotW * 0.58f)
                rt.HoverCardLeft = true;
            else if (vs->AnimCrossX < (f32)pricePlot.Left + (f32)plotW * 0.42f)
                rt.HoverCardLeft = false;
            const bool placeLeft = rt.HoverCardLeft;
            const i32 cardX = placeLeft ? (pricePlot.Left + 8) : (pricePlot.Right - cardW - 8);
            const i32 minTop = placeLeft ? (pricePlot.Top + 6 + topLeftReservedH) : (pricePlot.Top + 8);
            const i32 cardY = ClampI32(minTop, pricePlot.Top + 4, MaxI32(pricePlot.Top + 4, pricePlot.Bottom - cardH - 4));
            hoverCardRect = {cardX, cardY, cardX + cardW, cardY + cardH};
        }

        const f64 livePxForAxis = vs->AnimLastPx;
        const bool hasLiveAxisBadge = (livePxForAxis >= minPx && livePxForAxis <= maxPx);
        const i32 liveAxisBadgeY =
            hasLiveAxisBadge ? ClampI32((i32)roundf(priceToY(livePxForAxis)), pricePlot.Top + 9, pricePlot.Bottom - 9) : -10000;

        const bool simDraftActive = (eng->Mode == TradingMode::Sim && vs->Draft.Active);
        const f64 draftAxisPx =
            simDraftActive ? ((vs->Draft.Type == OrderType::Market && spec.LastPrice > 0.0) ? spec.LastPrice : vs->Draft.Price) : 0.0;
        const bool hasDraftAxisBadge = simDraftActive && (draftAxisPx >= minPx && draftAxisPx <= maxPx);
        const i32 draftAxisBadgeY =
            hasDraftAxisBadge ? ClampI32((i32)roundf(priceToY(draftAxisPx)), pricePlot.Top + 9, pricePlot.Bottom - 9) : -10000;

        const ChartPlotFrame frame = {
            .Scratch = scratch.Arena(),
            .Eng = eng,
            .Vs = vs,
            .Spec = &spec,
            .Bars = bars,
            .Ind = &ind,
            .InstIdx = instIdx,
            .BarIntervalIdx = eng->SelectedBarIndex,
            .TotalBars = totalBars,
            .Box = box,
            .FullPlot = fullPlot,
            .PricePlot = pricePlot,
            .TimeGutter = timeGutter,
            .TopInfoH = topInfoH,
            .PlotW = plotW,
            .PriceH = priceH,
            .BarOriginX = barOriginX,
            .InnerW = innerW,
            .StartF = startF,
            .StepX = stepX,
            .WholeStart = wholeStart,
            .WholeEnd = wholeEnd,
            .VisStart = visStart,
            .VisEnd = visEnd,
            .DrawStart = drawStart,
            .DrawEnd = drawEnd,
            .InspectIdx = inspectIdx,
            .MinPx = minPx,
            .MaxPx = maxPx,
            .SpanPx = spanPx,
            .BaselinePx = baselinePx,
            .BgCol = bg,
            .GridCol = gridCol,
            .MinorGridCol = minorGridCol,
            .SepCol = sepCol,
            .AxisTextCol = axisTextCol,
            .BullCol = darkWell ? Obsidian::Tokens::Green : Obsidian::Tokens::GreenInkLight,
            .BearCol = darkWell ? Obsidian::Tokens::Red : Obsidian::Tokens::RedInkLight,
            .Dark = darkWell,
            .SubpixelHoriz = (rt.HorizMoving || needAnim),
            .HoverVisible = hoverVisible,
            .HasHoverPriceBadge = hasHoverPriceBadge,
            .HoverBadgeY = hoverBadgeY,
            .HasOverlayStrip = hasOverlayStrip,
            .HistoryLoading = historyLoading,
            .TopLeftReservedH = topLeftReservedH,
            .HasHoverCard = hasHoverCard,
            .HoverCardRect = hoverCardRect,
            .LivePxForAxis = livePxForAxis,
            .HasLiveAxisBadge = hasLiveAxisBadge,
            .LiveAxisBadgeY = liveAxisBadgeY,
            .HasDraftAxisBadge = hasDraftAxisBadge,
            .DraftAxisBadgeY = draftAxisBadgeY,
        };

        DrawBarLockedTimeGridAndAxis(frame);
        DrawChartGridAndAxis(frame);

        Renderer::PushClipRect(pricePlot);
        {
            const u32 dCount = drawEnd > drawStart ? (drawEnd - drawStart) : 0u;
            f32* dxs = dCount > 0 ? SArena_PushArray<f32>(scratch.Arena(), dCount) : nullptr;
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                dxs[k] = barOriginX + (((f32)idx + 0.5f) - startF) * stepX;
            }

            DrawBollingerOverlay(frame, dxs, dCount);
            DrawPriceSeriesWithCrossfade(frame);
            DrawMainIndicatorOverlays(frame, dxs, dCount);
            DrawHistoricalFillMarkers(frame);
            DrawVisibleHighLowCallouts(frame);
            DrawPositionAndOrderLines(frame);
            DrawTacticalPriceRuler(frame);
            DrawOverlayReadoutStrip(frame);
        }
        Renderer::PopClipRect();

        for (u32 s = 0; s < subCount; s++)
        {
            const bool hoverInSub =
                hoverVisible && vs->AnimCrossY >= (f32)subPanes[s].Bounds.Top && vs->AnimCrossY < (f32)subPanes[s].Bounds.Bottom;
            RenderSubChartPane(frame, subPanes[s], hoverInSub);
        }

        DrawRightAxisPricePills(frame);
        DrawLiveCandleCountdownBadge(frame);
        DrawCrosshairAndHoverCard(frame);
        DrawCrosshairTimePill(frame);
        DrawTopTelemetryStrip(frame);

        // Floating Drag-Out Indicator Window Preview Badge when sub-pane header is dragged > 20px
        if (rt.DetachDrag.Active && rt.DetachDrag.ThresholdMet)
        {
            const SChar* indCode = I18n::SubIndicatorCode(rt.DetachDrag.IndIdx);
            SChar undockLbl[96];
            if (vs->UseChinese)
                SStr_Format(undockLbl, S(" ↗ 松开弹出独立指标窗口 // UNDOCK %s "), indCode);
            else
                SStr_Format(undockLbl, S(" ↗ RELEASE TO UNDOCK %s WINDOW "), indCode);

            const Font::Family uFont = vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
            const Renderer::FontSpec uSpec = TabularFont(uFont, 10, Renderer::FontStyle_Bold);
            const SString sUndock = FrameText(undockLbl);
            const i32 bw = (i32)Renderer::MeasureString(sUndock, uSpec).Width + 16;
            const i32 bh = 22;
            const i32 bx = ClampI32(rt.DetachDrag.CurrentPos.X - bw / 2, box.Left + 6, MaxI32(box.Left + 6, box.Right - bw - 6));
            const i32 by = ClampI32(rt.DetachDrag.CurrentPos.Y - 26, box.Top + 6, MaxI32(box.Top + 6, box.Bottom - bh - 6));
            const Rect32 bRect = {bx, by, bx + bw, by + bh};
            Obsidian::DrawClosedChamferTag(bRect, 5.0f, 0, Obsidian::Tokens::ObsidianBezel, Obsidian::Tokens::Yellow);
            Renderer::FillRect({bRect.Left, bRect.Top, bRect.Left + 3, bRect.Bottom}, Obsidian::Tokens::Yellow);
            Renderer::DrawString(sUndock, {bRect.Left + 4, bRect.Top, bRect.Right - 4, bRect.Bottom}, Obsidian::Tokens::Yellow, uSpec,
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
        }

        if (needAnim) UI::RequestNextFrame(UI::FrameReason::Animation);
    }
} // namespace Trade::Charts::Internal
