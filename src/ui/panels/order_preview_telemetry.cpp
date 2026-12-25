#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;

        i32 ComputeHoverWheelSteps(const UI::Event& evt, UI::WheelDelta wheel)
        {
            if (wheel.Y == 0.0f) return 0;
            i32 steps = (evt.ScrollUnit == ::Input::ScrollUnit::Line) ? (i32)roundf(-evt.ScrollDeltaY) : (i32)roundf(-wheel.Y / 28.0f);
            if (steps == 0) steps = (wheel.Y < 0.0f) ? 1 : -1;
            if ((evt.Modifiers & ::Input::Modifier::Shift) != 0) steps *= 10;
            return steps;
        }
    } // namespace

    f64 ResolveOrderRefPrice(Trade::OrderType ordType, bool isStopOrder, f64 limitPrice, f64 triggerPrice, f64 lastPrice)
    {
        if (ordType == Trade::OrderType::Limit && limitPrice > 0.0) return limitPrice;
        if (isStopOrder && triggerPrice > 0.0) return triggerPrice;
        return lastPrice > 0.0 ? lastPrice : 0.0;
    }

    UI::Element& BeginWheelRow(const SChar* id, u16 gap)
    {
        UI::Element& el = UI::MakeElement(id, UI::ElementOptions{}
                                                  .Width(UI::SizeFill())
                                                  .Padding(UI::Padding(2, 4, 2, 7))
                                                  .Row()
                                                  .AlignItems(UI::AlignItems::Center)
                                                  .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                  .Gap(gap)
                                                  .Overflow(UI::Overflow::Scroll)
                                                  .HideScrollbar()
                                                  .RenderBackground(Obsidian::RenderHudFieldFrameBg));
        UI::BeginParent(&el);
        return el;
    }

    void EndWheelRow(UI::Element& el)
    {
        UI::EndParent();
        (void)UI::ResultFromElement(&el);
    }

    i32 ConsumeUnfocusedWheelSteps(UI::Element& rowEl, bool active, const UI::NumberField::State* fieldState)
    {
        if (!active) return 0;
        UI::ReportScrollEnds(&rowEl, false, false, false, false);
        if (fieldState && UI::NumberField::IsFocused(fieldState)) return 0;
        i32 totalSteps = 0;
        UI::ConsumeScrollEvents(rowEl.ID, UI::ScrollAxes::Vertical,
                                [&](const UI::Event& evt, UI::WheelDelta wheel) { totalSteps += ComputeHoverWheelSteps(evt, wheel); });
        return totalSteps;
    }

    void StepDraftPriceByWheel(AppState* state, const Trade::InstrumentSpec& spec, f64 pxStep, bool allowTpSl, i32 wheelSteps)
    {
        if (!state || wheelSteps == 0) return;
        Trade::Charts::ChartDraftOrder& draft = state->ChartView.Draft;
        const f64 minPx = spec.TickSize > 0.0 ? spec.TickSize : pxStep;
        f64 basePx = draft.Price;
        if (draft.Type != Trade::OrderType::Limit)
        {
            draft.Type = Trade::OrderType::Limit;
            basePx = (spec.LastPrice > 0.0) ? spec.LastPrice : (draft.Price > 0.0 ? draft.Price : minPx);
        }
        else if (basePx <= 0.0)
        {
            basePx = (spec.LastPrice > 0.0) ? spec.LastPrice : minPx;
        }

        f64 nextPx = basePx + (f64)wheelSteps * pxStep;
        if (nextPx < minPx) nextPx = minPx;
        draft.Price = Trade::SnapPriceToTick(nextPx, spec.TickSize);
        if (draft.Price < minPx) draft.Price = Trade::SnapPriceToTick(minPx, spec.TickSize);

        if (allowTpSl)
        {
            auto pushGuard = [&](f64& target, bool mustBeAbove, UI::NumberField::State*& fld)
            {
                if (target <= 0.0) return;
                if (mustBeAbove && target <= draft.Price)
                {
                    target = Trade::SnapPriceToTick(draft.Price + minPx, spec.TickSize);
                    ResetNumberFieldState(fld);
                }
                else if (!mustBeAbove && target >= draft.Price)
                {
                    const f64 pushed = draft.Price - minPx;
                    target = (pushed >= minPx) ? Trade::SnapPriceToTick(pushed, spec.TickSize) : 0.0;
                    ResetNumberFieldState(fld);
                }
            };
            const bool isBuy = (draft.Side == Trade::OrderSide::Buy);
            pushGuard(draft.TpPrice, isBuy, state->ChartTpField);
            pushGuard(draft.SlPrice, !isBuy, state->ChartSlField);
        }

        if (state->ChartQtyInUsdt)
            draft.Quantity = (draft.Price > 0.0) ? Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / draft.Price, spec.LotSize) : 0.0;
        else
            state->ChartUsdtDraft = (draft.Price > 0.0) ? (floor(draft.Quantity * draft.Price * 100.0 + 0.5) / 100.0) : 0.0;

        ResetNumberFieldState(state->ChartPriceField);
        state->SyncedDraftRevision = ++draft.Revision;
    }

    void StepDraftTriggerByWheel(AppState* state, const Trade::InstrumentSpec& spec, f64 pxStep, i32 wheelSteps)
    {
        if (!state || wheelSteps == 0) return;
        Trade::Charts::ChartDraftOrder& draft = state->ChartView.Draft;
        const f64 minPx = spec.TickSize > 0.0 ? spec.TickSize : pxStep;
        f64 basePx = draft.TriggerPrice > 0.0 ? draft.TriggerPrice : (spec.LastPrice > 0.0 ? spec.LastPrice : minPx);
        f64 nextPx = basePx + (f64)wheelSteps * pxStep;
        if (nextPx < minPx) nextPx = minPx;
        draft.TriggerPrice = Trade::SnapPriceToTick(nextPx, spec.TickSize);
        if (draft.TriggerPrice < minPx) draft.TriggerPrice = Trade::SnapPriceToTick(minPx, spec.TickSize);
        if (draft.Type == Trade::OrderType::Market && state->ChartQtyInUsdt && draft.TriggerPrice > 0.0)
            draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / draft.TriggerPrice, spec.LotSize);
        ResetNumberFieldState(state->ChartTriggerField);
        state->SyncedDraftRevision = ++draft.Revision;
    }

    void StepDraftTpSlByWheel(AppState* state, const Trade::InstrumentSpec& spec, bool isTp, f64 curRefPx, f64 tpSlStep, f64 tickGuard,
                              i32 wheelSteps)
    {
        if (!state || wheelSteps == 0 || curRefPx <= 0.0) return;
        Trade::Charts::ChartDraftOrder& draft = state->ChartView.Draft;
        const bool isBuy = (draft.Side == Trade::OrderSide::Buy);
        const bool mustBeAbove = (isTp == isBuy);
        f64& targetPx = isTp ? draft.TpPrice : draft.SlPrice;
        const f64 seedMult = isTp ? (isBuy ? 1.02 : 0.98) : (isBuy ? 0.99 : 1.01);
        f64 nextPx = (targetPx > 0.0 ? targetPx : (curRefPx * seedMult)) + (f64)wheelSteps * tpSlStep;
        if (mustBeAbove)
        {
            const f64 minAllowed = curRefPx + tickGuard;
            if (nextPx < minAllowed) nextPx = minAllowed;
        }
        else
        {
            const f64 maxAllowed = curRefPx > tickGuard ? (curRefPx - tickGuard) : tickGuard;
            if (nextPx > maxAllowed) nextPx = maxAllowed;
            if (nextPx < tickGuard) nextPx = tickGuard;
        }
        targetPx = Trade::SnapPriceToTick(nextPx, spec.TickSize);
        ResetNumberFieldState(isTp ? state->ChartTpField : state->ChartSlField);
        state->SyncedDraftRevision = ++draft.Revision;
    }

    void BuildChartTpSlRow(AppState* state, const Trade::InstrumentSpec& spec, bool isTp, const SChar* rowId, const SChar* fieldId,
                           const SChar* label, Color labelCol, UI::NumberField::State* fieldState, f64* ioValue, f64 curRefPx, f64 tpSlStep,
                           f64 tickGuard, u8 pxDec, bool invalid, bool isLive)
    {
        UI::Element& rowEl = BeginWheelRow(rowId, 4);
        {
            UI::Text(S("l"), FrameText(label),
                     UI::TextOptions{}
                         .FontSize(Obsidian::HasCjk(label) ? 11 : 10)
                         .FontFamily(Obsidian::FontForText(label, true))
                         .FontColor(labelCol));
            const UI::NumberField::Result nr =
                UI::NumberField::Build(fieldId, fieldState, *ioValue,
                                       UI::NumberField::Options{}
                                           .Small()
                                           .Min(0.0)
                                           .Step(tpSlStep)
                                           .Decimals(pxDec)
                                           .Status(invalid ? UI::ValidationState::Error : UI::ValidationState::None)
                                           .Width(UI::SizePixels(166)));
            if (nr.Changed)
            {
                *ioValue = nr.Value > 0.0 ? Trade::SnapPriceToTick(nr.Value, spec.TickSize) : 0.0;
                state->SyncedDraftRevision = ++state->ChartView.Draft.Revision;
            }
            const i32 wheelSteps = ConsumeUnfocusedWheelSteps(rowEl, !isLive, fieldState);
            if (wheelSteps != 0) StepDraftTpSlByWheel(state, spec, isTp, curRefPx, tpSlStep, tickGuard, wheelSteps);
        }
        EndWheelRow(rowEl);
    }

    void BuildOrderExecutionPreviewBox(AppState* state, const Trade::OrderSubmitParams& params, bool compactCard)
    {
        if (!state || params.InstIdx >= state->Engine.InstrumentCount) return;
        const Trade::UiLang lang = state->Engine.Language;
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[params.InstIdx];
        const bool isZh = Trade::IsZh(lang);
        const bool isTrigger = (params.TriggerPrice > 0.0);

        Trade::OrderExecutionPreview prev = {};
        Trade::PreviewOrderExecution(&state->Engine, params, 0, &prev);

        SChar line1[128] = {};
        SChar line2[128] = {};
        Color col1 = Obsidian::CyanText();
        Color col2 = Obsidian::AccentText();
        Color borderCol = Obsidian::RingColor();

        if (!prev.Valid)
        {
            SStr_Copy(line1, isZh ? S("请输入有效委托数量与价格") : S("ENTER VALID SIZE & PRICE"));
            col1 = Obsidian::SteelText();
        }
        else if (prev.PostOnlyWouldCross)
        {
            SStr_Copy(line1, isZh ? S("⚠ 只做Maker将被拒：委托价穿过对手盘") : S("⚠ POST-ONLY REJECT: CROSSES SPREAD"));
            col1 = Obsidian::NegativeText();
            borderCol = Obsidian::NegativeBorder();
        }
        else if (prev.FokInsufficientLiquidity)
        {
            SStr_Copy(line1, isZh ? S("⚠ FOK 深度不足：限价内无法全部成交") : S("⚠ FOK: INSUFFICIENT DEPTH AT LIMIT"));
            col1 = Obsidian::NegativeText();
            borderCol = Obsidian::NegativeBorder();
        }
        else if (prev.TierLeverageExceeded)
        {
            SStr_Format(line1, isZh ? S("⚠ 超出分档杠杆上限（当前档 ≤%.1fx）") : S("⚠ EXCEEDS TIER LEVERAGE (MAX %.1fx)"),
                        prev.TierMaxLeverage);
            col1 = Obsidian::NegativeText();
            borderCol = Obsidian::NegativeBorder();
        }
        else if (prev.InsufficientCashOrHoldings)
        {
            const bool isSpotSell = (spec.Type == Trade::InstType::Spot && params.Side == Trade::OrderSide::Sell);
            if (isSpotSell)
                SStr_Copy(line1, isZh ? S("⚠ 可用现货余额不足（已扣除挂单）") : S("⚠ INSUFFICIENT SPOT HOLDINGS"));
            else if (params.ReduceOnly)
                SStr_Copy(line1, isZh ? S("⚠ 可平只减仓仓位不足") : S("⚠ INSUFFICIENT REDUCIBLE POSITION"));
            else
                SStr_Copy(line1, isZh ? S("⚠ 可用保证金/余额不足") : S("⚠ INSUFFICIENT AVAILABLE MARGIN"));
            col1 = Obsidian::NegativeText();
            borderCol = Obsidian::NegativeBorder();
        }
        else
        {
            SChar pxS[28];
            Trade::FormatPrice(pxS, 28, prev.EstAvgFillPx, spec.TickSize);
            if (isTrigger)
            {
                const SChar* basisTxt = (params.TriggerBasis == Trade::TriggerPriceBasis::Mark) ? (isZh ? S("标记") : S("MARK"))
                                                                                                : (isZh ? S("最新") : S("LAST"));
                const SChar* execTxt =
                    (params.OrdType == Trade::OrderType::Market) ? (isZh ? S("市价") : S("MKT")) : (isZh ? S("限价") : S("LMT"));
                SStr_Format(line1, isZh ? S("计划[%s/%s] 预估 %s · 零冻结") : S("STOP[%s/%s] EST %s · NO LOCK"), basisTxt, execTxt, pxS);
            }
            else if (prev.ImmediateTakerQty > 1e-12 && prev.RestingMakerQty > 1e-12)
            {
                SChar tS[20], mS[20];
                Trade::FormatQty(tS, 20, prev.ImmediateTakerQty);
                Trade::FormatQty(mS, 20, prev.RestingMakerQty);
                SStr_Format(line1, isZh ? S("拆单 吃 %s / 挂 %s · 均价 %s") : S("SPLIT T %s / M %s · %s"), tS, mS, pxS);
            }
            else if (prev.ImmediateTakerQty > 1e-12)
            {
                if (prev.SlippageBps >= 0.05)
                    SStr_Format(line1, isZh ? S("预估均价 %s · 滑点 %.1fbps") : S("VWAP %s · SLIP %.1fbps"), pxS, prev.SlippageBps);
                else
                    SStr_Format(line1, isZh ? S("预估均价 %s · 零滑点") : S("VWAP %s · 0.0bps"), pxS);
            }
            else
            {
                SStr_Format(line1, isZh ? S("挂单入簿 Maker @ %s") : S("PASSIVE MAKER @ %s"), pxS);
                col1 = Obsidian::SteelText();
            }
        }

        if (prev.Valid)
        {
            const f64 refPx = ResolveOrderRefPrice(params.OrdType, isTrigger, params.LimitPrice, params.TriggerPrice, spec.LastPrice);
            const bool hasRr = (!params.ReduceOnly && !(spec.Type == Trade::InstType::Spot && params.Side == Trade::OrderSide::Sell) &&
                                params.TpPrice > 0.0 && params.SlPrice > 0.0 && refPx > 0.0);
            if (prev.EstLiqPrice > 0.0)
            {
                SChar liqS[28];
                Trade::FormatPrice(liqS, 28, prev.EstLiqPrice, spec.TickSize);
                if (hasRr)
                {
                    const f64 dir = params.Side == Trade::OrderSide::Buy ? 1.0 : -1.0;
                    const f64 tpD = (params.TpPrice - refPx) * dir;
                    const f64 slD = (refPx - params.SlPrice) * dir;
                    const f64 rr = (slD > 1e-9 && tpD > 0.0) ? (tpD / slD) : 0.0;
                    SStr_Format(line2, isZh ? S("保证金 %.2fU · 强平 %s · R:R %.2f") : S("MGN %.2fU · LIQ %s · R:R %.2f"),
                                prev.EstMarginUsdt, liqS, rr);
                }
                else
                {
                    SStr_Format(line2, isZh ? S("保证金 %.2fU · 强平 %s · 费 %.2fU") : S("MGN %.2fU · LIQ %s · FEE %.2fU"),
                                prev.EstMarginUsdt, liqS, prev.EstFeeUsdt);
                }
            }
            else if (hasRr)
            {
                const f64 dir = params.Side == Trade::OrderSide::Buy ? 1.0 : -1.0;
                const f64 tpD = (params.TpPrice - refPx) * dir;
                const f64 slD = (refPx - params.SlPrice) * dir;
                const f64 tpU = (tpD > 0.0 ? tpD : 0.0) * params.Quantity;
                const f64 slU = (slD > 0.0 ? slD : 0.0) * params.Quantity;
                const f64 rr = slU > 1e-6 ? (tpU / slU) : 0.0;
                Trade::I18n::FormatChartRrSummary(line2, 128, lang, tpU, slU, rr);
            }
            else
            {
                SStr_Format(line2, isZh ? S("保证金 %.2fU · 预估费 %.2fU") : S("MGN %.2fU · EST FEE %.2fU"), prev.EstMarginUsdt,
                            prev.EstFeeUsdt);
            }
        }

        UI::BeginContainer(compactCard ? S("co_preview_box") : S("ticket_preview_box"), UI::ElementOptions{}
                                                                                            .Width(UI::SizeFill())
                                                                                            .Padding(UI::Padding(3, 6))
                                                                                            .Column()
                                                                                            .Gap(1)
                                                                                            .BackgroundColor(Obsidian::SunkenBg())
                                                                                            .Border(UI::Border(1))
                                                                                            .BorderColor(borderCol));
        {
            UI::Text(S("l1"), FrameText(line1),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(isZh ? 11 : 10)
                         .TabularNums(true)
                         .FontFamily(Obsidian::FontForText(line1, true))
                         .FontColor(col1)
                         .TextWrap(UI::TextWrap::Wrap));
            if (line2[0] != u'\0')
            {
                UI::Text(S("l2"), FrameText(line2),
                         UI::TextOptions{}
                             .Width(UI::SizeFill())
                             .FontSize(isZh ? 11 : 10)
                             .TabularNums(true)
                             .FontFamily(Obsidian::FontForText(line2, true))
                             .FontColor(col2)
                             .TextWrap(UI::TextWrap::Wrap));
            }
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
