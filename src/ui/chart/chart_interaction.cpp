#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        f64 ClampDirectionalTpSlPrice(f64 rawPx, f64 refPx, f64 tickSize, bool isLong, bool isTakeProfit)
        {
            const f64 tick = tickSize > 0.0 ? tickSize : 1e-8;
            const f64 snapped = MaxF(tick, SnapPriceToTick(rawPx, tick));
            if (refPx <= 0.0) return snapped;

            const f64 aboveMin = MaxF(tick, SnapPriceToTick(refPx + tick, tick));
            const f64 belowMax = MaxF(tick, SnapPriceToTick(MaxF(tick, refPx - tick), tick));
            const bool requireAbove = (isLong == isTakeProfit);
            return requireAbove ? MaxF(aboveMin, snapped) : MinF(belowMax, snapped);
        }

        f64 ClampDraggedLinePrice(const EngineState* eng, const ViewState* vs, const InstrumentSpec& spec, LineDragKind kind, u64 targetId,
                                  f64 rawPx, bool* outValid)
        {
            const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 1e-8;
            const f64 snapped = MaxF(tick, SnapPriceToTick(rawPx, tick));
            if (outValid) *outValid = true;

            if (kind == LineDragKind::DraftEntry || kind == LineDragKind::OpenOrderLimit) return snapped;

            if (kind == LineDragKind::DraftTp || kind == LineDragKind::DraftSl)
            {
                if (!vs->Draft.Active || (spec.Type == InstType::Spot && vs->Draft.Side == OrderSide::Sell))
                {
                    if (outValid) *outValid = false;
                    return 0.0;
                }
                const f64 entryPx = (vs->Draft.Type == OrderType::Market || vs->Draft.Price <= 0.0) ? spec.LastPrice : vs->Draft.Price;
                const bool isLong = (vs->Draft.Side == OrderSide::Buy);
                return ClampDirectionalTpSlPrice(snapped, entryPx, tick, isLong, kind == LineDragKind::DraftTp);
            }

            if (kind == LineDragKind::PositionTp || kind == LineDragKind::PositionSl)
            {
                const PaperLedger& ledger = ActiveLedger(eng);
                for (u32 i = 0; i < ledger.PositionCount; i++)
                {
                    const PaperPosition& p = ledger.Positions[i];
                    if (p.Id != targetId) continue;
                    const bool isLong = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                    const f64 refPx = spec.LastPrice > 0.0 ? spec.LastPrice : p.AvgEntry;
                    return ClampDirectionalTpSlPrice(snapped, refPx, tick, isLong, kind == LineDragKind::PositionTp);
                }
            }

            if (outValid) *outValid = false;
            return 0.0;
        }

        i32 FindHoveredSubPaneSplitter(const ChartRuntimeState& rt, u32 instIdx, Point32 mouse, bool showPopoutButtons)
        {
            if (!rt.CanvasMouseOver || rt.Splitters.InstIdx != instIdx || rt.Splitters.Count == 0) return -1;
            for (u32 s = 0; s < rt.Splitters.Count; s++)
            {
                const Rect32& b = rt.Splitters.Bounds[s];
                const i32 rightInset = ((b.Right - b.Left) >= 120) ? (showPopoutButtons ? 38 : 20) : 0;
                if (mouse.X < b.Left || mouse.X >= b.Right - rightInset) continue;
                if (abs(mouse.Y - b.Top) <= 3) return (i32)s;
            }
            return -1;
        }

        i32 FindHoveredSubPaneDetachHeader(const ChartRuntimeState& rt, u32 instIdx, Point32 mouse, bool showPopoutButtons)
        {
            if (!rt.CanvasMouseOver || rt.Splitters.InstIdx != instIdx || rt.Splitters.Count == 0) return -1;
            for (u32 s = 0; s < rt.Splitters.Count; s++)
            {
                const Rect32& b = rt.Splitters.Bounds[s];
                const i32 rightInset = ((b.Right - b.Left) >= 120) ? (showPopoutButtons ? 38 : 20) : 0;
                if (mouse.X < b.Left || mouse.X >= b.Right - rightInset) continue;
                if (mouse.Y >= b.Top + 4 && mouse.Y <= b.Top + 16) return (i32)s;
            }
            return -1;
        }
    } // namespace

    UI::Cursor ResolveCanvasCursor(const EngineState* eng, const ViewState* vs, u32 instIdx, Point32 mouse)
    {
        ChartRuntimeState& rt = RuntimeState();
        const i32 knownPlotLeft = vs->LastKnownPlotLeft;
        const i32 knownPlotTop = vs->LastKnownPlotTop;
        const i32 knownPlotW = vs->LastKnownPlotWidth;
        const i32 knownPriceH = vs->LastKnownPriceH;

        bool hoverInlineBtn = false;
        if (rt.CanvasMouseOver && rt.InlineHits.InstIdx == instIdx)
        {
            for (i32 i = (i32)rt.InlineHits.Count - 1; i >= 0; i--)
            {
                if (PointInRect32(mouse, rt.InlineHits.Items[i].Rect))
                {
                    hoverInlineBtn = true;
                    break;
                }
            }
        }

        const bool showPopoutBtns = (eng != nullptr && eng->Prefs.ShowPopoutButtons);
        const i32 hoverSplitter = hoverInlineBtn ? -1 : FindHoveredSubPaneSplitter(rt, instIdx, mouse, showPopoutBtns);
        rt.Splitters.HoverIdx = hoverSplitter;
        const i32 hoverDetachHdr =
            (hoverInlineBtn || hoverSplitter >= 0) ? -1 : FindHoveredSubPaneDetachHeader(rt, instIdx, mouse, showPopoutBtns);

        const bool pointerInKnownPrice = rt.CanvasMouseOver && knownPlotW > 40 && knownPriceH > 40 && mouse.X >= knownPlotLeft &&
                                         mouse.X < knownPlotLeft + knownPlotW && mouse.Y >= knownPlotTop &&
                                         mouse.Y <= knownPlotTop + knownPriceH;

        const bool pointerInKnownPriceBand = rt.CanvasMouseOver && knownPlotW > 40 && knownPriceH > 40 && mouse.X >= knownPlotLeft - 8 &&
                                             mouse.X < knownPlotLeft + knownPlotW + 76 && mouse.Y >= knownPlotTop - 12 &&
                                             mouse.Y <= knownPlotTop + knownPriceH + 12;

        const bool hoverDraggableLine = !hoverInlineBtn && hoverSplitter < 0 && hoverDetachHdr < 0 && !vs->RulerModeActive &&
                                        eng->Mode == TradingMode::Sim && pointerInKnownPriceBand &&
                                        FindNearestDraggablePriceLine(eng, vs, instIdx, knownPlotLeft, knownPlotTop, knownPlotW,
                                                                      knownPriceH, mouse, nullptr, nullptr, nullptr);

        if (rt.DetachDrag.Active) return rt.DetachDrag.ThresholdMet ? UI::Cursor::SizeAll : UI::Cursor::Hand;
        if (rt.LineDrag.Kind != LineDragKind::None || rt.Splitters.DragIdx >= 0 || hoverSplitter >= 0 || hoverDraggableLine)
            return UI::Cursor::SizeNS;
        if (rt.Ruler.Dragging) return UI::Cursor::SizeAll;
        if (hoverInlineBtn || hoverDetachHdr >= 0) return UI::Cursor::Hand;
        if (vs->RulerModeActive && pointerInKnownPrice) return UI::Cursor::SizeAll;
        if (vs->WasDragging) return UI::Cursor::SizeWE;
        return UI::Cursor::Arrow;
    }

    bool HandleCanvasDraftWheelEvent(const EngineState* eng, ViewState* vs, u32 instIdx, const InstrumentSpec& spec, i32 plotTop,
                                     i32 priceH, const UI::Event& evt, UI::WheelDelta delta)
    {
        if (!eng || !vs || !vs->Draft.Active || eng->Mode != TradingMode::Sim) return false;

        ChartRuntimeState& rt = RuntimeState();
        const bool shiftHeld = (evt.Modifiers & ::Input::Modifier::Shift) != 0;
        i32 ticks = 0;
        if (evt.ScrollUnit == ::Input::ScrollUnit::Line)
        {
            const f32 lineScroll = (fabsf(evt.ScrollDeltaY) > 1e-4f) ? evt.ScrollDeltaY : (shiftHeld ? evt.ScrollDeltaX : 0.0f);
            ticks = (i32)roundf(-lineScroll);
            if (ticks == 0 && fabsf(lineScroll) > 1e-4f) ticks = lineScroll < 0.0f ? 1 : -1;
            if (ticks == 0)
            {
                const f32 dScroll = (fabsf(delta.Y) > 1e-4f) ? delta.Y : (shiftHeld ? delta.X : 0.0f);
                if (fabsf(dScroll) > 1e-4f)
                {
                    ticks = (i32)roundf(-dScroll / 40.0f);
                    if (ticks == 0) ticks = dScroll < 0.0f ? 1 : -1;
                }
            }
        }
        else
        {
            const f32 pixScroll = (fabsf(delta.Y) > 1e-4f) ? delta.Y : (shiftHeld ? delta.X : 0.0f);
            rt.DraftWheelResiduePx += -pixScroll;
            ticks = (i32)(rt.DraftWheelResiduePx / 28.0f);
            rt.DraftWheelResiduePx -= (f32)ticks * 28.0f;
        }
        ticks = ClampI32(ticks, -40, 40);
        if (ticks == 0) return false;

        const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
        const f64 deltaPx = (f64)ticks * (shiftHeld ? 10.0 : 1.0) * tick;
        const bool isBuy = (vs->Draft.Side == OrderSide::Buy);
        const bool allowDraftTpSl = !(spec.Type == InstType::Spot && !isBuy);

        const f64 curEntry = (vs->Draft.Type == OrderType::Market || vs->Draft.Price <= 0.0)
                                 ? (spec.LastPrice > 0.0 ? spec.LastPrice : (vs->Draft.Price > 0.0 ? vs->Draft.Price : 100.0))
                                 : vs->Draft.Price;

        LineDragKind nearKind = LineDragKind::None;
        if (allowDraftTpSl && (vs->Draft.TpPrice > 0.0 || vs->Draft.SlPrice > 0.0))
        {
            if (rt.LineHits.InstIdx == instIdx)
            {
                for (i32 i = (i32)rt.LineHits.Count - 1; i >= 0; i--)
                {
                    const DraggableLineHit& item = rt.LineHits.Items[i];
                    if ((item.Kind == LineDragKind::DraftTp || item.Kind == LineDragKind::DraftSl ||
                         item.Kind == LineDragKind::DraftEntry) &&
                        PointInRect32(evt.Position, item.TagRect))
                    {
                        nearKind = item.Kind;
                        break;
                    }
                }
            }
            if (nearKind == LineDragKind::None && vs->ScaleInitialized && priceH > 10)
            {
                const i32 plotLeft = vs->LastKnownPlotLeft;
                const i32 plotW = vs->LastKnownPlotWidth;
                if (plotW <= 40 || (evt.Position.X >= plotLeft && evt.Position.X <= plotLeft + plotW))
                {
                    const f64 minPx = vs->AnimMinPx;
                    const f64 spanPx = MaxF(1e-12, vs->AnimMaxPx - minPx);
                    i32 bestDist = 12;
                    auto considerDraftLine = [&](LineDragKind kind, f64 px)
                    {
                        if (px <= 0.0 || px < minPx || px > minPx + spanPx) return;
                        const i32 ly = (i32)roundf((f32)plotTop + (f32)priceH * (1.0f - (f32)((px - minPx) / spanPx)));
                        const i32 dist = abs(evt.Position.Y - ly);
                        if (dist < bestDist)
                        {
                            bestDist = dist;
                            nearKind = kind;
                        }
                    };
                    considerDraftLine(LineDragKind::DraftTp, vs->Draft.TpPrice);
                    considerDraftLine(LineDragKind::DraftSl, vs->Draft.SlPrice);
                    considerDraftLine(LineDragKind::DraftEntry, curEntry);
                }
            }
        }

        if (allowDraftTpSl && nearKind == LineDragKind::DraftTp && vs->Draft.TpPrice > 0.0)
        {
            const f64 nextTp = ClampDirectionalTpSlPrice(vs->Draft.TpPrice + deltaPx, curEntry, tick, isBuy, true);
            if (fabs(nextTp - vs->Draft.TpPrice) <= tick * 0.25) return false;
            vs->Draft.TpPrice = nextTp;
            vs->Draft.Revision++;
            return true;
        }

        if (allowDraftTpSl && nearKind == LineDragKind::DraftSl && vs->Draft.SlPrice > 0.0)
        {
            const f64 nextSl = ClampDirectionalTpSlPrice(vs->Draft.SlPrice + deltaPx, curEntry, tick, isBuy, false);
            if (fabs(nextSl - vs->Draft.SlPrice) <= tick * 0.25) return false;
            vs->Draft.SlPrice = nextSl;
            vs->Draft.Revision++;
            return true;
        }

        const bool wasMarket = (vs->Draft.Type == OrderType::Market);
        const f64 nextEntry = MaxF(tick, SnapPriceToTick(curEntry + deltaPx, tick));
        if (!wasMarket && fabs(nextEntry - vs->Draft.Price) <= tick * 0.25) return false;

        vs->Draft.Type = OrderType::Limit;
        vs->Draft.Price = nextEntry;
        if (allowDraftTpSl)
        {
            if (vs->Draft.TpPrice > 0.0) vs->Draft.TpPrice = ClampDirectionalTpSlPrice(vs->Draft.TpPrice, nextEntry, tick, isBuy, true);
            if (vs->Draft.SlPrice > 0.0) vs->Draft.SlPrice = ClampDirectionalTpSlPrice(vs->Draft.SlPrice, nextEntry, tick, isBuy, false);
        }
        vs->Draft.Revision++;
        return true;
    }

    void HandleCanvasOrderLineInput(EngineState* eng, ViewState* vs, u32 instIdx, const InstrumentSpec& spec, const UI::Element& canvas,
                                    const UI::ElementResult& canvasRes, Point32 mouse, i32 plotLeft, i32 plotTop, i32 plotW, i32 priceH)
    {
        ChartRuntimeState& rt = RuntimeState();
        const u32 totalBars = eng->CandleCounts[instIdx];
        if (eng->Mode != TradingMode::Sim && rt.LineDrag.Kind != LineDragKind::None) rt.LineDrag = {};

        const bool inPricePlot = rt.CanvasMouseOver && mouse.X >= plotLeft && mouse.X < plotLeft + plotW && mouse.Y >= plotTop &&
                                 mouse.Y <= plotTop + priceH && vs->ScaleInitialized;
        const bool inPriceBand = rt.CanvasMouseOver && mouse.X >= plotLeft - 8 && mouse.X < plotLeft + plotW + 76 &&
                                 mouse.Y >= plotTop - 12 && mouse.Y <= plotTop + priceH + 12 && vs->ScaleInitialized;
        vs->IsMouseInPricePlot = inPricePlot;

        auto mouseYToSnappedPrice = [&](i32 my) -> f64
        {
            const f64 span = MaxF(1e-12, vs->AnimMaxPx - vs->AnimMinPx);
            const f64 norm = ClampF64((f64)(my - plotTop) / (f64)MaxI32(1, priceH), 0.0, 1.0);
            const f64 raw = vs->AnimMaxPx - norm * span;
            return MaxF(spec.TickSize > 0.0 ? spec.TickSize : 1e-10, SnapPriceToTick(raw, spec.TickSize));
        };

        auto mouseXToClampedBar = [&](i32 mx) -> i32
        {
            if (totalBars == 0) return 0;
            const f32 visF = ClampF32(vs->VisibleBarsF, MinZoomBarsForCount(totalBars), MaxZoomBarsForCount(totalBars));
            const f32 panF = ClampF32(vs->PanBarsF, 0.0f, MaxF32(0.0f, (f32)totalBars - visF));
            const f32 startF = MaxF32(0.0f, ((f32)totalBars - panF) - visF);
            const f32 relFrac = ClampF32(((f32)mx - PlotBarOriginX(plotLeft)) / PlotInnerWidth(plotW), 0.0f, 0.9999f);
            return ClampI32((i32)floorf(startF + relFrac * visF), 0, (i32)totalBars - 1);
        };

        if (inPricePlot) vs->LastHoveredPrice = mouseYToSnappedPrice(mouse.Y);

        if (canvasRes.MousePressed(::Input::PointerButton::Right))
        {
            if (rt.Ruler.HasBox || rt.Ruler.Dragging)
            {
                rt.Ruler = {};
            }
            else
            {
                const Point32 rp = canvasRes.PressPosition;
                const bool pressInPrice =
                    vs->ScaleInitialized && rp.X >= plotLeft && rp.X < plotLeft + plotW && rp.Y >= plotTop && rp.Y <= plotTop + priceH;
                const f64 targetPx = pressInPrice ? mouseYToSnappedPrice(rp.Y) : (inPricePlot ? vs->LastHoveredPrice : spec.LastPrice);
                OpenChartOrderAtPrice(eng, vs, targetPx);
                vs->Draft.SpawnScreenX = rp.X;
                vs->Draft.SpawnScreenY = rp.Y;
            }
        }

        // Left-Press Priority: Inline Chips -> Subpane Splitters -> Subpane Header Drag-Out -> Ruler -> Draggable Price Lines
        if (canvasRes.MousePressed(::Input::PointerButton::Left))
        {
            const bool shiftHeld = (canvasRes.Modifiers & ::Input::Modifier::Shift) != 0;
            bool handledInline = false;
            if (rt.InlineHits.InstIdx == instIdx)
            {
                for (i32 i = (i32)rt.InlineHits.Count - 1; i >= 0; i--)
                {
                    const InlineBtnHit& hit = rt.InlineHits.Items[i];
                    if (!PointInRect32(mouse, hit.Rect)) continue;

                    const bool isSim = (eng->Mode == TradingMode::Sim);
                    const bool isSpotSellDraft = (spec.Type == InstType::Spot && vs->Draft.Side == OrderSide::Sell);
                    if (hit.Action == InlineBtnAction::CloseSubPane)
                    {
                        vs->SetSubActive((u32)hit.TargetId, false);
                        eng->Prefs.SetSubActive((u32)hit.TargetId, false);
                        rt.Splitters.DragIdx = -1;
                        rt.Splitters.HoverIdx = -1;
                    }
                    else if (hit.Action == InlineBtnAction::DetachSubPane)
                    {
                        vs->PendingDetachRequest = true;
                        vs->PendingDetachIndIdx = (u8)hit.TargetId;
                        vs->PendingDetachAtCursor = false;
                        rt.Splitters.DragIdx = -1;
                        rt.Splitters.HoverIdx = -1;
                    }
                    else if (!isSim)
                    {
                        continue;
                    }
                    else if (hit.Action == InlineBtnAction::DismissDraft)
                        DismissChartOrder(vs);
                    else if (hit.Action == InlineBtnAction::ClearDraftTp)
                    {
                        vs->Draft.TpPrice = 0.0;
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::ClearDraftSl)
                    {
                        vs->Draft.SlPrice = 0.0;
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::SpawnDraftTp && vs->Draft.Active && !isSpotSellDraft)
                    {
                        const f64 base = vs->Draft.Type == OrderType::Market ? spec.LastPrice : vs->Draft.Price;
                        const f64 mult = vs->Draft.Side == OrderSide::Buy ? 1.015 : 0.985;
                        vs->Draft.TpPrice =
                            ClampDirectionalTpSlPrice(base * mult, base, spec.TickSize, vs->Draft.Side == OrderSide::Buy, true);
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::SpawnDraftSl && vs->Draft.Active && !isSpotSellDraft)
                    {
                        const f64 base = vs->Draft.Type == OrderType::Market ? spec.LastPrice : vs->Draft.Price;
                        const f64 mult = vs->Draft.Side == OrderSide::Buy ? 0.990 : 1.010;
                        vs->Draft.SlPrice =
                            ClampDirectionalTpSlPrice(base * mult, base, spec.TickSize, vs->Draft.Side == OrderSide::Buy, false);
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::CancelOpenOrder)
                    {
                        CancelSimOrder(eng, hit.TargetId);
                    }
                    else if (hit.Action == InlineBtnAction::SpawnPositionTp || hit.Action == InlineBtnAction::SpawnPositionSl ||
                             hit.Action == InlineBtnAction::ClearPositionTp || hit.Action == InlineBtnAction::ClearPositionSl)
                    {
                        const PaperLedger& ledger = ActiveLedger(eng);
                        for (u32 pIdx = 0; pIdx < ledger.PositionCount; pIdx++)
                        {
                            const PaperPosition& p = ledger.Positions[pIdx];
                            if (p.Id != hit.TargetId) continue;

                            const bool isLongPos = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                            const f64 refPx = spec.LastPrice > 0.0 ? spec.LastPrice : p.AvgEntry;
                            f64 nextTp = p.TpPrice;
                            f64 nextSl = p.SlPrice;

                            if (hit.Action == InlineBtnAction::SpawnPositionTp)
                                nextTp =
                                    ClampDirectionalTpSlPrice(refPx * (isLongPos ? 1.015 : 0.985), refPx, spec.TickSize, isLongPos, true);
                            else if (hit.Action == InlineBtnAction::SpawnPositionSl)
                                nextSl =
                                    ClampDirectionalTpSlPrice(refPx * (isLongPos ? 0.990 : 1.010), refPx, spec.TickSize, isLongPos, false);
                            else if (hit.Action == InlineBtnAction::ClearPositionTp)
                                nextTp = 0.0;
                            else if (hit.Action == InlineBtnAction::ClearPositionSl)
                                nextSl = 0.0;

                            UpdatePositionTpSl(eng, p.Id, nextTp, nextSl);
                            break;
                        }
                    }

                    handledInline = true;
                    rt.SuppressPanUntilRelease = true;
                    UI::CancelDrag(canvas.ID);
                    break;
                }
            }

            bool handledSubChrome = false;
            if (!handledInline)
            {
                const bool showPopoutBtns = (eng != nullptr && eng->Prefs.ShowPopoutButtons);
                const i32 spIdx = FindHoveredSubPaneSplitter(rt, instIdx, mouse, showPopoutBtns);
                if (spIdx >= 0)
                {
                    rt.Splitters.DragIdx = spIdx;
                    rt.Splitters.DragStartY = mouse.Y;
                    for (u32 k = 0; k < MaxSubIndicators; k++)
                    {
                        const f32 w = vs->SubPaneWeights[k] > 0.05f ? vs->SubPaneWeights[k] : 1.0f;
                        rt.Splitters.DragStartWeights[k] = ClampF32(w, 0.35f, 3.0f);
                    }
                    rt.SuppressPanUntilRelease = true;
                    vs->PanVelocityF = 0.0f;
                    UI::CancelDrag(canvas.ID);
                    handledSubChrome = true;
                }
                else
                {
                    const i32 hdrSlot = FindHoveredSubPaneDetachHeader(rt, instIdx, mouse, showPopoutBtns);
                    if (hdrSlot >= 0)
                    {
                        rt.DetachDrag = {
                            .Active = true,
                            .ThresholdMet = false,
                            .IndIdx = (u8)rt.Splitters.Kinds[hdrSlot],
                            .PressPos = mouse,
                            .CurrentPos = mouse,
                        };
                        rt.SuppressPanUntilRelease = true;
                        vs->PanVelocityF = 0.0f;
                        UI::CancelDrag(canvas.ID);
                        handledSubChrome = true;
                    }
                }
            }

            if (!handledInline && !handledSubChrome)
            {
                const Point32 pp = canvasRes.PressPosition;
                const bool pressInPrice =
                    vs->ScaleInitialized && pp.X >= plotLeft && pp.X < plotLeft + plotW && pp.Y >= plotTop && pp.Y <= plotTop + priceH;

                if ((shiftHeld || vs->RulerModeActive) && pressInPrice && totalBars >= 2)
                {
                    const i32 startBar = mouseXToClampedBar(pp.X);
                    const f64 startPx = mouseYToSnappedPrice(ClampI32(pp.Y, plotTop, plotTop + priceH));
                    rt.Ruler = {true, true, instIdx, eng->SelectedBarIndex, startBar, startBar, startPx, startPx};
                    rt.SuppressPanUntilRelease = true;
                    vs->PanVelocityF = 0.0f;
                    UI::CancelDrag(canvas.ID);
                }
                else
                {
                    if (rt.Ruler.HasBox) rt.Ruler = {};

                    if (eng->Mode == TradingMode::Sim && inPriceBand)
                    {
                        LineDragKind pickKind = LineDragKind::None;
                        u64 pickId = 0;
                        f64 pickPx = 0.0;
                        if (FindNearestDraggablePriceLine(eng, vs, instIdx, plotLeft, plotTop, plotW, priceH, mouse, &pickKind, &pickId,
                                                          &pickPx))
                        {
                            rt.LineDrag = {pickKind, instIdx, pickId, pickPx};
                            rt.SuppressPanUntilRelease = true;
                            vs->PanVelocityF = 0.0f;
                            UI::CancelDrag(canvas.ID);
                        }
                    }
                }
            }
        }

        // Active Drag Updates: Detach Gesture -> Splitter Drag -> Ruler -> Price Line Drag
        if (UI::IsMouseButtonDown(::Input::PointerButton::Left))
        {
            if (rt.DetachDrag.Active)
            {
                UI::CancelDrag(canvas.ID);
                rt.DetachDrag.CurrentPos = mouse;
                const i32 dx = mouse.X - rt.DetachDrag.PressPos.X;
                const i32 dy = mouse.Y - rt.DetachDrag.PressPos.Y;
                if (dx * dx + dy * dy >= 400) rt.DetachDrag.ThresholdMet = true;
            }
            else if (rt.Splitters.DragIdx >= 0 && rt.Splitters.InstIdx == instIdx && (u32)rt.Splitters.DragIdx < rt.Splitters.Count)
            {
                UI::CancelDrag(canvas.ID);
                const i32 s = rt.Splitters.DragIdx;
                const i32 dy = mouse.Y - rt.Splitters.DragStartY;
                const u32 subCount = rt.Splitters.Count;
                const i32 fullH = MaxI32(120, rt.Splitters.FullPlotH);
                const i32 minPaneH = subCount >= 5u ? 28 : (subCount >= 3u ? 31 : 34);

                f32 startSumW = 0.0f;
                for (u32 k = 0; k < subCount; k++)
                    startSumW += rt.Splitters.DragStartWeights[(u8)rt.Splitters.Kinds[k]];
                startSumW = MaxF32(0.1f, startSumW);

                if (s == 0)
                {
                    f32 basePctF = 0.24f;
                    if (subCount == 2u)
                        basePctF = 0.34f;
                    else if (subCount == 3u)
                        basePctF = 0.42f;
                    else if (subCount == 4u)
                        basePctF = 0.48f;
                    else if (subCount >= 5u)
                        basePctF = 0.54f;

                    const i32 minMainH = fullH >= 240 ? 156 : MaxI32(84, (fullH * 50) / 100);
                    const i32 minSubTotal = (i32)subCount * minPaneH;
                    const i32 maxSubTotal = MaxI32(minSubTotal, fullH - minMainH);
                    const f32 basePx = MaxF32(1.0f, (f32)fullH * basePctF);
                    const f32 minEffAvgW = ClampF32((f32)minSubTotal / basePx, 0.35f, 3.0f);
                    const f32 maxEffAvgW = ClampF32((f32)maxSubTotal / basePx, minEffAvgW, 3.0f);
                    const f32 rawStartAvgW = startSumW / (f32)subCount;
                    const f32 effStartAvgW = ClampF32(rawStartAvgW, minEffAvgW, maxEffAvgW);
                    const f32 targetAvgW = ClampF32(effStartAvgW + (-(f32)dy / basePx), minEffAvgW, maxEffAvgW);
                    const f32 scale = targetAvgW / MaxF32(0.05f, rawStartAvgW);
                    for (u32 k = 0; k < subCount; k++)
                    {
                        const u8 kindIdx = (u8)rt.Splitters.Kinds[k];
                        const f32 nw = ClampF32(rt.Splitters.DragStartWeights[kindIdx] * scale, 0.35f, 3.0f);
                        vs->SubPaneWeights[kindIdx] = nw;
                        eng->Prefs.SubPaneWeights[kindIdx] = nw;
                    }
                }
                else
                {
                    const i32 extraTotal =
                        (rt.Splitters.Bounds[subCount - 1u].Bottom - rt.Splitters.Bounds[0].Top) - (i32)subCount * minPaneH;
                    if (extraTotal > 0)
                    {
                        const f32 rawDeltaW = ((f32)dy / (f32)extraTotal) * startSumW;
                        const u8 upperKind = (u8)rt.Splitters.Kinds[s - 1];
                        const u8 lowerKind = (u8)rt.Splitters.Kinds[s];
                        const f32 minDelta =
                            MaxF32(0.35f - rt.Splitters.DragStartWeights[upperKind], rt.Splitters.DragStartWeights[lowerKind] - 3.0f);
                        const f32 maxDelta =
                            MinF32(3.0f - rt.Splitters.DragStartWeights[upperKind], rt.Splitters.DragStartWeights[lowerKind] - 0.35f);
                        const f32 clampedDelta = ClampF32(rawDeltaW, minDelta, maxDelta);
                        const f32 wUp = ClampF32(rt.Splitters.DragStartWeights[upperKind] + clampedDelta, 0.35f, 3.0f);
                        const f32 wLo = ClampF32(rt.Splitters.DragStartWeights[lowerKind] - clampedDelta, 0.35f, 3.0f);
                        vs->SubPaneWeights[upperKind] = wUp;
                        vs->SubPaneWeights[lowerKind] = wLo;
                        eng->Prefs.SubPaneWeights[upperKind] = wUp;
                        eng->Prefs.SubPaneWeights[lowerKind] = wLo;
                    }
                }
            }
            else if (rt.Ruler.Dragging && rt.Ruler.InstIdx == instIdx && vs->ScaleInitialized)
            {
                UI::CancelDrag(canvas.ID);
                rt.Ruler.EndBar = mouseXToClampedBar(mouse.X);
                rt.Ruler.EndPx = mouseYToSnappedPrice(ClampI32(mouse.Y, plotTop, plotTop + priceH));
            }
            else if (eng->Mode == TradingMode::Sim && rt.LineDrag.Kind != LineDragKind::None && rt.LineDrag.InstIdx == instIdx &&
                     vs->ScaleInitialized)
            {
                UI::CancelDrag(canvas.ID);
                const i32 clampedY = ClampI32(mouse.Y, plotTop + 2, plotTop + priceH - 2);
                const f64 rawPx = mouseYToSnappedPrice(clampedY);
                bool validDrag = false;
                const f64 newPx = ClampDraggedLinePrice(eng, vs, spec, rt.LineDrag.Kind, rt.LineDrag.TargetId, rawPx, &validDrag);
                if (!validDrag)
                {
                    rt.LineDrag = {};
                    return;
                }
                const f64 tickEps = MaxF(1e-12, spec.TickSize * 0.25);

                if (rt.LineDrag.Kind == LineDragKind::DraftEntry && vs->Draft.Active)
                {
                    const f64 curDraftPx = (vs->Draft.Type == OrderType::Market && spec.LastPrice > 0.0) ? spec.LastPrice : vs->Draft.Price;
                    if (vs->Draft.Type == OrderType::Market || fabs(newPx - curDraftPx) > tickEps)
                    {
                        vs->Draft.Type = OrderType::Limit;
                        vs->Draft.Price = newPx;
                        const bool isSpotSellDraft = (spec.Type == InstType::Spot && vs->Draft.Side == OrderSide::Sell);
                        if (!isSpotSellDraft)
                        {
                            const bool isBuy = (vs->Draft.Side == OrderSide::Buy);
                            if (vs->Draft.TpPrice > 0.0)
                                vs->Draft.TpPrice = ClampDirectionalTpSlPrice(vs->Draft.TpPrice, newPx, spec.TickSize, isBuy, true);
                            if (vs->Draft.SlPrice > 0.0)
                                vs->Draft.SlPrice = ClampDirectionalTpSlPrice(vs->Draft.SlPrice, newPx, spec.TickSize, isBuy, false);
                        }
                        vs->Draft.Revision++;
                    }
                }
                else if (rt.LineDrag.Kind == LineDragKind::DraftTp && vs->Draft.Active)
                {
                    if (fabs(newPx - vs->Draft.TpPrice) > tickEps)
                    {
                        vs->Draft.TpPrice = newPx;
                        vs->Draft.Revision++;
                    }
                }
                else if (rt.LineDrag.Kind == LineDragKind::DraftSl && vs->Draft.Active)
                {
                    if (fabs(newPx - vs->Draft.SlPrice) > tickEps)
                    {
                        vs->Draft.SlPrice = newPx;
                        vs->Draft.Revision++;
                    }
                }
                else
                {
                    rt.LineDrag.PreviewPx = newPx;
                }
            }
        }
        else
        {
            rt.SuppressPanUntilRelease = false;
            rt.Splitters.DragIdx = -1;
            if (rt.DetachDrag.Active)
            {
                if (rt.DetachDrag.ThresholdMet)
                {
                    vs->PendingDetachRequest = true;
                    vs->PendingDetachIndIdx = rt.DetachDrag.IndIdx;
                    vs->PendingDetachAtCursor = true;
                }
                rt.DetachDrag = {};
            }
            if (rt.Ruler.Dragging)
            {
                rt.Ruler.Dragging = false;
                const f64 minTickSpan = MaxF(1e-12, spec.TickSize * 1.5);
                if (abs(rt.Ruler.EndBar - rt.Ruler.StartBar) == 0 && fabs(rt.Ruler.EndPx - rt.Ruler.StartPx) <= minTickSpan)
                {
                    rt.Ruler = {};
                }
            }
            if (rt.LineDrag.Kind != LineDragKind::None)
            {
                if (eng->Mode == TradingMode::Sim && rt.LineDrag.InstIdx == instIdx)
                {
                    const PaperLedger& ledger = ActiveLedger(eng);
                    const f64 halfTick = MaxF(1e-12, spec.TickSize * 0.45);
                    const u64 nowSec = eng->LiveServerEpochMs >= 1700000000000ull ? (eng->LiveServerEpochMs / 1000ull) : 0ull;

                    bool validCommit = false;
                    const f64 commitPx =
                        ClampDraggedLinePrice(eng, vs, spec, rt.LineDrag.Kind, rt.LineDrag.TargetId, rt.LineDrag.PreviewPx, &validCommit);

                    if (validCommit && rt.LineDrag.Kind == LineDragKind::OpenOrderLimit)
                    {
                        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                        {
                            const PaperOrder& o = ledger.OpenOrders[i];
                            if (o.OrderId == rt.LineDrag.TargetId && o.Status == OrderStatus::Open)
                            {
                                const f64 oldRef = o.IsTriggerOrder ? o.TriggerPrice : o.Price;
                                if (fabs(commitPx - oldRef) > halfTick)
                                {
                                    if (o.IsTriggerOrder)
                                    {
                                        const f64 limPx = (o.OrdType == OrderType::Limit) ? o.Price : commitPx;
                                        AmendSimOrder(eng, o.OrderId, limPx, o.TpPrice, o.SlPrice, nowSec, commitPx);
                                    }
                                    else
                                        AmendSimOrder(eng, o.OrderId, commitPx, o.TpPrice, o.SlPrice, nowSec);
                                }
                                break;
                            }
                        }
                    }
                    else if (validCommit && rt.LineDrag.Kind == LineDragKind::PositionTp)
                    {
                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            const PaperPosition& p = ledger.Positions[i];
                            if (p.Id == rt.LineDrag.TargetId)
                            {
                                if (fabs(commitPx - p.TpPrice) > halfTick) UpdatePositionTpSl(eng, p.Id, commitPx, p.SlPrice);
                                break;
                            }
                        }
                    }
                    else if (validCommit && rt.LineDrag.Kind == LineDragKind::PositionSl)
                    {
                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            const PaperPosition& p = ledger.Positions[i];
                            if (p.Id == rt.LineDrag.TargetId)
                            {
                                if (fabs(commitPx - p.SlPrice) > halfTick) UpdatePositionTpSl(eng, p.Id, p.TpPrice, commitPx);
                                break;
                            }
                        }
                    }
                }
                rt.LineDrag = {};
            }
        }
    }
} // namespace Trade::Charts::Internal

