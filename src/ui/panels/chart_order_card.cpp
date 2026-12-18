#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/endfield_theme.h"
#include "ui/chart/chart_canvas.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        void RenderFloatingOrderCardBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool dark = Endfield::IsDark();
            const Color top = dark ? Color(0x1F, 0x22, 0x28, 248) : Color(0xFC, 0xFC, 0xF9, 250);
            const Color bot = dark ? Color(0x16, 0x18, 0x1D, 250) : Color(0xF0, 0xF0, 0xEA, 252);
            const Color ring = dark ? Endfield::Tokens::Yellow.WithOpacity(0.55f) : Color(0x8E8012);
            Endfield::DrawChamferPlate(r, top, bot, ring, 9.0f, !dark);
            if (r.Right - r.Left > 64)
            {
                Renderer::FillRect({r.Left + 1, r.Top, r.Left + 52, r.Top + 2}, Endfield::Tokens::Yellow);
            }
        }

        bool BuildChartUnitPill(const SChar* id, const SChar* label, bool active)
        {
            const UI::ElementRenderFn bgFn = active ? Endfield::RenderActiveOverlayBtnBg : Endfield::RenderToolbarPillBg;
            const Color textCol = active ? Endfield::CyanInk() : Endfield::SecondaryText();
            UI::Button::Begin(id, UI::Button::Options{}
                                      .FlexShrink(0)
                                      .Height(UI::SizePixels(18))
                                      .Padding(UI::Padding(0, 4))
                                      .Border(UI::Border(0))
                                      .BackgroundColor(Color(0, 0, 0, 0))
                                      .JustifyContent(UI::JustifyContent::Center)
                                      .AlignItems(UI::AlignItems::Center)
                                      .KeyboardFocusable(false)
                                      .PixelSnapping(false)
                                      .SuppressInteractionOverlays()
                                      .RenderBackground(bgFn));
            {
                UI::TextOptions txtOpts{};
                txtOpts.FontSize(9).FontFamily(Endfield::FontForText(label, false)).FontColor(textCol).TextWrap(UI::TextWrap::NoWrap);
                if (active) txtOpts.Bold();
                UI::Text(S("lbl"), FrameText(label), txtOpts);
            }
            const UI::ElementResult res = UI::Button::End();
            if (res.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
            return res.Activated();
        }

        UI::Element& BeginWheelRow(const SChar* id, u16 gap = 4)
        {
            UI::Element& el = UI::MakeElement(id, UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Row()
                                                      .AlignItems(UI::AlignItems::Center)
                                                      .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                      .Gap(gap)
                                                      .Overflow(UI::Overflow::Scroll)
                                                      .HideScrollbar());
            UI::BeginParent(&el);
            return el;
        }

        void EndWheelRow(UI::Element& el)
        {
            UI::EndParent();
            (void)UI::ResultFromElement(&el);
        }

        i32 ComputeHoverWheelSteps(const UI::Event& evt, UI::WheelDelta wheel)
        {
            if (wheel.Y == 0.0f) return 0;
            i32 steps = (evt.ScrollUnit == ::Input::ScrollUnit::Line) ? (i32)roundf(-evt.ScrollDeltaY) : (i32)roundf(-wheel.Y / 28.0f);
            if (steps == 0) steps = (wheel.Y < 0.0f) ? 1 : -1;
            if ((evt.Modifiers & ::Input::Modifier::Shift) != 0) steps *= 10;
            return steps;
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
                if (draft.Side == Trade::OrderSide::Buy)
                {
                    if (draft.TpPrice > 0.0 && draft.TpPrice <= draft.Price)
                    {
                        draft.TpPrice = Trade::SnapPriceToTick(draft.Price + minPx, spec.TickSize);
                        ResetNumberFieldState(state->ChartTpField);
                    }
                    if (draft.SlPrice > 0.0 && draft.SlPrice >= draft.Price)
                    {
                        const f64 pushed = draft.Price - minPx;
                        draft.SlPrice = (pushed >= minPx) ? Trade::SnapPriceToTick(pushed, spec.TickSize) : 0.0;
                        ResetNumberFieldState(state->ChartSlField);
                    }
                }
                else
                {
                    if (draft.TpPrice > 0.0 && draft.TpPrice >= draft.Price)
                    {
                        const f64 pushed = draft.Price - minPx;
                        draft.TpPrice = (pushed >= minPx) ? Trade::SnapPriceToTick(pushed, spec.TickSize) : 0.0;
                        ResetNumberFieldState(state->ChartTpField);
                    }
                    if (draft.SlPrice > 0.0 && draft.SlPrice <= draft.Price)
                    {
                        draft.SlPrice = Trade::SnapPriceToTick(draft.Price + minPx, spec.TickSize);
                        ResetNumberFieldState(state->ChartSlField);
                    }
                }
            }

            if (state->ChartQtyInUsdt)
                draft.Quantity =
                    (draft.Price > 0.0) ? Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / draft.Price, spec.LotSize) : 0.0;
            else
                state->ChartUsdtDraft = (draft.Price > 0.0) ? (floor(draft.Quantity * draft.Price * 100.0 + 0.5) / 100.0) : 0.0;

            ResetNumberFieldState(state->ChartPriceField);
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
                               const SChar* label, Color labelCol, UI::NumberField::State* fieldState, f64* ioValue, f64 curRefPx,
                               f64 tpSlStep, f64 tickGuard, u8 pxDec, bool invalid, bool isLive)
        {
            UI::Element& rowEl = BeginWheelRow(rowId, 4);
            {
                UI::Text(S("l"), FrameText(label),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(label, true)).FontColor(labelCol));
                const UI::NumberField::Result nr =
                    UI::NumberField::Build(fieldId, fieldState, *ioValue,
                                           UI::NumberField::Options{}
                                               .Small()
                                               .Min(0.0)
                                               .Step(tpSlStep)
                                               .Decimals(pxDec)
                                               .Status(invalid ? UI::ValidationState::Error : UI::ValidationState::None)
                                               .Width(UI::SizePixels(178)));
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
    } // namespace

    // =========================================================================
    // Chart-Direct Floating Order Card (Right-Click / Spacebar)
    // =========================================================================
    void BuildFloatingChartOrderCard(AppState* state)
    {
        Trade::Charts::ChartDraftOrder& draft = state->ChartView.Draft;
        if (!draft.Active) return;

        // Single-press Esc dismissal even when an inner NumberField currently holds active focus
        if (!state->Engine.Confirm.Active && UI::CancelPressed())
        {
            ResetChartOrderFields(state);
            Trade::Charts::DismissChartOrder(&state->ChartView);
            UI::ClearKeyboardFocus();
            return;
        }

        const Trade::UiLang lang = state->Engine.Language;
        const bool isLive = (state->Engine.Mode == Trade::TradingMode::Live);
        const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&state->Engine);
        const u8 pxDec = PriceDecimalsForTick(spec.TickSize);
        const u8 qtyDec = QtyDecimalsForLot(spec.LotSize);
        const f64 pxStep = EffectiveNumberFieldStep(spec.TickSize, pxDec);
        const f64 tpSlStep = EffectiveNumberFieldStep(spec.TickSize * 10.0, pxDec);
        const f64 qtyStep = EffectiveNumberFieldStep(spec.LotSize, qtyDec);
        const f64 maxLev = EffectiveMaxLeverage(spec);
        const f64 minOrdQty = EffectiveMinOrderQty(spec);

        if (spec.Type == Trade::InstType::Spot)
            draft.Leverage = 1.0;
        else if (draft.Leverage > maxLev)
            draft.Leverage = maxLev;

        const f64 refPx = (draft.Type == Trade::OrderType::Limit && draft.Price > 0.0) ? draft.Price : spec.LastPrice;
        if (draft.Revision != state->SyncedDraftRevision)
        {
            state->SyncedDraftRevision = draft.Revision;
            state->ChartUsdtDraft = (refPx > 0.0) ? (floor(draft.Quantity * refPx * 100.0 + 0.5) / 100.0) : 0.0;
            ResetChartOrderFields(state);
        }
        const bool allowTpSl = !(spec.Type == Trade::InstType::Spot && draft.Side == Trade::OrderSide::Sell);
        if (!allowTpSl && (draft.TpPrice > 0.0 || draft.SlPrice > 0.0))
        {
            draft.TpPrice = 0.0;
            draft.SlPrice = 0.0;
            ResetNumberFieldState(state->ChartTpField);
            ResetNumberFieldState(state->ChartSlField);
            state->SyncedDraftRevision = ++draft.Revision;
        }

        const Size32 winSz = UI::GetWindowSize();
        const u16 maxCardH = (u16)(winSz.Height > 440 ? (winSz.Height - 120) : 320);
        const bool lockCardWheel = (winSz.Height >= 460);

        UI::ElementOptions cardOpts = UI::ElementOptions{}
                                          .Position(UI::Position::Absolute)
                                          .Inset(UI::Inset(8, 58, UI::InsetAuto, UI::InsetAuto))
                                          .Layer(UI::Layer::Overlay)
                                          .Width(UI::SizePixels(262))
                                          .MaxHeight(UI::SizePixels(maxCardH))
                                          .Padding(UI::Padding(7, 9))
                                          .Column()
                                          .Gap(3)
                                          .Hoverable()
                                          .Clickable()
                                          .PixelSnapping(false)
                                          .RenderBackground(RenderFloatingOrderCardBg);
        if (lockCardWheel)
            cardOpts.Overflow(UI::Overflow::Scroll).HideScrollbar();
        else
            cardOpts.Overflow(UI::Overflow::Auto);

        UI::Element& cardEl =
            lockCardWheel ? UI::MakeElement(S("chart_ord_card"), cardOpts) : UI::BeginContainer(S("chart_ord_card"), cardOpts);
        if (lockCardWheel) UI::BeginParent(&cardEl);
        {
            // Header row + close button
            UI::BeginContainer(S("co_hdr"), UI::ElementOptions{}
                                                .Width(UI::SizeFill())
                                                .Row()
                                                .AlignItems(UI::AlignItems::Center)
                                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                .Gap(4));
            {
                const SChar* ttl = I18n::ChartOrderCardTitle(lang);
                UI::Text(S("ttl"), FrameText(ttl),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(10)
                             .Bold()
                             .FontFamily(Endfield::FontForText(ttl, false))
                             .FontColor(Endfield::AccentInk())
                             .TextWrap(UI::TextWrap::NoWrap));

                if (BuildToolbarPill(S("chart_ord_close"), S("×"), false, false, 18, 6, 11))
                {
                    ResetChartOrderFields(state);
                    Trade::Charts::DismissChartOrder(&state->ChartView);
                }
            }
            UI::EndContainer();

            // Side selector: chart_ord_buy / chart_ord_sell
            UI::BeginContainer(S("co_side"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
            {
                const bool isBuy = (draft.Side == Trade::OrderSide::Buy);
                auto applySide = [&](Trade::OrderSide targetSide)
                {
                    if (draft.Side == targetSide) return;
                    const Trade::OrderSide prevSide = draft.Side;
                    draft.Side = targetSide;
                    AdjustTpSlForSideChange(spec, prevSide, draft.Side, refPx, &draft.TpPrice, &draft.SlPrice);
                    ResetNumberFieldState(state->ChartTpField);
                    ResetNumberFieldState(state->ChartSlField);
                    state->SyncedDraftRevision = ++draft.Revision;
                };
                const UI::Button::Result buyRes =
                    UI::Button::Build(S("chart_ord_buy"), FrameText(I18n::ChartOrderBuyLong(lang, spec.Type)),
                                      isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false)
                                            : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false));
                if (buyRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                if (buyRes.Activated()) applySide(Trade::OrderSide::Buy);

                const UI::Button::Result sellRes =
                    UI::Button::Build(S("chart_ord_sell"), FrameText(I18n::ChartOrderSellShort(lang, spec.Type)),
                                      !isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Danger().KeyboardFocusable(false)
                                             : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false));
                if (sellRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                if (sellRes.Activated()) applySide(Trade::OrderSide::Sell);
            }
            UI::EndContainer();

            // Order Type row (chart_ord_limit / chart_ord_mkt + chart_chk_post_only on Limit)
            UI::BeginContainer(
                S("co_type"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(4, 3));
            {
                const bool isLim = (draft.Type == Trade::OrderType::Limit);
                if (BuildToolbarPill(S("chart_ord_limit"), I18n::ChartOrderLimit(lang), isLim, false, 20, 8, 10))
                {
                    draft.Type = Trade::OrderType::Limit;
                    if (draft.Price <= 0.0) draft.Price = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                    if (state->ChartQtyInUsdt && draft.Price > 0.0)
                        draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / draft.Price, spec.LotSize);
                    ResetNumberFieldState(state->ChartPriceField);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_mkt"), I18n::ChartOrderMarket(lang), !isLim, false, 20, 8, 10))
                {
                    draft.Type = Trade::OrderType::Market;
                    if (state->ChartQtyInUsdt && spec.LastPrice > 0.0)
                        draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / spec.LastPrice, spec.LotSize);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (isLim)
                {
                    UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));
                    const SChar* poLbl = Trade::Tr(lang, S("只做Maker"), S("Post-only"));
                    if (UI::Checkbox::Build(S("chart_chk_post_only"), state->ChartPostOnly, FrameText(poLbl),
                                            UI::Checkbox::Options{}.KeyboardFocusable(false))
                            .Toggled)
                    {
                        state->ChartPostOnly = !state->ChartPostOnly;
                    }
                }
            }
            UI::EndContainer();

            // Dedicated SWAP Leverage row (dynamic contract MaxLeverage cap)
            if (spec.Type == Trade::InstType::Swap)
            {
                UI::BeginContainer(S("co_lev_row"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Row()
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                        .Gap(3));
                {
                    SChar levLbl[28];
                    SStr_Format(levLbl, Trade::IsZh(lang) ? S("杠杆 ≤%.0fx") : S("LEV ≤%.0fx"), maxLev);
                    UI::Text(
                        S("l"), FrameText(levLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(levLbl, true)).FontColor(Endfield::SteelText()));

                    UI::BeginContainer(S("pills"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(3));
                    {
                        f64 levs[5] = {};
                        const u32 levCount = BuildLeveragePresets(spec, levs);
                        for (u32 li = 0; li < levCount; li++)
                        {
                            SChar lid[20], llbl[10];
                            SStr_Format(lid, S("chart_lev_%u"), li);
                            SStr_Format(llbl, S("%.0fx"), levs[li]);
                            const bool sel = fabs(draft.Leverage - levs[li]) < 0.1;
                            if (BuildToolbarPill(UI::CopyFrameText(lid), llbl, sel, true, 19, 6, 9))
                            {
                                draft.Leverage = levs[li];
                                state->SyncedDraftRevision = ++draft.Revision;
                            }
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }

            // Price row (Limit NumberField or hover-wheelable Market price pill that auto-promotes to Limit on wheel/click)
            UI::Element& pxRowEl = BeginWheelRow(S("co_px_row"), 4);
            {
                const SChar* pxLbl = I18n::ChartOrderPrice(lang);
                UI::Text(S("l"), FrameText(pxLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(pxLbl, true)).FontColor(Endfield::SteelText()));
                if (draft.Type == Trade::OrderType::Limit)
                {
                    const UI::NumberField::Result pr = UI::NumberField::Build(
                        S("chart_ord_px"), state->ChartPriceField, draft.Price,
                        UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDec).Width(UI::SizePixels(178)));
                    if (pr.Changed)
                    {
                        draft.Price = Trade::SnapPriceToTick(pr.Value, spec.TickSize);
                        if (state->ChartQtyInUsdt && draft.Price > 0.0)
                            draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / draft.Price, spec.LotSize);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                else
                {
                    SChar mktPxStr[28], mktTag[64];
                    Trade::FormatPrice(mktPxStr, 28, spec.LastPrice, spec.TickSize);
                    SStr_Format(mktTag, Trade::IsZh(lang) ? S("市价 %s · 滚轮限价") : S("MKT %s · WHEEL"), mktPxStr);
                    if (BuildToolbarPill(S("chart_ord_mkt_px"), mktTag, false, false, 24, 8, 9) && !isLive)
                    {
                        draft.Type = Trade::OrderType::Limit;
                        draft.Price = Trade::SnapPriceToTick(spec.LastPrice > 0.0 ? spec.LastPrice : draft.Price, spec.TickSize);
                        ResetNumberFieldState(state->ChartPriceField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                }

                const UI::NumberField::State* focusGuard = (draft.Type == Trade::OrderType::Limit) ? state->ChartPriceField : nullptr;
                const i32 pxWheelSteps = ConsumeUnfocusedWheelSteps(pxRowEl, !isLive, focusGuard);
                if (pxWheelSteps != 0) StepDraftPriceByWheel(state, spec, pxStep, allowTpSl, pxWheelSteps);
            }
            EndWheelRow(pxRowEl);

            const f64 curRefPx = (draft.Type == Trade::OrderType::Limit && draft.Price > 0.0) ? draft.Price : spec.LastPrice;

            // Quantity field + [<Base> | USDT] unit toggle + hover-wheel stepping
            UI::Element& qtyRowEl = BeginWheelRow(S("co_qty_row"), 3);
            {
                UI::BeginContainer(S("q_lhs"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(2));
                {
                    const SChar* qLbl = I18n::ChartOrderQty(lang);
                    UI::Text(S("l"), FrameText(qLbl),
                             UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(qLbl, true)).FontColor(Endfield::SteelText()));
                    const SChar* baseLbl = spec.BaseCcy[0] ? spec.BaseCcy : S("BASE");
                    if (BuildChartUnitPill(S("chart_unit_base"), baseLbl, !state->ChartQtyInUsdt) && state->ChartQtyInUsdt)
                    {
                        state->ChartQtyInUsdt = false;
                        if (curRefPx > 0.0) draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / curRefPx, spec.LotSize);
                        ResetNumberFieldState(state->ChartQtyField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildChartUnitPill(S("chart_unit_usdt"), S("USDT"), state->ChartQtyInUsdt) && !state->ChartQtyInUsdt)
                    {
                        state->ChartQtyInUsdt = true;
                        state->ChartUsdtDraft = (curRefPx > 0.0) ? (floor(draft.Quantity * curRefPx * 100.0 + 0.5) / 100.0) : 0.0;
                        ResetNumberFieldState(state->ChartQtyField);
                    }
                }
                UI::EndContainer();

                auto syncQtyFromInput = [&](f64 rawVal, bool clampMinLot)
                {
                    if (state->ChartQtyInUsdt)
                    {
                        state->ChartUsdtDraft = rawVal >= 0.0 ? (floor(rawVal * 100.0 + 0.5) / 100.0) : 0.0;
                        draft.Quantity =
                            (curRefPx > 0.0) ? Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / curRefPx, spec.LotSize) : 0.0;
                    }
                    else
                    {
                        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : qtyStep;
                        const f64 clamped = (clampMinLot && rawVal < lot) ? lot : (rawVal >= 0.0 ? rawVal : 0.0);
                        draft.Quantity = Trade::SnapQtyToLot(clamped, spec.LotSize);
                        state->ChartUsdtDraft = (curRefPx > 0.0) ? (floor(draft.Quantity * curRefPx * 100.0 + 0.5) / 100.0) : 0.0;
                    }
                    state->SyncedDraftRevision = ++draft.Revision;
                };

                const UI::NumberField::Result qr = UI::NumberField::Build(S("chart_ord_qty"), state->ChartQtyField,
                                                                          state->ChartQtyInUsdt ? state->ChartUsdtDraft : draft.Quantity,
                                                                          UI::NumberField::Options{}
                                                                              .Small()
                                                                              .Min(0.0)
                                                                              .Step(state->ChartQtyInUsdt ? 100.0 : qtyStep)
                                                                              .Decimals(state->ChartQtyInUsdt ? (u8)2 : qtyDec)
                                                                              .Width(UI::SizePixels(134)));
                if (qr.Changed) syncQtyFromInput(qr.Value, false);

                const i32 qtyWheelSteps = ConsumeUnfocusedWheelSteps(qtyRowEl, !isLive, state->ChartQtyField);
                if (qtyWheelSteps != 0)
                {
                    const f64 baseVal = state->ChartQtyInUsdt ? state->ChartUsdtDraft : draft.Quantity;
                    const f64 stepVal = state->ChartQtyInUsdt ? 100.0 : qtyStep;
                    syncQtyFromInput(baseVal + (f64)qtyWheelSteps * stepVal, true);
                    ResetNumberFieldState(state->ChartQtyField);
                }
            }
            EndWheelRow(qtyRowEl);

            const bool belowMinQty = (draft.Quantity + 1e-12 < minOrdQty);
            if (state->ChartQtyInUsdt || (draft.Quantity > 0.0 && belowMinQty))
            {
                SChar qBuf[24], minBuf[24], hintBuf[96];
                Trade::FormatQty(qBuf, 24, draft.Quantity);
                Trade::FormatQty(minBuf, 24, minOrdQty);
                if (belowMinQty)
                    SStr_Format(hintBuf, Trade::IsZh(lang) ? S("≈ %s %s · 最小 %s") : S("≈ %s %s · Min %s"), qBuf, spec.BaseCcy, minBuf);
                else
                    SStr_Format(hintBuf, Trade::IsZh(lang) ? S("≈ %s %s (最小 %s)") : S("≈ %s %s (Min %s)"), qBuf, spec.BaseCcy, minBuf);
                UI::Text(S("co_unit_hint"), FrameText(hintBuf),
                         UI::TextOptions{}
                             .Width(UI::SizeFill())
                             .FontSize(9)
                             .FontFamily(Endfield::FontForText(hintBuf, true))
                             .FontColor(belowMinQty ? Endfield::NegativeInk() : Endfield::CyanInk())
                             .TextWrap(UI::TextWrap::Wrap));
            }

            UI::BeginContainer(S("co_pct_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
            {
                const f64 c_pcts[3] = {0.25, 0.50, 1.0};
                const SChar* c_pctIds[3] = {S("chart_ord_pct_25"), S("chart_ord_pct_50"), S("chart_ord_pct_100")};
                const SChar* c_pctLbls[3] = {S("25%"), S("50%"), I18n::TicketMaxBtn(lang)};
                for (u32 pi = 0; pi < 3; pi++)
                {
                    if (BuildToolbarPill(c_pctIds[pi], c_pctLbls[pi], false, false, 19, 7, 9))
                    {
                        draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, draft.Type, curRefPx, draft.Leverage, c_pcts[pi]);
                        state->ChartUsdtDraft = (curRefPx > 0.0) ? (floor(draft.Quantity * curRefPx * 100.0 + 0.5) / 100.0) : 0.0;
                        ResetNumberFieldState(state->ChartQtyField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                if (allowTpSl)
                {
                    if (BuildToolbarPill(S("chart_ord_tp_preset"), S("+TP"), draft.TpPrice > 0.0, true, 19, 6, 9))
                    {
                        draft.TpPrice =
                            (draft.TpPrice > 0.0)
                                ? 0.0
                                : Trade::SnapPriceToTick(curRefPx * (draft.Side == Trade::OrderSide::Buy ? 1.02 : 0.98), spec.TickSize);
                        ResetNumberFieldState(state->ChartTpField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_sl_preset"), S("+SL"), draft.SlPrice > 0.0, true, 19, 6, 9))
                    {
                        draft.SlPrice =
                            (draft.SlPrice > 0.0)
                                ? 0.0
                                : Trade::SnapPriceToTick(curRefPx * (draft.Side == Trade::OrderSide::Buy ? 0.99 : 1.01), spec.TickSize);
                        ResetNumberFieldState(state->ChartSlField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                }
            }
            UI::EndContainer();

            const bool tpInvalid = allowTpSl && IsTpPriceInvalid(spec.Type, draft.Side, curRefPx, draft.TpPrice);
            const bool slInvalid = allowTpSl && IsSlPriceInvalid(spec.Type, draft.Side, curRefPx, draft.SlPrice);

            if (allowTpSl)
            {
                const f64 tickGuard = spec.TickSize > 0.0 ? spec.TickSize : pxStep;
                BuildChartTpSlRow(state, spec, true, S("co_tp_row"), S("chart_ord_tp"), I18n::ChartOrderTp(lang), Endfield::PositiveInk(),
                                  state->ChartTpField, &draft.TpPrice, curRefPx, tpSlStep, tickGuard, pxDec, tpInvalid, isLive);
                BuildChartTpSlRow(state, spec, false, S("co_sl_row"), S("chart_ord_sl"), I18n::ChartOrderSl(lang), Endfield::NegativeInk(),
                                  state->ChartSlField, &draft.SlPrice, curRefPx, tpSlStep, tickGuard, pxDec, slInvalid, isLive);
            }

            // Live Read-Only notice, TP/SL error feedback, or R:R / Est Margin telemetry line
            SChar rrLine[120];
            Color rrColor = Endfield::AccentInk();
            if (isLive)
            {
                SStr_Copy(rrLine,
                          Trade::Tr(lang, S("实盘只读模式 — 切换至「模拟盘」可下单"), S("LIVE READ-ONLY — SWITCH TO SIM TO TRADE")));
                rrColor = Endfield::CyanInk();
            }
            else if (tpInvalid || slInvalid)
            {
                SStr_Copy(rrLine,
                          (draft.Side == Trade::OrderSide::Buy)
                              ? Trade::Tr(lang, S("止盈需高于委托价，止损需低于委托价"), S("BUY: TP must be > entry, SL < entry"))
                              : Trade::Tr(lang, S("做空止盈需低于委托价，止损需高于委托价"), S("SHORT: TP must be < entry, SL > entry")));
                rrColor = Endfield::NegativeInk();
            }
            else if (allowTpSl && draft.TpPrice > 0.0 && draft.SlPrice > 0.0 && curRefPx > 0.0)
            {
                const f64 dir = draft.Side == Trade::OrderSide::Buy ? 1.0 : -1.0;
                const f64 tpDist = (draft.TpPrice - curRefPx) * dir;
                const f64 slDist = (curRefPx - draft.SlPrice) * dir;
                const f64 tpUsdt = (tpDist > 0.0 ? tpDist : 0.0) * draft.Quantity;
                const f64 slUsdt = (slDist > 0.0 ? slDist : 0.0) * draft.Quantity;
                const f64 rr = slUsdt > 1e-6 ? (tpUsdt / slUsdt) : 0.0;
                I18n::FormatChartRrSummary(rrLine, 120, lang, tpUsdt, slUsdt, rr);
            }
            else
            {
                const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : (draft.Leverage > 1.0 ? draft.Leverage : 1.0);
                I18n::FormatEstMargin(rrLine, 120, lang, (curRefPx * draft.Quantity) / lev);
            }
            UI::Text(S("co_rr"), FrameText(rrLine),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(9)
                         .FontFamily(Endfield::FontForText(rrLine, true))
                         .FontColor(rrColor)
                         .TextWrap(UI::TextWrap::Wrap));

            // Cancel & Signal-Yellow Submit buttons
            UI::BeginContainer(S("co_acts"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
            {
                if (UI::Button::Build(S("chart_ord_cancel"), FrameText(I18n::ChartOrderCancel(lang)),
                                      UI::Button::Options{}.Small().Secondary().KeyboardFocusable(false))
                        .Activated())
                {
                    ResetChartOrderFields(state);
                    Trade::Charts::DismissChartOrder(&state->ChartView);
                }

                UI::Button::Begin(S("chart_ord_submit"), UI::Button::Options{}
                                                             .FlexGrow(1)
                                                             .Height(UI::SizePixels(27))
                                                             .Border(UI::Border(isLive ? 1 : 0))
                                                             .BorderColor(Endfield::SubtleRingColor())
                                                             .BackgroundColor(Endfield::WellBg())
                                                             .JustifyContent(UI::JustifyContent::Center)
                                                             .AlignItems(UI::AlignItems::Center)
                                                             .KeyboardFocusable(false)
                                                             .Disabled(isLive)
                                                             .PixelSnapping(false)
                                                             .SuppressInteractionOverlays()
                                                             .RenderBackground(isLive ? nullptr : Endfield::RenderPrimaryYellowBtnBg));
                {
                    const SChar* subTxt = isLive ? Trade::Tr(lang, S("实盘只读"), S("READ-ONLY")) : I18n::ChartOrderSubmit(lang);
                    UI::Text(S("lbl"), FrameText(subTxt),
                             UI::TextOptions{}
                                 .FontSize(11)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(subTxt, false))
                                 .FontColor(isLive ? Endfield::SteelText() : Endfield::Tokens::NearBlack));
                }
                const UI::ElementResult subRes = UI::Button::End();
                if (subRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                if (subRes.Activated() && !isLive)
                {
                    const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : draft.Leverage;
                    const f64 subTp = allowTpSl ? draft.TpPrice : 0.0;
                    const f64 subSl = allowTpSl ? draft.SlPrice : 0.0;
                    const bool subPostOnly = (draft.Type == Trade::OrderType::Limit) && state->ChartPostOnly;
                    const bool ok = Trade::StageOrSubmitOrder(
                        &state->Engine, state->Engine.SelectedInstrument, draft.Side, draft.Type, draft.Price, draft.Quantity, lev, subTp,
                        subSl, false, Trade::OrderSource::Manual, state->Engine.Prefs.UseChartOrderConfirm, NowSeconds(), subPostOnly);
                    if (ok)
                    {
                        ResetChartOrderFields(state);
                        Trade::Charts::DismissChartOrder(&state->ChartView);
                    }
                }
            }
            UI::EndContainer();

            if (lockCardWheel)
            {
                UI::ReportScrollEnds(&cardEl, false, false, false, false);
                const bool anyFieldFocused =
                    UI::NumberField::IsFocused(state->ChartPriceField) || UI::NumberField::IsFocused(state->ChartQtyField) ||
                    UI::NumberField::IsFocused(state->ChartTpField) || UI::NumberField::IsFocused(state->ChartSlField);
                UI::ConsumeScrollEvents(cardEl.ID, UI::ScrollAxes::Both,
                                        [&](const UI::Event& evt, UI::WheelDelta wheel)
                                        {
                                            if (!isLive && !anyFieldFocused)
                                            {
                                                StepDraftPriceByWheel(state, spec, pxStep, allowTpSl, ComputeHoverWheelSteps(evt, wheel));
                                            }
                                        });
                UI::EndParent();
                (void)UI::ResultFromElement(&cardEl);
            }
            else
            {
                UI::EndContainer();
            }
        }
    }
} // namespace Trade::Panels
