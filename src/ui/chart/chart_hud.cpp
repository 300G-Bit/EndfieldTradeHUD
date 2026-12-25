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
        const Color chCol = f.Dark ? Color(220, 228, 224, 96) : Color(20, 24, 22, 112);

        // Fine high-density micro-grid crosshair rules (3px dash / 2px gap)
        Renderer::PushClipRect(f.FullPlot);
        {
            const i32 cx = (i32)roundf(vs->AnimCrossX);
            if (cx >= f.FullPlot.Left && cx <= f.FullPlot.Right) DrawDashedVertRule(cx, f.FullPlot.Top, f.FullPlot.Bottom, chCol, 3, 2);
            if (vs->AnimCrossY >= (f32)f.FullPlot.Top && vs->AnimCrossY <= (f32)f.FullPlot.Bottom)
                DrawDashedHorizRule(f.FullPlot.Left, f.FullPlot.Right, (i32)roundf(vs->AnimCrossY), chCol, 3, 2);
        }
        Renderer::PopClipRect();

        Renderer::PushClipRect(f.PricePlot);
        {
            bool dotBull = f.Bars[f.InspectIdx].Close >= f.Bars[f.InspectIdx].Open;
            if (vs->ActiveMode == ChartMode::Baseline)
                dotBull = f.Bars[f.InspectIdx].Close >= f.BaselinePx;
            else if (vs->ActiveMode == ChartMode::HeikinAshi)
                dotBull = f.Ind->HaClose[f.InspectIdx] >= f.Ind->HaOpen[f.InspectIdx];

            const Color dotCol = (vs->ActiveMode == ChartMode::SmoothArea) ? WellAccentText(f.Dark) : (dotBull ? f.BullCol : f.BearCol);

            Renderer::FillEllipse(vs->AnimDotX, vs->AnimDotY, 3.8f, 3.8f, Obsidian::Tokens::NearBlack);
            Renderer::DrawEllipse(vs->AnimDotX, vs->AnimDotY, 3.9f, 3.9f, dotCol, 1.6f);
        }
        Renderer::PopClipRect();

        // Closed-Seam 45-deg BL-Chamfered Hover Price Pill (#181A19 + #15CEDE Telemetry Cyan)
        if (f.HasHoverPriceBadge)
        {
            const i32 hy = ClampI32(f.HoverBadgeY, f.PricePlot.Top + 9, f.PricePlot.Bottom - 9);
            const f64 hoverPx = f.MaxPx - (((f64)(vs->AnimCrossY - (f32)f.PricePlot.Top)) / (f64)MaxI32(1, f.PriceH)) * f.SpanPx;
            SChar hTxt[32];
            FormatPrice(hTxt, 32, hoverPx, spec.TickSize);
            const Rect32 hRect = {f.PricePlot.Right + 2, hy - 8, f.Box.Right - 3, hy + 8};
            Obsidian::DrawClosedChamferTag(hRect, 4.5f, 1, Obsidian::Tokens::ObsidianBezel, Obsidian::Tokens::Cyan);
            Renderer::DrawString(FrameText(hTxt), hRect, Obsidian::Tokens::Cyan,
                                 TabularFont(Obsidian::MonoFontFamily(), 10, Renderer::FontStyle_Bold), Renderer::TextAlign::Center,
                                 Renderer::TextOverflow::Hidden);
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

            const Color cTop = f.Dark ? Color(0x181B1A) : Color(0xF3F4F3);
            const Color cBot = f.Dark ? Color(0x121514) : Color(0xE8EAEA);
            const Color cBorder = f.Dark ? Color(0x363C39) : Color(0xAEB4B2);
            Obsidian::DrawChamferPlate(cardR, cTop, cBot, cBorder, 8.0f, true);

            const bool hBull = cardC >= cardO;
            const Color dirCol = hBull ? f.BullCol : f.BearCol;
            const Color dirTextCol = hBull ? WellPositiveText(f.Dark) : WellNegativeText(f.Dark);
            const Color bodyTextCol = f.Dark ? Obsidian::Tokens::DarkText : Obsidian::Tokens::LightText;
            Renderer::FillRect({cardR.Left, cardR.Top + 1, cardR.Left + 3, cardR.Bottom - 1}, dirCol);

            const Font::Family hudFont = vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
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

            Renderer::DrawString(FrameText(tsStr), {cardR.Left + 8, cardR.Top + 4, cardR.Right - 64, cardR.Top + 18}, f.AxisTextCol,
                                 TabularFont(Obsidian::MonoFontFamily(), 10), Renderer::TextAlign::MiddleLeft);
            Renderer::DrawString(FrameText(chgStr), {cardR.Right - 72, cardR.Top + 4, cardR.Right - 8, cardR.Top + 18}, dirTextCol,
                                 TabularFont(Obsidian::MonoFontFamily(), 10, Renderer::FontStyle_Bold), Renderer::TextAlign::MiddleRight,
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

            const u16 hcSz = vs->UseChinese ? 11 : 10;
            Renderer::DrawString(FrameText(rowOh), {cardR.Left + 8, cardR.Top + 19, cardR.Right - 6, cardR.Top + 33}, bodyTextCol,
                                 TabularFont(hudFont, hcSz), Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowLc), {cardR.Left + 8, cardR.Top + 33, cardR.Right - 6, cardR.Top + 47}, dirTextCol,
                                 TabularFont(hudFont, hcSz, Renderer::FontStyle_Bold), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowVr), {cardR.Left + 8, cardR.Top + 47, cardR.Right - 6, cardR.Top + 61}, f.AxisTextCol,
                                 TabularFont(hudFont, hcSz), Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowEm), {cardR.Left + 8, cardR.Top + 61, cardR.Right - 6, cardR.Top + 74},
                                 WellAccentText(f.Dark), TabularFont(Obsidian::MonoFontFamily(), 10), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Ellipsis);
            Renderer::DrawString(FrameText(rowBl), {cardR.Left + 8, cardR.Top + 74, cardR.Right - 6, cardR.Top + 88}, WellCyanText(f.Dark),
                                 TabularFont(hudFont, hcSz), Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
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

        auto barHigh = [&](u32 i) -> f64 { return useHa ? f.Ind->HaHigh[i] : (useCloseOnly ? f.Bars[i].Close : f.Bars[i].High); };
        auto barLow = [&](u32 i) -> f64 { return useHa ? f.Ind->HaLow[i] : (useCloseOnly ? f.Bars[i].Close : f.Bars[i].Low); };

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

        const Renderer::FontSpec lblFont = TabularFont(Obsidian::MonoFontFamily(), 10, Renderer::FontStyle_Bold);
        const Color inkCol = f.Dark ? Obsidian::Tokens::DarkTitle : Obsidian::Tokens::LightTitle;
        const Color leaderCol = f.Dark ? Color(240, 242, 240, 175) : Color(18, 20, 18, 175);
        const Color pillBg = f.BgCol.WithOpacity(0.88f);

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
            bool goRight = (spaceRight >= armX + (f32)txtW + 4.0f) || (spaceRight >= spaceLeft);

            const f32 clampedY = ClampF32(y, (f32)f.PricePlot.Top + 2.0f, (f32)f.PricePlot.Bottom - 2.0f);
            f32 elbowY = ClampF32(y + armY, (f32)(f.PricePlot.Top + 7), (f32)(f.PricePlot.Bottom - 7));
            const i32 minTop = f.PricePlot.Top + 2;
            const i32 maxTop = MaxI32(minTop, f.PricePlot.Bottom - txtH - 2);

            auto makeCalloutLayout = [&](bool dirRight, f32 targetCenterY, f32* outTipX, Rect32* outRect)
            {
                const f32 tX = dirRight ? MinF32((f32)f.PricePlot.Right - 2.0f, x + armX) : MaxF32((f32)f.PricePlot.Left + 2.0f, x - armX);
                i32 rL = dirRight ? ((i32)roundf(tX) + 2) : ((i32)roundf(tX) - txtW - 2);
                rL = ClampI32(rL, f.PricePlot.Left + 2, MaxI32(f.PricePlot.Left + 2, f.PricePlot.Right - txtW - 2));
                const i32 rT = ClampI32((i32)roundf(targetCenterY) - txtH / 2, minTop, maxTop);
                *outTipX = tX;
                *outRect = {rL, rT, rL + txtW, rT + txtH};
            };

            f32 tipX = 0.0f;
            Rect32 txtRect = {};
            makeCalloutLayout(goRight, elbowY, &tipX, &txtRect);

            if (f.HasHoverCard && RectsIntersect(txtRect, f.HoverCardRect))
            {
                f32 altTipX = 0.0f;
                Rect32 altRect = {};
                makeCalloutLayout(!goRight, elbowY, &altTipX, &altRect);
                if (!RectsIntersect(altRect, f.HoverCardRect))
                {
                    goRight = !goRight;
                    tipX = altTipX;
                    txtRect = altRect;
                }
                else
                {
                    const i32 belowTop = f.HoverCardRect.Bottom + 3;
                    const i32 aboveTop = f.HoverCardRect.Top - txtH - 3;
                    i32 nudgedTop = txtRect.Top;
                    if (belowTop <= maxTop)
                        nudgedTop = belowTop;
                    else if (aboveTop >= minTop)
                        nudgedTop = aboveTop;
                    txtRect.Top = nudgedTop;
                    txtRect.Bottom = nudgedTop + txtH;
                    elbowY = (f32)(nudgedTop + txtH / 2);
                }
            }

            Renderer::FillEllipse(x, clampedY, 2.0f, 2.0f, inkCol);

            Renderer::PathBuilder pb(UI::GetArena(), 3);
            pb.MoveTo(x, clampedY).LineTo(x, elbowY).LineTo(tipX, elbowY);
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Stroke(leaderCol, 1.0f));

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

        // Single-line 18px recessed #0D0F0E micro-readout strip along top of chart well (+overlay & momentum telemetry)
        Renderer::FillRect({f.Box.Left + 1, f.Box.Top + 1, f.Box.Right - 1, f.Box.Top + f.TopInfoH}, Obsidian::Tokens::TapeWellDark);
        Renderer::FillRect({f.Box.Left + 1, f.Box.Top + f.TopInfoH - 1, f.Box.Right - 1, f.Box.Top + f.TopInfoH}, Color(0x222725));

        SChar oStr[24], hStr[24], lStr[24], cStr[24], vBarStr[24];
        FormatPrice(oStr, 24, dispO, spec.TickSize);
        FormatPrice(hStr, 24, dispH, spec.TickSize);
        FormatPrice(lStr, 24, dispL, spec.TickSize);
        FormatPrice(cStr, 24, dispC, spec.TickSize);
        FormatCompactVolume(vBarStr, 24, ib.Volume);

        SChar winBadge[56];
        if (vs->PanBars > 0)
        {
            if (vs->UseChinese)
                SStr_Format(winBadge, S("%u/%u根 // -%d"), vs->VisibleBars, f.TotalBars, vs->PanBars);
            else
                SStr_Format(winBadge, S("%u/%uB // -%d"), vs->VisibleBars, f.TotalBars, vs->PanBars);
        }
        else
        {
            if (vs->UseChinese)
                SStr_Format(winBadge, S("%u/%u根 // 实时"), vs->VisibleBars, f.TotalBars);
            else
                SStr_Format(winBadge, S("%u/%uB // LIVE"), vs->VisibleBars, f.TotalBars);
        }

        const Font::Family stripFont = vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
        const Renderer::FontSpec stripSpec = TabularFont(stripFont, vs->UseChinese ? 11 : 10);
        const Renderer::FontSpec ovSpec = TabularFont(Obsidian::MonoFontFamily(), 10);
        const Renderer::FontSpec badgeSpec = TabularFont(stripFont, vs->UseChinese ? 11 : 10);

        const SString sBadge = FrameText(winBadge);
        const i32 badgeW = (i32)Renderer::MeasureString(sBadge, badgeSpec).Width + 8;
        const i32 badgeRight = f.Box.Right - 6;
        const i32 badgeLeft = MaxI32(f.FullPlot.Left + 80, badgeRight - badgeW);

        const i32 stripLeft = f.FullPlot.Left + 2;
        const i32 availRight = badgeLeft - 8;
        const i32 totalAvailW = MaxI32(20, availRight - stripLeft);

        ColoredTextBuf ovBuf = {};
        BuildOverlayReadoutSpans(f, &ovBuf);

        ChartRuntimeState& rt = RuntimeState();
        if (fabsf(spec.MomentumBps) >= 0.14f || spec.TradeRateTps >= 0.35f)
        {
            if (!rt.TopStripHasMom)
                rt.TopStripMomBull = (spec.MomentumBps > 0.02f) || (fabsf(spec.MomentumBps) <= 0.02f && spec.LastTickDir >= 0);
            rt.TopStripHasMom = true;
        }
        else if (fabsf(spec.MomentumBps) < 0.04f && spec.TradeRateTps < 0.12f)
        {
            rt.TopStripHasMom = false;
        }
        if (spec.MomentumBps >= 0.06f)
            rt.TopStripMomBull = true;
        else if (spec.MomentumBps <= -0.06f)
            rt.TopStripMomBull = false;

        const SChar* shortMode = ChartModeShortName(vs->ActiveMode, vs->UseChinese);
        const Color barDirCol = dispC >= dispO ? Obsidian::Tokens::Green : Obsidian::Tokens::RedTextDark;
        const bool hasMom = rt.TopStripHasMom;
        const Color momCol = rt.TopStripMomBull ? Obsidian::Tokens::Green : Obsidian::Tokens::Red;
        const bool useCompactStrip = (totalAvailW < (ovBuf.Len > 0 ? 640 : 440));

        ColoredTextBuf leftBuf = {};
        SChar tagSeg[48], ohlSeg[96], cSeg[64], vSeg[36], momSeg[48];
        if (vs->UseChinese)
        {
            SStr_Format(ohlSeg, S("开%s 高%s 低%s "), oStr, hStr, lStr);
            SStr_Format(cSeg, S("收%s (%s%.2f%%)"), cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct);
            SStr_Format(vSeg, S(" 量%s"), vBarStr);
        }
        else
        {
            SStr_Format(ohlSeg, S("O %s H %s L %s "), oStr, hStr, lStr);
            SStr_Format(cSeg, S("C %s (%s%.2f%%)"), cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct);
            SStr_Format(vSeg, S(" V %s"), vBarStr);
        }

        if (useCompactStrip)
        {
            SStr_Format(tagSeg, S("[#%u %s] "), f.InspectIdx, shortMode);
            leftBuf.Append(tagSeg, Color(0x8E9591));
            leftBuf.Append(cSeg, barDirCol, true);
            leftBuf.Append(vSeg, Color(0x98A09C));
            if (hasMom)
            {
                SStr_Format(momSeg, S("MOM %s%.1fbps·%.1f/s"), spec.MomentumBps >= 0.0f ? S("+") : S(""), (f64)spec.MomentumBps,
                            (f64)spec.TradeRateTps);
                leftBuf.Append(S(" │ "), Color(0x4E5652));
                leftBuf.Append(momSeg, momCol, true);
            }
        }
        else
        {
            SStr_Format(tagSeg, S("[BAR #%u · %s] "), f.InspectIdx, shortMode);
            leftBuf.Append(tagSeg, Color(0x8E9591));
            leftBuf.Append(ohlSeg, Color(0xC8CEC9));
            leftBuf.Append(cSeg, barDirCol, true);
            leftBuf.Append(vSeg, Color(0x98A09C));
            if (hasMom)
            {
                SStr_Format(momSeg, S("MOM %s%.1fbps · %.1f/s"), spec.MomentumBps >= 0.0f ? S("+") : S(""), (f64)spec.MomentumBps,
                            (f64)spec.TradeRateTps);
                leftBuf.Append(S("  │  "), Color(0x4E5652));
                leftBuf.Append(momSeg, momCol, true);
            }
        }

        const i32 leftTextW = (i32)Renderer::MeasureString(FrameText(leftBuf.Chars), stripSpec).Width;
        const i32 rowTop = f.Box.Top + 1;
        const i32 rowBot = f.Box.Top + f.TopInfoH - 1;
        const i32 leftDrawRight = MinI32(availRight, stripLeft + leftTextW + 4);
        if (leftDrawRight > stripLeft)
        {
            const Rect32 stripRect = {stripLeft, rowTop, leftDrawRight, rowBot};
            Renderer::PushClipRect(stripRect);
            DrawColoredSpans(leftBuf, stripRect, Color(0xC8CEC9), stripSpec, Renderer::TextAlign::MiddleLeft,
                             Renderer::TextOverflow::Ellipsis);
            Renderer::PopClipRect();
        }

        if (ovBuf.Len > 0)
        {
            const i32 minOvAnchor = stripLeft + (useCompactStrip ? 248 : 420);
            const i32 ovLeft = MaxI32(minOvAnchor, leftDrawRight + 10);
            if (availRight - ovLeft >= 64)
            {
                const Rect32 ovRect = {ovLeft, rowTop, availRight, rowBot};
                Renderer::PushClipRect(ovRect);
                DrawColoredSpans(ovBuf, ovRect, Color(0x9AA29E), ovSpec, Renderer::TextAlign::MiddleRight,
                                 Renderer::TextOverflow::Ellipsis);
                Renderer::PopClipRect();
            }
        }

        const Rect32 badgeRect = {badgeLeft, rowTop, badgeRight, rowBot};
        Renderer::PushClipRect(badgeRect);
        Renderer::DrawString(sBadge, badgeRect, Obsidian::Tokens::Yellow, badgeSpec, Renderer::TextAlign::MiddleRight,
                             Renderer::TextOverflow::Hidden);
        Renderer::PopClipRect();
    }

    void DrawBollingerOverlay(const ChartPlotFrame& f, const f32* dxs, u32 dCount)
    {
        if (!f.Vs->ShowBollinger || dCount < 2) return;

        f32* byUp = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* byMid = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* byLo = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* tUp = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* tMid = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* tLo = SArena_PushArray<f32>(f.Scratch, dCount);

        for (u32 k = 0; k < dCount; k++)
        {
            const u32 idx = f.DrawStart + k;
            byUp[k] = PriceToY(f, f.Ind->BollUpper[idx]);
            byMid[k] = PriceToY(f, f.Ind->BollMid[idx]);
            byLo[k] = PriceToY(f, f.Ind->BollLower[idx]);
        }
        ComputeMonotoneTangents(f.Scratch, dxs, byUp, dCount, tUp);
        ComputeMonotoneTangents(f.Scratch, dxs, byMid, dCount, tMid);
        ComputeMonotoneTangents(f.Scratch, dxs, byLo, dCount, tLo);

        Renderer::PathBuilder pbBand(UI::GetArena(), dCount * 4 + 8);
        AppendMonotoneCubicForward(pbBand, dxs, byUp, tUp, dCount, true);
        AppendMonotoneCubicReverse(pbBand, dxs, byLo, tLo, dCount);
        pbBand.Close();

        Renderer::PathBuilder pbUp(UI::GetArena(), dCount * 2 + 4);
        Renderer::PathBuilder pbMid(UI::GetArena(), dCount * 2 + 4);
        Renderer::PathBuilder pbLo(UI::GetArena(), dCount * 2 + 4);
        AppendMonotoneCubicForward(pbUp, dxs, byUp, tUp, dCount, true);
        AppendMonotoneCubicForward(pbMid, dxs, byMid, tMid, dCount, true);
        AppendMonotoneCubicForward(pbLo, dxs, byLo, tLo, dCount, true);

        const Color bollEdge = WellCyanText(f.Dark);
        const Color bollMid = WellWarningText(f.Dark);
        Renderer::DrawPath(pbBand.View(), Renderer::PathStyle{}.Fill(bollEdge.WithOpacity(0.07f)));
        Renderer::DrawPath(pbUp.View(),
                           Renderer::PathStyle{}.Stroke(bollEdge.WithOpacity(0.66f), 1.15f).Join(Renderer::PathStrokeJoin::Round));
        Renderer::DrawPath(pbLo.View(),
                           Renderer::PathStyle{}.Stroke(bollEdge.WithOpacity(0.66f), 1.15f).Join(Renderer::PathStrokeJoin::Round));
        Renderer::DrawPath(pbMid.View(),
                           Renderer::PathStyle{}.Stroke(bollMid.WithOpacity(0.58f), 1.05f).Join(Renderer::PathStrokeJoin::Round));
    }

    void DrawMainIndicatorOverlays(const ChartPlotFrame& f, const f32* dxs, u32 dCount)
    {
        if (f.Vs->ShowEma && dCount >= 2)
        {
            f32* ey9 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* ey21 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* ey55 = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = f.DrawStart + k;
                ey9[k] = PriceToY(f, f.Ind->Ema9[idx]);
                ey21[k] = PriceToY(f, f.Ind->Ema21[idx]);
                ey55[k] = PriceToY(f, f.Ind->Ema55[idx]);
            }
            DrawSmoothSeriesLine(f.Scratch, dxs, ey55, dCount, WellWarningText(f.Dark).WithOpacity(0.84f), 1.20f);
            DrawSmoothSeriesLine(f.Scratch, dxs, ey21, dCount, WellCyanText(f.Dark), 1.30f);
            DrawSmoothSeriesLine(f.Scratch, dxs, ey9, dCount, WellAccentText(f.Dark), 1.45f);
        }

        if (f.Vs->ShowMa && dCount >= 2)
        {
            f32* my20 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* my60 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* my120 = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = f.DrawStart + k;
                my20[k] = PriceToY(f, f.Ind->Ma20[idx]);
                my60[k] = PriceToY(f, f.Ind->Ma60[idx]);
                my120[k] = PriceToY(f, f.Ind->Ma120[idx]);
            }
            DrawSmoothSeriesLine(f.Scratch, dxs, my120, dCount, f.Dark ? Color(0xC57BFF) : Color(0x7B35B8), 1.25f);
            DrawSmoothSeriesLine(f.Scratch, dxs, my60, dCount, WellMintText(f.Dark), 1.25f);
            DrawSmoothSeriesLine(f.Scratch, dxs, my20, dCount, f.Dark ? Color(0xF6C844) : Color(0x886A00), 1.25f);
        }

        if (f.Vs->ShowVwap && dCount >= 2)
        {
            f32* vy = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
                vy[k] = PriceToY(f, f.Ind->Vwap[f.DrawStart + k]);
            DrawSmoothSeriesLine(f.Scratch, dxs, vy, dCount, WellMintText(f.Dark).WithOpacity(0.92f), 1.35f);
        }

        if (f.Vs->ShowSar && dCount >= 1)
        {
            const f32 dotR = ClampF32(f.StepX * 0.16f, 1.3f, 2.7f);
            for (u32 k = 0; k < dCount; k++)
            {
                if (!IsBarGlyphIntact(dxs[k], dotR + 0.5f, f.PricePlot.Left, f.PricePlot.Right)) continue;
                const u32 idx = f.DrawStart + k;
                const f32 sy = PriceToY(f, f.Ind->SarVal[idx]);
                const Color sCol = f.Ind->SarBull[idx] != 0 ? f.BullCol : f.BearCol;
                Renderer::FillEllipse(dxs[k], sy, dotR, dotR, sCol.WithOpacity(0.88f));
            }
        }
    }

    void BuildOverlayReadoutSpans(const ChartPlotFrame& f, ColoredTextBuf* outBuf)
    {
        if (!outBuf) return;
        *outBuf = {};
        if (!f.HasOverlayStrip) return;

        constexpr bool kDarkBar = true;
        auto beginGroup = [&]()
        {
            if (outBuf->Len > 0) outBuf->Append(S("  │  "), Color(0x4E5652));
        };

        if (f.Vs->ShowEma)
        {
            beginGroup();
            SChar a[24], b[24], c[24], s9[28], s21[28], s55[28];
            FormatPrice(a, 24, f.Ind->Ema9[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(b, 24, f.Ind->Ema21[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(c, 24, f.Ind->Ema55[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(s9, S("EMA9 %s"), a);
            SStr_Format(s21, S("21 %s"), b);
            SStr_Format(s55, S("55 %s"), c);
            outBuf->Append(s9, WellAccentText(kDarkBar), true);
            outBuf->Append(S("/"));
            outBuf->Append(s21, WellCyanText(kDarkBar), true);
            outBuf->Append(S("/"));
            outBuf->Append(s55, WellWarningText(kDarkBar));
        }
        if (f.Vs->ShowMa)
        {
            beginGroup();
            SChar a[24], b[24], c[24], s20[28], s60[28], s120[32];
            FormatPrice(a, 24, f.Ind->Ma20[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(b, 24, f.Ind->Ma60[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(c, 24, f.Ind->Ma120[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(s20, S("MA20 %s"), a);
            SStr_Format(s60, S("60 %s"), b);
            SStr_Format(s120, S("120 %s"), c);
            outBuf->Append(s20, Color(0xF6C844));
            outBuf->Append(S("/"));
            outBuf->Append(s60, WellMintText(kDarkBar));
            outBuf->Append(S("/"));
            outBuf->Append(s120, Color(0xC57BFF));
        }
        if (f.Vs->ShowBollinger)
        {
            beginGroup();
            SChar m[20], u[20], l[20], sMid[28], sBand[52];
            FormatPrice(m, 20, f.Ind->BollMid[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(u, 20, f.Ind->BollUpper[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(l, 20, f.Ind->BollLower[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(sMid, S("BOLL %s"), m);
            SStr_Format(sBand, S("[%s..%s]"), l, u);
            outBuf->Append(sMid, WellWarningText(kDarkBar));
            outBuf->Append(S(" "));
            outBuf->Append(sBand, WellCyanText(kDarkBar));
        }
        if (f.Vs->ShowVwap)
        {
            beginGroup();
            SChar v[20], seg[36];
            FormatPrice(v, 20, f.Ind->Vwap[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(seg, S("VWAP %s"), v);
            outBuf->Append(seg, WellMintText(kDarkBar), true);
        }
        if (f.Vs->ShowSar)
        {
            beginGroup();
            SChar s[20], seg[36];
            FormatPrice(s, 20, f.Ind->SarVal[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(seg, S("SAR %s"), s);
            outBuf->Append(seg, f.Ind->SarBull[f.InspectIdx] != 0 ? WellPositiveText(kDarkBar) : WellNegativeText(kDarkBar));
        }
    }

    void DrawOverlayReadoutStrip(const ChartPlotFrame& f)
    {
        if (!f.HistoryLoading)
        {
            if (f.Eng->CandleHistoryExhausted[f.InstIdx] && f.VisStart == 0 && f.TotalBars > 0)
            {
                SChar endTxt[48];
                if (f.Vs->UseChinese)
                    SStr_Format(endTxt, S(" ◄ 历史起点 · %u 根 "), f.TotalBars);
                else
                    SStr_Format(endTxt, S(" ◄ HIST START · %u BARS "), f.TotalBars);
                const Font::Family lFont = f.Vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
                const SString sEnd = FrameText(endTxt);
                const Renderer::FontSpec endSpec = TabularFont(lFont, f.Vs->UseChinese ? 11 : 10);
                const Size16 esz = Renderer::MeasureString(sEnd, endSpec);
                const i32 topY = f.PricePlot.Top + 4;
                const Rect32 eRect = {f.PricePlot.Left + 6, topY, f.PricePlot.Left + 12 + (i32)esz.Width, topY + 17};
                Obsidian::DrawClosedChamferTag(eRect, 4.0f, 0, Obsidian::Tokens::ObsidianBezel, Color(0x363C39));
                Renderer::DrawString(sEnd, eRect, f.AxisTextCol, endSpec, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            }
            return;
        }

        const SChar* loadTxt = f.Vs->UseChinese ? S(" ◄ 加载历史K线... ") : S(" ◄ LOADING HISTORY... ");
        const Font::Family lFont = f.Vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
        const SString sLoad = FrameText(loadTxt);
        const Renderer::FontSpec loadFontSpec = TabularFont(lFont, f.Vs->UseChinese ? 11 : 10, Renderer::FontStyle_Bold);
        const Size16 lsz = Renderer::MeasureString(sLoad, loadFontSpec);
        const i32 topY = f.PricePlot.Top + 4;
        const Rect32 lRect = {f.PricePlot.Left + 6, topY, f.PricePlot.Left + 12 + (i32)lsz.Width, topY + 17};
        Obsidian::DrawClosedChamferTag(lRect, 4.0f, 0, Obsidian::Tokens::ObsidianBezel, Obsidian::Tokens::Cyan);
        Renderer::FillRect({lRect.Left, lRect.Top, lRect.Left + 2, lRect.Bottom}, Obsidian::Tokens::Cyan);
        Renderer::DrawString(sLoad, lRect, Obsidian::Tokens::Cyan, loadFontSpec, Renderer::TextAlign::Center,
                             Renderer::TextOverflow::Hidden);
    }
} // namespace Trade::Charts::Internal
