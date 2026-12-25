#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    ChartRuntimeState& RuntimeState()
    {
        static ChartRuntimeState s_runtime = {};
        return s_runtime;
    }
} // namespace Trade::Charts::Internal

namespace Trade::Charts
{
    const SChar* ChartModeShortName(ChartMode mode, bool zh)
    {
        switch (mode)
        {
        case ChartMode::Candlestick:
            return zh ? S("蜡烛") : S("CNDL");
        case ChartMode::HollowCandle:
            return zh ? S("空心") : S("HLLW");
        case ChartMode::HeikinAshi:
            return zh ? S("平均K") : S("HA");
        case ChartMode::OhlcBar:
            return zh ? S("美国线") : S("OHLC");
        case ChartMode::SmoothArea:
            return zh ? S("面积") : S("AREA");
        case ChartMode::Baseline:
            return zh ? S("基准") : S("BASE");
        case ChartMode::Count:
            break;
        }
        return zh ? S("空心") : S("HLLW");
    }

    const SChar* ChartModeFullName(ChartMode mode, bool zh)
    {
        switch (mode)
        {
        case ChartMode::Candlestick:
            return zh ? S("实心蜡烛") : S("CANDLE");
        case ChartMode::HollowCandle:
            return zh ? S("空心蜡烛") : S("HOLLOW");
        case ChartMode::HeikinAshi:
            return zh ? S("平均K线") : S("HEIKIN-ASHI");
        case ChartMode::OhlcBar:
            return zh ? S("美国线") : S("OHLC BAR");
        case ChartMode::SmoothArea:
            return zh ? S("平滑面积") : S("SMOOTH AREA");
        case ChartMode::Baseline:
            return zh ? S("基准分界") : S("BASELINE");
        case ChartMode::Count:
            break;
        }
        return zh ? S("空心蜡烛") : S("HOLLOW");
    }

    void InitViewState(ViewState* vs)
    {
        if (!vs) return;
        *vs = {};
        vs->VisibleBars = 64;
        vs->PanBars = 0;
        vs->ShowEma = true;
        vs->ShowCrosshair = true;
        vs->ShowPositionLines = true;

        // Prototype v3 default: Hollow Wireframe Bullish Candles (#8CE03C)
        vs->Mode = ChartMode::HollowCandle;
        vs->ShowMa = false;
        vs->ShowBollinger = false;
        vs->ShowVwap = false;
        vs->ShowSar = false;
        vs->ShowExtremes = true;
        vs->UseChinese = true;

        vs->SubActiveMask = DefaultSubIndicatorMask;
        vs->DetachedSubMask = 0u;
        vs->SyncSubBoolsFromMask();
        vs->ChartMaximized = false;

        vs->ShowFillMarkers = true;
        vs->RulerModeActive = false;
        for (u32 i = 0; i < MaxSubIndicators; i++)
            vs->SubPaneWeights[i] = 1.0f;

        vs->Draft = {};
        vs->LastHoveredPrice = 0.0;
        vs->IsMouseInPricePlot = false;

        vs->VisibleBarsF = 64.0f;
        vs->TargetVisibleBarsF = 64.0f;
        vs->PanBarsF = 0.0f;
        vs->TargetPanBarsF = 0.0f;
        vs->PanVelocityF = 0.0f;

        vs->AnimMinPx = 0.0;
        vs->AnimMaxPx = 0.0;
        vs->AnimLastPx = 0.0;
        vs->PrevObservedLastPx = 0.0;
        vs->LastTickDir = 1;
        vs->ScaleInitialized = false;
        vs->BoundInstIdx = 0xFFFFFFFFu;
        vs->BoundBarIdx = 0xFFFFFFFFu;

        vs->PrevMode = ChartMode::HollowCandle;
        vs->ActiveMode = ChartMode::HollowCandle;
        vs->ModeBlendT = 1.0f;

        vs->SyncedVisibleBars = 64;
        vs->SyncedPanBars = 0;
    }

