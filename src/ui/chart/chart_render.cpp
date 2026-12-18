#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        void DrawCrosshairAndHoverCard(const ChartPlotFrame& f)
        {
            if (!f.HoverVisible) return;

            const ViewState* vs = f.Vs;
            const InstrumentSpec& spec = *f.Spec;
            const f32 alpha = vs->CrosshairAlpha;
            const Color chCol = f.Dark ? Color(255, 255, 255, (u8)(84.0f * alpha)) : Color(15, 15, 15, (u8)(84.0f * alpha));

            Renderer::PushClipRect(f.FullPlot);
            {
                Renderer::PathBuilder chPath(UI::GetArena(), 4);
                chPath.MoveTo(vs->AnimCrossX, (f32)f.FullPlot.Top).LineTo(vs->AnimCrossX, (f32)f.FullPlot.Bottom);
                if (vs->AnimCrossY >= (f32)f.FullPlot.Top && vs->AnimCrossY <= (f32)f.FullPlot.Bottom)
                    chPath.MoveTo((f32)f.FullPlot.Left, vs->AnimCrossY).LineTo((f32)f.FullPlot.Right, vs->AnimCrossY);
                Renderer::DrawPath(chPath.View(), Renderer::PathStyle{}.Stroke(chCol, 1.0f));
            }
            Renderer::PopClipRect();

            Renderer::PushClipRect(f.PricePlot);
            {
                bool dotBull = f.Bars[f.InspectIdx].Close >= f.Bars[f.InspectIdx].Open;
                if (vs->ActiveMode == ChartMode::Baseline)
                    dotBull = f.Bars[f.InspectIdx].Close >= f.BaselinePx;
                else if (vs->ActiveMode == ChartMode::HeikinAshi)
                    dotBull = f.Ind->HaClose[f.InspectIdx] >= f.Ind->HaOpen[f.InspectIdx];

                const Color dotCol = (vs->ActiveMode == ChartMode::SmoothArea) ? (f.Dark ? Endfield::Tokens::Yellow : Color(0x9E8600))
                                                                               : (dotBull ? f.BullCol : f.BearCol);

                Renderer::FillEllipse(vs->AnimDotX, vs->AnimDotY, 6.5f, 6.5f, dotCol.WithOpacity(0.22f * alpha));
                Renderer::FillEllipse(vs->AnimDotX, vs->AnimDotY, 3.6f, 3.6f,
                                      (f.Dark ? Endfield::Tokens::NearBlack : Color(0xFFFFFF)).WithOpacity(alpha));
                Renderer::DrawEllipse(vs->AnimDotX, vs->AnimDotY, 3.8f, 3.8f, dotCol.WithOpacity(alpha), 1.6f);
                Renderer::FillEllipse(vs->AnimDotX, vs->AnimDotY, 1.5f, 1.5f, dotCol.WithOpacity(alpha));
            }
            Renderer::PopClipRect();

            if (f.HasHoverPriceBadge)
            {
                const i32 hy = f.HoverBadgeY;
                const f64 hoverPx = f.MaxPx - (((f64)(vs->AnimCrossY - (f32)f.PricePlot.Top)) / (f64)f.PriceH) * f.SpanPx;
                SChar hTxt[32];
                FormatPrice(hTxt, 32, hoverPx, spec.TickSize);
                const Rect32 hRect = {f.PricePlot.Right + 2, hy - 9, f.Box.Right - 3, hy + 9};
                Renderer::PushOpacity(alpha);
                Renderer::FillRect(hRect, Endfield::Tokens::CounterBg);
                Renderer::DrawRect(hRect, f.Dark ? Endfield::Tokens::Yellow : Endfield::Tokens::NearBlack, 1);
                Renderer::DrawString(FrameText(hTxt), hRect, Endfield::Tokens::Yellow, TabularFont(Endfield::MonoFontFamily(), 10),
                                     Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                Renderer::PopOpacity();
            }

            if (f.HasHoverCard)
            {
                const CandleBar& hb = f.Bars[f.InspectIdx];
                const bool dispHa = (vs->ActiveMode == ChartMode::HeikinAshi);
                const f64 cardO = dispHa ? f.Ind->HaOpen[f.InspectIdx] : hb.Open;
                const f64 cardH = dispHa ? f.Ind->HaHigh[f.InspectIdx] : hb.High;
                const f64 cardL = dispHa ? f.Ind->HaLow[f.InspectIdx] : hb.Low;
                const f64 cardC = dispHa ? f.Ind->HaClose[f.InspectIdx] : hb.Close;
                const Rect32 cardR = f.HoverCardRect;

                Renderer::PushOpacity(alpha * 0.95f);
                const Color cTop = f.Dark ? Color(0x1E2023) : Color(0xF6F6F2);
                const Color cBot = f.Dark ? Color(0x16171A) : Color(0xEAEAE4);
                const Color cBorder = f.Dark ? Color(0x3B3E44) : Color(0xC2C3BD);
                Endfield::DrawChamferPlate(cardR, cTop, cBot, cBorder, 8.0f, true);

                const bool hBull = cardC >= cardO;
                const Color dirCol = hBull ? f.BullCol : f.BearCol;
                Renderer::FillRect({cardR.Left, cardR.Top + 1, cardR.Left + 3, cardR.Bottom - 1}, dirCol);

                const Font::Family hudFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                const f64 chgPct = cardO > 1e-12 ? ((cardC - cardO) / cardO) * 100.0 : 0.0;

                SChar tsStr[24], chgStr[24], oS[24], hS[24], lS[24], cS[24], vS[24];
                SChar e9S[24], e21S[24], bUpS[24], bLoS[24];
                FormatTimestampShort(tsStr, 24, hb.TimestampMs);
                SStr_Format(chgStr, S("%s%.2f%%"), chgPct >= 0.0 ? S("+") : S(""), chgPct);
                FormatPrice(oS, 24, cardO, spec.TickSize);
                FormatPrice(hS, 24, cardH, spec.TickSize);
                FormatPrice(lS, 24, cardL, spec.TickSize);
                FormatPrice(cS, 24, cardC, spec.TickSize);
                FormatCompactVolume(vS, 24, hb.Volume);
                FormatPrice(e9S, 24, f.Ind->Ema9[f.InspectIdx], spec.TickSize);
                FormatPrice(e21S, 24, f.Ind->Ema21[f.InspectIdx], spec.TickSize);
                FormatPrice(bUpS, 24, f.Ind->BollUpper[f.InspectIdx], spec.TickSize);
                FormatPrice(bLoS, 24, f.Ind->BollLower[f.InspectIdx], spec.TickSize);

                Renderer::DrawString(FrameText(tsStr), {cardR.Left + 8, cardR.Top + 4, cardR.Right - 64, cardR.Top + 18},
                                     Endfield::SteelText(), TabularFont(Endfield::MonoFontFamily(), 9), Renderer::TextAlign::MiddleLeft);
                Renderer::DrawString(FrameText(chgStr), {cardR.Right - 72, cardR.Top + 4, cardR.Right - 8, cardR.Top + 18}, dirCol,
                                     TabularFont(Endfield::MonoFontFamily(), 10, Renderer::FontStyle_Bold),
                                     Renderer::TextAlign::MiddleRight, Renderer::TextOverflow::Hidden);

                SChar rowOh[80], rowLc[80], rowVr[80], rowEm[88], rowBl[88];
                if (vs->UseChinese)
                {
                    SStr_Format(rowOh, S("开 %s   高 %s"), oS, hS);
                    SStr_Format(rowLc, S("低 %s   收 %s"), lS, cS);
                    SStr_Format(rowVr, S("成交量 %s   RSI14 %.1f"), vS, f.Ind->Rsi14[f.InspectIdx]);
                    SStr_Format(rowBl, S("布林 %s .. %s"), bLoS, bUpS);
                }
                else
                {
                    SStr_Format(rowOh, S("O %s   H %s"), oS, hS);
                    SStr_Format(rowLc, S("L %s   C %s"), lS, cS);
                    SStr_Format(rowVr, S("VOL %s   RSI14 %.1f"), vS, f.Ind->Rsi14[f.InspectIdx]);
                    SStr_Format(rowBl, S("BOLL %s .. %s"), bLoS, bUpS);
                }
                SStr_Format(rowEm, S("EMA9 %s  /  21 %s"), e9S, e21S);

                Renderer::DrawString(FrameText(rowOh), {cardR.Left + 8, cardR.Top + 19, cardR.Right - 6, cardR.Top + 33},
                                     Endfield::BodyText(), TabularFont(hudFont, 9), Renderer::TextAlign::MiddleLeft,
                                     Renderer::TextOverflow::Ellipsis);
                Renderer::DrawString(FrameText(rowLc), {cardR.Left + 8, cardR.Top + 33, cardR.Right - 6, cardR.Top + 47}, dirCol,
                                     TabularFont(hudFont, 9, Renderer::FontStyle_Bold), Renderer::TextAlign::MiddleLeft,
                                     Renderer::TextOverflow::Ellipsis);
                Renderer::DrawString(FrameText(rowVr), {cardR.Left + 8, cardR.Top + 47, cardR.Right - 6, cardR.Top + 61},
                                     Endfield::SteelText(), TabularFont(hudFont, 9), Renderer::TextAlign::MiddleLeft,
                                     Renderer::TextOverflow::Ellipsis);
                Renderer::DrawString(FrameText(rowEm), {cardR.Left + 8, cardR.Top + 61, cardR.Right - 6, cardR.Top + 74},
                                     Endfield::AccentInk(), TabularFont(Endfield::MonoFontFamily(), 9), Renderer::TextAlign::MiddleLeft,
                                     Renderer::TextOverflow::Ellipsis);
                Renderer::DrawString(FrameText(rowBl), {cardR.Left + 8, cardR.Top + 74, cardR.Right - 6, cardR.Top + 88},
                                     Endfield::CyanInk(), TabularFont(hudFont, 9), Renderer::TextAlign::MiddleLeft,
                                     Renderer::TextOverflow::Ellipsis);
                Renderer::PopOpacity();
            }
        }

        void DrawVisibleHighLowCallouts(const ChartPlotFrame& f)
        {
            if (!f.Vs->ShowExtremes || f.VisEnd <= f.VisStart || f.TotalBars == 0) return;

            const bool useHa = (f.Vs->ActiveMode == ChartMode::HeikinAshi);
            const bool useCloseOnly = (f.Vs->ActiveMode == ChartMode::SmoothArea || f.Vs->ActiveMode == ChartMode::Baseline);
            const u32 callStart = (!useCloseOnly && f.WholeEnd > f.WholeStart) ? f.WholeStart : f.VisStart;
            const u32 callEnd = (!useCloseOnly && f.WholeEnd > f.WholeStart) ? f.WholeEnd : f.VisEnd;
            if (callEnd <= callStart) return;

            auto barHigh = [&](u32 i) -> f64
            {
                if (useHa) return f.Ind->HaHigh[i];
                if (useCloseOnly) return f.Bars[i].Close;
                return f.Bars[i].High;
            };
            auto barLow = [&](u32 i) -> f64
            {
                if (useHa) return f.Ind->HaLow[i];
                if (useCloseOnly) return f.Bars[i].Close;
                return f.Bars[i].Low;
            };

            u32 hiIdx = callStart;
            u32 loIdx = callStart;
            f64 hiVal = barHigh(hiIdx);
            f64 loVal = barLow(loIdx);

            for (u32 i = callStart + 1u; i < callEnd; i++)
            {
                const f64 h = barHigh(i);
                const f64 l = barLow(i);
                if (h >= hiVal)
                {
                    hiVal = h;
                    hiIdx = i;
                }
                if (l <= loVal)
                {
                    loVal = l;
                    loIdx = i;
                }
            }

            const Renderer::FontSpec lblFont = TabularFont(Endfield::MonoFontFamily(), 10, Renderer::FontStyle_Bold);
            const Color inkCol = f.Dark ? Color(0xF0F1F4) : Color(0x16171A);
            const Color leaderCol = f.Dark ? Color(255, 255, 255, 165) : Color(18, 18, 18, 165);
            const Color pillBg = f.BgCol.WithOpacity(0.86f);

            auto drawCallout = [&](u32 barIdx, f64 priceVal, bool isHigh)
            {
                const f32 x = BarIndexToCenterX(f.BarOriginX, f.StartF, f.StepX, barIdx, f.SubpixelHoriz);
                const f32 y = PriceToY(f, priceVal);

                if (x < (f32)f.PricePlot.Left + 1.0f || x > (f32)f.PricePlot.Right - 1.0f) return;

                SChar pxTxt[32];
                FormatPrice(pxTxt, 32, priceVal, f.Spec->TickSize);
                const SString sTxt = FrameText(pxTxt);
                const Size16 textSz = Renderer::MeasureString(sTxt, lblFont);
                const i32 txtW = (i32)textSz.Width + 6;
                const i32 txtH = 14;
                const f32 armX = 12.0f;
                const f32 armY = isHigh ? -5.0f : 5.0f;

                const f32 spaceRight = (f32)f.PricePlot.Right - x;
                const f32 spaceLeft = x - (f32)f.PricePlot.Left;
                const bool goRight = (spaceRight >= armX + (f32)txtW + 4.0f) || (spaceRight >= spaceLeft);

                const f32 elbowY = ClampF32(y + armY, (f32)(f.PricePlot.Top + 7), (f32)(f.PricePlot.Bottom - 7));
                const f32 tipX = goRight ? MinF32((f32)f.PricePlot.Right - 2.0f, x + armX) : MaxF32((f32)f.PricePlot.Left + 2.0f, x - armX);

                // Crisp anchor dot on the candle wick extreme + short angled leader (OKX style)
                Renderer::FillEllipse(x, ClampF32(y, (f32)f.PricePlot.Top + 2.0f, (f32)f.PricePlot.Bottom - 2.0f), 2.0f, 2.0f, inkCol);

                Renderer::PathBuilder pb(UI::GetArena(), 3);
                pb.MoveTo(x, ClampF32(y, (f32)f.PricePlot.Top + 2.0f, (f32)f.PricePlot.Bottom - 2.0f))
                    .LineTo(x, elbowY)
                    .LineTo(tipX, elbowY);
                Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Stroke(leaderCol, 1.0f));

                i32 rectL = goRight ? ((i32)roundf(tipX) + 2) : ((i32)roundf(tipX) - txtW - 2);
                rectL = ClampI32(rectL, f.PricePlot.Left + 2, MaxI32(f.PricePlot.Left + 2, f.PricePlot.Right - txtW - 2));
                const i32 minTop = f.PricePlot.Top + 2 + (rectL < f.PricePlot.Left + 240 ? f.TopLeftReservedH : 0);
                i32 rectT = (i32)roundf(elbowY) - txtH / 2;
                rectT = ClampI32(rectT, minTop, MaxI32(minTop, f.PricePlot.Bottom - txtH - 2));
                const Rect32 txtRect = {rectL, rectT, rectL + txtW, rectT + txtH};

                Renderer::FillRect(txtRect, pillBg);
                Renderer::DrawString(sTxt, txtRect, inkCol, lblFont,
                                     goRight ? Renderer::TextAlign::MiddleLeft : Renderer::TextAlign::MiddleRight,
                                     Renderer::TextOverflow::Hidden);
            };

            drawCallout(hiIdx, hiVal, true);
            drawCallout(loIdx, loVal, false);
        }

        void DrawTopTelemetryStrip(const ChartPlotFrame& f)
        {
            const ViewState* vs = f.Vs;
            const InstrumentSpec& spec = *f.Spec;
            const CandleBar& ib = f.Bars[f.InspectIdx];
            const bool dispHa = (vs->ActiveMode == ChartMode::HeikinAshi);
            const f64 dispO = dispHa ? f.Ind->HaOpen[f.InspectIdx] : ib.Open;
            const f64 dispH = dispHa ? f.Ind->HaHigh[f.InspectIdx] : ib.High;
            const f64 dispL = dispHa ? f.Ind->HaLow[f.InspectIdx] : ib.Low;
            const f64 dispC = dispHa ? f.Ind->HaClose[f.InspectIdx] : ib.Close;
            const f64 iChgPct = dispO > 1e-12 ? ((dispC - dispO) / dispO) * 100.0 : 0.0;

            SChar oStr[24], hStr[24], lStr[24], cStr[24], vBarStr[24];
            FormatPrice(oStr, 24, dispO, spec.TickSize);
            FormatPrice(hStr, 24, dispH, spec.TickSize);
            FormatPrice(lStr, 24, dispL, spec.TickSize);
            FormatPrice(cStr, 24, dispC, spec.TickSize);
            FormatCompactVolume(vBarStr, 24, ib.Volume);

            const SChar* modeLbl = ChartModeFullName(vs->ActiveMode, vs->UseChinese);
            SChar strip[256];
            if (vs->UseChinese)
            {
                SStr_Format(strip, S("[%s]  开 %s  高 %s  低 %s  收 %s (%s%.2f%%)  量 %s  //  RSI %.1f"), modeLbl, oStr, hStr, lStr, cStr,
                            iChgPct >= 0.0 ? S("+") : S(""), iChgPct, vBarStr, f.Ind->Rsi14[f.InspectIdx]);
            }
            else
            {
                SStr_Format(strip, S("[%s]  O %s  H %s  L %s  C %s (%s%.2f%%)  V %s  //  RSI %.1f"), modeLbl, oStr, hStr, lStr, cStr,
                            iChgPct >= 0.0 ? S("+") : S(""), iChgPct, vBarStr, f.Ind->Rsi14[f.InspectIdx]);
            }

            SChar winBadge[56];
            if (vs->PanBars > 0)
            {
                if (vs->UseChinese)
                    SStr_Format(winBadge, S("%u/%u 根 // -%d"), vs->VisibleBars, f.TotalBars, vs->PanBars);
                else
                    SStr_Format(winBadge, S("%u/%uB // -%d"), vs->VisibleBars, f.TotalBars, vs->PanBars);
            }
            else
            {
                if (vs->UseChinese)
                    SStr_Format(winBadge, S("%u/%u 根 // 实时"), vs->VisibleBars, f.TotalBars);
                else
                    SStr_Format(winBadge, S("%u/%uB // LIVE"), vs->VisibleBars, f.TotalBars);
            }

            const Font::Family stripFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
            const Renderer::FontSpec stripSpec = TabularFont(stripFont, 10);
            const Renderer::FontSpec badgeSpec = TabularFont(stripFont, 9);

            const SString sBadge = FrameText(winBadge);
            const i32 badgeW = (i32)Renderer::MeasureString(sBadge, badgeSpec).Width + 8;
            const i32 badgeRight = f.Box.Right - 8;
            const i32 badgeLeft = MaxI32(f.FullPlot.Left + 80, badgeRight - badgeW);

            // Clip OHLCV telemetry strictly within the left plot span and degrade gracefully when narrow
            const i32 stripLeft = f.FullPlot.Left + 2;
            const i32 stripRight = MinI32(f.FullPlot.Right, badgeLeft - 8);
            const i32 maxStripW = MaxI32(20, stripRight - stripLeft);

            SString sStrip = FrameText(strip);
            if ((i32)Renderer::MeasureString(sStrip, stripSpec).Width > maxStripW)
            {
                if (vs->UseChinese)
                {
                    SStr_Format(strip, S("[%s]  开 %s  高 %s  低 %s  收 %s (%s%.2f%%)"), modeLbl, oStr, hStr, lStr, cStr,
                                iChgPct >= 0.0 ? S("+") : S(""), iChgPct);
                }
                else
                {
                    SStr_Format(strip, S("[%s]  O %s  H %s  L %s  C %s (%s%.2f%%)"), modeLbl, oStr, hStr, lStr, cStr,
                                iChgPct >= 0.0 ? S("+") : S(""), iChgPct);
                }
                sStrip = FrameText(strip);
            }
            if ((i32)Renderer::MeasureString(sStrip, stripSpec).Width > maxStripW)
            {
                const SChar* shortMode = ChartModeShortName(vs->ActiveMode, vs->UseChinese);
                if (vs->UseChinese)
                {
                    SStr_Format(strip, S("[%s]  收 %s (%s%.2f%%)  量 %s"), shortMode, cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct,
                                vBarStr);
                }
                else
                {
                    SStr_Format(strip, S("[%s]  C %s (%s%.2f%%)  V %s"), shortMode, cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct,
                                vBarStr);
                }
                sStrip = FrameText(strip);
            }

            if (stripRight > stripLeft)
            {
                const Rect32 stripRect = {stripLeft, f.Box.Top + 3, stripRight, f.Box.Top + f.TopInfoH - 1};
                Renderer::PushClipRect(stripRect);
                Renderer::DrawString(sStrip, stripRect, dispC >= dispO ? Endfield::PositiveInk() : Endfield::NegativeInk(), stripSpec,
                                     Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                Renderer::PopClipRect();
            }

            const Rect32 badgeRect = {badgeLeft, f.Box.Top + 3, badgeRight, f.Box.Top + f.TopInfoH - 1};
            Renderer::PushClipRect(badgeRect);
            Renderer::DrawString(sBadge, badgeRect, Endfield::SteelText(), badgeSpec, Renderer::TextAlign::MiddleRight,
                                 Renderer::TextOverflow::Hidden);
            Renderer::PopClipRect();
        }
    } // namespace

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
        const Color bg = dark ? Color(0x131416) : Color(0xEDEDEA);
        const Color gridCol = dark ? Color(0x222429) : Color(0xD8D8D2);
        const Color axisTextCol = Endfield::SteelText();

        Renderer::FillRect(box, bg);
        Renderer::DrawRect(box, Endfield::RingColor(), 1);
        Endfield::DrawLCorner(box, Endfield::AccentInk(), 9, true);

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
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

        IndicatorBank ind = {};
        ComputeIndicators(scratch.Arena(), bars, totalBars, &ind);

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
            if (vs->Draft.Active)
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

        const f64 draftAxisPx =
            vs->Draft.Active ? ((vs->Draft.Type == OrderType::Market && spec.LastPrice > 0.0) ? spec.LastPrice : vs->Draft.Price) : 0.0;
        const bool hasDraftAxisBadge = vs->Draft.Active && (draftAxisPx >= minPx && draftAxisPx <= maxPx);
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