namespace Trade::Charts
{
    void OpenChartOrderAtPrice(EngineState* eng, ViewState* vs, f64 rawPrice)
    {
        if (!eng || !vs || eng->InstrumentCount == 0) return;
        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const f64 fallbackPx = spec.LastPrice > 0.0 ? spec.LastPrice : 100.0;
        const f64 seedPx = rawPrice > 0.0 ? rawPrice : fallbackPx;
        const f64 snappedPx = Internal::MaxF(spec.TickSize > 0.0 ? spec.TickSize : 1e-10, SnapPriceToTick(seedPx, spec.TickSize));

        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.001;
        const f64 minQty = Internal::MaxF(lot, spec.MinOrderQty);
        f64 snappedQty = SnapQtyToLot(1000.0 / Internal::MaxF(1e-9, snappedPx), lot);
        if (snappedQty < minQty)
        {
            const f64 ceilLots = ceil((minQty - 1e-12) / lot);
            snappedQty = ceilLots > 1.0 ? (ceilLots * lot) : lot;
        }

        const f64 maxLev = (spec.Type == InstType::Swap) ? Internal::MaxF(1.0, spec.MaxLeverage > 0.0 ? spec.MaxLeverage : 20.0) : 1.0;

        vs->Draft.Active = true;
        vs->Draft.Type = OrderType::Limit;
        vs->Draft.Side = (snappedPx <= spec.LastPrice) ? OrderSide::Buy : OrderSide::Sell;
        vs->Draft.Price = snappedPx;
        vs->Draft.Quantity = snappedQty;
        vs->Draft.Leverage = (spec.Type == InstType::Swap) ? Internal::MinF(5.0, maxLev) : 1.0;
        vs->Draft.TpPrice = 0.0;
        vs->Draft.SlPrice = 0.0;
        vs->Draft.Revision++;
        vs->Draft.SpawnScreenX = 0;
        vs->Draft.SpawnScreenY = 0;
        vs->Draft.SpawnSeq++;
        if (!Internal::IsMotionReduced()) UI::RequestNextFrame(UI::FrameReason::Animation);
    }

    void OpenChartOrderFromSpaceKey(EngineState* eng, ViewState* vs)
    {
        if (!eng || !vs || eng->InstrumentCount == 0) return;
        const InstrumentSpec& spec = ActiveInstrument(eng);
        const f64 targetPx = (vs->IsMouseInPricePlot && vs->LastHoveredPrice > 0.0) ? vs->LastHoveredPrice : spec.LastPrice;
        OpenChartOrderAtPrice(eng, vs, targetPx);
        const Point32 mp = UI::GetMousePosition();
        vs->Draft.SpawnScreenX = mp.X;
        vs->Draft.SpawnScreenY = mp.Y;
    }

    void DismissChartOrder(ViewState* vs)
    {
        if (!vs) return;
        vs->Draft.Active = false;
        vs->Draft.TpPrice = 0.0;
        vs->Draft.SlPrice = 0.0;
        vs->Draft.Revision++;
    }
} // namespace Trade::Charts
