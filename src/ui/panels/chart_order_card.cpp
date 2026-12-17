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

        if (draft.Revision != state->SyncedDraftRevision)
        {
            state->SyncedDraftRevision = draft.Revision;
            ResetChartOrderFields(state);
        }

        const f64 refPx = (draft.Type == Trade::OrderType::Limit && draft.Price > 0.0) ? draft.Price : spec.LastPrice;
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

        UI::BeginContainer(S("chart_ord_card"), UI::ElementOptions{}
                                                    .Position(UI::Position::Absolute)
                                                    .Inset(UI::Inset(8, 58, UI::InsetAuto, UI::InsetAuto))
                                                    .Layer(UI::Layer::Overlay)
                                                    .Width(UI::SizePixels(262))
                                                    .MaxHeight(UI::SizePixels(maxCardH))
                                                    .Padding(UI::Padding(7, 9))
                                                    .Column()
                                                    .Gap(3)
                                                    .Overflow(UI::Overflow::Auto)
                                                    .Hoverable()
                                                    .Clickable()
                                                    .PixelSnapping(false)
                                                    .RenderBackground(RenderFloatingOrderCardBg));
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
                const UI::Button::Result buyRes =
                    UI::Button::Build(S("chart_ord_buy"), FrameText(I18n::ChartOrderBuyLong(lang, spec.Type)),
                                      isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false)
                                            : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false));
                if (buyRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                if (buyRes.Activated() && draft.Side != Trade::OrderSide::Buy)
                {
                    const Trade::OrderSide prevSide = draft.Side;
                    draft.Side = Trade::OrderSide::Buy;
                    AdjustTpSlForSideChange(spec, prevSide, draft.Side, refPx, &draft.TpPrice, &draft.SlPrice);
                    ResetNumberFieldState(state->ChartTpField);
                    ResetNumberFieldState(state->ChartSlField);
                    state->SyncedDraftRevision = ++draft.Revision;
                }

                const UI::Button::Result sellRes =
                    UI::Button::Build(S("chart_ord_sell"), FrameText(I18n::ChartOrderSellShort(lang, spec.Type)),
                                      !isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Danger().KeyboardFocusable(false)
                                             : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false));
                if (sellRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                if (sellRes.Activated() && draft.Side != Trade::OrderSide::Sell)
                {
                    const Trade::OrderSide prevSide = draft.Side;
                    draft.Side = Trade::OrderSide::Sell;
                    AdjustTpSlForSideChange(spec, prevSide, draft.Side, refPx, &draft.TpPrice, &draft.SlPrice);
                    ResetNumberFieldState(state->ChartTpField);
                    ResetNumberFieldState(state->ChartSlField);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
            }
            UI::EndContainer();

            // Order Type row (chart_ord_limit / chart_ord_mkt)
            UI::BeginContainer(S("co_type"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(4));
            {
                const bool isLim = (draft.Type == Trade::OrderType::Limit);
                if (BuildToolbarPill(S("chart_ord_limit"), I18n::ChartOrderLimit(lang), isLim, false, 20, 8, 10))
                {
                    draft.Type = Trade::OrderType::Limit;
                    if (draft.Price <= 0.0) draft.Price = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                    ResetNumberFieldState(state->ChartPriceField);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_mkt"), I18n::ChartOrderMarket(lang), !isLim, false, 20, 8, 10))
                {
                    draft.Type = Trade::OrderType::Market;
                    state->SyncedDraftRevision = ++draft.Revision;
                }
            }
            UI::EndContainer();

            // Dedicated SWAP Leverage row (prevents English LIMIT + MARKET + 1x..20x overflow)
            if (spec.Type == Trade::InstType::Swap)
            {
                UI::BeginContainer(S("co_lev_row"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Row()
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                        .Gap(3));
                {
                    const SChar* levLbl = Trade::Tr(lang, S("杠杆"), S("LEV"));
                    UI::Text(
                        S("l"), FrameText(levLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(levLbl, true)).FontColor(Endfield::SteelText()));

                    UI::BeginContainer(S("pills"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(3));
                    {
                        constexpr f64 c_levs[] = {1.0, 3.0, 5.0, 10.0, 20.0};
                        for (u32 li = 0; li < 5; li++)
                        {
                            SChar lid[20], llbl[10];
                            SStr_Format(lid, S("chart_lev_%u"), li);
                            SStr_Format(llbl, S("%.0fx"), c_levs[li]);
                            const bool sel = fabs(draft.Leverage - c_levs[li]) < 0.1;
                            if (BuildToolbarPill(UI::CopyFrameText(lid), llbl, sel, true, 19, 6, 9))
                            {
                                draft.Leverage = c_levs[li];
                                state->SyncedDraftRevision = ++draft.Revision;
                            }
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }

            // Price field (when Limit)
            if (draft.Type == Trade::OrderType::Limit)
            {
                UI::BeginContainer(S("co_px_row"), UI::ElementOptions{}
                                                       .Width(UI::SizeFill())
                                                       .Row()
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                       .Gap(4));
                {
                    const SChar* pxLbl = I18n::ChartOrderPrice(lang);
                    UI::Text(
                        S("l"), FrameText(pxLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(pxLbl, true)).FontColor(Endfield::SteelText()));
                    const UI::NumberField::Result pr = UI::NumberField::Build(
                        S("chart_ord_px"), state->ChartPriceField, draft.Price,
                        UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDec).Width(UI::SizePixels(178)));
                    if (pr.Changed)
                    {
                        draft.Price = Trade::SnapPriceToTick(pr.Value, spec.TickSize);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();
            }

            // Quantity field + quick % pills (25% / 50% / 100%)
            UI::BeginContainer(S("co_qty_row"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .Row()
                                                    .AlignItems(UI::AlignItems::Center)
                                                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                    .Gap(4));
            {
                const SChar* qLbl = I18n::ChartOrderQty(lang);
                UI::Text(S("l"), FrameText(qLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(qLbl, true)).FontColor(Endfield::SteelText()));
                const UI::NumberField::Result qr = UI::NumberField::Build(
                    S("chart_ord_qty"), state->ChartQtyField, draft.Quantity,
                    UI::NumberField::Options{}.Small().Min(0.0).Step(qtyStep).Decimals(qtyDec).Width(UI::SizePixels(178)));
                if (qr.Changed)
                {
                    draft.Quantity = Trade::SnapQtyToLot(qr.Value, spec.LotSize);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
            }
            UI::EndContainer();

            const f64 curRefPx = (draft.Type == Trade::OrderType::Limit && draft.Price > 0.0) ? draft.Price : spec.LastPrice;

            UI::BeginContainer(S("co_pct_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
            {
                if (BuildToolbarPill(S("chart_ord_pct_25"), S("25%"), false, false, 19, 7, 9))
                {
                    draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, draft.Type, curRefPx, draft.Leverage, 0.25);
                    ResetNumberFieldState(state->ChartQtyField);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_pct_50"), S("50%"), false, false, 19, 7, 9))
                {
                    draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, draft.Type, curRefPx, draft.Leverage, 0.50);
                    ResetNumberFieldState(state->ChartQtyField);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_pct_100"), I18n::TicketMaxBtn(lang), false, false, 19, 7, 9))
                {
                    draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, draft.Type, curRefPx, draft.Leverage, 1.0);
                    ResetNumberFieldState(state->ChartQtyField);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (allowTpSl)
                {
                    if (BuildToolbarPill(S("chart_ord_tp_preset"), S("+TP"), draft.TpPrice > 0.0, true, 19, 6, 9))
                    {
                        if (draft.TpPrice > 0.0)
                            draft.TpPrice = 0.0;
                        else
                            draft.TpPrice =
                                Trade::SnapPriceToTick(curRefPx * (draft.Side == Trade::OrderSide::Buy ? 1.02 : 0.98), spec.TickSize);
                        ResetNumberFieldState(state->ChartTpField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_sl_preset"), S("+SL"), draft.SlPrice > 0.0, true, 19, 6, 9))
                    {
                        if (draft.SlPrice > 0.0)
                            draft.SlPrice = 0.0;
                        else
                            draft.SlPrice =
                                Trade::SnapPriceToTick(curRefPx * (draft.Side == Trade::OrderSide::Buy ? 0.99 : 1.01), spec.TickSize);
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
                UI::BeginContainer(S("co_tp_row"), UI::ElementOptions{}
                                                       .Width(UI::SizeFill())
                                                       .Row()
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                       .Gap(4));
                {
                    const SChar* tpLbl = I18n::ChartOrderTp(lang);
                    UI::Text(
                        S("l"), FrameText(tpLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(tpLbl, true)).FontColor(Endfield::PositiveInk()));
                    const UI::NumberField::Result tr =
                        UI::NumberField::Build(S("chart_ord_tp"), state->ChartTpField, draft.TpPrice,
                                               UI::NumberField::Options{}
                                                   .Small()
                                                   .Min(0.0)
                                                   .Step(tpSlStep)
                                                   .Decimals(pxDec)
                                                   .Status(tpInvalid ? UI::ValidationState::Error : UI::ValidationState::None)
                                                   .Width(UI::SizePixels(178)));
                    if (tr.Changed)
                    {
                        draft.TpPrice = tr.Value > 0.0 ? Trade::SnapPriceToTick(tr.Value, spec.TickSize) : 0.0;
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("co_sl_row"), UI::ElementOptions{}
                                                       .Width(UI::SizeFill())
                                                       .Row()
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                       .Gap(4));
                {
                    const SChar* slLbl = I18n::ChartOrderSl(lang);
                    UI::Text(
                        S("l"), FrameText(slLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(slLbl, true)).FontColor(Endfield::NegativeInk()));
                    const UI::NumberField::Result sr =
                        UI::NumberField::Build(S("chart_ord_sl"), state->ChartSlField, draft.SlPrice,
                                               UI::NumberField::Options{}
                                                   .Small()
                                                   .Min(0.0)
                                                   .Step(tpSlStep)
                                                   .Decimals(pxDec)
                                                   .Status(slInvalid ? UI::ValidationState::Error : UI::ValidationState::None)
                                                   .Width(UI::SizePixels(178)));
                    if (sr.Changed)
                    {
                        draft.SlPrice = sr.Value > 0.0 ? Trade::SnapPriceToTick(sr.Value, spec.TickSize) : 0.0;
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();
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
                if (draft.Side == Trade::OrderSide::Buy)
                    SStr_Copy(rrLine, Trade::Tr(lang, S("止盈需高于委托价，止损需低于委托价"), S("BUY: TP must be > entry, SL < entry")));
                else
                    SStr_Copy(rrLine,
                              Trade::Tr(lang, S("做空止盈需低于委托价，止损需高于委托价"), S("SHORT: TP must be < entry, SL > entry")));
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
                if (subRes.MousePressed(::Input::PointerButton::Left))
                {
                    UI::ClearKeyboardFocus();
                }
                if (subRes.Activated() && !isLive)
                {
                    const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : draft.Leverage;
                    const f64 subTp = allowTpSl ? draft.TpPrice : 0.0;
                    const f64 subSl = allowTpSl ? draft.SlPrice : 0.0;
                    const bool ok = Trade::StageOrSubmitOrder(
                        &state->Engine, state->Engine.SelectedInstrument, draft.Side, draft.Type, draft.Price, draft.Quantity, lev, subTp,
                        subSl, false, Trade::OrderSource::Manual, state->Engine.Prefs.UseChartOrderConfirm, NowSeconds());
                    if (ok)
                    {
                        ResetChartOrderFields(state);
                        Trade::Charts::DismissChartOrder(&state->ChartView);
                    }
                }
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
