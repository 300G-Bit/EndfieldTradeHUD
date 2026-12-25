#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        bool BuildUnitTogglePill(const SChar* id, const SChar* label, bool active, u16 heightPx, u16 padX, u8 fontSize)
        {
            return BuildToolbarPill(id, label, active, true, heightPx, padX, fontSize);
        }

        bool BuildTicketPctBtn(const SChar* id, const SChar* label, bool hasRightSep)
        {
            UI::Button::Begin(id, UI::Button::Options{}
                                      .FlexGrow(1)
                                      .Height(UI::SizePixels(22))
                                      .Border(UI::Border(0, hasRightSep ? 1 : 0, 0, 0))
                                      .BorderColor(Obsidian::RingColor())
                                      .BackgroundColor(Obsidian::SunkenBg())
                                      .JustifyContent(UI::JustifyContent::Center)
                                      .AlignItems(UI::AlignItems::Center)
                                      .KeyboardFocusable(false));
            {
                UI::Text(S("l"), FrameText(label),
                         UI::TextOptions{}
                             .FontSize(10)
                             .TabularNums(true)
                             .FontFamily(Obsidian::FontForText(label, true))
                             .FontColor(Obsidian::SecondaryText())
                             .TextWrap(UI::TextWrap::NoWrap));
            }
            const UI::ElementResult res = UI::Button::End();
            if (res.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
            return res.Activated();
        }

        void BuildOrderTicketSection(AppState* state)
        {
            RefreshTicketInitialPrice(state);

            const Trade::UiLang lang = state->Engine.Language;
            const bool isLive = (state->Engine.Mode == Trade::TradingMode::Live);
            const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&state->Engine);
            const u8 pxDecimals = PriceDecimalsForTick(spec.TickSize);
            const u8 qtyDecimals = QtyDecimalsForLot(spec.LotSize);
            const f64 pxStep = EffectiveNumberFieldStep(spec.TickSize, pxDecimals);
            const f64 tpSlStep = EffectiveNumberFieldStep(spec.TickSize * 10.0, pxDecimals);
            const f64 qtyStep = EffectiveNumberFieldStep(spec.LotSize, qtyDecimals);
            const f64 maxLev = EffectiveMaxLeverage(spec);
            const f64 minOrdQty = EffectiveMinOrderQty(spec);

            if (spec.Type == Trade::InstType::Spot)
            {
                state->TicketReduceOnly = false;
                state->TicketLeverage = 1.0;
            }
            else if (state->TicketLeverage > maxLev)
            {
                state->TicketLeverage = maxLev;
            }
            const f64 refPx = ResolveOrderRefPrice(state->TicketType, state->TicketIsStopOrder, state->TicketPrice,
                                                   state->TicketTriggerPrice, spec.LastPrice);
            const bool allowTpSl =
                !state->TicketReduceOnly && !(spec.Type == Trade::InstType::Spot && state->TicketSide == Trade::OrderSide::Sell);
            if (!allowTpSl && (state->TicketTp > 0.0 || state->TicketSl > 0.0))
            {
                state->TicketTp = 0.0;
                state->TicketSl = 0.0;
                ResetNumberFieldState(state->TpField);
                ResetNumberFieldState(state->SlField);
            }

            UI::BeginContainer(
                S("ticket_panel"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(0).BackgroundColor(Obsidian::PanelBg()));
            {
                Obsidian::BuildMicroBezel(S("hdr_ticket"), S("EXEC // 05 · ORDER_UNIT"), I18n::InstSwapOrSpot(lang, spec.Type));

                UI::BeginContainer(S("ticket_body"), UI::ElementOptions{}
                                                         .Width(UI::SizeFill())
                                                         .FlexGrow(1)
                                                         .MinHeight(UI::SizePixels(0))
                                                         .Padding(UI::Padding(6, 8))
                                                         .Column()
                                                         .Gap(5)
                                                         .Overflow(UI::Overflow::Auto));
                {
                    Obsidian::BuildSteppedUnitGroove(S("unit_05"), S("UNIT // #05"));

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

                    // MARKET / LIMIT / STOP + Post-Only (Limit) + SWAP Reduce-Only row
                    UI::BeginContainer(
                        S("type_row"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(4, 4));
                    {
                        const bool isStop = state->TicketIsStopOrder;
                        const bool isMkt = !isStop && state->TicketType == Trade::OrderType::Market;
                        const bool isLim = !isStop && state->TicketType == Trade::OrderType::Limit;
                        if (BuildToolbarPill(S("btn_type_market"), I18n::TicketMarketBtn(lang), isMkt, false, 23, 7, 10))
                        {
                            state->TicketIsStopOrder = false;
                            state->TicketType = Trade::OrderType::Market;
                            if (state->TicketQtyInUsdt && spec.LastPrice > 0.0)
                            {
                                state->TicketQty = Trade::SnapQtyToLot((state->TicketUsdtDraft + 1e-9) / spec.LastPrice, spec.LotSize);
                            }
                        }

                        if (BuildToolbarPill(S("btn_type_limit"), I18n::TicketLimitBtn(lang), isLim, false, 23, 7, 10))
                        {
                            state->TicketIsStopOrder = false;
                            state->TicketType = Trade::OrderType::Limit;
                            if (state->TicketPrice <= 0.0) state->TicketPrice = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                            if (state->TicketQtyInUsdt && state->TicketPrice > 0.0)
                            {
                                state->TicketQty = Trade::SnapQtyToLot((state->TicketUsdtDraft + 1e-9) / state->TicketPrice, spec.LotSize);
                            }
                            ResetNumberFieldState(state->PriceField);
                        }

                        if (BuildToolbarPill(S("btn_type_stop"), Trade::Tr(lang, S("计划"), S("STOP")), isStop, false, 23, 7, 10))
                        {
                            state->TicketIsStopOrder = true;
                            if (state->TicketTriggerPrice <= 0.0)
                            {
                                state->TicketTriggerPrice = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                                ResetNumberFieldState(state->TicketTriggerField);
                            }
                            if (state->TicketType == Trade::OrderType::Limit && state->TicketPrice <= 0.0)
                            {
                                state->TicketPrice = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                                ResetNumberFieldState(state->PriceField);
                            }
                        }

                        UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));

                        if (isLim)
                        {
                            const SChar* poLbl = Trade::Tr(lang, S("只做Maker"), S("Post-only"));
                            const UI::Checkbox::Result poRes =
                                UI::Checkbox::Build(S("chk_post_only"), state->TicketPostOnly, FrameText(poLbl),
                                                    UI::Checkbox::Options{}.KeyboardFocusable(false));
                            if (poRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                            if (poRes.Toggled)
                            {
                                state->TicketPostOnly = !state->TicketPostOnly;
                                if (state->TicketPostOnly) state->TicketTif = Trade::TimeInForce::GTC;
                            }
                        }

                        if (spec.Type == Trade::InstType::Swap)
                        {
                            const SChar* roLbl = Trade::Tr(lang, S("只减仓"), S("Reduce-only"));
                            const UI::Checkbox::Result roRes =
                                UI::Checkbox::Build(S("chk_reduce_only"), state->TicketReduceOnly, FrameText(roLbl),
                                                    UI::Checkbox::Options{}.KeyboardFocusable(false));
                            if (roRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                            if (roRes.Toggled) state->TicketReduceOnly = !state->TicketReduceOnly;
                        }
                    }
                    UI::EndContainer();

                    // Stop / Trigger config row (only shown when STOP is active)
                    if (state->TicketIsStopOrder)
                    {
                        UI::BeginContainer(
                            S("stop_cfg_row"),
                            UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(4, 3));
                        {
                            if (BuildToolbarPill(S("btn_stop_exec_mkt"), Trade::Tr(lang, S("触发市价"), S("STOP MKT")),
                                                 state->TicketType == Trade::OrderType::Market, true, 20, 6, 9))
                            {
                                state->TicketType = Trade::OrderType::Market;
                            }
                            if (BuildToolbarPill(S("btn_stop_exec_lim"), Trade::Tr(lang, S("触发限价"), S("STOP LMT")),
                                                 state->TicketType == Trade::OrderType::Limit, true, 20, 6, 9))
                            {
                                state->TicketType = Trade::OrderType::Limit;
                                if (state->TicketPrice <= 0.0)
                                {
                                    state->TicketPrice = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                                    ResetNumberFieldState(state->PriceField);
                                }
                            }
                            if (spec.Type == Trade::InstType::Swap)
                            {
                                UI::MakeElement(S("sp"),
                                                UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));
                                if (BuildToolbarPill(S("btn_stop_basis_last"), Trade::Tr(lang, S("最新"), S("LAST")),
                                                     state->TicketTriggerBasis == Trade::TriggerPriceBasis::Last, true, 20, 5, 9))
                                    state->TicketTriggerBasis = Trade::TriggerPriceBasis::Last;
                                if (BuildToolbarPill(S("btn_stop_basis_mark"), Trade::Tr(lang, S("标记"), S("MARK")),
                                                     state->TicketTriggerBasis == Trade::TriggerPriceBasis::Mark, true, 20, 5, 9))
                                    state->TicketTriggerBasis = Trade::TriggerPriceBasis::Mark;
                            }
                        }
                        UI::EndContainer();

                        UI::BeginContainer(S("stop_trig_row"), UI::ElementOptions{}
                                                                   .Width(UI::SizeFill())
                                                                   .Padding(UI::Padding(3, 4, 3, 7))
                                                                   .Row()
                                                                   .AlignItems(UI::AlignItems::Center)
                                                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                   .Gap(6)
                                                                   .RenderBackground(Obsidian::RenderHudFieldFrameBg));
                        {
                            const SChar* trLbl = Trade::Tr(lang, S("触发价"), S("TRIGGER PX"));
                            UI::Text(S("lbl"), FrameText(trLbl),
                                     UI::TextOptions{}
                                         .FontSize(Obsidian::HasCjk(trLbl) ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(trLbl, true))
                                         .FontColor(Obsidian::CyanText()));
                            const UI::NumberField::Result trf = UI::NumberField::Build(
                                S("ticket_trigger_px"), state->TicketTriggerField, state->TicketTriggerPrice,
                                UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDecimals).Width(UI::SizePixels(152)));
                            if (trf.Changed) state->TicketTriggerPrice = Trade::SnapPriceToTick(trf.Value, spec.TickSize);
                        }
                        UI::EndContainer();
                    }
                    else if (state->TicketType == Trade::OrderType::Limit && !state->TicketPostOnly)
                    {
                        UI::BeginContainer(S("tif_row"),
                                           UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(4));
                        {
                            const SChar* tifLbl = Trade::Tr(lang, S("时效"), S("TIF"));
                            UI::Text(S("lbl"), FrameText(tifLbl),
                                     UI::TextOptions{}
                                         .FontSize(Obsidian::HasCjk(tifLbl) ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(tifLbl, true))
                                         .FontColor(Obsidian::SteelText()));
                            if (BuildToolbarPill(S("btn_tif_gtc"), S("GTC"), state->TicketTif == Trade::TimeInForce::GTC, true, 19, 6, 9))
                                state->TicketTif = Trade::TimeInForce::GTC;
                            if (BuildToolbarPill(S("btn_tif_ioc"), S("IOC"), state->TicketTif == Trade::TimeInForce::IOC, true, 19, 6, 9))
                                state->TicketTif = Trade::TimeInForce::IOC;
                            if (BuildToolbarPill(S("btn_tif_fok"), S("FOK"), state->TicketTif == Trade::TimeInForce::FOK, true, 19, 6, 9))
                                state->TicketTif = Trade::TimeInForce::FOK;
                        }
                        UI::EndContainer();
                    }

                    // Dedicated SWAP Leverage row (dynamic contract MaxLeverage cap)
                    if (spec.Type == Trade::InstType::Swap)
                    {
                        UI::BeginContainer(S("lev_row"), UI::ElementOptions{}
                                                             .Width(UI::SizeFill())
                                                             .Row()
                                                             .AlignItems(UI::AlignItems::Center)
                                                             .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                             .Gap(4));
                        {
                            SChar levLbl[32];
                            SStr_Format(levLbl, Trade::IsZh(lang) ? S("杠杆 (≤%.0fx)") : S("LEV (≤%.0fx)"), maxLev);
                            UI::Text(S("lbl"), FrameText(levLbl),
                                     UI::TextOptions{}
                                         .FontSize(Obsidian::HasCjk(levLbl) ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(levLbl, true))
                                         .FontColor(Obsidian::SteelText()));

                            UI::BeginContainer(S("pills"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(4));
                            {
                                f64 levs[5] = {};
                                const u32 levCount = BuildLeveragePresets(spec, levs);
                                for (u32 li = 0; li < levCount; li++)
                                {
                                    SChar lid[16], llbl[12];
                                    SStr_Format(lid, S("lev_%u"), li);
                                    SStr_Format(llbl, S("%.0fx"), levs[li]);
                                    const bool sel = fabs(state->TicketLeverage - levs[li]) < 0.1;
                                    if (BuildToolbarPill(UI::CopyFrameText(lid), llbl, sel, true, 22, 6, 10))
                                        state->TicketLeverage = levs[li];
                                }
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();
                    }

                    // Price (Limit) & Quantity fields wrapped in HUDFieldFrame (3px #FFFA00 focus spine)
                    if (state->TicketType == Trade::OrderType::Limit)
                    {
                        UI::BeginContainer(S("px_row"), UI::ElementOptions{}
                                                            .Width(UI::SizeFill())
                                                            .Padding(UI::Padding(3, 4, 3, 7))
                                                            .Row()
                                                            .AlignItems(UI::AlignItems::Center)
                                                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                            .Gap(6)
                                                            .RenderBackground(Obsidian::RenderHudFieldFrameBg));
                        {
                            const SChar* pxLbl = I18n::TicketLimitPxLabel(lang);
                            UI::Text(S("lbl"), FrameText(pxLbl),
                                     UI::TextOptions{}
                                         .FontSize(Obsidian::HasCjk(pxLbl) ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(pxLbl, true))
                                         .FontColor(Obsidian::SteelText()));
                            const UI::NumberField::Result pr = UI::NumberField::Build(
                                S("ticket_price"), state->PriceField, state->TicketPrice,
                                UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDecimals).Width(UI::SizePixels(152)));
                            if (pr.Changed)
                            {
                                state->TicketPrice = Trade::SnapPriceToTick(pr.Value, spec.TickSize);
                                if (state->TicketQtyInUsdt && state->TicketPrice > 0.0)
                                {
                                    state->TicketQty =
                                        Trade::SnapQtyToLot((state->TicketUsdtDraft + 1e-9) / state->TicketPrice, spec.LotSize);
                                }
                            }
                        }
                        UI::EndContainer();
                    }

                    const f64 liveRefPx = ResolveOrderRefPrice(state->TicketType, state->TicketIsStopOrder, state->TicketPrice,
                                                               state->TicketTriggerPrice, spec.LastPrice);

                    UI::BeginContainer(S("qty_row"), UI::ElementOptions{}
                                                         .Width(UI::SizeFill())
                                                         .Padding(UI::Padding(3, 4, 3, 7))
                                                         .Row()
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                         .Gap(4)
                                                         .RenderBackground(Obsidian::RenderHudFieldFrameBg));
                    {
                        UI::BeginContainer(S("q_lhs"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(3));
                        {
                            const SChar* qLbl = Trade::Tr(lang, S("数量"), S("SIZE"));
                            UI::Text(S("lbl"), FrameText(qLbl),
                                     UI::TextOptions{}
                                         .FontSize(Obsidian::HasCjk(qLbl) ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(qLbl, true))
                                         .FontColor(Obsidian::SteelText()));
                            const SChar* baseLbl = spec.BaseCcy[0] ? spec.BaseCcy : S("BASE");
                            if (BuildUnitTogglePill(S("btn_unit_base"), baseLbl, !state->TicketQtyInUsdt, 18, 4, 9) &&
                                state->TicketQtyInUsdt)
                            {
                                state->TicketQtyInUsdt = false;
                                if (liveRefPx > 0.0)
                                {
                                    state->TicketQty = Trade::SnapQtyToLot((state->TicketUsdtDraft + 1e-9) / liveRefPx, spec.LotSize);
                                }
                                ResetNumberFieldState(state->QtyField);
                            }
                            if (BuildUnitTogglePill(S("btn_unit_usdt"), S("USDT"), state->TicketQtyInUsdt, 18, 4, 9) &&
                                !state->TicketQtyInUsdt)
                            {
                                state->TicketQtyInUsdt = true;
                                state->TicketUsdtDraft =
                                    (liveRefPx > 0.0) ? (floor(state->TicketQty * liveRefPx * 100.0 + 0.5) / 100.0) : 0.0;
                                ResetNumberFieldState(state->QtyField);
                            }
                        }
                        UI::EndContainer();

                        if (state->TicketQtyInUsdt)
                        {
                            const UI::NumberField::Result qr = UI::NumberField::Build(
                                S("ticket_qty"), state->QtyField, state->TicketUsdtDraft,
                                UI::NumberField::Options{}.Small().Min(0.0).Step(100.0).Decimals(2).Width(UI::SizePixels(126)));
                            if (qr.Changed)
                            {
                                state->TicketUsdtDraft = qr.Value >= 0.0 ? qr.Value : 0.0;
                                state->TicketQty = (liveRefPx > 0.0)
                                                       ? Trade::SnapQtyToLot((state->TicketUsdtDraft + 1e-9) / liveRefPx, spec.LotSize)
                                                       : 0.0;
                            }
                        }
                        else
                        {
                            const UI::NumberField::Result qr = UI::NumberField::Build(
                                S("ticket_qty"), state->QtyField, state->TicketQty,
                                UI::NumberField::Options{}.Small().Min(0.0).Step(qtyStep).Decimals(qtyDecimals).Width(UI::SizePixels(126)));
                            if (qr.Changed)
                            {
                                state->TicketQty = Trade::SnapQtyToLot(qr.Value, spec.LotSize);
                                state->TicketUsdtDraft =
                                    (liveRefPx > 0.0) ? (floor(state->TicketQty * liveRefPx * 100.0 + 0.5) / 100.0) : 0.0;
                            }
                        }
                    }
                    UI::EndContainer();

                    const bool belowMinQty = !state->TicketReduceOnly && (state->TicketQty + 1e-12 < minOrdQty);
                    if (state->TicketQtyInUsdt || (state->TicketQty > 0.0 && belowMinQty))
                    {
                        SChar qBuf[24], minBuf[24], hintBuf[96];
                        Trade::FormatQty(qBuf, 24, state->TicketQty);
                        Trade::FormatQty(minBuf, 24, minOrdQty);
                        if (belowMinQty)
                        {
                            SStr_Format(hintBuf, Trade::IsZh(lang) ? S("≈ %s %s  ·  低于最小下单量 %s") : S("≈ %s %s  ·  Min order %s"),
                                        qBuf, spec.BaseCcy, minBuf);
                        }
                        else
                        {
                            SStr_Format(hintBuf, Trade::IsZh(lang) ? S("≈ %s %s  (最小 %s)") : S("≈ %s %s  (Min %s)"), qBuf, spec.BaseCcy,
                                        minBuf);
                        }
                        UI::Text(S("unit_hint"), FrameText(hintBuf),
                                 UI::TextOptions{}
                                     .Width(UI::SizeFill())
                                     .FontSize(Obsidian::HasCjk(hintBuf) ? 11 : 10)
                                     .FontFamily(Obsidian::FontForText(hintBuf, true))
                                     .FontColor(belowMinQty ? Obsidian::NegativeText() : Obsidian::CyanText())
                                     .TextWrap(UI::TextWrap::Wrap));
                    }

                    // Flush 1px-divided Quick % sizing strip
                    UI::BeginContainer(
                        S("pct_row"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(0).Border(UI::Border(1)).BorderColor(Obsidian::RingColor()));
                    {
                        if (BuildTicketPctBtn(S("qty_25"), S("25%"), true)) ApplyQuickPercentSize(state, 0.25);
                        if (BuildTicketPctBtn(S("qty_50"), S("50%"), true)) ApplyQuickPercentSize(state, 0.50);
                        if (BuildTicketPctBtn(S("qty_75"), S("75%"), true)) ApplyQuickPercentSize(state, 0.75);
                        if (BuildTicketPctBtn(S("qty_100"), I18n::TicketMaxBtn(lang), false)) ApplyQuickPercentSize(state, 1.0);
                    }
                    UI::EndContainer();

                    const f64 curRefPx = ResolveOrderRefPrice(state->TicketType, state->TicketIsStopOrder, state->TicketPrice,
                                                              state->TicketTriggerPrice, spec.LastPrice);
                    const bool tpInvalid = allowTpSl && IsTpPriceInvalid(spec.Type, state->TicketSide, curRefPx, state->TicketTp);
                    const bool slInvalid = allowTpSl && IsSlPriceInvalid(spec.Type, state->TicketSide, curRefPx, state->TicketSl);

                    // TP / SL row (hidden on SPOT Sell where short positions cannot exist)
                    if (allowTpSl)
                    {
                        UI::BeginContainer(S("tpsl_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(5));
                        {
                            UI::BeginContainer(S("tp_c"), UI::ElementOptions{}
                                                              .FlexGrow(1)
                                                              .MinWidth(UI::SizePixels(0))
                                                              .Padding(UI::Padding(3, 4, 3, 7))
                                                              .Column()
                                                              .Gap(2)
                                                              .RenderBackground(Obsidian::RenderHudFieldFrameBg));
                            {
                                const SChar* tpLbl = I18n::TicketTpLabel(lang);
                                UI::Text(S("l"), FrameText(tpLbl),
                                         UI::TextOptions{}
                                             .FontSize(Obsidian::HasCjk(tpLbl) ? 11 : 10)
                                             .FontFamily(Obsidian::FontForText(tpLbl, true))
                                             .FontColor(Obsidian::PositiveText()));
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

                            UI::BeginContainer(S("sl_c"), UI::ElementOptions{}
                                                              .FlexGrow(1)
                                                              .MinWidth(UI::SizePixels(0))
                                                              .Padding(UI::Padding(3, 4, 3, 7))
                                                              .Column()
                                                              .Gap(2)
                                                              .RenderBackground(Obsidian::RenderHudFieldFrameBg));
                            {
                                const SChar* slLbl = I18n::TicketSlLabel(lang);
                                UI::Text(S("l"), FrameText(slLbl),
                                         UI::TextOptions{}
                                             .FontSize(Obsidian::HasCjk(slLbl) ? 11 : 10)
                                             .FontFamily(Obsidian::FontForText(slLbl, true))
                                             .FontColor(Obsidian::NegativeText()));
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

                        if (spec.Type == Trade::InstType::Swap && (state->TicketTp > 0.0 || state->TicketSl > 0.0))
                        {
                            const bool isMark = (state->TicketTpSlBasis == Trade::TriggerPriceBasis::Mark);
                            const SChar* bLbl = isMark ? Trade::Tr(lang, S("止盈止损触发: 标记价"), S("TP/SL TRIGGER: MARK"))
                                                       : Trade::Tr(lang, S("止盈止损触发: 最新价"), S("TP/SL TRIGGER: LAST"));
                            if (BuildToolbarPill(S("btn_ticket_tpsl_basis"), bLbl, isMark, true, 18, 6, 9))
                            {
                                state->TicketTpSlBasis = isMark ? Trade::TriggerPriceBasis::Last : Trade::TriggerPriceBasis::Mark;
                                state->Engine.Prefs.DefaultTpSlBasis = state->TicketTpSlBasis;
                                Trade::SaveEngineState(&state->Engine);
                            }
                        }

                        if (tpInvalid || slInvalid)
                        {
                            const SChar* errMsg =
                                (state->TicketSide == Trade::OrderSide::Buy)
                                    ? Trade::Tr(lang, S("止盈需高于委托价，止损需低于委托价"), S("BUY: TP must be > entry, SL < entry"))
                                    : Trade::Tr(lang, S("做空止盈需低于委托价，止损需高于委托价"),
                                                S("SHORT: TP must be < entry, SL > entry"));
                            UI::Text(S("tpsl_err"), FrameText(errMsg),
                                     UI::TextOptions{}
                                         .Width(UI::SizeFill())
                                         .FontSize(Obsidian::HasCjk(errMsg) ? 11 : 10)
                                         .FontFamily(Obsidian::FontForText(errMsg, true))
                                         .FontColor(Obsidian::NegativeText())
                                         .TextWrap(UI::TextWrap::Wrap));
                        }
                    }

                    // Live Pre-Trade Execution Preview (VWAP / Slippage / Split / Tier Limit / Post-Trade Liq)
                    if (!isLive && !tpInvalid && !slInvalid)
                    {
                        const bool isStop = state->TicketIsStopOrder;
                        const bool pvPostOnly = !isStop && (state->TicketType == Trade::OrderType::Limit) && state->TicketPostOnly;
                        Trade::OrderSubmitParams pv = {};
                        pv.InstIdx = state->Engine.SelectedInstrument;
                        pv.Side = state->TicketSide;
                        pv.OrdType = state->TicketType;
                        pv.Tif = (state->TicketType == Trade::OrderType::Limit && !pvPostOnly) ? state->TicketTif : Trade::TimeInForce::GTC;
                        pv.LimitPrice = state->TicketPrice;
                        pv.Quantity = state->TicketQty;
                        pv.Leverage = state->TicketLeverage;
                        pv.TpPrice = allowTpSl ? state->TicketTp : 0.0;
                        pv.SlPrice = allowTpSl ? state->TicketSl : 0.0;
                        pv.TpSlBasis = state->TicketTpSlBasis;
                        pv.TriggerPrice = isStop ? state->TicketTriggerPrice : 0.0;
                        pv.TriggerBasis = state->TicketTriggerBasis;
                        pv.ReduceOnly = state->TicketReduceOnly;
                        pv.PostOnly = pvPostOnly;
                        pv.Source = Trade::OrderSource::Manual;
                        BuildOrderExecutionPreviewBox(state, pv, false);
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
                        const UI::Checkbox::Result cbRes = UI::Checkbox::Build(S("chk_confirm_band"), state->Engine.Prefs.UseConfirmBand,
                                                                               FrameText(I18n::TicketConfirmBandChk(lang)),
                                                                               UI::Checkbox::Options{}.KeyboardFocusable(false));
                        if (cbRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                        if (cbRes.Toggled)
                        {
                            state->Engine.Prefs.UseConfirmBand = !state->Engine.Prefs.UseConfirmBand;
                            Trade::SaveEngineState(&state->Engine);
                        }
                        UI::Text(S("est"), FrameText(estTxt),
                                 UI::TextOptions{}
                                     .FlexShrink(1)
                                     .MinWidth(UI::SizePixels(0))
                                     .FontSize(Obsidian::HasCjk(estTxt) ? 11 : 10)
                                     .FontFamily(Obsidian::FontForText(estTxt, true))
                                     .FontColor(Obsidian::AccentText())
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    UI::EndContainer();

                    // Obsidian Signature Chamfered Primary Submit Button (Focal Signal Yellow CTA)
                    SChar submitLbl[64];
                    I18n::FormatSubmitOrderBtn(submitLbl, 64, lang, state->TicketSide, state->TicketType, state->Engine.Mode);

                    UI::Button::Begin(S("btn_submit_order"), UI::Button::Options{}
                                                                 .Width(UI::SizeFill())
                                                                 .Height(UI::SizePixels(34))
                                                                 .Border(UI::Border(isLive ? 1 : 0))
                                                                 .BorderColor(Obsidian::SubtleRingColor())
                                                                 .BackgroundColor(Obsidian::WellBg())
                                                                 .JustifyContent(UI::JustifyContent::Center)
                                                                 .AlignItems(UI::AlignItems::Center)
                                                                 .KeyboardFocusable(false)
                                                                 .Disabled(isLive)
                                                                 .SuppressInteractionOverlays()
                                                                 .RenderBackground(isLive ? nullptr : Obsidian::RenderNotchedPrimaryCtaBg));
                    {
                        UI::Text(S("lbl"), FrameText(submitLbl),
                                 UI::TextOptions{}
                                     .FontSize(12)
                                     .FontWeight(Renderer::FontWeight::Medium)
                                     .FontFamily(Obsidian::FontForText(submitLbl, false))
                                     .FontColor(isLive ? Obsidian::SteelText() : Obsidian::Tokens::NearBlack));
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
                        const bool isStop = state->TicketIsStopOrder;
                        const bool subPostOnly = !isStop && (state->TicketType == Trade::OrderType::Limit) && state->TicketPostOnly;
                        Trade::OrderSubmitParams p = {};
                        p.InstIdx = state->Engine.SelectedInstrument;
                        p.Side = state->TicketSide;
                        p.OrdType = state->TicketType;
                        p.Tif = (state->TicketType == Trade::OrderType::Limit && !subPostOnly) ? state->TicketTif : Trade::TimeInForce::GTC;
                        p.LimitPrice = state->TicketPrice;
                        p.Quantity = state->TicketQty;
                        p.Leverage = state->TicketLeverage;
                        p.TpPrice = subTp;
                        p.SlPrice = subSl;
                        p.TpSlBasis = state->TicketTpSlBasis;
                        p.TriggerPrice = isStop ? state->TicketTriggerPrice : 0.0;
                        p.TriggerBasis = state->TicketTriggerBasis;
                        p.ReduceOnly = state->TicketReduceOnly;
                        p.PostOnly = subPostOnly;
                        p.Source = Trade::OrderSource::Manual;
                        p.RequireConfirm = state->Engine.Prefs.UseConfirmBand;
                        p.NowSec = NowSeconds();
                        Trade::StageOrSubmitOrderEx(&state->Engine, p);
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    } // namespace

    // =========================================================================
    // 5. Optional Collapsible Right Rail (Hidden by default; toggleable via AppBar or Settings)
    // =========================================================================
    void BuildRightRail(AppState* state)
    {
        UI::BeginContainer(S("right_rail"), UI::ElementOptions{}
                                                .FlexShrink(0)
                                                .Width(UI::SizePixels(268))
                                                .Height(UI::SizeFill())
                                                .Column()
                                                .Gap(0)
                                                .BackgroundColor(Obsidian::PanelBg())
                                                .Border(UI::Border(0, 0, 0, 1))
                                                .BorderColor(Obsidian::CadLineColor()));
        {
            BuildOrderTicketSection(state);
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
