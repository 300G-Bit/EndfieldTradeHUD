#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        void FormatDurationSpan(SChar* out, u32 cap, u64 totalMinutes, bool zh)
        {
            const u64 days = totalMinutes / 1440ull;
            const u64 hours = (totalMinutes % 1440ull) / 60ull;
            const u64 mins = totalMinutes % 60ull;
            if (days > 0)
            {
                if (zh)
                    SStr_Format(out, cap, S("%llu天%llu时"), (unsigned long long)days, (unsigned long long)hours);
                else
                    SStr_Format(out, cap, S("%llud %lluh"), (unsigned long long)days, (unsigned long long)hours);
            }
            else if (hours > 0)
            {
                if (zh)
                    SStr_Format(out, cap, S("%llu时%02llu分"), (unsigned long long)hours, (unsigned long long)mins);
                else
                    SStr_Format(out, cap, S("%lluh %02llum"), (unsigned long long)hours, (unsigned long long)mins);
            }
            else
            {
                if (zh)
                    SStr_Format(out, cap, S("%llu分"), (unsigned long long)mins);
                else
                    SStr_Format(out, cap, S("%llum"), (unsigned long long)mins);
            }
        }
    } // namespace

    void DrawHistoricalFillMarkers(const ChartPlotFrame& f)
    {
        if (!f.Vs->ShowFillMarkers || f.Eng->Mode != TradingMode::Sim || f.DrawEnd <= f.DrawStart || f.TotalBars == 0) return;

        const PaperLedger& ledger = f.Eng->SimLedger;
        if (ledger.FillCount == 0) return;

        const u32 dCount = f.DrawEnd - f.DrawStart;
        u8* buyStack = SArena_PushArray<u8>(f.Scratch, dCount);
        u8* sellStack = SArena_PushArray<u8>(f.Scratch, dCount);

        const PaperOrder* inspectFill = nullptr;
        u32 inspectFillCount = 0;

        const u64 firstBarTs = f.Bars[0].TimestampMs;
        const u64 barDurMs = Trade::BarDurationMs((i32)f.Eng->SelectedBarIndex);

        for (u32 i = 0; i < ledger.FillCount; i++)
        {
            const PaperOrder& ord = ledger.FillHistory[i];
            if (ord.Status != OrderStatus::Filled || ord.Source == OrderSource::Funding || ord.FilledTsMs == 0) continue;
            if (SStr_Compare(ord.InstId, f.Spec->InstId) != 0) continue;
            if (ord.FilledTsMs + barDurMs < firstBarTs) continue;

            // Binary search candle containing ord.FilledTsMs
            u32 lo = 0;
            u32 hi = f.TotalBars - 1u;
            while (lo < hi)
            {
                const u32 mid = lo + (hi - lo + 1u) / 2u;
                if (f.Bars[mid].TimestampMs <= ord.FilledTsMs)
                    lo = mid;
                else
                    hi = mid - 1u;
            }
            const u32 barIdx = lo;
            if (barIdx < f.DrawStart || barIdx >= f.DrawEnd) continue;

            if (barIdx == f.InspectIdx)
            {
                inspectFill = &ord;
                inspectFillCount++;
            }

            const u32 localIdx = barIdx - f.DrawStart;
            const bool isBuy = (ord.Side == OrderSide::Buy);
            u8& stk = isBuy ? buyStack[localIdx] : sellStack[localIdx];
            if (stk >= 4u) continue;

            const f32 hw = 4.4f;
            const f32 hh = 5.8f;
            const f32 cx = BarIndexToCenterX(f.BarOriginX, f.StartF, f.StepX, barIdx, f.SubpixelHoriz);
            if (!IsBarGlyphIntact(cx, hw + 0.5f, f.PricePlot.Left, f.PricePlot.Right)) continue;
            const f64 fillPx = ord.FilledPrice > 0.0 ? ord.FilledPrice : ord.Price;
            const f32 yFill = ClampF32(PriceToY(f, fillPx), (f32)f.PricePlot.Top + 4.0f, (f32)f.PricePlot.Bottom - 4.0f);
            const Color col = isBuy ? f.BullCol : f.BearCol;

            // Exact fill price execution pip
            Renderer::FillEllipse(cx, yFill, 1.8f, 1.8f, col);

            Renderer::PathBuilder tri(UI::GetArena(), 5);
            if (isBuy)
            {
                const f32 yLow = PriceToY(f, f.Bars[barIdx].Low);
                const f32 tipY = ClampF32(MaxF32(yLow + 4.0f, yFill + 3.0f) + (f32)stk * 7.0f, (f32)f.PricePlot.Top + 4.0f,
                                          (f32)f.PricePlot.Bottom - 8.0f);
                tri.MoveTo(cx, tipY).LineTo(cx + hw, tipY + hh).LineTo(cx - hw, tipY + hh).Close();
            }
            else
            {
                const f32 yHigh = PriceToY(f, f.Bars[barIdx].High);
                const f32 tipY = ClampF32(MinF32(yHigh - 4.0f, yFill - 3.0f) - (f32)stk * 7.0f, (f32)f.PricePlot.Top + 8.0f,
                                          (f32)f.PricePlot.Bottom - 4.0f);
                tri.MoveTo(cx, tipY).LineTo(cx + hw, tipY - hh).LineTo(cx - hw, tipY - hh).Close();
            }
            Renderer::DrawPath(tri.View(), Renderer::PathStyle{}.Fill(col).Stroke(Obsidian::Tokens::NearBlack, 1.0f));
            stk++;
        }

        // Hovered candle fill execution telemetry badge
        if (f.HoverVisible && inspectFill != nullptr)
        {
            const bool isBuy = (inspectFill->Side == OrderSide::Buy);
            const f64 fillPx = inspectFill->FilledPrice > 0.0 ? inspectFill->FilledPrice : inspectFill->Price;
            SChar qS[24], pS[24], pnlS[24], badge[112];
            FormatQty(qS, 24, inspectFill->Quantity);
            FormatPrice(pS, 24, fillPx, f.Spec->TickSize);

            if (fabs(inspectFill->RealizedPnl) > 1e-4)
            {
                FormatSignedUsdt(pnlS, 24, inspectFill->RealizedPnl);
                if (f.Vs->UseChinese)
                    SStr_Format(badge, S(" %s 成交%s %s @ %s (%sU)%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("买入") : S("卖出"), qS, pS,
                                pnlS, inspectFillCount > 1 ? S(" +") : S(""));
                else
                    SStr_Format(badge, S(" %s FILL %s %s @ %s (%sU)%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("BUY") : S("SELL"), qS, pS,
                                pnlS, inspectFillCount > 1 ? S(" +") : S(""));
            }
            else
            {
                if (f.Vs->UseChinese)
                    SStr_Format(badge, S(" %s 成交%s %s @ %s%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("买入") : S("卖出"), qS, pS,
                                inspectFillCount > 1 ? S(" +") : S(""));
                else
                    SStr_Format(badge, S(" %s FILL %s %s @ %s%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("BUY") : S("SELL"), qS, pS,
                                inspectFillCount > 1 ? S(" +") : S(""));
            }

            const Font::Family bFont = f.Vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
            const Renderer::FontSpec bSpec = TabularFont(bFont, 9, Renderer::FontStyle_Bold);
            const SString sBadge = FrameText(badge);
            const i32 bw = MinI32(f.PlotW - 16, (i32)Renderer::MeasureString(sBadge, bSpec).Width + 10);
            const i32 bx = f.HasHoverCard ? f.HoverCardRect.Left : MaxI32(f.PricePlot.Left + 8, f.PricePlot.Right - bw - 8);
            const i32 by = f.HasHoverCard ? MinI32(f.PricePlot.Bottom - 19, f.HoverCardRect.Bottom + 3) : (f.PricePlot.Top + 8);
            const Rect32 bRect = {bx, by, MinI32(f.PricePlot.Right - 6, bx + bw), by + 16};
            const Color accent = isBuy ? (f.Dark ? Obsidian::Tokens::Green : Obsidian::Tokens::GreenInkLight)
                                       : (f.Dark ? Obsidian::Tokens::RedTextDark : Obsidian::Tokens::RedInkLight);
            const Color tagBg = f.Dark ? Obsidian::Tokens::ObsidianBezel : Obsidian::Tokens::LightField;

            Renderer::PushOpacity(f.Vs->CrosshairAlpha);
            Obsidian::DrawClosedChamferTag(bRect, 3.0f, 0, tagBg, isBuy ? f.BullCol : f.BearCol);
            Renderer::FillRect({bRect.Left, bRect.Top, bRect.Left + 3, bRect.Bottom}, accent);
            Renderer::DrawString(sBadge, {bRect.Left + 3, bRect.Top, bRect.Right - 2, bRect.Bottom}, accent, bSpec,
                                 Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Hidden);
            Renderer::PopOpacity();
        }
    }

    void DrawTacticalPriceRuler(const ChartPlotFrame& f)
    {
        const RulerState& rul = RuntimeState().Ruler;
        if (!rul.HasBox || rul.InstIdx != f.InstIdx || rul.BarIdx != f.Eng->SelectedBarIndex) return;

        const f32 xA = f.BarOriginX + (((f32)rul.StartBar + 0.5f) - f.StartF) * f.StepX;
        const f32 xB = f.BarOriginX + (((f32)rul.EndBar + 0.5f) - f.StartF) * f.StepX;
        const f32 yA = PriceToY(f, rul.StartPx);
        const f32 yB = PriceToY(f, rul.EndPx);

        const i32 rx0 = ClampI32((i32)roundf(MinF32(xA, xB)), f.PricePlot.Left, f.PricePlot.Right);
        const i32 rx1 = ClampI32((i32)roundf(MaxF32(xA, xB)), rx0 + 1, f.PricePlot.Right);
        const i32 ry0 = ClampI32((i32)roundf(MinF32(yA, yB)), f.PricePlot.Top, f.PricePlot.Bottom);
        const i32 ry1 = ClampI32((i32)roundf(MaxF32(yA, yB)), ry0 + 1, f.PricePlot.Bottom);
        const Rect32 boxR = {rx0, ry0, rx1, ry1};

        const f64 dPx = rul.EndPx - rul.StartPx;
        const bool up = (dPx >= 0.0);
        const Color col = up ? f.BullCol : f.BearCol;
        const Color brightCol = up ? (f.Dark ? Obsidian::Tokens::Green : Obsidian::Tokens::GreenInkLight)
                                   : (f.Dark ? Obsidian::Tokens::RedTextDark : Obsidian::Tokens::RedInkLight);

        Renderer::FillRect(boxR, col.WithOpacity(f.Dark ? 0.14f : 0.11f));
        Renderer::DrawRect(boxR, col.WithOpacity(0.85f), 1);
        Obsidian::DrawLCorner(boxR, col, 7, true);

        Renderer::PathBuilder diag(UI::GetArena(), 3);
        diag.MoveTo(xA, yA).LineTo(xB, yB);
        Renderer::DrawPath(diag.View(), Renderer::PathStyle{}.Stroke(col.WithOpacity(0.70f), 1.15f));
        Renderer::FillEllipse(xA, yA, 2.4f, 2.4f, col);
        Renderer::FillEllipse(xB, yB, 2.8f, 2.8f, col);

        // Tactical range telemetry readout card
        const f64 dPct = rul.StartPx > 1e-12 ? (dPx / rul.StartPx) * 100.0 : 0.0;
        const i32 dBars = abs(rul.EndBar - rul.StartBar);
        const u64 durMins = (u64)dBars * (Trade::BarDurationMs((i32)f.Eng->SelectedBarIndex) / 60000ull);

        const PaperPosition* pos = nullptr;
        f64 refQty = 0.0;
        if (f.Eng->Mode == TradingMode::Sim)
        {
            const PaperLedger& ledger = f.Eng->SimLedger;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (SStr_Compare(ledger.Positions[i].InstId, f.Spec->InstId) == 0 && ledger.Positions[i].Quantity > 0.0)
                {
                    pos = &ledger.Positions[i];
                    refQty = pos->Quantity;
                    break;
                }
            }
        }
        bool isShortSide = (pos != nullptr && pos->Side == PosSide::Short);
        if (refQty <= 0.0 && f.Eng->Mode == TradingMode::Sim && f.Vs->Draft.Active && f.Vs->Draft.Quantity > 0.0)
        {
            refQty = f.Vs->Draft.Quantity;
            isShortSide = (f.Spec->Type == InstType::Swap && f.Vs->Draft.Side == OrderSide::Sell);
        }
        if (refQty <= 0.0) refQty = 1000.0 / MaxF(1e-9, rul.StartPx);

        const f64 simPnl = (pos != nullptr ? (pos->Side == PosSide::Short ? -dPx : dPx) : (isShortSide ? -dPx : dPx)) * refQty;
        SChar dPxAbs[24], durS[24], pnlS[24], line1[80], line2[96];
        FormatPrice(dPxAbs, 24, fabs(dPx), f.Spec->TickSize);
        FormatDurationSpan(durS, 24, durMins, f.Vs->UseChinese);
        FormatSignedUsdt(pnlS, 24, simPnl);

        SStr_Format(line1, S("Δ %s%s  (%s%.2f%%)"), up ? S("+") : S("-"), dPxAbs, up ? S("+") : S(""), dPct);
        if (f.Vs->UseChinese)
            SStr_Format(line2, S("%d 根 · %s  |  模拟 %sU"), dBars, durS, pnlS);
        else
            SStr_Format(line2, S("%d BARS · %s  |  EST %sU"), dBars, durS, pnlS);

        const Font::Family rFont = f.Vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
        const Renderer::FontSpec spec1 = TabularFont(Obsidian::MonoFontFamily(), 9, Renderer::FontStyle_Bold);
        const Renderer::FontSpec spec2 = TabularFont(rFont, 8);
        const SString s1 = FrameText(line1);
        const SString s2 = FrameText(line2);
        const i32 cardW =
            MinI32(f.PlotW - 12, MaxI32((i32)Renderer::MeasureString(s1, spec1).Width, (i32)Renderer::MeasureString(s2, spec2).Width) + 18);
        const i32 cardH = 34;

        const i32 cx = (rx0 + rx1) / 2;
        const i32 cl = ClampI32(cx - cardW / 2, f.PricePlot.Left + 6, MaxI32(f.PricePlot.Left + 6, f.PricePlot.Right - cardW - 6));
        i32 ct = (ry0 - cardH - 6 >= f.PricePlot.Top + 4) ? (ry0 - cardH - 6) : (ry1 + 6);
        ct = ClampI32(ct, f.PricePlot.Top + 4, MaxI32(f.PricePlot.Top + 4, f.PricePlot.Bottom - cardH - 4));
        const Rect32 cardR = {cl, ct, cl + cardW, ct + cardH};
        const Color cardBg = f.Dark ? Obsidian::Tokens::ObsidianBezel : Obsidian::Tokens::LightField;
        const Color subTextCol = f.Dark ? Obsidian::Tokens::MicroTagText : Obsidian::Tokens::LightMuted;

        Obsidian::DrawClosedChamferTag(cardR, 4.0f, 0, cardBg, col);
        Renderer::FillRect({cardR.Left, cardR.Top, cardR.Left + 3, cardR.Bottom}, brightCol);
        Renderer::DrawString(s1, {cardR.Left + 7, cardR.Top + 2, cardR.Right - 4, cardR.Top + 17}, brightCol, spec1,
                             Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
        Renderer::DrawString(s2, {cardR.Left + 7, cardR.Top + 17, cardR.Right - 4, cardR.Bottom - 2}, subTextCol, spec2,
                             Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
    }

    bool FindNearestDraggablePriceLine(const EngineState* eng, const ViewState* vs, u32 instIdx, i32 plotLeft, i32 plotTop, i32 plotW,
                                       i32 priceH, Point32 mouse, LineDragKind* outKind, u64* outId, f64* outPx)
    {
        if (!eng || !vs || eng->Mode != TradingMode::Sim || !vs->ScaleInitialized || priceH <= 10) return false;

        const bool inPlotHoriz = (plotW > 0 && mouse.X >= plotLeft && mouse.X <= plotLeft + plotW);
        const DraggableLineHitTable& lineHits = RuntimeState().LineHits;
        if (lineHits.InstIdx == instIdx && lineHits.Count > 0)
        {
            for (i32 i = (i32)lineHits.Count - 1; i >= 0; i--)
            {
                const DraggableLineHit& item = lineHits.Items[i];
                if (PointInRect32(mouse, item.TagRect))
                {
                    if (outKind) *outKind = item.Kind;
                    if (outId) *outId = item.TargetId;
                    if (outPx) *outPx = item.Price;
                    return true;
                }
            }
            if (!inPlotHoriz) return false;
            i32 bestDist = 12;
            i32 bestIdx = -1;
            for (i32 i = (i32)lineHits.Count - 1; i >= 0; i--)
            {
                const i32 dist = abs(mouse.Y - lineHits.Items[i].LineY);
                if (dist < bestDist)
                {
                    bestDist = dist;
                    bestIdx = i;
                }
            }
            if (bestIdx >= 0)
            {
                if (outKind) *outKind = lineHits.Items[bestIdx].Kind;
                if (outId) *outId = lineHits.Items[bestIdx].TargetId;
                if (outPx) *outPx = lineHits.Items[bestIdx].Price;
                return true;
            }
            return false;
        }

        if (!inPlotHoriz) return false;
        const f64 minPx = vs->AnimMinPx;
        const f64 maxPx = MaxF(minPx + 1e-12, vs->AnimMaxPx);
        const f64 spanPx = maxPx - minPx;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        auto pxToY = [&](f64 px) -> i32 { return (i32)roundf((f32)plotTop + (f32)priceH * (1.0f - (f32)((px - minPx) / spanPx))); };
        i32 bestDist = 12;
        LineDragKind bestKind = LineDragKind::None;
        u64 bestId = 0;
        f64 bestPx = 0.0;

        auto consider = [&](LineDragKind kind, u64 id, f64 px)
        {
            if (px <= 0.0 || px < minPx || px > maxPx) return;
            const i32 dist = abs(mouse.Y - pxToY(px));
            if (dist < bestDist)
            {
                bestDist = dist;
                bestKind = kind;
                bestId = id;
                bestPx = px;
            }
        };

        if (vs->Draft.Active)
        {
            const bool allowDraftTpSl = !(spec.Type == InstType::Spot && vs->Draft.Side == OrderSide::Sell);
            const f64 draftEntryPx = (vs->Draft.Type == OrderType::Market && spec.LastPrice > 0.0) ? spec.LastPrice : vs->Draft.Price;
            consider(LineDragKind::DraftEntry, 0, draftEntryPx);
            if (allowDraftTpSl)
            {
                consider(LineDragKind::DraftSl, 0, vs->Draft.SlPrice);
                consider(LineDragKind::DraftTp, 0, vs->Draft.TpPrice);
            }
        }

        if (vs->ShowPositionLines && eng->Mode == TradingMode::Sim)
        {
            const PaperLedger& ledger = ActiveLedger(eng);
            for (i32 i = (i32)ledger.OpenOrderCount - 1; i >= 0; i--)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.Status != OrderStatus::Open || SStr_Compare(o.InstId, spec.InstId) != 0) continue;
                if (o.IsTriggerOrder)
                    consider(LineDragKind::OpenOrderLimit, o.OrderId, o.TriggerPrice);
                else if (o.OrdType == OrderType::Limit)
                    consider(LineDragKind::OpenOrderLimit, o.OrderId, o.Price);
            }
            for (i32 i = (i32)ledger.PositionCount - 1; i >= 0; i--)
            {
                const PaperPosition& p = ledger.Positions[i];
                if (SStr_Compare(p.InstId, spec.InstId) != 0) continue;
                if (p.SlPrice > 0.0) consider(LineDragKind::PositionSl, p.Id, p.SlPrice);
                if (p.TpPrice > 0.0) consider(LineDragKind::PositionTp, p.Id, p.TpPrice);
            }
        }

        if (bestKind == LineDragKind::None) return false;
        if (outKind) *outKind = bestKind;
        if (outId) *outId = bestId;
        if (outPx) *outPx = bestPx;
        return true;
    }
} // namespace Trade::Charts::Internal