    void BuildCandlestickCanvas(const SChar* id, EngineState* eng, ViewState* vs)
    {
        if (!eng || !vs) return;
        Internal::ChartRuntimeState& rt = Internal::RuntimeState();

        vs->ReconcileSubMask();

        if (vs->VisibleBarsF < 4.0f || vs->TargetVisibleBarsF < 4.0f)
        {
            const f32 initVis = vs->VisibleBars >= 16u ? (f32)vs->VisibleBars : 64.0f;
            vs->VisibleBars = (u32)initVis;
            vs->VisibleBarsF = initVis;
            vs->TargetVisibleBarsF = initVis;
            vs->SyncedVisibleBars = vs->VisibleBars;
            vs->ModeBlendT = 1.0f;
        }

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const u32 totalBars = eng->CandleCounts[instIdx];
        const f32 minVisF = Internal::MinZoomBarsForCount(totalBars);
        const f32 maxVisF = Internal::MaxZoomBarsForCount(totalBars);
        const bool awaitingLiveCandles =
            (!UI::IsAutomated() && eng->MarketStreamMode != StreamMode::OfflineSim && !eng->HasLiveCandles[instIdx]);

        if (rt.PrevRulerModeActive && !vs->RulerModeActive)
        {
            rt.Ruler = {};
        }
        rt.PrevRulerModeActive = vs->RulerModeActive;
        if (!vs->Draft.Active) rt.DraftWheelResiduePx = 0.0f;

        // Bidirectional sync & instant snap on instrument switch or atomic initial live candle snapshot
        if (vs->BoundInstIdx != instIdx)
        {
            vs->BoundInstIdx = instIdx;
            vs->BoundBarIdx = eng->SelectedBarIndex;
            rt.SyncedCandleResetRev = eng->CandleResetRevision[instIdx];
            rt.DraftWheelResiduePx = 0.0f;
            vs->ScaleInitialized = false;
            vs->HoverInitialized = false;
            vs->CrosshairAlpha = 0.0f;
            vs->PanVelocityF = 0.0f;
            vs->PrevObservedLastPx = 0.0;
            vs->LastTickDir = spec.Change24hPct >= 0.0 ? 1 : -1;
            DismissChartOrder(vs);
            rt.LineDrag = {};
            rt.InlineHits = {};
            rt.LineHits = {};
            rt.Ruler = {};
            rt.DetachDrag = {};
            rt.HoverCardLeft = false;
            rt.TopStripHasMom = false;
            rt.TopStripMomBull = spec.Change24hPct >= 0.0;
            rt.CountdownAbove = false;
            for (u32 s = 0; s < MaxSubIndicators; s++)
                rt.SubScaleLatches[s] = {};
            for (u32 t = 0; t < 24u; t++)
                rt.TagLatches[t] = {};
            rt.Splitters.HoverIdx = -1;
            rt.Splitters.DragIdx = -1;

            vs->TargetVisibleBarsF = Internal::ClampF32((f32)vs->VisibleBars, minVisF, maxVisF);
            vs->VisibleBarsF = vs->TargetVisibleBarsF;
            const f32 maxPan = Internal::MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
            vs->TargetPanBarsF = Internal::ClampF32((f32)vs->PanBars, 0.0f, maxPan);
            vs->PanBarsF = vs->TargetPanBarsF;
            vs->SyncedVisibleBars = (u32)roundf(vs->VisibleBarsF);
            vs->SyncedPanBars = (i32)roundf(vs->PanBarsF);
        }
        else
        {
            if (vs->BoundBarIdx != eng->SelectedBarIndex)
            {
                vs->BoundBarIdx = eng->SelectedBarIndex;
                rt.SyncedCandleResetRev = eng->CandleResetRevision[instIdx];
                vs->PanBars = 0;
                vs->TargetPanBarsF = 0.0f;
                vs->PanBarsF = 0.0f;
                vs->SyncedPanBars = 0;
                vs->PanVelocityF = 0.0f;
                vs->ScaleInitialized = false;
                rt.Ruler = {};
            }
            if (rt.SyncedCandleResetRev != eng->CandleResetRevision[instIdx])
            {
                rt.SyncedCandleResetRev = eng->CandleResetRevision[instIdx];
                vs->ScaleInitialized = false;
                vs->PanVelocityF = 0.0f;
                vs->TargetVisibleBarsF = Internal::ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
                vs->VisibleBarsF = vs->TargetVisibleBarsF;
                const f32 maxPan = Internal::MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
                vs->TargetPanBarsF = Internal::ClampF32(vs->TargetPanBarsF, 0.0f, maxPan);
                vs->PanBarsF = vs->TargetPanBarsF;
                vs->VisibleBars = (u32)Internal::ClampI32((i32)roundf(vs->VisibleBarsF), (i32)roundf(minVisF), (i32)roundf(maxVisF));
                vs->PanBars = Internal::ClampI32((i32)roundf(vs->PanBarsF), 0, Internal::MaxI32(0, (i32)totalBars - (i32)vs->VisibleBars));
                vs->SyncedVisibleBars = vs->VisibleBars;
                vs->SyncedPanBars = vs->PanBars;
            }
            if (vs->VisibleBars != vs->SyncedVisibleBars)
            {
                vs->TargetVisibleBarsF = Internal::ClampF32((f32)vs->VisibleBars, minVisF, maxVisF);
                vs->SyncedVisibleBars = vs->VisibleBars;
            }
            if (vs->PanBars != vs->SyncedPanBars)
            {
                const f32 maxPan = Internal::MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
                vs->TargetPanBarsF = Internal::ClampF32((f32)vs->PanBars, 0.0f, maxPan);
                vs->PanVelocityF = 0.0f;
                vs->SyncedPanBars = vs->PanBars;
            }
        }
        if (awaitingLiveCandles)
        {
            vs->ScaleInitialized = false;
            vs->PanVelocityF = 0.0f;
        }

        const Point32 mouse = UI::GetMousePosition();
        const UI::Cursor desiredCursor = Internal::ResolveCanvasCursor(eng, vs, instIdx, mouse);

        rt.RenderEng = eng;
        rt.RenderVs = vs;

        bool needAnim = false;

        UI::Element& canvas = UI::MakeElement(id, UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .FlexGrow(1)
                                                      .MinHeight(UI::SizePixels(180))
                                                      .Overflow(UI::Overflow::Scroll)
                                                      .HideScrollbar(true)
                                                      .Hoverable()
                                                      .Clickable()
                                                      .Draggable(UI::DragMode::Threshold)
                                                      .SuppressInteractionOverlays()
                                                      .TouchAction(UI::TouchAction::None)
                                                      .SetCursor(desiredCursor)
                                                      .RenderBackground(Internal::RenderCandlestickCanvasBg));
        UI::ReportScrollEnds(&canvas, false, false, false, false);

        const i32 fallbackLeft = canvas.Geometry.BorderRect.Left + 8;
        const i32 fallbackTop = canvas.Geometry.BorderRect.Top + 18;
        const i32 fallbackW = Internal::MaxI32(120, (canvas.Geometry.BorderRect.Right - canvas.Geometry.BorderRect.Left) - 84);
        const i32 fallbackPriceH = Internal::MaxI32(100, (canvas.Geometry.BorderRect.Bottom - canvas.Geometry.BorderRect.Top) - 48);

        const i32 plotLeft = vs->LastKnownPlotWidth > 40 ? vs->LastKnownPlotLeft : fallbackLeft;
        const i32 plotTop = vs->LastKnownPriceH > 40 ? vs->LastKnownPlotTop : fallbackTop;
        const i32 plotW = vs->LastKnownPlotWidth > 40 ? vs->LastKnownPlotWidth : fallbackW;
        const i32 priceH = vs->LastKnownPriceH > 40 ? vs->LastKnownPriceH : fallbackPriceH;
        const f32 innerW = Internal::PlotInnerWidth(plotW);
        const f32 barOriginX = Internal::PlotBarOriginX(plotLeft);

        auto applyAnchoredZoom = [&](f32 zoomFactor, i32 anchorMouseX)
        {
            const f32 u = (anchorMouseX >= plotLeft && anchorMouseX <= plotLeft + plotW)
                              ? Internal::ClampF32(((f32)anchorMouseX - barOriginX) / innerW, 0.0f, 1.0f)
                              : 0.75f;
            const f32 oldVis = Internal::ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
            const f32 newVis = Internal::ClampF32(oldVis * zoomFactor, minVisF, maxVisF);
            const f32 maxPanNew = Internal::MaxF32(0.0f, (f32)totalBars - newVis);
            const f32 newPan = Internal::ClampF32(vs->TargetPanBarsF + (1.0f - u) * (oldVis - newVis), 0.0f, maxPanNew);
            if (fabsf(newVis - vs->VisibleBarsF) > 0.003f || fabsf(newPan - vs->PanBarsF) > 0.003f) needAnim = true;
            vs->TargetVisibleBarsF = newVis;
            vs->TargetPanBarsF = newPan;
            vs->PanVelocityF = 0.0f;
        };

        // Consume Magnify & Scroll events BEFORE ResultFromElement(&canvas)
        for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
        {
            if (evt->Kind != UI::EventKind::Magnify || evt->TargetID != canvas.ID) continue;
            if (!awaitingLiveCandles && !(eng->Mode == TradingMode::Sim && vs->Draft.Active))
            {
                const f32 mag = Internal::ClampF32(evt->MagnifyDelta, -1.2f, 1.2f);
                if (fabsf(mag) > 1e-4f) applyAnchoredZoom(expf(-mag * 1.35f), evt->Position.X);
            }
            UI::ConsumeEvent(evt);
        }

        UI::ConsumeScrollEvents(canvas.ID, UI::ScrollAxes::Both,
                                [&](const UI::Event& evt, UI::WheelDelta delta)
                                {
                                    if (awaitingLiveCandles) return;
                                    if (eng->Mode == TradingMode::Sim && vs->Draft.Active)
                                    {
                                        if (Internal::HandleCanvasDraftWheelEvent(eng, vs, instIdx, spec, plotTop, priceH, evt, delta))
                                        {
                                            needAnim = true;
                                        }
                                        return;
                                    }
                                    if (evt.ScrollUnit == ::Input::ScrollUnit::Pixel && fabsf(delta.X) > fabsf(delta.Y) * 1.15f)
                                    {
                                        const f32 stepX = innerW / Internal::MaxF32(1.0f, vs->VisibleBarsF);
                                        const f32 maxPan = Internal::MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
                                        const f32 nextPan =
                                            Internal::ClampF32(vs->TargetPanBarsF + delta.X / Internal::MaxF32(1.0f, stepX), 0.0f, maxPan);
                                        if (fabsf(nextPan - vs->PanBarsF) > 0.003f) needAnim = true;
                                        vs->TargetPanBarsF = nextPan;
                                        vs->PanVelocityF = 0.0f;
                                        return;
                                    }

                                    if (fabsf(delta.Y) > 1e-4f)
                                    {
                                        const f32 clampedDeltaY = Internal::ClampF32(delta.Y, -480.0f, 480.0f);
                                        applyAnchoredZoom(powf(2.0f, clampedDeltaY / 240.0f), evt.Position.X);
                                    }
                                });

        const UI::ElementResult canvasRes = UI::ResultFromElement(&canvas);
        rt.CanvasMouseOver = canvasRes.MouseOver();

        Internal::HandleCanvasOrderLineInput(eng, vs, instIdx, spec, canvas, canvasRes, mouse, plotLeft, plotTop, plotW, priceH);

        if (!awaitingLiveCandles && !rt.SuppressPanUntilRelease && rt.LineDrag.Kind == Internal::LineDragKind::None &&
            !vs->RulerModeActive && !rt.Ruler.Dragging && rt.Splitters.DragIdx < 0 && !rt.DetachDrag.Active &&
            canvasRes.MouseDoubleClicked(::Input::PointerButton::Left))
        {
            if (vs->PanBarsF > 0.003f) needAnim = true;
            vs->TargetPanBarsF = 0.0f;
            vs->PanVelocityF = 0.0f;
        }

        const f32 dt = Internal::SampleFrameDt();
        const bool reduced = Internal::IsMotionReduced();
        const f32 stepXForDrag = innerW / Internal::MaxF32(1.0f, vs->VisibleBarsF);

        const UI::DragState drag = UI::GetDragState(canvas.ID);
        const bool allowHorizDrag =
            !awaitingLiveCandles && (rt.LineDrag.Kind == Internal::LineDragKind::None && !rt.Ruler.Dragging && rt.Splitters.DragIdx < 0 &&
                                     !rt.DetachDrag.Active && !rt.SuppressPanUntilRelease);
        const bool activeDrag = allowHorizDrag && (drag.DragID == canvas.ID && !drag.Released && !drag.Cancelled);
        if (allowHorizDrag && drag.Started && drag.DragID == canvas.ID)
        {
            UI::SetDragStartValue(canvas.ID, vs->PanBarsF);
            vs->PanVelocityF = 0.0f;
            vs->LastDragMouseX = drag.Position.X;
            vs->WasDragging = true;
        }
        if (activeDrag)
        {
            const i32 totalDx = drag.Position.X - drag.PressPosition.X;
            const i32 frameDx = drag.Position.X - vs->LastDragMouseX;
            vs->LastDragMouseX = drag.Position.X;

            const f32 maxPan = Internal::MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
            const f32 nextPan = Internal::ClampF32(drag.DragStartValue + (f32)totalDx / Internal::MaxF32(1.0f, stepXForDrag), 0.0f, maxPan);
            vs->TargetPanBarsF = nextPan;
            vs->PanBarsF = nextPan;

            const f32 instVel = ((f32)frameDx / Internal::MaxF32(1.0f, stepXForDrag)) / Internal::MaxF32(0.004f, dt);
            vs->PanVelocityF = Internal::ClampF32(vs->PanVelocityF * 0.55f + instVel * 0.45f, -260.0f, 260.0f);
            vs->WasDragging = true;
        }
        else if (vs->WasDragging)
        {
            vs->WasDragging = false;
            if (!allowHorizDrag || reduced || fabsf(vs->PanVelocityF) < 7.0f) vs->PanVelocityF = 0.0f;
        }

        vs->TargetVisibleBarsF = Internal::ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
        const f32 maxPanTarget = Internal::MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
        vs->TargetPanBarsF = Internal::ClampF32(vs->TargetPanBarsF, 0.0f, maxPanTarget);

        if (!activeDrag && fabsf(vs->PanVelocityF) > 0.0f)
        {
            if (reduced)
            {
                vs->PanVelocityF = 0.0f;
            }
            else
            {
                vs->TargetPanBarsF += vs->PanVelocityF * dt;
                if (vs->TargetPanBarsF <= 0.0f)
                {
                    vs->TargetPanBarsF = 0.0f;
                    vs->PanVelocityF = 0.0f;
                }
                else if (vs->TargetPanBarsF >= maxPanTarget)
                {
                    vs->TargetPanBarsF = maxPanTarget;
                    vs->PanVelocityF = 0.0f;
                }
                else
                {
                    vs->PanVelocityF *= expf(-7.5f * dt);
                    if (fabsf(vs->PanVelocityF) < 0.45f)
                        vs->PanVelocityF = 0.0f;
                    else
                        needAnim = true;
                }
            }
        }

        // Layered Fluent-feel 24.0f damping rate for responsive zoom & pan with silky tail
        bool zoomPanGliding = false;
        Internal::DampF32(vs->VisibleBarsF, vs->TargetVisibleBarsF, 24.0f, dt, 0.003f, reduced, zoomPanGliding);
        Internal::DampF32(vs->PanBarsF, vs->TargetPanBarsF, 24.0f, dt, 0.003f, reduced, zoomPanGliding);
        if (zoomPanGliding) needAnim = true;
        rt.HorizMoving = activeDrag || zoomPanGliding || (fabsf(vs->PanVelocityF) > 0.0f);

        vs->VisibleBars = (u32)Internal::ClampI32((i32)roundf(vs->VisibleBarsF), (i32)roundf(minVisF), (i32)roundf(maxVisF));
        vs->PanBars = Internal::ClampI32((i32)roundf(vs->PanBarsF), 0, Internal::MaxI32(0, (i32)totalBars - (i32)vs->VisibleBars));
        vs->SyncedVisibleBars = vs->VisibleBars;
        vs->SyncedPanBars = vs->PanBars;

        if (vs->Mode != vs->ActiveMode)
        {
            vs->PrevMode = vs->ActiveMode;
            vs->ActiveMode = vs->Mode;
            vs->ModeBlendT = reduced ? 1.0f : 0.0f;
        }
        if (vs->ModeBlendT < 1.0f)
        {
            if (reduced)
            {
                vs->ModeBlendT = 1.0f;
            }
            else
            {
                vs->ModeBlendT += dt * 5.55f;
                if (vs->ModeBlendT >= 0.999f)
                    vs->ModeBlendT = 1.0f;
                else
                    needAnim = true;
            }
        }

        if (needAnim) UI::RequestNextFrame(UI::FrameReason::Animation);
    }

