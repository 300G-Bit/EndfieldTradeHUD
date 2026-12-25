#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        struct TagCollisionTracker
        {
            Rect32 Placed[64] = {};
            u32 Count = 0;

            void Reserve(Rect32 r)
            {
                if (Count < 64 && r.Right > r.Left && r.Bottom > r.Top) Placed[Count++] = r;
            }

            bool OverlapsAny(Rect32 cand, i32 extraPadY = 0) const
            {
                const Rect32 pad = {cand.Left - 2, cand.Top - 1 - extraPadY, cand.Right + 2, cand.Bottom + 1 + extraPadY};
                for (u32 i = 0; i < Count; i++)
                {
                    if (RectsIntersect(pad, Placed[i])) return true;
                }
                return false;
            }
        };

        TagSideLatch* FindOrAllocTagLatch(u64 tagKey)
        {
            if (tagKey == 0) return nullptr;
            ChartRuntimeState& rt = RuntimeState();
            u32 freeIdx = 24u;
            for (u32 i = 0; i < 24u; i++)
            {
                if (rt.TagLatches[i].Valid && rt.TagLatches[i].Key == tagKey) return &rt.TagLatches[i];
                if (!rt.TagLatches[i].Valid && freeIdx == 24u) freeIdx = i;
            }
            const u32 slot = freeIdx < 24u ? freeIdx : (u32)(tagKey % 24ull);
            rt.TagLatches[slot] = {.Key = tagKey, .Below = false, .Valid = true};
            return &rt.TagLatches[slot];
        }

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

        void RegisterDraggableLineHit(LineDragKind kind, u64 targetId, f64 price, i32 lineY, Rect32 tagRect)
        {
            DraggableLineHitTable& hits = RuntimeState().LineHits;
            if (hits.Count >= kMaxDraggableLines) return;
            hits.Items[hits.Count++] = {
                .Kind = kind,
                .TargetId = targetId,
                .Price = price,
                .LineY = lineY,
                .TagRect = tagRect,
            };
        }

        Rect32 ResolveNonCollidingTagRect(Rect32 plot, i32 lineY, i32 totalW, i32 pillH, u64 tagKey, TagCollisionTracker& tracker)
        {
            const i32 minTop = plot.Top + 3;
            const i32 maxTop = MaxI32(minTop, plot.Bottom - pillH - 2);
            const i32 maxRight = plot.Right - 6;
            const i32 baseLeft = plot.Left + 15;

            auto makeBox = [&](i32 left, i32 top) -> Rect32
            {
                const i32 clampedTop = ClampI32(top, minTop, maxTop);
                return {left, clampedTop, MinI32(maxRight, left + totalW), clampedTop + pillH};
            };

            const i32 aboveTop = ClampI32(lineY - pillH - 2, minTop, maxTop);
            const i32 belowTop = ClampI32(lineY + 2, minTop, maxTop);
            const Rect32 cAbove = makeBox(baseLeft, aboveTop);
            const Rect32 cBelow = makeBox(baseLeft, belowTop);

            TagSideLatch* latch = FindOrAllocTagLatch(tagKey);
            if (latch && latch->Below)
            {
                if (!tracker.OverlapsAny(cBelow, 0))
                {
                    tracker.Reserve(cBelow);
                    return cBelow;
                }
                if (!tracker.OverlapsAny(cAbove, 3))
                {
                    latch->Below = false;
                    tracker.Reserve(cAbove);
                    return cAbove;
                }
            }
            else
            {
                if (!tracker.OverlapsAny(cAbove, 0))
                {
                    tracker.Reserve(cAbove);
                    return cAbove;
                }
                if (!tracker.OverlapsAny(cBelow, 3))
                {
                    if (latch) latch->Below = true;
                    tracker.Reserve(cBelow);
                    return cBelow;
                }
                if (!tracker.OverlapsAny(cBelow, 0))
                {
                    tracker.Reserve(cBelow);
                    return cBelow;
                }
            }

            for (i32 pass = 0; pass < 2; pass++)
            {
                const i32 tryTop = (pass == 0) ? aboveTop : belowTop;
                i32 colLeft = baseLeft;
                for (i32 col = 0; col < 3; col++)
                {
                    i32 blockingRight = colLeft;
                    const Rect32 probe = makeBox(colLeft, tryTop);
                    for (u32 i = 0; i < tracker.Count; i++)
                    {
                        const Rect32& p = tracker.Placed[i];
                        if (probe.Top - 1 < p.Bottom && probe.Bottom + 1 > p.Top && p.Right > blockingRight && p.Left <= probe.Right + 2)
                        {
                            blockingRight = p.Right;
                        }
                    }
                    colLeft = blockingRight + 6;
                    if (colLeft + totalW > maxRight) break;
                    const Rect32 cRight = makeBox(colLeft, tryTop);
                    if (!tracker.OverlapsAny(cRight))
                    {
                        tracker.Reserve(cRight);
                        return cRight;
                    }
                }
            }

            const i32 stepH = pillH + 2;
            for (i32 step = 1; step <= 10; step++)
            {
                const Rect32 cDown = makeBox(baseLeft, aboveTop + step * stepH);
                if (!tracker.OverlapsAny(cDown))
                {
                    tracker.Reserve(cDown);
                    return cDown;
                }
                const Rect32 cUp = makeBox(baseLeft, aboveTop - step * stepH);
                if (!tracker.OverlapsAny(cUp))
                {
                    tracker.Reserve(cUp);
                    return cUp;
                }
            }

            tracker.Reserve(cAbove);
            return cAbove;
        }

        // Renders Prototype v3 Closed-Seam 45-deg TR Chamfered Tag + Left Diamond Fiducial + Optional Inline Action Chips
        Rect32 DrawInteractiveLineTag(Rect32 plot, i32 lineY, Color tagAccent, Color borderAccent, const SChar* label,
                                      Font::Family fontFamily, bool isDraggingThis, TagCollisionTracker& tracker,
                                      InlineBtnAction closeAction, u64 actionTargetId, InlineBtnAction tpChipAction = InlineBtnAction::None,
                                      InlineBtnAction slChipAction = InlineBtnAction::None)
        {
            // Left margin diamond fiducial anchor on the price rule
            Obsidian::DrawDiamondFiducial((f32)(plot.Left + 8), (f32)lineY + 0.5f, 3.5f, Obsidian::Tokens::ObsidianBezel, borderAccent);

            const SString sLbl = FrameText(label);
            const Renderer::FontSpec lblFontSpec = TabularFont(fontFamily, 9, Renderer::FontStyle_Bold);
            const Size16 lsz = Renderer::MeasureString(sLbl, lblFontSpec);
            const i32 pillH = 16;
            const i32 textW = (i32)lsz.Width + 13;
            const i32 chipTpW = (tpChipAction != InlineBtnAction::None) ? 28 : 0;
            const i32 chipSlW = (slChipAction != InlineBtnAction::None) ? 28 : 0;
            const i32 closeW = (closeAction != InlineBtnAction::None) ? 18 : 0;
            const i32 totalW = textW + chipTpW + chipSlW + closeW;

            const u64 tagKey = ((u64)closeAction << 48) ^ ((u64)(u32)tagAccent.R << 40) ^ ((u64)(u32)tagAccent.G << 32) ^
                               (actionTargetId * 0x9E3779B97F4A7C15ull + 1ull);
            const Rect32 boxR = ResolveNonCollidingTagRect(plot, lineY, totalW, pillH, tagKey, tracker);

            if (boxR.Bottom < lineY - 3)
                Renderer::FillRect({boxR.Left + 1, boxR.Bottom, boxR.Left + 2, lineY}, borderAccent);
            else if (boxR.Top > lineY + 3)
                Renderer::FillRect({boxR.Left + 1, lineY + 1, boxR.Left + 2, boxR.Top}, borderAccent);

            const Color bgCol = isDraggingThis ? Color(0x222725) : Obsidian::Tokens::ObsidianBezel;
            Obsidian::DrawClosedChamferTag(boxR, 5.0f, 0, bgCol, borderAccent);
            Renderer::FillRect({boxR.Left, boxR.Top, boxR.Left + 3, boxR.Bottom}, tagAccent);

            i32 curX = boxR.Left + 3;
            const i32 mainRight = MinI32(boxR.Right, boxR.Left + textW);
            Renderer::DrawString(sLbl, {curX + 2, boxR.Top, mainRight - 2, boxR.Bottom}, tagAccent, lblFontSpec,
                                 Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Hidden);
            curX = mainRight;

            if (tpChipAction != InlineBtnAction::None && curX + 26 <= boxR.Right)
            {
                const Rect32 tpR = {curX, boxR.Top + 1, curX + 27, boxR.Bottom - 1};
                Renderer::FillRect({tpR.Left, boxR.Top + 2, tpR.Left + 1, boxR.Bottom - 2}, Obsidian::Tokens::DarkRing);
                Renderer::DrawString(FrameText(S("+TP")), tpR, Obsidian::Tokens::Green,
                                     TabularFont(Obsidian::MonoFontFamily(), 8, Renderer::FontStyle_Bold), Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
                RegisterInlineHit(tpChipAction, actionTargetId, tpR);
                curX += 28;
            }

            if (slChipAction != InlineBtnAction::None && curX + 26 <= boxR.Right)
            {
                const Rect32 slR = {curX, boxR.Top + 1, curX + 27, boxR.Bottom - 1};
                Renderer::FillRect({slR.Left, boxR.Top + 2, slR.Left + 1, boxR.Bottom - 2}, Obsidian::Tokens::DarkRing);
                Renderer::DrawString(FrameText(S("+SL")), slR, Obsidian::Tokens::RedTextDark,
                                     TabularFont(Obsidian::MonoFontFamily(), 8, Renderer::FontStyle_Bold), Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
                RegisterInlineHit(slChipAction, actionTargetId, slR);
                curX += 28;
            }

            if (closeAction != InlineBtnAction::None && curX + 14 <= boxR.Right)
            {
                const Rect32 xR = {curX, boxR.Top + 1, boxR.Right - 1, boxR.Bottom - 1};
                Renderer::FillRect({xR.Left, boxR.Top + 2, xR.Left + 1, boxR.Bottom - 2}, Obsidian::Tokens::DarkRing);
                Renderer::DrawString(FrameText(S("×")), xR, Obsidian::Tokens::MicroTagText,
                                     TabularFont(Obsidian::UiFontFamily(), 10, Renderer::FontStyle_Bold), Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
                RegisterInlineHit(closeAction, actionTargetId, xR);
            }

            return boxR;
        }
    } // namespace

    void RegisterInlineHitAction(InlineBtnAction action, u64 targetId, Rect32 rect)
    {
        RegisterInlineHit(action, targetId, rect);
    }

    void DrawPositionAndOrderLines(const ChartPlotFrame& f)
    {
        const LineDragState& lineDrag = RuntimeState().LineDrag;
        const InstrumentSpec& spec = *f.Spec;
        const ViewState* vs = f.Vs;
        const PaperLedger& ledger = ActiveLedger(f.Eng);
        const Font::Family refFont = vs->UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();

        TagCollisionTracker tracker = {};
        if (f.TopLeftReservedH > 0)
        {
            tracker.Reserve({f.PricePlot.Left, f.PricePlot.Top, MinI32(f.PricePlot.Right, f.PricePlot.Left + 340),
                             f.PricePlot.Top + 4 + f.TopLeftReservedH});
        }
        if (f.HasHoverCard)
        {
            tracker.Reserve(f.HoverCardRect);
        }

        const Color yellowLine = f.Dark ? Obsidian::Tokens::Yellow : Obsidian::Tokens::AmberBorderLight;
        const Color greenLine = f.Dark ? Obsidian::Tokens::Green : Obsidian::Tokens::GreenInkLight;
        const Color redLine = f.Dark ? Obsidian::Tokens::Red : Obsidian::Tokens::RedInkLight;

        // Active Simulated Positions (Entry + -45deg LIQ_ZONE Hatch + Draggable TP / SL) & Resting Open Limit Orders
        if (vs->ShowPositionLines && f.Eng->Mode == TradingMode::Sim)
        {
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                const PaperPosition& p = ledger.Positions[i];
                if (SStr_Compare(p.InstId, spec.InstId) != 0) continue;

                // Prototype v3 -45deg Diagonal Hatched Liquidation Danger Zone when EstLiqPrice is inside visible bounds
                if (p.Type == InstType::Swap && p.EstLiqPrice > 0.0 && p.EstLiqPrice >= f.MinPx && p.EstLiqPrice <= f.MaxPx)
                {
                    const i32 yLiq = ClampI32((i32)roundf(PriceToY(f, p.EstLiqPrice)), f.PricePlot.Top, f.PricePlot.Bottom);
                    const bool isShortPos = (p.Side == PosSide::Short);
                    const i32 bandTop = isShortPos ? MaxI32(f.PricePlot.Top, yLiq - 52) : yLiq;
                    const i32 bandBot = isShortPos ? yLiq : MinI32(f.PricePlot.Bottom, yLiq + 52);
                    if (bandBot - bandTop >= 4)
                    {
                        const Rect32 bandR = {f.PricePlot.Left, bandTop, f.PricePlot.Right, bandBot};
                        Renderer::FillRect(bandR, redLine.WithOpacity(0.08f));
                        Obsidian::DrawDiagonalHatch(bandR, redLine.WithOpacity(0.24f), 6.0f);
                    }
                    Renderer::FillRect({f.PricePlot.Left, yLiq, f.PricePlot.Right, yLiq + 1}, redLine);

                    SChar liqPxS[24], liqLbl[64];
                    FormatPrice(liqPxS, 24, p.EstLiqPrice, spec.TickSize);
                    SStr_Format(liqLbl, S(" ⚠ LIQ_ZONE // -45° · %s "), liqPxS);
                    const SString sLiq = FrameText(liqLbl);
                    const Renderer::FontSpec liqSpec = TabularFont(Obsidian::MonoFontFamily(), 9, Renderer::FontStyle_Bold);
                    const i32 lw = MinI32(f.PlotW - 20, (i32)Renderer::MeasureString(sLiq, liqSpec).Width + 12);
                    const i32 lt = isShortPos ? MaxI32(f.PricePlot.Top + 2, yLiq - 18) : MinI32(f.PricePlot.Bottom - 17, yLiq + 3);
                    const Rect32 lRect = {MaxI32(f.PricePlot.Left + 8, f.PricePlot.Right - lw - 6), lt, f.PricePlot.Right - 6, lt + 15};
                    Obsidian::DrawClosedChamferTag(lRect, 4.5f, 0, Obsidian::Tokens::ObsidianBezel, redLine);
                    Renderer::DrawString(sLiq, lRect, Obsidian::Tokens::RedTextDark, liqSpec, Renderer::TextAlign::Center,
                                         Renderer::TextOverflow::Hidden);
                }

                // Position Entry Line (Fine high-density micro-grid rule + closed chamfer tag)
                if (p.AvgEntry >= f.MinPx && p.AvgEntry <= f.MaxPx)
                {
                    const i32 ly = (i32)roundf(PriceToY(f, p.AvgEntry));
                    DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, ly, yellowLine.WithOpacity(f.Dark ? 0.86f : 0.94f), 3, 2);
                    SChar pStr[24], qStr[24], badge[72];
                    FormatPrice(pStr, 24, p.AvgEntry, spec.TickSize);
                    FormatQty(qStr, 24, p.Quantity);
                    const SChar* dirTag =
                        vs->UseChinese
                            ? (p.Type == InstType::Spot ? S("现货持仓") : (p.Side == PosSide::Long ? S("模拟多单") : S("模拟空单")))
                            : (p.Type == InstType::Spot ? S("SIM SPOT") : (p.Side == PosSide::Long ? S("SIM LONG") : S("SIM SHORT")));
                    SStr_Format(badge, S(" %s %s @ %s "), dirTag, qStr, pStr);
                    const InlineBtnAction posTpChip = (p.TpPrice <= 0.0) ? InlineBtnAction::SpawnPositionTp : InlineBtnAction::None;
                    const InlineBtnAction posSlChip = (p.SlPrice <= 0.0) ? InlineBtnAction::SpawnPositionSl : InlineBtnAction::None;
                    DrawInteractiveLineTag(f.PricePlot, ly, Obsidian::Tokens::Yellow, yellowLine, badge, refFont, false, tracker,
                                           InlineBtnAction::None, p.Id, posTpChip, posSlChip);
                }

                // Draggable Position TP
                if (p.TpPrice > 0.0)
                {
                    const bool draggingTp = (lineDrag.Kind == LineDragKind::PositionTp && lineDrag.TargetId == p.Id);
                    const f64 effTp = draggingTp ? lineDrag.PreviewPx : p.TpPrice;
                    if (effTp >= f.MinPx && effTp <= f.MaxPx)
                    {
                        const i32 ly = (i32)roundf(PriceToY(f, effTp));
                        DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, ly, greenLine.WithOpacity(f.Dark ? 0.88f : 0.95f), 3, 2);
                        const bool isLong = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                        const f64 estPnl = (isLong ? (effTp - p.AvgEntry) : (p.AvgEntry - effTp)) * p.Quantity;
                        SChar pStr[24], pnlStr[24], badge[84];
                        FormatPrice(pStr, 24, effTp, spec.TickSize);
                        FormatSignedUsdt(pnlStr, 24, estPnl);
                        if (vs->UseChinese)
                            SStr_Format(badge, S(" ⇅ 止盈 TP %s (%sU) "), pStr, pnlStr);
                        else
                            SStr_Format(badge, S(" ⇅ TP %s (%sU) "), pStr, pnlStr);
                        const Rect32 tagR = DrawInteractiveLineTag(f.PricePlot, ly, Obsidian::Tokens::Green, greenLine, badge, refFont,
                                                                   draggingTp, tracker, InlineBtnAction::ClearPositionTp, p.Id);
                        RegisterDraggableLineHit(LineDragKind::PositionTp, p.Id, effTp, ly, tagR);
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
                        DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, ly, redLine.WithOpacity(f.Dark ? 0.88f : 0.95f), 3, 2);
                        const bool isLong = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                        const f64 estPnl = (isLong ? (effSl - p.AvgEntry) : (p.AvgEntry - effSl)) * p.Quantity;
                        SChar pStr[24], pnlStr[24], badge[84];
                        FormatPrice(pStr, 24, effSl, spec.TickSize);
                        FormatSignedUsdt(pnlStr, 24, estPnl);
                        if (vs->UseChinese)
                            SStr_Format(badge, S(" ⇅ 止损 SL %s (%sU) "), pStr, pnlStr);
                        else
                            SStr_Format(badge, S(" ⇅ SL %s (%sU) "), pStr, pnlStr);
                        const Rect32 tagR = DrawInteractiveLineTag(f.PricePlot, ly, Obsidian::Tokens::RedTextDark, redLine, badge, refFont,
                                                                   draggingSl, tracker, InlineBtnAction::ClearPositionSl, p.Id);
                        RegisterDraggableLineHit(LineDragKind::PositionSl, p.Id, effSl, ly, tagR);
                    }
                }
            }

            // Resting Open Limit Orders
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.Status != OrderStatus::Open || o.OrdType != OrderType::Limit) continue;
                if (SStr_Compare(o.InstId, spec.InstId) != 0) continue;

                const bool draggingOrd = (lineDrag.Kind == LineDragKind::OpenOrderLimit && lineDrag.TargetId == o.OrderId);
                const f64 effPx = draggingOrd ? lineDrag.PreviewPx : o.Price;
                if (effPx < f.MinPx || effPx > f.MaxPx) continue;

                const i32 ly = (i32)roundf(PriceToY(f, effPx));
                const bool isBuyOrd = (o.Side == OrderSide::Buy);
                const Color ordTagCol = isBuyOrd ? Obsidian::Tokens::Green : Obsidian::Tokens::RedTextDark;
                const Color ordLineCol = isBuyOrd ? greenLine : redLine;
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, ly, ordLineCol.WithOpacity(f.Dark ? 0.90f : 0.95f), 3, 2);

                SChar qStr[24], pStr[24], badge[88];
                FormatQty(qStr, 24, o.Quantity);
                FormatPrice(pStr, 24, effPx, spec.TickSize);
                if (vs->UseChinese)
                    SStr_Format(badge, S(" ⇅ 限价%s %s @ %s "), isBuyOrd ? S("买入") : S("卖出"), qStr, pStr);
                else
                    SStr_Format(badge, S(" ⇅ LMT %s %s @ %s "), isBuyOrd ? S("BUY") : S("SELL"), qStr, pStr);

                const Rect32 tagR = DrawInteractiveLineTag(f.PricePlot, ly, ordTagCol, ordLineCol, badge, refFont, draggingOrd, tracker,
                                                           InlineBtnAction::CancelOpenOrder, o.OrderId);
                RegisterDraggableLineHit(LineDragKind::OpenOrderLimit, o.OrderId, effPx, ly, tagR);
            }
        }

        // Chart-Direct Draft Order Entry + TP / SL Draggable Lines (Sim Mode Only)
        if (f.Eng->Mode == TradingMode::Sim && vs->Draft.Active)
        {
            const f64 entryPx = (vs->Draft.Type == OrderType::Market) ? spec.LastPrice : vs->Draft.Price;
            const bool isBuy = (vs->Draft.Side == OrderSide::Buy);
            const bool allowDraftTpSl = !(spec.Type == InstType::Spot && !isBuy);

            if (allowDraftTpSl && vs->Draft.TpPrice > 0.0 && vs->Draft.TpPrice >= f.MinPx && vs->Draft.TpPrice <= f.MaxPx)
            {
                const i32 tpY = (i32)roundf(PriceToY(f, vs->Draft.TpPrice));
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, tpY, greenLine, 3, 2);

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
                const Rect32 tagR =
                    DrawInteractiveLineTag(f.PricePlot, tpY, Obsidian::Tokens::Green, greenLine, tpLbl, refFont,
                                           lineDrag.Kind == LineDragKind::DraftTp, tracker, InlineBtnAction::ClearDraftTp, 0);
                RegisterDraggableLineHit(LineDragKind::DraftTp, 0, vs->Draft.TpPrice, tpY, tagR);
            }

            if (allowDraftTpSl && vs->Draft.SlPrice > 0.0 && vs->Draft.SlPrice >= f.MinPx && vs->Draft.SlPrice <= f.MaxPx)
            {
                const i32 slY = (i32)roundf(PriceToY(f, vs->Draft.SlPrice));
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, slY, redLine, 3, 2);

                const f64 slPnl = (isBuy ? (vs->Draft.SlPrice - entryPx) : (entryPx - vs->Draft.SlPrice)) * vs->Draft.Quantity;
                SChar slPxS[24], pnlS[24], slLbl[96];
                FormatPrice(slPxS, 24, vs->Draft.SlPrice, spec.TickSize);
                FormatSignedUsdt(pnlS, 24, slPnl);
                if (vs->UseChinese)
                    SStr_Format(slLbl, S(" ⇅ 止损 SL %s | %s USDT "), slPxS, pnlS);
                else
                    SStr_Format(slLbl, S(" ⇅ SL %s | %s USDT "), slPxS, pnlS);
                const Rect32 tagR =
                    DrawInteractiveLineTag(f.PricePlot, slY, Obsidian::Tokens::RedTextDark, redLine, slLbl, refFont,
                                           lineDrag.Kind == LineDragKind::DraftSl, tracker, InlineBtnAction::ClearDraftSl, 0);
                RegisterDraggableLineHit(LineDragKind::DraftSl, 0, vs->Draft.SlPrice, slY, tagR);
            }

            if (entryPx >= f.MinPx && entryPx <= f.MaxPx)
            {
                const i32 dY = (i32)roundf(PriceToY(f, entryPx));
                DrawDashedHorizRule(f.PricePlot.Left, f.PricePlot.Right, dY, yellowLine, 3, 2);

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
                const InlineBtnAction draftTpChip =
                    (allowDraftTpSl && vs->Draft.TpPrice <= 0.0) ? InlineBtnAction::SpawnDraftTp : InlineBtnAction::None;
                const InlineBtnAction draftSlChip =
                    (allowDraftTpSl && vs->Draft.SlPrice <= 0.0) ? InlineBtnAction::SpawnDraftSl : InlineBtnAction::None;
                const Rect32 tagR = DrawInteractiveLineTag(f.PricePlot, dY, Obsidian::Tokens::Yellow, yellowLine, dLbl, refFont,
                                                           lineDrag.Kind == LineDragKind::DraftEntry, tracker,
                                                           InlineBtnAction::DismissDraft, 0, draftTpChip, draftSlChip);
                RegisterDraggableLineHit(LineDragKind::DraftEntry, 0, entryPx, dY, tagR);
            }
        }

        // Subpixel High-Density Directional Live Price & Trade Execution Line (2px dash / 2px gap + tip terminal anchor)
        if (f.LivePxForAxis >= f.MinPx && f.LivePxForAxis <= f.MaxPx)
        {
            const f32 liveY = PriceToY(f, f.LivePxForAxis);
            const bool upDir = (vs->LastTickDir >= 0);
            const Color dirCol = upDir ? f.BullCol : f.BearCol;
            const Color lineCol = dirCol.WithOpacity(f.Dark ? 0.78f : 0.88f);
            Renderer::PathBuilder pbLive(UI::GetArena(), ((u32)MaxI32(1, f.PlotW) / 4u + 4u) * 2u);
            for (f32 x = (f32)f.PricePlot.Left; x < (f32)f.PricePlot.Right; x += 4.0f)
            {
                const f32 xe = MinF32(x + 2.0f, (f32)f.PricePlot.Right);
                pbLive.MoveTo(x, liveY).LineTo(xe, liveY);
            }
            Renderer::DrawPath(pbLive.View(), Renderer::PathStyle{}.Stroke(lineCol, 1.0f));

            if (f.TotalBars > 0)
            {
                const f32 tipX = BarIndexToCenterX(f.BarOriginX, f.StartF, f.StepX, f.TotalBars - 1u, f.SubpixelHoriz);
                if (tipX >= (f32)f.PricePlot.Left + 2.0f && tipX <= (f32)f.PricePlot.Right - 2.0f)
                {
                    Obsidian::DrawDiamondFiducial(tipX, liveY, 3.6f, Obsidian::Tokens::NearBlack, dirCol);
                }
            }
        }
    }

    void DrawRightAxisPricePills(const ChartPlotFrame& f)
    {
        ChartRuntimeState& rt = RuntimeState();
        rt.PlacedAxisPillCount = 0;

        const InstrumentSpec& spec = *f.Spec;
        const ViewState* vs = f.Vs;
        const bool simDraftActive = (f.Eng != nullptr && f.Eng->Mode == TradingMode::Sim && vs->Draft.Active);

        auto reserveAxisPill = [&](Rect32 r)
        {
            if (rt.PlacedAxisPillCount < 8u && r.Right > r.Left && r.Bottom > r.Top)
            {
                rt.PlacedAxisPills[rt.PlacedAxisPillCount++] = r;
            }
        };

        auto overlapsAxisPill = [&](Rect32 cand) -> bool
        {
            const Rect32 pad = {cand.Left, cand.Top - 1, cand.Right, cand.Bottom + 1};
            for (u32 i = 0; i < rt.PlacedAxisPillCount; i++)
            {
                if (RectsIntersect(pad, rt.PlacedAxisPills[i])) return true;
            }
            return false;
        };

        struct PendingDraftPill
        {
            LineDragKind Kind = LineDragKind::None;
            f64 Price = 0.0;
            i32 RawY = 0;
            i32 PlacedY = 0;
            Rect32 Rect = {};
            Color Bg = {};
            Color Fg = {};
            Color Ring = {};
            i32 PrefDir = -1;
        };

        PendingDraftPill draftPills[3] = {};
        u32 draftPillCount = 0;

        if (simDraftActive)
        {
            const bool isBuy = (vs->Draft.Side == OrderSide::Buy);
            const bool allowDraftTpSl = !(spec.Type == InstType::Spot && !isBuy);
            const i32 minCenterY = f.PricePlot.Top + 8;
            const i32 maxCenterY = MaxI32(minCenterY, f.PricePlot.Bottom - 8);

            auto enqueueDraftPill = [&](LineDragKind kind, f64 px, Color bgCol, Color fgCol, Color ringCol, i32 prefDir)
            {
                if (px <= 0.0 || px < f.MinPx || px > f.MaxPx || draftPillCount >= 3u) return;
                const i32 rawY = ClampI32((i32)roundf(PriceToY(f, px)), minCenterY, maxCenterY);
                i32 bestY = rawY;
                Rect32 candR = {f.PricePlot.Right + 2, bestY - 8, f.Box.Right - 3, bestY + 8};
                if (overlapsAxisPill(candR))
                {
                    bool found = false;
                    const i32 dirs[2] = {prefDir, -prefDir};
                    for (i32 step = 1; step <= 6 && !found; step++)
                    {
                        for (i32 d = 0; d < 2; d++)
                        {
                            const i32 tryY = ClampI32(rawY + dirs[d] * step * 17, minCenterY, maxCenterY);
                            const Rect32 tryR = {f.PricePlot.Right + 2, tryY - 8, f.Box.Right - 3, tryY + 8};
                            if (!overlapsAxisPill(tryR))
                            {
                                bestY = tryY;
                                candR = tryR;
                                found = true;
                                break;
                            }
                        }
                    }
                }
                reserveAxisPill(candR);
                draftPills[draftPillCount++] = {
                    .Kind = kind,
                    .Price = px,
                    .RawY = rawY,
                    .PlacedY = bestY,
                    .Rect = candR,
                    .Bg = bgCol,
                    .Fg = fgCol,
                    .Ring = ringCol,
                    .PrefDir = prefDir,
                };
            };

            const f64 draftAxisPx = (vs->Draft.Type == OrderType::Market && spec.LastPrice > 0.0) ? spec.LastPrice : vs->Draft.Price;
            enqueueDraftPill(LineDragKind::DraftEntry, draftAxisPx, Obsidian::Tokens::ObsidianBezel, Obsidian::Tokens::Yellow,
                             Obsidian::Tokens::Yellow, -1);
            if (allowDraftTpSl)
            {
                enqueueDraftPill(LineDragKind::DraftTp, vs->Draft.TpPrice, Obsidian::Tokens::Green, Obsidian::Tokens::NearBlack,
                                 Obsidian::Tokens::NearBlack, isBuy ? -1 : 1);
                enqueueDraftPill(LineDragKind::DraftSl, vs->Draft.SlPrice, Obsidian::Tokens::Red, Color(0xFFFFFF),
                                 Obsidian::Tokens::NearBlack, isBuy ? 1 : -1);
            }
        }

        // Right-Axis Closed-Seam 45-deg Chamfered Directional Live Price Pill (▲ #8CE03C / ▼ #E5383B)
        if (f.HasLiveAxisBadge)
        {
            const Rect32 tagR = {f.PricePlot.Right + 2, f.LiveAxisBadgeY - 9, f.Box.Right - 3, f.LiveAxisBadgeY + 9};
            if (!overlapsAxisPill(tagR))
            {
                const bool yieldedToHover = (f.HasHoverPriceBadge && abs(f.HoverBadgeY - f.LiveAxisBadgeY) < 19);
                if (!yieldedToHover)
                {
                    const bool upDir = (vs->LastTickDir >= 0);
                    const Color pillFill = upDir ? Obsidian::Tokens::Green : Obsidian::Tokens::Red;
                    const Color pillInk = upDir ? Obsidian::Tokens::NearBlack : Color(0xFFFFFF);
                    Obsidian::DrawClosedChamferTag(tagR, 5.0f, 1, pillFill, Obsidian::Tokens::NearBlack);

                    SChar rawPx[28], lastTxt[36];
                    FormatPrice(rawPx, 28, spec.LastPrice, spec.TickSize);
                    SStr_Format(lastTxt, S("%s%s"), upDir ? S("▲") : S("▼"), rawPx);
                    const SString sLast = FrameText(lastTxt);
                    const Renderer::FontSpec pSpec = TabularFont(Obsidian::MonoFontFamily(), 9, Renderer::FontStyle_Bold);
                    if ((i32)Renderer::MeasureString(sLast, pSpec).Width > (tagR.Right - tagR.Left) - 4)
                    {
                        Renderer::DrawString(FrameText(rawPx), tagR, pillInk, pSpec, Renderer::TextAlign::Center,
                                             Renderer::TextOverflow::Hidden);
                    }
                    else
                    {
                        Renderer::DrawString(sLast, tagR, pillInk, pSpec, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                    }
                    reserveAxisPill(tagR);
                }
            }
        }

        for (i32 i = (i32)draftPillCount - 1; i >= 0; i--)
        {
            const PendingDraftPill& dp = draftPills[i];
            RegisterDraggableLineHit(dp.Kind, 0, dp.Price, dp.RawY, dp.Rect);
            if (f.HasHoverPriceBadge && vs->CrosshairAlpha > 0.6f && abs(f.HoverBadgeY - dp.PlacedY) < 18) continue;
            Obsidian::DrawClosedChamferTag(dp.Rect, 4.5f, 1, dp.Bg, dp.Ring);
            SChar pTxt[32];
            FormatPrice(pTxt, 32, dp.Price, spec.TickSize);
            Renderer::DrawString(FrameText(pTxt), dp.Rect, dp.Fg, TabularFont(Obsidian::MonoFontFamily(), 9, Renderer::FontStyle_Bold),
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
        }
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

        auto pxToY = [&](f64 px) -> i32
        {
            const f64 norm = (px - minPx) / spanPx;
            return (i32)roundf((f32)plotTop + (f32)priceH * (1.0f - (f32)norm));
        };

        i32 bestDist = 12;
        LineDragKind bestKind = LineDragKind::None;
        u64 bestId = 0;
        f64 bestPx = 0.0;

        auto consider = [&](LineDragKind kind, u64 id, f64 px)
        {
            if (px <= 0.0 || px < minPx || px > maxPx) return;
            const i32 ly = pxToY(px);
            const i32 dist = abs(mouse.Y - ly);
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
                if (o.Status == OrderStatus::Open && o.OrdType == OrderType::Limit && SStr_Compare(o.InstId, spec.InstId) == 0)
                {
                    consider(LineDragKind::OpenOrderLimit, o.OrderId, o.Price);
                }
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
