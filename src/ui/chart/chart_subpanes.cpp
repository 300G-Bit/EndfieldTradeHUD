#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    u32 LayoutSubPanes(const ViewState* vs, Rect32 fullPlot, i32* outPriceH, SubPaneLayout outPanes[5])
    {
        const i32 fullPlotH = fullPlot.Bottom - fullPlot.Top;
        SubPaneKind reqPanes[5] = {};
        u32 reqCount = 0;
        if (!vs->ChartMaximized)
        {
            if (vs->SubVol) reqPanes[reqCount++] = SubPaneKind::Vol;
            if (vs->SubMacd) reqPanes[reqCount++] = SubPaneKind::Macd;
            if (vs->SubRsi) reqPanes[reqCount++] = SubPaneKind::Rsi;
            if (vs->SubKdj) reqPanes[reqCount++] = SubPaneKind::Kdj;
            if (vs->SubAtr) reqPanes[reqCount++] = SubPaneKind::Atr;
        }

        i32 priceH = fullPlotH;
        u32 subCount = 0;
        if (reqCount > 0)
        {
            const i32 minPaneH = 34;
            const i32 minMainH = fullPlotH >= 232 ? 164 : MaxI32(84, (fullPlotH * 54) / 100);
            const i32 maxSubTotal = MaxI32(0, fullPlotH - minMainH);
            const i32 fitCount = maxSubTotal >= 36 ? MinI32((i32)reqCount, maxSubTotal / 36) : 0;
            if (fitCount > 0)
            {
                subCount = (u32)fitCount;
                i32 baseSubPct = 24;
                if (subCount == 2)
                    baseSubPct = 34;
                else if (subCount == 3)
                    baseSubPct = 40;
                else if (subCount >= 4)
                    baseSubPct = 46;

                f32 paneW[5] = {};
                f32 sumW = 0.0f;
                for (u32 s = 0; s < subCount; s++)
                {
                    const u8 kindIdx = (u8)reqPanes[s];
                    const f32 rawW = kindIdx < 5u ? vs->SubPaneWeights[kindIdx] : 1.0f;
                    paneW[s] = ClampF32(rawW > 0.05f ? rawW : 1.0f, 0.35f, 3.0f);
                    sumW += paneW[s];
                }
                const f32 avgW = sumW / (f32)subCount;
                const f32 desiredSubPct = (f32)baseSubPct * avgW;
                const i32 minSubTotal = (i32)subCount * minPaneH;
                const i32 totalSubH = ClampI32((i32)roundf((f32)fullPlotH * (desiredSubPct * 0.01f)), minSubTotal, maxSubTotal);
                priceH = fullPlotH - totalSubH;

                const i32 extraTotal = MaxI32(0, totalSubH - minSubTotal);
                f32 cumW = 0.0f;
                i32 curY = fullPlot.Top + priceH;
                for (u32 s = 0; s < subCount; s++)
                {
                    const i32 prevExtra = (i32)roundf((f32)extraTotal * (cumW / MaxF32(0.01f, sumW)));
                    cumW += paneW[s];
                    const i32 nextExtra = (s + 1u == subCount) ? extraTotal : (i32)roundf((f32)extraTotal * (cumW / MaxF32(0.01f, sumW)));
                    const i32 paneH = minPaneH + MaxI32(0, nextExtra - prevExtra);
                    outPanes[s] = {reqPanes[s], {fullPlot.Left, curY, fullPlot.Right, curY + paneH}};
                    curY += paneH;
                }
            }
        }

        if (outPriceH) *outPriceH = priceH;
        return subCount;
    }

    void RenderSubChartPane(const ChartPlotFrame& f, const SubPaneLayout& pane, bool hoverInPane)
    {
        const Rect32 pr = pane.Bounds;
        const i32 ph = pr.Bottom - pr.Top;
        if (ph < 28 || pr.Right <= pr.Left || f.DrawEnd <= f.DrawStart) return;

        const CandleBar* bars = f.Bars;
        const IndicatorBank& ind = *f.Ind;
        const InstrumentSpec& spec = *f.Spec;
        const bool zh = f.Vs->UseChinese;
        const f32 hoverCrossY = f.Vs->AnimCrossY;
        const f32 hoverAlpha = f.Vs->CrosshairAlpha;

        const ChartRuntimeState& rt = RuntimeState();
        const SubPaneSplitterState& spState = rt.Splitters;
        const Point32 mouse = UI::GetMousePosition();
        const i32 headerH = 14;
        const i32 bodyTop = pr.Top + headerH;
        const i32 bodyBot = pr.Bottom - 2;
        const i32 bodyH = MaxI32(12, bodyBot - bodyTop);
        const u32 dCount = f.DrawEnd - f.DrawStart;
        const Font::Family hdrFont = zh ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
        const bool showCloseBtn = ((pr.Right - pr.Left) >= 96);
        const Rect32 closeRect = {pr.Right - 17, pr.Top + 2, pr.Right - 3, pr.Top + 14};
        const bool closeHot = showCloseBtn && rt.CanvasMouseOver && PointInRect32(mouse, closeRect);
        const Rect32 hdrRect = {pr.Left + 6, pr.Top + 1, showCloseBtn ? (closeRect.Left - 4) : (pr.Right - 6), pr.Top + headerH + 1};

        // Top pane separator (highlighted when dragging or hovering this splitter)
        const bool splitterDragging =
            (spState.DragIdx >= 0 && (u32)spState.DragIdx < spState.Count && spState.Kinds[spState.DragIdx] == pane.Kind);
        const bool splitterHovered =
            !splitterDragging && spState.DragIdx < 0 && !closeHot &&
            ((spState.HoverIdx >= 0 && (u32)spState.HoverIdx < spState.Count && spState.Kinds[spState.HoverIdx] == pane.Kind) ||
             (rt.CanvasMouseOver && mouse.X >= pr.Left && mouse.X < pr.Right - 20 && abs(mouse.Y - pr.Top) <= 4));
        if (splitterDragging)
        {
            Renderer::FillRect({pr.Left, pr.Top, pr.Right, pr.Top + 2}, Endfield::AccentBorder());
        }
        else if (splitterHovered)
        {
            Renderer::FillRect({pr.Left, pr.Top, pr.Right, pr.Top + 1}, Endfield::AccentBorder().WithOpacity(0.82f));
            const i32 midX = (pr.Left + pr.Right) / 2;
            Renderer::FillRect({MaxI32(pr.Left, midX - 16), pr.Top, MinI32(pr.Right, midX + 16), pr.Top + 2}, Endfield::AccentBorder());
        }
        else
        {
            Renderer::FillRect({pr.Left, pr.Top, pr.Right, pr.Top + 1}, Endfield::RingColor());
        }

        f32* xs = SArena_PushArray<f32>(f.Scratch, dCount);
        for (u32 k = 0; k < dCount; k++)
        {
            const u32 idx = f.DrawStart + k;
            xs[k] = f.BarOriginX + (((f32)idx + 0.5f) - f.StartF) * f.StepX;
        }

        const u32 sStart = f.WholeEnd > f.WholeStart ? f.WholeStart : f.VisStart;
        const u32 sEnd = f.WholeEnd > f.WholeStart ? f.WholeEnd : f.VisEnd;

        f64 paneMin = 0.0;
        f64 paneMax = 1.0;

        Renderer::PushClipRect({pr.Left, pr.Top + 1, pr.Right, pr.Bottom});

        if (pane.Kind == SubPaneKind::Vol)
        {
            f64 maxVol = 1.0;
            for (u32 i = sStart; i < sEnd; i++)
            {
                if (bars[i].Volume > maxVol) maxVol = bars[i].Volume;
                if (ind.VolMa5[i] > maxVol) maxVol = ind.VolMa5[i];
                if (ind.VolMa20[i] > maxVol) maxVol = ind.VolMa20[i];
            }
            paneMin = 0.0;
            paneMax = maxVol * 1.08;

            const f32 vHalfW = ClampF32(f.StepX * 0.32f, 0.8f, 7.5f);
            const f32 vBotF = (f32)bodyBot;
            Renderer::PathBuilder bullVol(UI::GetArena(), dCount * 5 + 4);
            Renderer::PathBuilder bearVol(UI::GetArena(), dCount * 5 + 4);
            f32* yMa5 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* yMa20 = SArena_PushArray<f32>(f.Scratch, dCount);

            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = f.DrawStart + k;
                const f32 cx = f.SubpixelHoriz ? xs[k] : (floorf(xs[k]) + 0.5f);
                if (IsBarGlyphIntact(cx, vHalfW, pr.Left, pr.Right))
                {
                    const bool bull = bars[idx].Close >= bars[idx].Open;
                    const f32 vh = MaxF32(1.5f, (f32)((bars[idx].Volume / paneMax) * (f64)bodyH));
                    Renderer::PathBuilder& pb = bull ? bullVol : bearVol;
                    pb.MoveTo(cx - vHalfW, vBotF - vh)
                        .LineTo(cx + vHalfW, vBotF - vh)
                        .LineTo(cx + vHalfW, vBotF)
                        .LineTo(cx - vHalfW, vBotF)
                        .Close();
                }

                yMa5[k] = vBotF - (f32)((ind.VolMa5[idx] / paneMax) * (f64)bodyH);
                yMa20[k] = vBotF - (f32)((ind.VolMa20[idx] / paneMax) * (f64)bodyH);
            }
            const Color ma5LineCol = f.Dark ? Endfield::Tokens::Yellow : Color(0x9E8600);
            const Color ma20LineCol = Endfield::CyanInk();
            Renderer::DrawPath(bullVol.View(), Renderer::PathStyle{}.Fill(f.BullCol.WithOpacity(0.32f)));
            Renderer::DrawPath(bearVol.View(), Renderer::PathStyle{}.Fill(f.BearCol.WithOpacity(0.32f)));
            DrawSmoothSeriesLine(f.Scratch, xs, yMa20, dCount, ma20LineCol.WithOpacity(0.85f), 1.1f);
            DrawSmoothSeriesLine(f.Scratch, xs, yMa5, dCount, ma5LineCol.WithOpacity(0.90f), 1.15f);

            SChar v0[24], v5[24], v20[24], s5[32], s20[32];
            FormatCompactVolume(v0, 24, bars[f.InspectIdx].Volume);
            FormatCompactVolume(v5, 24, ind.VolMa5[f.InspectIdx]);
            FormatCompactVolume(v20, 24, ind.VolMa20[f.InspectIdx]);
            SStr_Format(s5, S("MA5 %s"), v5);
            SStr_Format(s20, S("MA20 %s"), v20);

            ColoredTextBuf hBuf = {};
            hBuf.Append(zh ? S("成交量 VOL ") : S("VOL "));
            hBuf.Append(v0, bars[f.InspectIdx].Close >= bars[f.InspectIdx].Open ? Endfield::PositiveText() : Endfield::NegativeText(),
                        true);
            hBuf.Append(S("   "));
            hBuf.Append(s5, Endfield::AccentText());
            hBuf.Append(S("   "));
            hBuf.Append(s20, Endfield::CyanText());
            DrawColoredSpans(hBuf, hdrRect, Endfield::SteelText(), TabularFont(hdrFont, 9));
        }
        else if (pane.Kind == SubPaneKind::Macd)
        {
            f64 maxAbs = 1e-8;
            for (u32 i = sStart; i < sEnd; i++)
            {
                maxAbs = MaxF(maxAbs, fabs(ind.MacdDif[i]));
                maxAbs = MaxF(maxAbs, fabs(ind.MacdDea[i]));
                maxAbs = MaxF(maxAbs, fabs(ind.MacdHist[i]));
            }
            paneMax = maxAbs * 1.15;
            paneMin = -paneMax;
            const f64 span = MaxF(1e-9, paneMax - paneMin);
            auto mapM = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            const i32 zeroY = (i32)roundf(mapM(0.0));
            Renderer::FillRect({pr.Left, zeroY, pr.Right, zeroY + 1}, f.GridCol);

            const f32 hHalfW = ClampF32(f.StepX * 0.28f, 0.8f, 6.5f);
            const f32 yZeroF = mapM(0.0);
            Renderer::PathBuilder posStrong(UI::GetArena(), dCount * 5 + 4);
            Renderer::PathBuilder posWeak(UI::GetArena(), dCount * 5 + 4);
            Renderer::PathBuilder negStrong(UI::GetArena(), dCount * 5 + 4);
            Renderer::PathBuilder negWeak(UI::GetArena(), dCount * 5 + 4);
            f32* yDif = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* yDea = SArena_PushArray<f32>(f.Scratch, dCount);

            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = f.DrawStart + k;
                const f32 cx = f.SubpixelHoriz ? xs[k] : (floorf(xs[k]) + 0.5f);
                if (IsBarGlyphIntact(cx, hHalfW, pr.Left, pr.Right))
                {
                    const f64 hv = ind.MacdHist[idx];
                    const f64 prevHv = idx > 0 ? ind.MacdHist[idx - 1] : 0.0;
                    const f32 yh = mapM(hv);
                    const f32 y0 = MinF32(yZeroF, yh);
                    const f32 y1 = MaxF32(yZeroF, yh);
                    const f32 yBotClamp = (y1 - y0 < 1.2f) ? (y0 + 1.2f) : y1;

                    Renderer::PathBuilder* targetPb = nullptr;
                    if (hv >= 0.0)
                        targetPb = (hv >= prevHv) ? &posStrong : &posWeak;
                    else
                        targetPb = (hv <= prevHv) ? &negStrong : &negWeak;

                    targetPb->MoveTo(cx - hHalfW, y0)
                        .LineTo(cx + hHalfW, y0)
                        .LineTo(cx + hHalfW, yBotClamp)
                        .LineTo(cx - hHalfW, yBotClamp)
                        .Close();
                }

                yDif[k] = mapM(ind.MacdDif[idx]);
                yDea[k] = mapM(ind.MacdDea[idx]);
            }

            const Color difLineCol = f.Dark ? Endfield::Tokens::Yellow : Color(0x9E8600);
            const Color deaLineCol = Endfield::CyanInk();
            Renderer::DrawPath(posStrong.View(), Renderer::PathStyle{}.Fill(f.BullCol.WithOpacity(0.68f)));
            Renderer::DrawPath(posWeak.View(), Renderer::PathStyle{}.Fill(f.BullCol.WithOpacity(0.36f)));
            Renderer::DrawPath(negStrong.View(), Renderer::PathStyle{}.Fill(f.BearCol.WithOpacity(0.68f)));
            Renderer::DrawPath(negWeak.View(), Renderer::PathStyle{}.Fill(f.BearCol.WithOpacity(0.36f)));
            DrawSmoothSeriesLine(f.Scratch, xs, yDea, dCount, deaLineCol, 1.15f);
            DrawSmoothSeriesLine(f.Scratch, xs, yDif, dCount, difLineCol, 1.25f);

            SChar dS[24], eS[24], mS[24], sDif[32], sDea[32], sHist[32];
            FormatPrice(dS, 24, ind.MacdDif[f.InspectIdx], spec.TickSize);
            FormatPrice(eS, 24, ind.MacdDea[f.InspectIdx], spec.TickSize);
            FormatPrice(mS, 24, ind.MacdHist[f.InspectIdx], spec.TickSize);
            SStr_Format(sDif, S("DIF %s"), dS);
            SStr_Format(sDea, S("DEA %s"), eS);
            SStr_Format(sHist, S("HIST %s"), mS);

            ColoredTextBuf hBuf = {};
            hBuf.Append(S("MACD(12,26,9)   "));
            hBuf.Append(sDif, Endfield::AccentText());
            hBuf.Append(S("   "));
            hBuf.Append(sDea, Endfield::CyanText());
            hBuf.Append(S("   "));
            hBuf.Append(sHist, ind.MacdHist[f.InspectIdx] >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText());
            DrawColoredSpans(hBuf, hdrRect, Endfield::SteelText(), TabularFont(Endfield::MonoFontFamily(), 9));
        }
        else if (pane.Kind == SubPaneKind::Rsi)
        {
            paneMin = 0.0;
            paneMax = 100.0;
            auto mapR = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)(val * 0.01)); };
            const i32 y70 = (i32)roundf(mapR(70.0));
            const i32 y30 = (i32)roundf(mapR(30.0));
            Renderer::FillRect({pr.Left, y70, pr.Right, y30}, Endfield::CyanInk().WithOpacity(0.05f));
            DrawDashedHorizRule(pr.Left, pr.Right, y70, f.GridCol, 5, 4);
            DrawDashedHorizRule(pr.Left, pr.Right, y30, f.GridCol, 5, 4);

            f32* yRsi = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
                yRsi[k] = mapR(ind.Rsi14[f.DrawStart + k]);

            const Color rsiCol = f.Dark ? Color(0xD58BFF) : Color(0x7B35B8);
            DrawSmoothSeriesLine(f.Scratch, xs, yRsi, dCount, rsiCol, 1.35f);

            SChar rVal[20];
            SStr_Format(rVal, 20, S("%.2f"), ind.Rsi14[f.InspectIdx]);
            ColoredTextBuf hBuf = {};
            hBuf.Append(S("RSI(14)   "));
            hBuf.Append(rVal, rsiCol, true);
            hBuf.Append(S("   [70 / 30]"));
            DrawColoredSpans(hBuf, hdrRect, Endfield::SteelText(), TabularFont(Endfield::MonoFontFamily(), 9));
        }
        else if (pane.Kind == SubPaneKind::Kdj)
        {
            f64 lo = 0.0;
            f64 hi = 100.0;
            for (u32 i = sStart; i < sEnd; i++)
            {
                lo = MinF(lo, MinF(ind.KdjK[i], MinF(ind.KdjD[i], ind.KdjJ[i])));
                hi = MaxF(hi, MaxF(ind.KdjK[i], MaxF(ind.KdjD[i], ind.KdjJ[i])));
            }
            paneMin = lo - 4.0;
            paneMax = hi + 4.0;
            const f64 span = MaxF(1.0, paneMax - paneMin);
            auto mapK = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            const i32 y80 = (i32)roundf(mapK(80.0));
            const i32 y20 = (i32)roundf(mapK(20.0));
            DrawDashedHorizRule(pr.Left, pr.Right, y80, f.GridCol, 5, 4);
            DrawDashedHorizRule(pr.Left, pr.Right, y20, f.GridCol, 5, 4);

            f32* yK = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* yD = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* yJ = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = f.DrawStart + k;
                yK[k] = mapK(ind.KdjK[idx]);
                yD[k] = mapK(ind.KdjD[idx]);
                yJ[k] = mapK(ind.KdjJ[idx]);
            }

            const Color kLineCol = f.Dark ? Endfield::Tokens::Yellow : Color(0x9E8600);
            const Color dLineCol = Endfield::CyanInk();
            const Color jCol = f.Dark ? Color(0xFF6AD5) : Color(0xA6207C);
            DrawSmoothSeriesLine(f.Scratch, xs, yK, dCount, kLineCol, 1.2f);
            DrawSmoothSeriesLine(f.Scratch, xs, yD, dCount, dLineCol, 1.2f);
            DrawSmoothSeriesLine(f.Scratch, xs, yJ, dCount, jCol, 1.15f);

            SChar sK[24], sD[24], sJ[24];
            SStr_Format(sK, 24, S("K %.1f"), ind.KdjK[f.InspectIdx]);
            SStr_Format(sD, 24, S("D %.1f"), ind.KdjD[f.InspectIdx]);
            SStr_Format(sJ, 24, S("J %.1f"), ind.KdjJ[f.InspectIdx]);
            ColoredTextBuf hBuf = {};
            hBuf.Append(S("KDJ(9,3,3)   "));
            hBuf.Append(sK, Endfield::AccentText());
            hBuf.Append(S("   "));
            hBuf.Append(sD, Endfield::CyanText());
            hBuf.Append(S("   "));
            hBuf.Append(sJ, jCol);
            DrawColoredSpans(hBuf, hdrRect, Endfield::SteelText(), TabularFont(Endfield::MonoFontFamily(), 9));
        }
        else if (pane.Kind == SubPaneKind::Atr)
        {
            f64 lo = ind.Atr14[sStart];
            f64 hi = ind.Atr14[sStart];
            for (u32 i = sStart; i < sEnd; i++)
            {
                if (ind.Atr14[i] < lo) lo = ind.Atr14[i];
                if (ind.Atr14[i] > hi) hi = ind.Atr14[i];
            }
            const f64 pad = MaxF(spec.TickSize, (hi - lo) * 0.15);
            paneMin = MaxF(0.0, lo - pad);
            paneMax = hi + pad;
            const f64 span = MaxF(1e-9, paneMax - paneMin);
            auto mapA = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            f32* yAtr = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* tangents = SArena_PushArray<f32>(f.Scratch, dCount);
            f32 minY = (f32)bodyBot;
            for (u32 k = 0; k < dCount; k++)
            {
                yAtr[k] = mapA(ind.Atr14[f.DrawStart + k]);
                if (yAtr[k] < minY) minY = yAtr[k];
            }
            ComputeMonotoneTangents(f.Scratch, xs, yAtr, dCount, tangents);

            const Color atrCol = Endfield::WarningInk();
            if (dCount >= 2)
            {
                const Renderer::PathView atrPoly = BuildFlattenedMonotoneAreaPoly(UI::GetArena(), xs, yAtr, tangents, dCount, (f32)bodyBot);
                const i32 topY = ClampI32((i32)floorf(minY) - 1, bodyTop, bodyBot);
                DrawLayeredAreaFill(atrPoly, {pr.Left, topY, pr.Right, bodyBot}, atrCol, 0.22f, 0.02f, true, 8);

                Renderer::PathBuilder pbLine(UI::GetArena(), dCount * 2 + 4);
                AppendMonotoneCubicForward(pbLine, xs, yAtr, tangents, dCount, true);
                Renderer::DrawPath(pbLine.View(), Renderer::PathStyle{}.Stroke(atrCol, 1.35f).Join(Renderer::PathStrokeJoin::Round));
            }

            SChar aStr[24];
            FormatPrice(aStr, 24, ind.Atr14[f.InspectIdx], spec.TickSize);
            ColoredTextBuf hBuf = {};
            hBuf.Append(S("ATR(14)   "));
            hBuf.Append(aStr, Endfield::WarningText(), true);
            DrawColoredSpans(hBuf, hdrRect, Endfield::SteelText(), TabularFont(Endfield::MonoFontFamily(), 9));
        }

        Renderer::PopClipRect();

        if (showCloseBtn)
        {
            const Color btnBg =
                closeHot ? (f.Dark ? Color(0x2A2D34) : Color(0xE6E2C4)) : (f.Dark ? Endfield::Tokens::CounterBg : Endfield::ChartBadgeBg());
            const Color btnBorder = closeHot ? Endfield::AccentBorder() : (f.Dark ? Endfield::SubtleRingColor() : Endfield::RingColor());
            const Color btnFg = closeHot ? (f.Dark ? Endfield::Tokens::Yellow : Endfield::Tokens::LightTitle)
                                         : (f.Dark ? Endfield::Tokens::MicroTagText : Endfield::SecondaryText());
            Renderer::FillRect(closeRect, btnBg);
            Renderer::DrawRect(closeRect, btnBorder, 1);
            Renderer::DrawString(FrameText(S("×")), closeRect, btnFg, TabularFont(Endfield::UiFontFamily(), 9, Renderer::FontStyle_Bold),
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            RegisterInlineHitAction(InlineBtnAction::CloseSubPane, (u64)pane.Kind, closeRect);
        }

        // Right-axis peak / reference label + hovered sub-pane value badge
        SChar hiLbl[24];
        if (pane.Kind == SubPaneKind::Vol)
            FormatCompactVolume(hiLbl, 24, paneMax);
        else if (pane.Kind == SubPaneKind::Rsi)
            SStr_Copy(hiLbl, 24, S("70 / 30"));
        else if (pane.Kind == SubPaneKind::Kdj)
            SStr_Copy(hiLbl, 24, S("80 / 20"));
        else
            FormatPrice(hiLbl, 24, paneMax, spec.TickSize);

        const i32 topLblY = pr.Top + 12;
        const i32 hy = (i32)roundf(hoverCrossY);
        if (!hoverInPane || abs(hy - topLblY) >= 14)
        {
            Renderer::DrawString(FrameText(hiLbl), {pr.Right + 6, topLblY - 7, f.Box.Right - 4, topLblY + 7}, Endfield::SteelText(),
                                 TabularFont(Endfield::MonoFontFamily(), 9), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Hidden);
        }

        if (hoverInPane && hoverAlpha > 0.02f)
        {
            const f64 norm = ClampF64((f64)(hoverCrossY - (f32)bodyTop) / (f64)MaxI32(1, bodyH), 0.0, 1.0);
            const f64 hVal = paneMax - norm * (paneMax - paneMin);
            SChar hStr[24];
            if (pane.Kind == SubPaneKind::Vol)
                FormatCompactVolume(hStr, 24, MaxF(0.0, hVal));
            else if (pane.Kind == SubPaneKind::Rsi || pane.Kind == SubPaneKind::Kdj)
                SStr_Format(hStr, 24, S("%.1f"), hVal);
            else
                FormatPrice(hStr, 24, hVal, spec.TickSize);

            const i32 badgeY = ClampI32(hy, pr.Top + 9, pr.Bottom - 9);
            const Rect32 bRect = {pr.Right + 2, badgeY - 8, f.Box.Right - 3, badgeY + 8};
            Renderer::PushOpacity(hoverAlpha);
            Renderer::FillRect(bRect, Endfield::Tokens::CounterBg);
            Renderer::DrawRect(bRect, Endfield::CyanBorder(), 1);
            Renderer::DrawString(FrameText(hStr), bRect, Endfield::Tokens::Cyan, TabularFont(Endfield::MonoFontFamily(), 9),
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            Renderer::PopOpacity();
        }
    }
} // namespace Trade::Charts::Internal