    void ZoomChart(ViewState* vs, f32 factor, u32 totalBars)
    {
        if (!vs || factor <= 0.0f) return;
        const u32 safeTotal = totalBars > 2u ? totalBars : 64u;
        const f32 minVis = Internal::MinZoomBarsForCount(safeTotal);
        const f32 maxVis = Internal::MaxZoomBarsForCount(safeTotal);
        const f32 baseVis = vs->TargetVisibleBarsF >= 2.0f ? vs->TargetVisibleBarsF : 64.0f;
        const f32 newVis = Internal::ClampF32(baseVis * factor, minVis, maxVis);
        const f32 maxPan = Internal::MaxF32(0.0f, (f32)safeTotal - newVis);

        vs->TargetVisibleBarsF = newVis;
        vs->TargetPanBarsF = Internal::ClampF32(vs->TargetPanBarsF, 0.0f, maxPan);
        vs->PanVelocityF = 0.0f;

        if (Internal::IsMotionReduced())
        {
            vs->VisibleBarsF = vs->TargetVisibleBarsF;
            vs->PanBarsF = vs->TargetPanBarsF;
        }
        else if (fabsf(vs->VisibleBarsF - vs->TargetVisibleBarsF) > 0.004f || fabsf(vs->PanBarsF - vs->TargetPanBarsF) > 0.004f)
        {
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }
        vs->VisibleBars = (u32)Internal::ClampI32((i32)roundf(vs->TargetVisibleBarsF), (i32)roundf(minVis), (i32)roundf(maxVis));
        vs->PanBars = Internal::ClampI32((i32)roundf(vs->TargetPanBarsF), 0, Internal::MaxI32(0, (i32)safeTotal - (i32)vs->VisibleBars));
        vs->SyncedVisibleBars = vs->VisibleBars;
        vs->SyncedPanBars = vs->PanBars;
    }

