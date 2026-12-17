#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        void RegisterInlineHit(InlineBtnAction action, u64 targetId, Rect32 rect)
        {
            InlineHitTable& hits = RuntimeState().InlineHits;
            if (hits.Count >= kMaxInlineButtons) return;
            hits.Items[hits.Count++] = {
                .Action = action,
                .TargetId = targetId,
                .Rect = rect,
            };
        }

        // Renders an interactive pill on a horizontal order/position/draft line + optional inline action chips
        Rect32 DrawInteractiveLineTag(Rect32 plot, i32 lineY, Color accent, const SChar* label, Font::Family fontFamily,
                                      bool isDraggingThis, InlineBtnAction closeAction, u64 closeTargetId, bool addTpChip = false,
                                      bool addSlChip = false)
        {
            const SString sLbl = FrameText(label);
            const Renderer::FontSpec lblFontSpec = {fontFamily, 9, Renderer::FontStyle_Bold};
            const Size16 lsz = Renderer::MeasureString(sLbl, lblFontSpec);
            const i32 pillH = 16;
            const i32 textW = (i32)lsz.Width + 12;
            const i32 chipTpW = addTpChip ? 28 : 0;
            const i32 chipSlW = addSlChip ? 28 : 0;
            const i32 closeW = (closeAction != InlineBtnAction::None) ? 18 : 0;
            const i32 totalW = textW + chipTpW + chipSlW + closeW;

            const i32 top = ClampI32(lineY - pillH - 2, plot.Top + 3, plot.Bottom - pillH - 2);
            const i32 left = plot.Left + 8;
            const Rect32 boxR = {left, top, MinI32(plot.Right - 6, left + totalW), top + pillH};

            Renderer::FillRect(boxR, isDraggingThis ? Color(0x202328) : Endfield::Tokens::CounterBg);
            Renderer::DrawRect(boxR, accent, 1);
            Renderer::FillRect({boxR.Left, boxR.Top, boxR.Left + 3, boxR.Bottom}, accent);

            i32 curX = boxR.Left + 3;
            const i32 mainRight = MinI32(boxR.Right, boxR.Left + textW);
            Renderer::DrawString(sLbl, {curX + 2, boxR.Top, mainRight - 2, boxR.Bottom}, accent, lblFontSpec,
                                 Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Hidden);
            curX = mainRight;

            if (addTpChip && curX + 26 <= boxR.Right)
            {
                const Rect32 tpR = {curX, boxR.Top + 1, curX + 27, boxR.Bottom - 1};
                Renderer::FillRect({tpR.Left, boxR.Top + 2, tpR.Left + 1, boxR.Bottom - 2}, Endfield::RingColor());
                Renderer::DrawString(FrameText(S("+TP")), tpR, Color(0x2EEA8B), {Endfield::MonoFontFamily(), 8, Renderer::FontStyle_Bold},
                                     Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                RegisterInlineHit(InlineBtnAction::SpawnDraftTp, 0, tpR);
                curX += 28;
            }

            if (addSlChip && curX + 26 <= boxR.Right)
            {
                const Rect32 slR = {curX, boxR.Top + 1, curX + 27, boxR.Bottom - 1};
                Renderer::FillRect({slR.Left, boxR.Top + 2, slR.Left + 1, boxR.Bottom - 2}, Endfield::RingColor());
                Renderer::DrawString(FrameText(S("+SL")), slR, Color(0xFF4D4F), {Endfield::MonoFontFamily(), 8, Renderer::FontStyle_Bold},
                                     Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                RegisterInlineHit(InlineBtnAction::SpawnDraftSl, 0, slR);
                curX += 28;
            }

            if (closeAction != InlineBtnAction::None && curX + 14 <= boxR.Right)
            {
                const Rect32 xR = {curX, boxR.Top + 1, boxR.Right - 1, boxR.Bottom - 1};
                Renderer::FillRect({xR.Left, boxR.Top + 2, xR.Left + 1, boxR.Bottom - 2}, Endfield::RingColor());
                Renderer::DrawString(FrameText(S("×")), xR, Endfield::Tokens::MicroTagText,
                                     {Endfield::UiFontFamily(), 10, Renderer::FontStyle_Bold}, Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
                RegisterInlineHit(closeAction, closeTargetId, xR);
            }

            return boxR;
        }
    } // namespace

    void DrawPositionAndOrderLines(const ChartPlotFrame& f)
    {
        const LineDragState& lineDrag = RuntimeState().LineDrag;
        const InstrumentSpec& spec = *f.Spec;
        const ViewState* vs = f.Vs;
        const PaperLedger& ledger = ActiveLedger(f.Eng);
        const Font::Family refFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();

        // Active Simulated Positions (Entry + Draggable TP / SL) & Resting Open Limit Orders (Draggable + [x] Cancel)
        if (vs->ShowPositionLines && f.Eng->Mode == TradingMode::Sim)
        {
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                const PaperPosition& p = ledger.Positions[i];
                if (SStr_Compare(p.InstId, spec.InstId) != 0) continue;

                // Position Entry
                if (p.AvgEntry >= f.MinPx && p.AvgEntry <= f.MaxPx)
                {
                    const i32 ly = (i32)roundf(PriceToY(f, p.AvgEntry));
                    Renderer::FillRect({f.PricePlot.Left, ly, f.PricePlot.Right, ly + 1}, Endfield::Tokens::Yellow.WithOpacity(0.82f));
                    SChar pStr[24], qStr[24], badge[72];
                    FormatPrice(pStr, 24, p.AvgEntry, spec.TickSize);
                    FormatQty(qStr, 24, p.Quantity);
                    const SChar* dirTag =
                        vs->UseChinese
                            ? (p.Type == InstType::Spot ? S("现货持仓") : (p.Side == PosSide::Long ? S("模拟多单") : S("模拟空单")))
                            : (p.Type == InstType::Spot ? S("SIM SPOT") : (p.Side == PosSide::Long ? S("SIM LONG") : S("SIM SHORT")));
                    SStr_Format(badge, S(" %s %s @ %s "), dirTag, qStr, pStr);
                    DrawInteractiveLineTag(f.PricePlot, ly, Endfield::Tokens::Yellow, badge, refFont, false, InlineBtnAction::None, 0);
                }

                // Draggable Position TP
                if (p.TpPrice > 0.0)
                {
                    const bool draggingTp = (lineDrag.Kind == LineDragKind::PositionTp && lineDrag.TargetId == p.Id);
                    const f64 effTp = draggingTp ? lineDrag.PreviewPx : p.TpPrice;
                    if (effTp >= f.MinPx && effTp <= f.MaxPx)
                    {
                        const i32 ly = (i32)roundf(PriceToY(f, effTp));
                        const Color tpCol = Color(0x2EEA8B);
                        DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, ly, tpCol.WithOpacity(0.88f), 7, 3);
                        const bool isLong = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                        const f64 estPnl = (isLong ? (effTp - p.AvgEntry) : (p.AvgEntry - effTp)) * p.Quantity;
                        SChar pStr[24], pnlStr[24], badge[84];
                        FormatPrice(pStr, 24, effTp, spec.TickSize);
                        FormatSignedUsdt(pnlStr, 24, estPnl);
                        if (vs->UseChinese)
                            SStr_Format(badge, S(" ⇅ 止盈 TP %s (%sU) "), pStr, pnlStr);
                        else
                            SStr_Format(badge, S(" ⇅ TP %s (%sU) "), pStr, pnlStr);
                        DrawInteractiveLineTag(f.PricePlot, ly, tpCol, badge, refFont, draggingTp, InlineBtnAction::None, 0);
                    }
                }

                // Draggable Position SL
                if (p.SlPrice > 0.0)
                {
                    const bool draggingSl = (lineDrag.Kind == LineDragKind::PositionSl && lineDrag.TargetId == p.Id);
                    const f64 effSl = draggingSl ? lineDrag.PreviewPx : p.SlPrice;
                    if (effSl >= f.MinPx && effSl <= f.MaxPx)
                    {
                        const i32 ly = (i32)roundf(PriceToY(f, effSl));
                        const Color slCol = Color(0xFF4D4F);
                        DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, ly, slCol.WithOpacity(0.88f), 7, 3);
                        const bool isLong = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                        const f64 estPnl = (isLong ? (effSl - p.AvgEntry) : (p.AvgEntry - effSl)) * p.Quantity;
                        SChar pStr[24], pnlStr[24], badge[84];
                        FormatPrice(pStr, 24, effSl, spec.TickSize);
                        FormatSignedUsdt(pnlStr, 24, estPnl);
                        if (vs->UseChinese)
                            SStr_Format(badge, S(" ⇅ 止损 SL %s (%sU) "), pStr, pnlStr);
                        else
                            SStr_Format(badge, S(" ⇅ SL %s (%sU) "), pStr, pnlStr);
                        DrawInteractiveLineTag(f.PricePlot, ly, slCol, badge, refFont, draggingSl, InlineBtnAction::None, 0);
                    }
                }
            }

            // Resting Open Limit Orders (Draggable price amendment + inline [x] cancel)
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.Status != OrderStatus::Open || o.OrdType != OrderType::Limit) continue;
                if (SStr_Compare(o.InstId, spec.InstId) != 0) continue;

                const bool draggingOrd = (lineDrag.Kind == LineDragKind::OpenOrderLimit && lineDrag.TargetId == o.OrderId);
                const f64 effPx = draggingOrd ? lineDrag.PreviewPx : o.Price;
                if (effPx < f.MinPx || effPx > f.MaxPx) continue;

                const i32 ly = (i32)roundf(PriceToY(f, effPx));
                const Color ordCol = (o.Side == OrderSide::Buy) ? Color(0x2EEA8B) : Color(0xFF6B6E);
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, ly, ordCol.WithOpacity(0.90f), 8, 4);

                SChar qStr[24], pStr[24], badge[88];
                FormatQty(qStr, 24, o.Quantity);
                FormatPrice(pStr, 24, effPx, spec.TickSize);
                if (vs->UseChinese)
                {
                    SStr_Format(badge, S(" ⇅ 限价%s %s @ %s "), o.Side == OrderSide::Buy ? S("买入") : S("卖出"), qStr, pStr);
                }
                else
                {
                    SStr_Format(badge, S(" ⇅ LMT %s %s @ %s "), o.Side == OrderSide::Buy ? S("BUY") : S("SELL"), qStr, pStr);
                }
                DrawInteractiveLineTag(f.PricePlot, ly, ordCol, badge, refFont, draggingOrd, InlineBtnAction::CancelOpenOrder, o.OrderId);
            }
        }

        // Chart-Direct Draft Order Entry + TP / SL Draggable Lines
        if (vs->Draft.Active)
        {
            const f64 entryPx = (vs->Draft.Type == OrderType::Market) ? spec.LastPrice : vs->Draft.Price;
            const bool isBuy = (vs->Draft.Side == OrderSide::Buy);

            // Draft TP Line (#2EEA8B)
            if (vs->Draft.TpPrice > 0.0 && vs->Draft.TpPrice >= f.MinPx && vs->Draft.TpPrice <= f.MaxPx)
            {
                const i32 tpY = (i32)roundf(PriceToY(f, vs->Draft.TpPrice));
                const Color tpCol = Color(0x2EEA8B);
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, tpY, tpCol, 6, 3);

                const f64 tpPnl = (isBuy ? (vs->Draft.TpPrice - entryPx) : (entryPx - vs->Draft.TpPrice)) * vs->Draft.Quantity;
                SChar tpPxS[24], pnlS[24], tpLbl[104];
                FormatPrice(tpPxS, 24, vs->Draft.TpPrice, spec.TickSize);
                FormatSignedUsdt(pnlS, 24, tpPnl);

                const f64 riskDist = vs->Draft.SlPrice > 0.0 ? fabs(entryPx - vs->Draft.SlPrice) : 0.0;
                const f64 rewDist = fabs(vs->Draft.TpPrice - entryPx);
                if (riskDist > 1e-9)
                {
                    const f64 rr = rewDist / riskDist;
                    if (vs->UseChinese)
                        SStr_Format(tpLbl, S(" ⇅ 止盈 TP %s | %s USDT | R:R %.2f "), tpPxS, pnlS, rr);
                    else
                        SStr_Format(tpLbl, S(" ⇅ TP %s | %s USDT | R:R %.2f "), tpPxS, pnlS, rr);
                }
                else
                {
                    if (vs->UseChinese)
                        SStr_Format(tpLbl, S(" ⇅ 止盈 TP %s | %s USDT "), tpPxS, pnlS);
                    else
                        SStr_Format(tpLbl, S(" ⇅ TP %s | %s USDT "), tpPxS, pnlS);
                }
                DrawInteractiveLineTag(f.PricePlot, tpY, tpCol, tpLbl, refFont, lineDrag.Kind == LineDragKind::DraftTp,
                                       InlineBtnAction::ClearDraftTp, 0);
            }

            // Draft SL Line (#FF4D4F)
            if (vs->Draft.SlPrice > 0.0 && vs->Draft.SlPrice >= f.MinPx && vs->Draft.SlPrice <= f.MaxPx)
            {
                const i32 slY = (i32)roundf(PriceToY(f, vs->Draft.SlPrice));
                const Color slCol = Color(0xFF4D4F);
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, slY, slCol, 6, 3);

                const f64 slPnl = (isBuy ? (vs->Draft.SlPrice - entryPx) : (entryPx - vs->Draft.SlPrice)) * vs->Draft.Quantity;
                SChar slPxS[24], pnlS[24], slLbl[96];
                FormatPrice(slPxS, 24, vs->Draft.SlPrice, spec.TickSize);
                FormatSignedUsdt(pnlS, 24, slPnl);
                if (vs->UseChinese)
                    SStr_Format(slLbl, S(" ⇅ 止损 SL %s | %s USDT "), slPxS, pnlS);
                else
                    SStr_Format(slLbl, S(" ⇅ SL %s | %s USDT "), slPxS, pnlS);
                DrawInteractiveLineTag(f.PricePlot, slY, slCol, slLbl, refFont, lineDrag.Kind == LineDragKind::DraftSl,
                                       InlineBtnAction::ClearDraftSl, 0);
            }

            // Draft Entry Line (#FFFA00 / side-tinted)
            if (entryPx >= f.MinPx && entryPx <= f.MaxPx)
            {
                const i32 dY = (i32)roundf(PriceToY(f, entryPx));
                const Color draftCol = Endfield::Tokens::Yellow;
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, dY, draftCol, 8, 3);

                SChar dPxS[24], dQtyS[24], dLbl[104];
                FormatPrice(dPxS, 24, entryPx, spec.TickSize);
                FormatQty(dQtyS, 24, vs->Draft.Quantity);
                const bool isSwap = (spec.Type == InstType::Swap);
                const bool isLimit = (vs->Draft.Type == OrderType::Limit);
                if (vs->UseChinese)
                {
                    const SChar* ordVerb =
                        isSwap ? (isBuy ? (isLimit ? S("限价做多") : S("市价做多")) : (isLimit ? S("限价做空") : S("市价做空")))
                               : (isBuy ? (isLimit ? S("限价买入") : S("市价买入")) : (isLimit ? S("限价卖出") : S("市价卖出")));
                    SStr_Format(dLbl, S(" ⇅ %s %s @ %s "), ordVerb, dQtyS, dPxS);
                }
                else
                {
                    const SChar* ordVerb =
                        isSwap ? (isBuy ? (isLimit ? S("LMT LONG") : S("MKT LONG")) : (isLimit ? S("LMT SHORT") : S("MKT SHORT")))
                               : (isBuy ? (isLimit ? S("LMT BUY") : S("MKT BUY")) : (isLimit ? S("LMT SELL") : S("MKT SELL")));
                    SStr_Format(dLbl, S(" ⇅ %s %s @ %s "), ordVerb, dQtyS, dPxS);
                }
                DrawInteractiveLineTag(f.PricePlot, dY, draftCol, dLbl, refFont, lineDrag.Kind == LineDragKind::DraftEntry,
                                       InlineBtnAction::DismissDraft, 0, vs->Draft.TpPrice <= 0.0, vs->Draft.SlPrice <= 0.0);
            }
        }

        // Smoothly Gliding Live Last Price Line
        if (f.LivePxForAxis >= f.MinPx && f.LivePxForAxis <= f.MaxPx)
        {
            const i32 lastY = (i32)roundf(PriceToY(f, f.LivePxForAxis));
            const Color liveLineCol = f.Dark ? Endfield::Tokens::Yellow.WithOpacity(0.55f) : Color(0x87, 0x78, 0x0A, 150);
            DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, lastY, liveLineCol, 5, 3);
        }
    }

    void DrawRightAxisPricePills(const ChartPlotFrame& f)
    {
        const InstrumentSpec& spec = *f.Spec;
        const ViewState* vs = f.Vs;

        // Right-Axis Price Pills (Live Price + Draft Entry/TP/SL)
        if (f.HasLiveAxisBadge)
        {
            f32 liveBadgeAlpha = 1.0f;
            if (f.HasHoverPriceBadge && abs(f.HoverBadgeY - f.LiveAxisBadgeY) < 20) liveBadgeAlpha = 1.0f - vs->CrosshairAlpha;
            if (f.HasDraftAxisBadge && abs(f.DraftAxisBadgeY - f.LiveAxisBadgeY) < 18) liveBadgeAlpha = MinF32(liveBadgeAlpha, 0.25f);

            if (liveBadgeAlpha > 0.03f)
            {
                if (liveBadgeAlpha < 0.999f) Renderer::PushOpacity(liveBadgeAlpha);
                const Rect32 tagR = {f.PricePlot.Right + 2, f.LiveAxisBadgeY - 9, f.Box.Right - 3, f.LiveAxisBadgeY + 9};
                Renderer::FillRect(tagR, Endfield::Tokens::Yellow);
                SChar lastTxt[32];
                FormatPrice(lastTxt, 32, spec.LastPrice, spec.TickSize);
                Renderer::DrawString(FrameText(lastTxt), tagR, Endfield::Tokens::NearBlack,
                                     {Endfield::MonoFontFamily(), 10, Renderer::FontStyle_Bold}, Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
                if (liveBadgeAlpha < 0.999f) Renderer::PopOpacity();
            }
        }

        if (vs->Draft.Active)
        {
            auto drawDraftAxisPill = [&](f64 px, Color bgCol, Color fgCol)
            {
                if (px <= 0.0 || px < f.MinPx || px > f.MaxPx) return;
                const i32 py = ClampI32((i32)roundf(PriceToY(f, px)), f.PricePlot.Top + 9, f.PricePlot.Bottom - 9);
                if (f.HasHoverPriceBadge && vs->CrosshairAlpha > 0.6f && abs(f.HoverBadgeY - py) < 18) return;
                const Rect32 pR = {f.PricePlot.Right + 2, py - 8, f.Box.Right - 3, py + 8};
                Renderer::FillRect(pR, bgCol);
                SChar pTxt[32];
                FormatPrice(pTxt, 32, px, spec.TickSize);
                Renderer::DrawString(FrameText(pTxt), pR, fgCol, {Endfield::MonoFontFamily(), 9, Renderer::FontStyle_Bold},
                                     Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            };

            drawDraftAxisPill(vs->Draft.TpPrice, Color(0x2EEA8B), Endfield::Tokens::NearBlack);
            drawDraftAxisPill(vs->Draft.SlPrice, Color(0xFF4D4F), Color(0xFFFFFF));
            drawDraftAxisPill(vs->Draft.Type == OrderType::Market ? spec.LastPrice : vs->Draft.Price, Endfield::Tokens::CounterBg,
                              Endfield::Tokens::Yellow);
            if (f.HasDraftAxisBadge && !(f.HasHoverPriceBadge && vs->CrosshairAlpha > 0.6f && abs(f.HoverBadgeY - f.DraftAxisBadgeY) < 18))
            {
                Renderer::DrawRect({f.PricePlot.Right + 2, f.DraftAxisBadgeY - 8, f.Box.Right - 3, f.DraftAxisBadgeY + 8},
                                   Endfield::Tokens::Yellow, 1);
            }
        }
    }

    bool FindNearestDraggablePriceLine(const EngineState* eng, const ViewState* vs, u32 instIdx, i32 plotTop, i32 priceH, i32 mouseY,
                                       LineDragKind* outKind, u64* outId, f64* outPx)
    {
        if (!vs->ScaleInitialized || priceH <= 10) return false;
        const f64 minPx = vs->AnimMinPx;
        const f64 maxPx = MaxF(minPx + 1e-12, vs->AnimMaxPx);
        const f64 spanPx = maxPx - minPx;

        auto pxToY = [&](f64 px) -> i32
        {
            const f64 norm = (px - minPx) / spanPx;
            return (i32)roundf((f32)plotTop + (f32)priceH * (1.0f - (f32)norm));
        };

        i32 bestDist = 8; // Must be within +-7px
        LineDragKind bestKind = LineDragKind::None;
        u64 bestId = 0;
        f64 bestPx = 0.0;

        auto consider = [&](LineDragKind kind, u64 id, f64 px)
        {
            if (px <= 0.0 || px < minPx || px > maxPx) return;
            const i32 ly = pxToY(px);
            const i32 dist = abs(mouseY - ly);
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
            consider(LineDragKind::DraftTp, 0, vs->Draft.TpPrice);
            consider(LineDragKind::DraftSl, 0, vs->Draft.SlPrice);
            if (vs->Draft.Type == OrderType::Limit) consider(LineDragKind::DraftEntry, 0, vs->Draft.Price);
        }

        if (vs->ShowPositionLines && eng->Mode == TradingMode::Sim)
        {
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const PaperLedger& ledger = ActiveLedger(eng);
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.Status == OrderStatus::Open && o.OrdType == OrderType::Limit && SStr_Compare(o.InstId, spec.InstId) == 0)
                {
                    consider(LineDragKind::OpenOrderLimit, o.OrderId, o.Price);
                }
            }
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                const PaperPosition& p = ledger.Positions[i];
                if (SStr_Compare(p.InstId, spec.InstId) != 0) continue;
                if (p.TpPrice > 0.0) consider(LineDragKind::PositionTp, p.Id, p.TpPrice);
                if (p.SlPrice > 0.0) consider(LineDragKind::PositionSl, p.Id, p.SlPrice);
            }
        }

        if (bestKind == LineDragKind::None) return false;
        if (outKind) *outKind = bestKind;
        if (outId) *outId = bestId;
        if (outPx) *outPx = bestPx;
        return true;
    }
} // namespace Trade::Charts::Internal
