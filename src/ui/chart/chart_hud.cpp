#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        f64 SampleInspectRsi14(const ChartPlotFrame& f)
        {
            if ((f.Ind->ComputedMask & IndMask_Rsi) != 0u) return f.Ind->Rsi14[f.InspectIdx];
            if (f.TotalBars == 0) return 50.0;
            const u32 target = f.InspectIdx < f.TotalBars ? f.InspectIdx : (f.TotalBars - 1u);
            if (target == 0u) return 50.0;
            const u32 start = target > 98u ? (target - 98u) : 0u;
            f64 avgGain = 0.0;
            f64 avgLoss = 0.0;
            for (u32 i = start + 1u; i <= target; i++)
            {
                const u32 step = i - start;
                const f64 diff = f.Bars[i].Close - f.Bars[i - 1u].Close;
                const f64 gain = diff > 0.0 ? diff : 0.0;
                const f64 loss = diff < 0.0 ? -diff : 0.0;
                if (step <= 14u)
                {
                    avgGain = (avgGain * (f64)(step - 1u) + gain) / (f64)step;
                    avgLoss = (avgLoss * (f64)(step - 1u) + loss) / (f64)step;
                }
                else
                {
                    avgGain = (avgGain * 13.0 + gain) / 14.0;
                    avgLoss = (avgLoss * 13.0 + loss) / 14.0;
                }
            }
            return avgLoss <= 1e-12 ? (avgGain <= 1e-12 ? 50.0 : 100.0) : (100.0 - (100.0 / (1.0 + avgGain / avgLoss)));
        }

        void SampleInspectEma9And21(const ChartPlotFrame& f, f64* outE9, f64* outE21)
        {
            if ((f.Ind->ComputedMask & IndMask_Ema) != 0u)
            {
                *outE9 = f.Ind->Ema9[f.InspectIdx];
                *outE21 = f.Ind->Ema21[f.InspectIdx];
                return;
            }
            const u32 target = f.InspectIdx < f.TotalBars ? f.InspectIdx : (f.TotalBars - 1u);
            const u32 start = target > 128u ? (target - 128u) : 0u;
            f64 e9 = f.Bars[start].Close;
            f64 e21 = e9;
            for (u32 i = start + 1u; i <= target; i++)
            {
                const f64 c = f.Bars[i].Close;
                e9 = c * (2.0 / 10.0) + e9 * (1.0 - 2.0 / 10.0);
                e21 = c * (2.0 / 22.0) + e21 * (1.0 - 2.0 / 22.0);
            }
            *outE9 = e9;
            *outE21 = e21;
        }

        void SampleInspectBoll20(const ChartPlotFrame& f, f64* outUpper, f64* outLower)
        {
            if ((f.Ind->ComputedMask & IndMask_Boll) != 0u)
            {
                *outUpper = f.Ind->BollUpper[f.InspectIdx];
                *outLower = f.Ind->BollLower[f.InspectIdx];
                return;
            }
            const u32 target = f.InspectIdx < f.TotalBars ? f.InspectIdx : (f.TotalBars - 1u);
            const u32 bWin = (target + 1u) < 20u ? (target + 1u) : 20u;
            const u32 bStart = target + 1u - bWin;
            f64 sum = 0.0;
            for (u32 k = bStart; k <= target; k++)
                sum += f.Bars[k].Close;
            const f64 mean = sum / (f64)bWin;
            f64 varSum = 0.0;
            for (u32 k = bStart; k <= target; k++)
            {
                const f64 d = f.Bars[k].Close - mean;
                varSum += d * d;
            }
            const f64 sigma = sqrt(varSum / (f64)bWin);
            *outUpper = mean + 2.0 * sigma;
            *outLower = mean - 2.0 * sigma;
        }
    } // namespace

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
            const Color dirTextCol = hBull ? Endfield::PositiveText() : Endfield::NegativeText();
            Renderer::FillRect({cardR.Left, cardR.Top + 1, cardR.Left + 3, cardR.Bottom - 1}, dirCol);

            const Font::Family hudFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
            const f64 chgPct = cardO > 1e-12 ? ((cardC - cardO) / cardO) * 100.0 : 0.0;
            f64 e9Val = 0.0, e21Val = 0.0, bUpVal = 0.0, bLoVal = 0.0;
            SampleInspectEma9And21(f, &e9Val, &e21Val);
            SampleInspectBoll20(f, &bUpVal, &bLoVal);
            const f64 rsiVal = SampleInspectRsi14(f);

            SChar tsStr[24], chgStr[24], oS[24], hS[24], lS[24], cS[24], vS[24];
            SChar e9S[24], e21S[24], bUpS[24], bLoS[24];
            FormatTimestampShort(tsStr, 24, hb.TimestampMs);
            SStr_Format(chgStr, S("%s%.2f%%"), chgPct >= 0.0 ? S("+") : S(""), chgPct);
            FormatPrice(oS, 24, cardO, spec.TickSize);
            FormatPrice(hS, 24, cardH, spec.TickSize);
            FormatPrice(lS, 24, cardL, spec.TickSize);
            FormatPrice(cS, 24, cardC, spec.TickSize);
            FormatCompactVolume(vS, 24, hb.Volume);
            FormatPrice(e9S, 24, e9Val, spec.TickSize);
            FormatPrice(e21S, 24, e21Val, spec.TickSize);
            FormatPrice(bUpS, 24, bUpVal, spec.TickSize);
            FormatPrice(bLoS, 24, bLoVal, spec.TickSize);

            Renderer::DrawString(FrameText(tsStr), {cardR.Left + 8, cardR.Top + 4, cardR.Right - 64, cardR.Top + 18}, Endfield::SteelText(),
                                 TabularFont(Endfield::MonoFontFamily(), 9), Renderer::TextAlign::MiddleLeft);
            Renderer::DrawString(FrameText(chgStr), {cardR.Right - 72, cardR.Top + 4, cardR.Right - 8, cardR.Top + 18}, dirTextCol,
                                 TabularFont(Endfield::MonoFontFamily(), 10, Renderer::FontStyle_Bold), Renderer::TextAlign::MiddleRight,
                                 Renderer::TextOverflow::Hidden);

            SChar rowOh[80], rowLc[80], rowVr[80], rowEm[88], rowBl[88];
            if (vs->UseChinese)
            {
                SStr_Format(rowOh, S("开 %s   高 %s"), oS, hS);
                SStr_Format(rowLc, S("低 %s   收 %s"), lS, cS);
                SStr_Format(rowVr, S("成交量 %s   RSI14 %.1f"), vS, rsiVal);
                SStr_Format(rowBl, S("布林 %s .. %s"), bLoS, bUpS);
            }
            else
            {
                SStr_Format(rowOh, S("O %s   H %s"), oS, hS);
                SStr_Format(rowLc, S("L %s   C %s"), lS, cS);
                SStr_Format(rowVr, S("VOL %s   RSI14 %.1f"), vS, rsiVal);
                SStr_Format(rowBl, S("BOLL %s .. %s"), bLoS, bUpS);
            }
            SStr_Format(rowEm, S("EMA9 %s  /  21 %s"), e9S, e21S);

            Renderer::DrawString(FrameText(rowOh), {cardR.Left + 8, cardR.Top + 19, cardR.Right - 6, cardR.Top + 33}, Endfield::BodyText(),
                                 TabularFont(hudFont, 9), Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowLc), {cardR.Left + 8, cardR.Top + 33, cardR.Right - 6, cardR.Top + 47}, dirTextCol,
                                 TabularFont(hudFont, 9, Renderer::FontStyle_Bold), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowVr), {cardR.Left + 8, cardR.Top + 47, cardR.Right - 6, cardR.Top + 61}, Endfield::SteelText(),
                                 TabularFont(hudFont, 9), Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowEm), {cardR.Left + 8, cardR.Top + 61, cardR.Right - 6, cardR.Top + 74},
                                 Endfield::AccentText(), TabularFont(Endfield::MonoFontFamily(), 9), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowBl), {cardR.Left + 8, cardR.Top + 74, cardR.Right - 6, cardR.Top + 88}, Endfield::CyanText(),
                                 TabularFont(hudFont, 9), Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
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
            pb.MoveTo(x, ClampF32(y, (f32)f.PricePlot.Top + 2.0f, (f32)f.PricePlot.Bottom - 2.0f)).LineTo(x, elbowY).LineTo(tipX, elbowY);
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Stroke(leaderCol, 1.0f));

            i32 rectL = goRight ? ((i32)roundf(tipX) + 2) : ((i32)roundf(tipX) - txtW - 2);
            rectL = ClampI32(rectL, f.PricePlot.Left + 2, MaxI32(f.PricePlot.Left + 2, f.PricePlot.Right - txtW - 2));
            const i32 minTop = f.PricePlot.Top + 2 + (rectL < f.PricePlot.Left + 240 ? f.TopLeftReservedH : 0);
            i32 rectT = (i32)roundf(elbowY) - txtH / 2;
            rectT = ClampI32(rectT, minTop, MaxI32(minTop, f.PricePlot.Bottom - txtH - 2));
            const Rect32 txtRect = {rectL, rectT, rectL + txtW, rectT + txtH};
            if (f.HasHoverCard && f.Vs->CrosshairAlpha > 0.45f && RectsIntersect(txtRect, f.HoverCardRect)) return;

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

        const f64 rsiVal = SampleInspectRsi14(f);
        const SChar* modeLbl = ChartModeFullName(vs->ActiveMode, vs->UseChinese);
        SChar strip[256];
        if (vs->UseChinese)
        {
            SStr_Format(strip, S("[%s]  开 %s  高 %s  低 %s  收 %s (%s%.2f%%)  量 %s  //  RSI %.1f"), modeLbl, oStr, hStr, lStr, cStr,
                        iChgPct >= 0.0 ? S("+") : S(""), iChgPct, vBarStr, rsiVal);
        }
        else
        {
            SStr_Format(strip, S("[%s]  O %s  H %s  L %s  C %s (%s%.2f%%)  V %s  //  RSI %.1f"), modeLbl, oStr, hStr, lStr, cStr,
                        iChgPct >= 0.0 ? S("+") : S(""), iChgPct, vBarStr, rsiVal);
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
                SStr_Format(strip, S("[%s]  收 %s (%s%.2f%%)  量 %s"), shortMode, cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct, vBarStr);
            }
            else
            {
                SStr_Format(strip, S("[%s]  C %s (%s%.2f%%)  V %s"), shortMode, cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct, vBarStr);
            }
            sStrip = FrameText(strip);
        }

        if (stripRight > stripLeft)
        {
            const Rect32 stripRect = {stripLeft, f.Box.Top + 3, stripRight, f.Box.Top + f.TopInfoH - 1};
            Renderer::PushClipRect(stripRect);
            Renderer::DrawString(sStrip, stripRect, dispC >= dispO ? Endfield::PositiveText() : Endfield::NegativeText(), stripSpec,
                                 Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            Renderer::PopClipRect();
        }

        const Rect32 badgeRect = {badgeLeft, f.Box.Top + 3, badgeRight, f.Box.Top + f.TopInfoH - 1};
        Renderer::PushClipRect(badgeRect);
        Renderer::DrawString(sBadge, badgeRect, Endfield::SteelText(), badgeSpec, Renderer::TextAlign::MiddleRight,
                             Renderer::TextOverflow::Hidden);
        Renderer::PopClipRect();
    }
} // namespace Trade::Charts::Internal