    void ResetChartViewport(ViewState* vs)
    {
        if (!vs) return;
        vs->TargetVisibleBarsF = 64.0f;
        vs->TargetPanBarsF = 0.0f;
        vs->PanVelocityF = 0.0f;
        if (Internal::IsMotionReduced())
        {
            vs->VisibleBarsF = 64.0f;
            vs->PanBarsF = 0.0f;
        }
        else if (fabsf(vs->VisibleBarsF - 64.0f) > 0.004f || fabsf(vs->PanBarsF) > 0.004f)
        {
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }
        vs->VisibleBars = 64u;
        vs->PanBars = 0;
        vs->SyncedVisibleBars = 64u;
        vs->SyncedPanBars = 0;
    }

    bool NeedsMoreHistory(const EngineState* eng, const ViewState* vs)
    {
        if (!eng || !vs || eng->InstrumentCount == 0) return false;
        const u32 inst = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const u32 totalBars = eng->CandleCounts[inst];
        if (totalBars == 0 || totalBars >= MaxCandles) return false;
        if (eng->CandleHistoryExhausted[inst] || eng->CandleHistoryLoading[inst]) return false;

        const f32 vis = Internal::MaxF32(vs->VisibleBarsF, vs->TargetVisibleBarsF);
        const f32 pan = Internal::MaxF32(vs->PanBarsF, vs->TargetPanBarsF);
        const f32 lookahead = Internal::MaxF32(360.0f, vis * 3.0f + (vs->PanVelocityF > 0.0f ? vs->PanVelocityF * 1.6f : 0.0f));
        return ((f32)totalBars - pan - vis) < lookahead;
    }
} // namespace Trade::Charts
