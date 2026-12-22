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

        const bool dark = Endfield::IsDark();
        const Color bg = Endfield::ChartBg();
        const Color gridCol = dark ? Color(0x222429) : Color(0xD8D8D2);
        const Color axisTextCol = Endfield::SteelText();

        Renderer::FillRect(box, bg);
        Renderer::DrawRect(box, Endfield::RingColor(), 1);
        Endfield::DrawLCorner(box, Endfield::AccentBorder(), 9, true);

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        rt.PlacedAxisPillCount = 0;
        rt.InlineHits.InstIdx = instIdx;
        rt.InlineHits.Count = 0;
        rt.LineHits.InstIdx = instIdx;
        rt.LineHits.Count = 0;

        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const u32 totalBars = eng->CandleCounts[instIdx];
        const i32 axisRightW = 72;
        const i32 topInfoH = 24;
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
            if (awaitingLiveCandles) DrawSyncingCandlesStatusPlate(box, fullPlot, gridCol, dark, vs->UseChinese);
            return;
        }

        const CandleBar* bars = eng->Candles[instIdx];

        // Partition fullPlot vertically into Main Price Plot + Active Sub-Chart Panes
        i32 priceH = fullPlotH;
        SubPaneLayout subPanes[5] = {};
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
        if (!vs->ChartMaximized)
        {
            if (vs->SubVol) activeMask |= IndMask_Vol;
            if (vs->SubMacd) activeMask |= IndMask_Macd;
            if (vs->SubRsi) activeMask |= IndMask_Rsi;
            if (vs->SubKdj) activeMask |= IndMask_Kdj;
            if (vs->SubAtr) activeMask |= IndMask_Atr;
        }
        EnsureIndicatorsCached(&rt.IndCache, instIdx, eng->SelectedBarIndex, eng->CandleResetRevision[instIdx], activeMask, bars,
                               totalBars);
        const IndicatorBank& ind = rt.IndCache;

        // Continuous fractional visible window [startF, endF] inside padded inner plot span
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

        // Exact intact discrete-bar index range [wholeStart, wholeEnd) where 100% of bar glyph fits inside plot borders
        f32 modeGlyphHalfW = ClampF32(stepX * 0.33f, 0.8f, 7.5f);
        if (vs->ActiveMode == ChartMode::HollowCandle)
            modeGlyphHalfW += 0.65f;
        else if (vs->ActiveMode == ChartMode::OhlcBar)
            modeGlyphHalfW = ClampF32(stepX * 0.36f, 1.8f, 8.0f) + 0.75f;

        u32 wholeStart = totalBars;
        u32 wholeEnd = 0u;
        for (u32 i = drawStart; i < drawEnd; i++)
        {
            const f32 cx = BarIndexToCenterX(barOriginX, startF, stepX, i, rt.HorizMoving);
            if (IsBarGlyphIntact(cx, modeGlyphHalfW, fullPlot.Left, fullPlot.Right))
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

        // Compute target vertical scale & visible VWAP baseline over complete visible bars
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

        // Frame nearby active Draft & Position TP/SL lines smoothly without collapsing scale on distant outliers
        {
            const f64 rawSpan = MaxF(spec.TickSize * 10.0, targetMaxPx - targetMinPx);
            const f64 guardMargin = MaxF(rawSpan * 0.65, targetMaxPx * 0.022);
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
                const f64 draftMargin = MaxF(rawSpan * 3.0, targetMaxPx * 0.20);
                const f64 draftLo = MaxF(spec.TickSize, targetMinPx - draftMargin);
                const f64 draftHi = targetMaxPx + draftMargin;
                const f64 draftEntryPx = (vs->Draft.Type == OrderType::Market && spec.LastPrice > 0.0) ? spec.LastPrice : vs->Draft.Price;
                const bool allowDraftTpSl = !(spec.Type == InstType::Spot && vs->Draft.Side == OrderSide::Sell);
                includeWithBounds(draftEntryPx, draftLo, draftHi);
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
                }
            }
        }

        const f64 baselinePx = vwapV > 1e-9 ? (vwapPV / vwapV) : bars[scaleStart].Open;
        const f64 padPx = MaxF(spec.TickSize * 4.0, (targetMaxPx - targetMinPx) * 0.13);
        targetMinPx -= padPx;
        targetMaxPx += padPx;
        const f64 targetSpan = MaxF(1e-12, targetMaxPx - targetMinPx);

        if (!vs->ScaleInitialized || reduced)
        {
            vs->AnimMinPx = targetMinPx;
            vs->AnimMaxPx = targetMaxPx;
            vs->AnimLastPx = spec.LastPrice;
            vs->ScaleInitialized = true;
        }
        else
        {
            const f64 scaleEps = MaxF(1e-13, targetSpan * 0.0012);
            DampF64(vs->AnimMinPx, targetMinPx, 18.0, dt, scaleEps, reduced, needAnim);
            DampF64(vs->AnimMaxPx, targetMaxPx, 18.0, dt, scaleEps, reduced, needAnim);
            DampF64(vs->AnimLastPx, spec.LastPrice, 20.0, dt, scaleEps, reduced, needAnim);
        }

        const f64 minPx = vs->AnimMinPx;
        const f64 maxPx = MaxF(minPx + 1e-12, vs->AnimMaxPx);
        const f64 spanPx = MaxF(1e-12, maxPx - minPx);

        auto priceToY = [&](f64 px) -> f32
        {
            const f64 norm = (px - minPx) / spanPx;
            return (f32)pricePlot.Top + (f32)priceH * (1.0f - (f32)norm);
        };

        // Pre-update subpixel crosshair, hover dot & floating card bounds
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
            const f32 targetCrossY = (f32)mouse.Y;
            const f64 dotPrice = vs->ActiveMode == ChartMode::HeikinAshi ? ind.HaClose[inspectIdx] : bars[inspectIdx].Close;
            const f32 targetDotY = ClampF32(priceToY(dotPrice), (f32)pricePlot.Top + 2.0f, (f32)pricePlot.Bottom - 2.0f);

            if (!vs->HoverInitialized || vs->CrosshairAlpha <= 0.01f || reduced)
            {
                vs->AnimCrossX = targetBarX;
                vs->AnimCrossY = targetCrossY;
                vs->AnimDotX = targetBarX;
                vs->AnimDotY = targetDotY;
                vs->HoverInitialized = true;
            }
            else
            {
                DampF32(vs->AnimCrossX, targetBarX, 30.0f, dt, 0.12f, reduced, needAnim);
                DampF32(vs->AnimCrossY, targetCrossY, 42.0f, dt, 0.12f, reduced, needAnim);
                DampF32(vs->AnimDotX, targetBarX, 30.0f, dt, 0.12f, reduced, needAnim);
                DampF32(vs->AnimDotY, targetDotY, 28.0f, dt, 0.12f, reduced, needAnim);
            }
        }

        const f32 targetAlpha = insidePlot ? 1.0f : 0.0f;
        if (reduced)
        {
            vs->CrosshairAlpha = targetAlpha;
        }
        else if (fabsf(targetAlpha - vs->CrosshairAlpha) > 0.004f)
        {
            const f32 step = dt * 8.0f;
            if (targetAlpha > vs->CrosshairAlpha)
                vs->CrosshairAlpha = MinF32(1.0f, vs->CrosshairAlpha + step);
            else
                vs->CrosshairAlpha = MaxF32(0.0f, vs->CrosshairAlpha - step);
            if (fabsf(targetAlpha - vs->CrosshairAlpha) <= 0.004f)
                vs->CrosshairAlpha = targetAlpha;
            else
                needAnim = true;
        }
        else
        {
            vs->CrosshairAlpha = targetAlpha;
        }

        const bool hoverVisible = (vs->CrosshairAlpha > 0.01f && vs->HoverInitialized);
        if (hoverVisible && !insidePlot)
        {
            const f32 relFrac = ClampF32((vs->AnimCrossX - barOriginX) / innerW, 0.0f, 0.9999f);
            const i32 rawBar = (i32)floorf(startF + relFrac * visF);
            inspectIdx = (u32)ClampI32(rawBar, (i32)inspLo, (i32)inspHi);
        }

        const bool hasHoverPriceBadge = hoverVisible && vs->AnimCrossY >= (f32)pricePlot.Top && vs->AnimCrossY <= (f32)pricePlot.Bottom;
        const i32 hoverBadgeY = hasHoverPriceBadge ? (i32)roundf(vs->AnimCrossY) : -10000;

        const bool hasOverlayStrip = (vs->ShowEma || vs->ShowMa || vs->ShowBollinger || vs->ShowVwap || vs->ShowSar);
        const bool historyLoading = eng->CandleHistoryLoading[instIdx];
        const i32 topLeftReservedH = (hasOverlayStrip ? 16 : 0) + (historyLoading ? 18 : 0);

        const bool hasHoverCard = hoverVisible && (plotW >= 250 && priceH >= 112);
        Rect32 hoverCardRect = {};
        if (hasHoverCard)
        {
            const i32 cardW = MinI32(238, plotW - 16);
            const i32 cardH = MinI32(92, priceH - 12);
            const bool placeLeft = (vs->AnimCrossX > (f32)pricePlot.Left + (f32)plotW * 0.52f);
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
            .AxisTextCol = axisTextCol,
            .BullCol = dark ? Endfield::Tokens::Green : Endfield::Tokens::GreenInkLight,
            .BearCol = dark ? Endfield::Tokens::Red : Endfield::Tokens::RedInkLight,
            .Dark = dark,
            .SubpixelHoriz = rt.HorizMoving,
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

        // =====================================================================
        // MAIN PRICE PLOT
        // =====================================================================
        Renderer::PushClipRect(pricePlot);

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

        Renderer::PopClipRect();

        // =====================================================================
        // SYNCHRONIZED MULTI-PANE SUB-CHARTS (VOL / MACD / RSI / KDJ / ATR)
        // =====================================================================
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

        if (needAnim) UI::RequestNextFrame(UI::FrameReason::Animation);
    }
} // namespace Trade::Charts::Internal
