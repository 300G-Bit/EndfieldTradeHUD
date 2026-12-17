#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/endfield_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        void BuildOrderTicketSection(AppState* state)
        {
            if (state->TicketBoundInst != state->Engine.SelectedInstrument) SyncTicketToInstrument(state, state->Engine.SelectedInstrument);

            const Trade::UiLang lang = state->Engine.Language;
            const bool isLive = (state->Engine.Mode == Trade::TradingMode::Live);
            const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&state->Engine);
            const u8 pxDecimals = PriceDecimalsForTick(spec.TickSize);
            const u8 qtyDecimals = QtyDecimalsForLot(spec.LotSize);
            const f64 pxStep = EffectiveNumberFieldStep(spec.TickSize, pxDecimals);
            const f64 tpSlStep = EffectiveNumberFieldStep(spec.TickSize * 10.0, pxDecimals);
            const f64 qtyStep = EffectiveNumberFieldStep(spec.LotSize, qtyDecimals);

            if (spec.Type == Trade::InstType::Spot) state->TicketReduceOnly = false;
            const f64 refPx =
                (state->TicketType == Trade::OrderType::Limit && state->TicketPrice > 0.0) ? state->TicketPrice : spec.LastPrice;
            const bool allowTpSl = !(spec.Type == Trade::InstType::Spot && state->TicketSide == Trade::OrderSide::Sell);
            if (!allowTpSl && (state->TicketTp > 0.0 || state->TicketSl > 0.0))
            {
                state->TicketTp = 0.0;
                state->TicketSl = 0.0;
                ResetNumberFieldState(state->TpField);
                ResetNumberFieldState(state->SlField);
            }

            UI::BeginContainer(S("ticket_panel"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Column()
                                                      .Gap(5)
                                                      .Padding(UI::Padding(10))
                                                      .PixelSnapping(false)
                                                      .RenderBackground(Endfield::RenderDarkChamferPanel));
            {
                Endfield::BuildSectionHeader(S("hdr_ticket"), I18n::TicketLead(lang), I18n::TicketTitle(lang), spec.InstId,
                                             I18n::InstSwapOrSpot(lang, spec.Type));

                // BUY / SELL direction buttons
                UI::BeginContainer(S("side_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
                {
                    const bool isBuy = state->TicketSide == Trade::OrderSide::Buy;
                    const UI::Button::Result buyRes =
                        UI::Button::Build(S("btn_side_buy"), FrameText(I18n::TicketBuyBtn(lang, spec.Type)),
                                          isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false)
                                                : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false));
                    if (buyRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                    if (buyRes.Activated() && state->TicketSide != Trade::OrderSide::Buy)
                    {
                        const Trade::OrderSide prevSide = state->TicketSide;
                        state->TicketSide = Trade::OrderSide::Buy;
                        AdjustTpSlForSideChange(spec, prevSide, state->TicketSide, refPx, &state->TicketTp, &state->TicketSl);
                        ResetNumberFieldState(state->TpField);
                        ResetNumberFieldState(state->SlField);
                    }

                    const UI::Button::Result sellRes =
                        UI::Button::Build(S("btn_side_sell"), FrameText(I18n::TicketSellBtn(lang, spec.Type)),
                                          !isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Danger().KeyboardFocusable(false)
                                                 : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false));
                    if (sellRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                    if (sellRes.Activated() && state->TicketSide != Trade::OrderSide::Sell)
                    {
                        const Trade::OrderSide prevSide = state->TicketSide;
                        state->TicketSide = Trade::OrderSide::Sell;
                        AdjustTpSlForSideChange(spec, prevSide, state->TicketSide, refPx, &state->TicketTp, &state->TicketSl);
                        ResetNumberFieldState(state->TpField);
                        ResetNumberFieldState(state->SlField);
                    }
                }
                UI::EndContainer();

                // MARKET / LIMIT + SWAP Reduce-Only row
                UI::BeginContainer(S("type_row"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(4));
                {
                    const bool isMkt = state->TicketType == Trade::OrderType::Market;
                    if (BuildToolbarPill(S("btn_type_market"), I18n::TicketMarketBtn(lang), isMkt, false, 23, 8, 10))
                        state->TicketType = Trade::OrderType::Market;

                    if (BuildToolbarPill(S("btn_type_limit"), I18n::TicketLimitBtn(lang), !isMkt, false, 23, 8, 10))
                    {
                        state->TicketType = Trade::OrderType::Limit;
                        if (state->TicketPrice <= 0.0) state->TicketPrice = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                        ResetNumberFieldState(state->PriceField);
                    }

                    if (spec.Type == Trade::InstType::Swap)
                    {
                        UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));
                        const SChar* roLbl = Trade::Tr(lang, S("只减仓"), S("Reduce-only"));
                        if (UI::Checkbox::Build(S("chk_reduce_only"), state->TicketReduceOnly, FrameText(roLbl),
                                                UI::Checkbox::Options{}.KeyboardFocusable(false))
                                .Toggled)
                        {
                            state->TicketReduceOnly = !state->TicketReduceOnly;
                        }
                    }
                }
                UI::EndContainer();

                // Dedicated SWAP Leverage row (prevents English MARKET + LIMIT + 1x..20x overflow)
                if (spec.Type == Trade::InstType::Swap)
                {
                    UI::BeginContainer(S("lev_row"), UI::ElementOptions{}
                                                         .Width(UI::SizeFill())
                                                         .Row()
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                         .Gap(4));
                    {
                        const SChar* levLbl = Trade::Tr(lang, S("杠杆倍数"), S("LEVERAGE"));
                        UI::Text(S("lbl"), FrameText(levLbl),
                                 UI::TextOptions{}
                                     .FontSize(10)
                                     .FontFamily(Endfield::FontForText(levLbl, true))
                                     .FontColor(Endfield::SteelText()));

                        UI::BeginContainer(S("pills"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(4));
                        {
                            constexpr f64 c_levs[] = {1.0, 3.0, 5.0, 10.0, 20.0};
                            for (u32 li = 0; li < 5; li++)
                            {
                                SChar lid[16], llbl[12];
                                SStr_Format(lid, S("lev_%u"), li);
                                SStr_Format(llbl, S("%.0fx"), c_levs[li]);
                                const bool sel = fabs(state->TicketLeverage - c_levs[li]) < 0.1;
                                if (BuildToolbarPill(UI::CopyFrameText(lid), llbl, sel, true, 22, 6, 10))
                                    state->TicketLeverage = c_levs[li];
                            }
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }

                // Price (Limit) & Quantity fields
                if (state->TicketType == Trade::OrderType::Limit)
                {
                    UI::BeginContainer(S("px_row"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Row()
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                        .Gap(6));
                    {
                        const SChar* pxLbl = I18n::TicketLimitPxLabel(lang);
                        UI::Text(
                            S("lbl"), FrameText(pxLbl),
                            UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(pxLbl, true)).FontColor(Endfield::SteelText()));
                        const UI::NumberField::Result pr = UI::NumberField::Build(
                            S("ticket_price"), state->PriceField, state->TicketPrice,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDecimals).Width(UI::SizePixels(168)));
                        if (pr.Changed) state->TicketPrice = Trade::SnapPriceToTick(pr.Value, spec.TickSize);
                    }
                    UI::EndContainer();
                }

                UI::BeginContainer(S("qty_row"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Row()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                     .Gap(6));
                {
                    SChar qLbl[32];
                    I18n::FormatTicketSizeLabel(qLbl, 32, lang, spec.BaseCcy);
                    UI::Text(S("lbl"), FrameText(qLbl),
                             UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(qLbl, true)).FontColor(Endfield::SteelText()));
                    const UI::NumberField::Result qr = UI::NumberField::Build(
                        S("ticket_qty"), state->QtyField, state->TicketQty,
                        UI::NumberField::Options{}.Small().Min(0.0).Step(qtyStep).Decimals(qtyDecimals).Width(UI::SizePixels(168)));
                    if (qr.Changed) state->TicketQty = Trade::SnapQtyToLot(qr.Value, spec.LotSize);
                }
                UI::EndContainer();

                // Quick % sizing strip
                UI::BeginContainer(S("pct_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
                {
                    if (UI::Button::Build(S("qty_25"), FrameText(S("25%")),
                                          UI::Button::Options{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false))
                            .Activated())
                        ApplyQuickPercentSize(state, 0.25);
                    if (UI::Button::Build(S("qty_50"), FrameText(S("50%")),
                                          UI::Button::Options{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false))
                            .Activated())
                        ApplyQuickPercentSize(state, 0.50);
                    if (UI::Button::Build(S("qty_75"), FrameText(S("75%")),
                                          UI::Button::Options{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false))
                            .Activated())
                        ApplyQuickPercentSize(state, 0.75);
                    if (UI::Button::Build(S("qty_100"), FrameText(I18n::TicketMaxBtn(lang)),
                                          UI::Button::Options{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false))
                            .Activated())
                        ApplyQuickPercentSize(state, 1.0);
                }
                UI::EndContainer();

                const f64 curRefPx =
                    (state->TicketType == Trade::OrderType::Limit && state->TicketPrice > 0.0) ? state->TicketPrice : spec.LastPrice;
                const bool tpInvalid = allowTpSl && IsTpPriceInvalid(spec.Type, state->TicketSide, curRefPx, state->TicketTp);
                const bool slInvalid = allowTpSl && IsSlPriceInvalid(spec.Type, state->TicketSide, curRefPx, state->TicketSl);

                // TP / SL row (hidden on SPOT Sell where short positions cannot exist)
                if (allowTpSl)
                {
                    UI::BeginContainer(S("tpsl_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
                    {
                        UI::BeginContainer(S("tp_c"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(0)).Column().Gap(2));
                        {
                            const SChar* tpLbl = I18n::TicketTpLabel(lang);
                            UI::Text(S("l"), FrameText(tpLbl),
                                     UI::TextOptions{}
                                         .FontSize(9)
                                         .FontFamily(Endfield::FontForText(tpLbl, true))
                                         .FontColor(Endfield::SteelText()));
                            const UI::NumberField::Result tr =
                                UI::NumberField::Build(S("ticket_tp"), state->TpField, state->TicketTp,
                                                       UI::NumberField::Options{}
                                                           .Small()
                                                           .Min(0.0)
                                                           .Step(tpSlStep)
                                                           .Decimals(pxDecimals)
                                                           .Status(tpInvalid ? UI::ValidationState::Error : UI::ValidationState::None)
                                                           .Width(UI::SizeFill()));
                            if (tr.Changed) state->TicketTp = tr.Value > 0.0 ? Trade::SnapPriceToTick(tr.Value, spec.TickSize) : 0.0;
                        }
                        UI::EndContainer();

                        UI::BeginContainer(S("sl_c"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(0)).Column().Gap(2));
                        {
                            const SChar* slLbl = I18n::TicketSlLabel(lang);
                            UI::Text(S("l"), FrameText(slLbl),
                                     UI::TextOptions{}
                                         .FontSize(9)
                                         .FontFamily(Endfield::FontForText(slLbl, true))
                                         .FontColor(Endfield::SteelText()));
                            const UI::NumberField::Result sr =
                                UI::NumberField::Build(S("ticket_sl"), state->SlField, state->TicketSl,
                                                       UI::NumberField::Options{}
                                                           .Small()
                                                           .Min(0.0)
                                                           .Step(tpSlStep)
                                                           .Decimals(pxDecimals)
                                                           .Status(slInvalid ? UI::ValidationState::Error : UI::ValidationState::None)
                                                           .Width(UI::SizeFill()));
                            if (sr.Changed) state->TicketSl = sr.Value > 0.0 ? Trade::SnapPriceToTick(sr.Value, spec.TickSize) : 0.0;
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();

                    if (tpInvalid || slInvalid)
                    {
                        const SChar* errMsg =
                            (state->TicketSide == Trade::OrderSide::Buy)
                                ? Trade::Tr(lang, S("止盈需高于委托价，止损需低于委托价"), S("BUY: TP must be > entry, SL < entry"))
                                : Trade::Tr(lang, S("做空止盈需低于委托价，止损需高于委托价"), S("SHORT: TP must be < entry, SL > entry"));
                        UI::Text(S("tpsl_err"), FrameText(errMsg),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(9)
                                     .FontFamily(Endfield::FontForText(errMsg, true))
                                     .FontColor(Endfield::NegativeInk())
                                     .TextWrap(UI::TextWrap::Wrap));
                    }
                }

                // Estimated Margin & Confirm toggle (wraps/shrinks cleanly without overflowing 272px)
                const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : state->TicketLeverage;
                const f64 estMargin = state->TicketReduceOnly ? 0.0 : ((curRefPx * state->TicketQty) / (lev > 0.0 ? lev : 1.0));
                SChar estTxt[64];
                I18n::FormatEstMargin(estTxt, 64, lang, estMargin);

                UI::BeginContainer(S("opt_row"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Row()
                                                     .FlexWrap(true)
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                     .Gap(4, 6));
                {
                    if (UI::Checkbox::Build(S("chk_confirm_band"), state->Engine.Prefs.UseConfirmBand,
                                            FrameText(I18n::TicketConfirmBandChk(lang)), UI::Checkbox::Options{}.KeyboardFocusable(false))
                            .Toggled)
                    {
                        state->Engine.Prefs.UseConfirmBand = !state->Engine.Prefs.UseConfirmBand;
                        Trade::SaveEngineState(&state->Engine);
                    }
                    UI::Text(S("est"), FrameText(estTxt),
                             UI::TextOptions{}
                                 .FlexShrink(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(10)
                                 .FontFamily(Endfield::FontForText(estTxt, true))
                                 .FontColor(Endfield::AccentInk())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                // Endfield Signature Chamfered Primary Submit Button (Focal Signal Yellow CTA)
                SChar submitLbl[64];
                I18n::FormatSubmitOrderBtn(submitLbl, 64, lang, state->TicketSide, state->TicketType, state->Engine.Mode);

                UI::Button::Begin(S("btn_submit_order"), UI::Button::Options{}
                                                             .Width(UI::SizeFill())
                                                             .Height(UI::SizePixels(34))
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
                    UI::Text(S("lbl"), FrameText(submitLbl),
                             UI::TextOptions{}
                                 .FontSize(12)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(submitLbl, false))
                                 .FontColor(isLive ? Endfield::SteelText() : Endfield::Tokens::NearBlack));
                }
                const UI::ElementResult subRes = UI::Button::End();
                if (subRes.MousePressed(::Input::PointerButton::Left))
                {
                    UI::ClearKeyboardFocus();
                }
                if (subRes.Activated() && !isLive)
                {
                    const f64 subTp = allowTpSl ? state->TicketTp : 0.0;
                    const f64 subSl = allowTpSl ? state->TicketSl : 0.0;
                    Trade::StageOrSubmitOrder(&state->Engine, state->Engine.SelectedInstrument, state->TicketSide, state->TicketType,
                                              state->TicketPrice, state->TicketQty, state->TicketLeverage, subTp, subSl,
                                              state->TicketReduceOnly, Trade::OrderSource::Manual, state->Engine.Prefs.UseConfirmBand,
                                              NowSeconds());
                }
            }
            UI::EndContainer();
        }
    } // namespace

    // =========================================================================
    // 5. Optional Right Rail (Hidden by default; toggleable in Settings)
    // =========================================================================
    void BuildRightRail(AppState* state)
    {
        UI::BeginContainer(S("right_rail"), UI::ElementOptions{}.Width(UI::SizePixels(292)).Height(UI::SizeFill()).Column().Gap(8));
        {
            BuildOrderTicketSection(state);
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
