#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"
#include "ui/chart/chart_canvas.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        i32 g_lastResolvedCardH = 0;

        i32 ClampI32(i32 v, i32 lo, i32 hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        void RenderFloatingOrderCardBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool dark = Obsidian::IsDark();
            const Color fill = dark ? Color(23, 25, 24, 250) : Color(239, 240, 240, 252);
            const Color innerRing = dark ? Obsidian::Tokens::DarkRingFld : Obsidian::Tokens::LightRingFld;
            Renderer::FillRect(r, fill);
            Renderer::DrawRect(r, Obsidian::Tokens::NearBlack, 1);
            if (r.Right - r.Left > 4 && r.Bottom - r.Top > 4)
            {
                Renderer::DrawRect({r.Left + 1, r.Top + 1, r.Right - 1, r.Bottom - 1}, innerRing, 1);
                Renderer::FillRect({r.Left + 1, r.Top + 1, r.Right - 1, r.Top + 3}, Obsidian::Tokens::Yellow);
            }
        }
    } // namespace

    // =========================================================================
    // Chart-Direct Floating Order Card (Right-Click / Spacebar)
    // =========================================================================
    void BuildFloatingChartOrderCard(AppState* state)
    {
        Trade::Charts::ChartDraftOrder& draft = state->ChartView.Draft;
        if (!draft.Active)
        {
            state->ChartDraftWasActive = false;
            state->ChartPostOnly = false;
            state->ChartCardHasPos = false;
            state->ChartCardDragging = false;
            g_lastResolvedCardH = 0;
            return;
        }
        if (!state->ChartDraftWasActive)
        {
            state->ChartDraftWasActive = true;
            state->ChartPostOnly = false;
        }

        auto closeChartCard = [&]()
        {
            state->ChartPostOnly = false;
            state->ChartDraftWasActive = false;
            state->ChartCardHasPos = false;
            state->ChartCardDragging = false;
            g_lastResolvedCardH = 0;
            ResetChartOrderFields(state);
            Trade::Charts::DismissChartOrder(&state->ChartView);
        };

        // Single-press Esc dismissal even when an inner NumberField currently holds active focus
        if (!state->Engine.Confirm.Active && UI::CancelPressed())
        {
            closeChartCard();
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
        {
            draft.Leverage = 1.0;
            draft.ReduceOnly = false;
        }
        else if (draft.Leverage > maxLev)
            draft.Leverage = maxLev;

        const f64 refPx = ResolveOrderRefPrice(draft.Type, draft.IsStopOrder, draft.Price, draft.TriggerPrice, spec.LastPrice);
        if (draft.Revision != state->SyncedDraftRevision)
        {
            state->SyncedDraftRevision = draft.Revision;
            state->ChartUsdtDraft = (refPx > 0.0) ? (floor(draft.Quantity * refPx * 100.0 + 0.5) / 100.0) : 0.0;
            ResetChartOrderFields(state);
        }
        const bool allowTpSl = !draft.ReduceOnly && !(spec.Type == Trade::InstType::Spot && draft.Side == Trade::OrderSide::Sell);
        if (!allowTpSl && (draft.TpPrice > 0.0 || draft.SlPrice > 0.0))
        {
            draft.TpPrice = 0.0;
            draft.SlPrice = 0.0;
            ResetNumberFieldState(state->ChartTpField);
            ResetNumberFieldState(state->ChartSlField);
            state->SyncedDraftRevision = ++draft.Revision;
        }

        const Size32 winSz = UI::GetWindowSize();
        const Rect32 stageRect = state->LastChartStageRect;
        const i32 fallbackStageW = winSz.Width - (state->Engine.Prefs.ShowRightOrderRail ? 268 : 0);
        const i32 stageW = (stageRect.Right - stageRect.Left) > 200 ? (stageRect.Right - stageRect.Left) : fallbackStageW;
        const i32 stageRefH = state->LastChartStageHeight > 190 ? state->LastChartStageHeight : (winSz.Height - 240);
        const i32 stageH = (stageRect.Bottom - stageRect.Top) > 120 ? (stageRect.Bottom - stageRect.Top) : stageRefH;
        const i32 clampedCardH = ClampI32(stageH - 8, 180, 520);
        const u16 maxCardH = (u16)clampedCardH;
        const i32 cardW = 268;
        const i32 estNaturalH = spec.Type == Trade::InstType::Swap ? 306 : (allowTpSl ? 282 : 224);
        const i32 estCardH = clampedCardH < estNaturalH ? clampedCardH : estNaturalH;
        const i32 activeCardH = (g_lastResolvedCardH > 80 && g_lastResolvedCardH <= clampedCardH) ? g_lastResolvedCardH : estCardH;
        const i32 maxCardX = (stageW - cardW - 2) > 2 ? (stageW - cardW - 2) : 2;
        const i32 maxCardY = (stageH - activeCardH - 2) > 2 ? (stageH - activeCardH - 2) : 2;

        if (draft.SpawnSeq != state->SyncedCardSpawnSeq || !state->ChartCardHasPos)
        {
            const bool hadPos = state->ChartCardHasPos;
            state->SyncedCardSpawnSeq = draft.SpawnSeq;
            state->ChartCardHasPos = true;
            state->ChartCardDragging = false;

            if (draft.SpawnScreenX > 0 || draft.SpawnScreenY > 0)
            {
                const i32 relX = draft.SpawnScreenX - stageRect.Left;
                const i32 relY = draft.SpawnScreenY - stageRect.Top;
                i32 cardX = relX + 16;
                if (cardX + cardW > stageW - 8) cardX = relX - cardW - 16;
                const i32 maxSpawnY = (stageH - estCardH - 4) > 4 ? (stageH - estCardH - 4) : 4;
                state->ChartCardX = ClampI32(cardX, 2, maxCardX);
                state->ChartCardY = ClampI32(relY - 18, 4, maxSpawnY);
            }
            else if (!hadPos)
            {
                state->ChartCardX = ClampI32(stageW - cardW - 78, 2, maxCardX);
                state->ChartCardY = 6;
            }
        }

        if (state->ChartCardDragging)
        {
            const Point32 mp = UI::GetMousePosition();
            state->ChartCardX = ClampI32((mp.X - stageRect.Left) - state->ChartCardGrabDX, 2, maxCardX);
            state->ChartCardY = ClampI32((mp.Y - stageRect.Top) - state->ChartCardGrabDY, 2, maxCardY);
            if (!UI::IsMouseButtonDown(::Input::PointerButton::Left)) state->ChartCardDragging = false;
        }

        const i32 dispX = ClampI32(state->ChartCardX, 2, maxCardX);
        const i32 dispY = ClampI32(state->ChartCardY, 2, maxCardY);

        const f32 cardT = Obsidian::Motion::SampleEntrance(0xC0CA4D01ull, (u64)draft.SpawnSeq + 1ull, 150.0f, true);
        UI::ElementOptions cardOpts = UI::ElementOptions{}
                                          .Position(UI::Position::Absolute)
                                          .Inset(UI::Inset(dispY, UI::InsetAuto, UI::InsetAuto, dispX))
                                          .Layer(UI::Layer::Overlay)
                                          .Width(UI::SizePixels((u16)cardW))
                                          .MaxHeight(UI::SizePixels(maxCardH))
                                          .Padding(UI::Padding(3, 2, 2, 2))
                                          .Column()
                                          .Gap(0)
                                          .Overflow(UI::Overflow::Hidden)
                                          .Hoverable()
                                          .Clickable()
                                          .RenderBackground(RenderFloatingOrderCardBg);

        UI::Element& cardEl = UI::BeginContainer(S("chart_ord_card"), cardOpts);
        Obsidian::Motion::ApplySlideEntrance(cardEl, cardT, 5.0f, 0.0f, 0.45f);
        {
            const i32 resolvedCardH = cardEl.Geometry.BorderRect.Bottom - cardEl.Geometry.BorderRect.Top;
            if (resolvedCardH > 80) g_lastResolvedCardH = resolvedCardH;

            bool closedThisFrame = false;
            UI::Element& hdrEl = UI::BeginContainer(S("co_hdr"), UI::ElementOptions{}
                                                                     .Width(UI::SizeFill())
                                                                     .Height(UI::SizePixels(22))
                                                                     .FlexShrink(0)
                                                                     .Padding(UI::Padding(0, 3, 0, 7))
                                                                     .Row()
                                                                     .AlignItems(UI::AlignItems::Center)
                                                                     .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                     .Gap(4)
                                                                     .Hoverable()
                                                                     .Clickable()
                                                                     .SetCursor(UI::Cursor::SizeAll)
                                                                     .SuppressInteractionOverlays()
                                                                     .BackgroundColor(Obsidian::Tokens::ObsidianBezel)
                                                                     .Border(UI::Border(0, 0, 1, 0))
                                                                     .BorderColor(Obsidian::Tokens::NearBlack));
            {
                UI::BeginContainer(
                    S("lhs"),
                    UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(6));
                {
                    UI::MakeElement(S("pip"), UI::ElementOptions{}
                                                  .FlexShrink(0)
                                                  .Width(UI::SizePixels(3))
                                                  .Height(UI::SizePixels(8))
                                                  .BackgroundColor(Obsidian::Tokens::Yellow));
                    const SChar* ttl = I18n::ChartOrderCardTitle(lang);
                    UI::Text(S("ttl"), FrameText(ttl),
                             UI::TextOptions{}
                                 .FlexShrink(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(Obsidian::HasCjk(ttl) ? 11 : 10)
                                 .FontWeight(Renderer::FontWeight::Medium)
                                 .FontFamily(Obsidian::FontForText(ttl, true))
                                 .FontColor(Color(0xF0F2F0))
                                 .TextWrap(UI::TextWrap::NoWrap)
                                 .TextOverflow(Renderer::TextOverflow::Ellipsis));
                }
                UI::EndContainer();

                if (BuildBezelPill(S("chart_ord_close"), S("×"), false, false, 16, 6, 10))
                {
                    closedThisFrame = true;
                    closeChartCard();
                }
            }
            const UI::ElementResult hdrRes = UI::EndContainer();
            if (!closedThisFrame && hdrRes.MousePressed(::Input::PointerButton::Left))
            {
                const Point32 mp = UI::GetMousePosition();
                if (hdrEl.Geometry.BorderRect.Right <= hdrEl.Geometry.BorderRect.Left || mp.X < hdrEl.Geometry.BorderRect.Right - 26)
                {
                    UI::ClearKeyboardFocus();
                    state->ChartCardDragging = true;
                    state->ChartCardX = dispX;
                    state->ChartCardY = dispY;
                    state->ChartCardGrabDX = mp.X - (stageRect.Left + dispX);
                    state->ChartCardGrabDY = mp.Y - (stageRect.Top + dispY);
                }
            }

            UI::BeginContainer(S("co_body"), UI::ElementOptions{}
                                                 .Width(UI::SizeFill())
                                                 .FlexGrow(1)
                                                 .MinHeight(UI::SizePixels(0))
                                                 .Padding(UI::Padding(5, 6))
                                                 .Column()
                                                 .Gap(3)
                                                 .Overflow(UI::Overflow::Auto)
                                                 .ScrollChaining(false));
            {

                // Order Type row (chart_ord_limit / chart_ord_mkt / chart_ord_stop + chart_chk_post_only on non-stop Limit)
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

                // Order Type row (chart_ord_limit / chart_ord_mkt / chart_ord_stop + chart_chk_post_only on non-stop Limit)
                UI::BeginContainer(
                    S("co_type"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(4, 3));
                {
                    const bool isStop = draft.IsStopOrder;
                    const bool isLim = !isStop && (draft.Type == Trade::OrderType::Limit);
                    const bool isMkt = !isStop && (draft.Type == Trade::OrderType::Market);
                    if (BuildToolbarPill(S("chart_ord_limit"), I18n::ChartOrderLimit(lang), isLim, false, 20, 7, 10))
                    {
                        draft.IsStopOrder = false;
                        draft.Type = Trade::OrderType::Limit;
                        if (draft.Price <= 0.0) draft.Price = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                        if (state->ChartQtyInUsdt && draft.Price > 0.0)
                            draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / draft.Price, spec.LotSize);
                        ResetNumberFieldState(state->ChartPriceField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_mkt"), I18n::ChartOrderMarket(lang), isMkt, false, 20, 7, 10))
                    {
                        draft.IsStopOrder = false;
                        draft.Type = Trade::OrderType::Market;
                        if (state->ChartQtyInUsdt && spec.LastPrice > 0.0)
                            draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / spec.LastPrice, spec.LotSize);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_stop"), Trade::Tr(lang, S("计划"), S("STOP")), isStop, false, 20, 7, 10))
                    {
                        draft.IsStopOrder = true;
                        if (draft.TriggerPrice <= 0.0)
                            draft.TriggerPrice = Trade::SnapPriceToTick(draft.Price > 0.0 ? draft.Price : spec.LastPrice, spec.TickSize);
                        if (draft.Type == Trade::OrderType::Limit && draft.Price <= 0.0)
                            draft.Price = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                        ResetNumberFieldState(state->ChartTriggerField);
                        ResetNumberFieldState(state->ChartPriceField);
                        state->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (isLim)
                    {
                        UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));
                        const SChar* poLbl = Trade::Tr(lang, S("只做Maker"), S("Post-only"));
                        const UI::Checkbox::Result poRes =
                            UI::Checkbox::Build(S("chart_chk_post_only"), state->ChartPostOnly, FrameText(poLbl),
                                                UI::Checkbox::Options{}.KeyboardFocusable(false));
                        if (poRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                        if (poRes.Toggled)
                        {
                            state->ChartPostOnly = !state->ChartPostOnly;
                            if (state->ChartPostOnly) draft.Tif = Trade::TimeInForce::GTC;
                        }
                    }
                }
                UI::EndContainer();

                if (draft.IsStopOrder)
                {
                    UI::BeginContainer(
                        S("co_stop_cfg"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(3, 3));
                    {
                        if (BuildToolbarPill(S("chart_stop_exec_mkt"), Trade::Tr(lang, S("触发市价"), S("STOP MKT")),
                                             draft.Type == Trade::OrderType::Market, true, 19, 5, 9))
                        {
                            draft.Type = Trade::OrderType::Market;
                            state->SyncedDraftRevision = ++draft.Revision;
                        }
                        if (BuildToolbarPill(S("chart_stop_exec_lim"), Trade::Tr(lang, S("触发限价"), S("STOP LMT")),
                                             draft.Type == Trade::OrderType::Limit, true, 19, 5, 9))
                        {
                            draft.Type = Trade::OrderType::Limit;
                            if (draft.Price <= 0.0) draft.Price = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                            ResetNumberFieldState(state->ChartPriceField);
                            state->SyncedDraftRevision = ++draft.Revision;
                        }
                        if (spec.Type == Trade::InstType::Swap)
                        {
                            UI::MakeElement(S("sp"),
                                            UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));
                            if (BuildToolbarPill(S("chart_stop_basis_last"), Trade::Tr(lang, S("最新"), S("LAST")),
                                                 draft.TriggerBasis == Trade::TriggerPriceBasis::Last, true, 19, 5, 9))
                                draft.TriggerBasis = Trade::TriggerPriceBasis::Last;
                            if (BuildToolbarPill(S("chart_stop_basis_mark"), Trade::Tr(lang, S("标记"), S("MARK")),
                                                 draft.TriggerBasis == Trade::TriggerPriceBasis::Mark, true, 19, 5, 9))
                                draft.TriggerBasis = Trade::TriggerPriceBasis::Mark;
                        }
                    }
                    UI::EndContainer();

                    UI::Element& trigRowEl = BeginWheelRow(S("co_trig_row"), 4);
                    {
                        const SChar* trLbl = Trade::Tr(lang, S("触发价"), S("TRIGGER"));
                        UI::Text(S("l"), FrameText(trLbl),
                                 UI::TextOptions{}
                                     .FontSize(Obsidian::HasCjk(trLbl) ? 11 : 10)
                                     .FontFamily(Obsidian::FontForText(trLbl, true))
                                     .FontColor(Obsidian::CyanText()));
                        const UI::NumberField::Result trf = UI::NumberField::Build(
                            S("chart_ord_trig_px"), state->ChartTriggerField, draft.TriggerPrice,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDec).Width(UI::SizePixels(166)));
                        if (trf.Changed)
                        {
                            draft.TriggerPrice = Trade::SnapPriceToTick(trf.Value, spec.TickSize);
                            state->SyncedDraftRevision = ++draft.Revision;
                        }
                        const i32 trWheelSteps = ConsumeUnfocusedWheelSteps(trigRowEl, !isLive, state->ChartTriggerField);
                        if (trWheelSteps != 0) StepDraftTriggerByWheel(state, spec, pxStep, trWheelSteps);
                    }
                    EndWheelRow(trigRowEl);
                }

                const bool showTifBar = (!draft.IsStopOrder && draft.Type == Trade::OrderType::Limit && !state->ChartPostOnly);
                if (showTifBar || spec.Type == Trade::InstType::Swap)
                {
                    UI::BeginContainer(S("co_tif_row"),
                                       UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(3));
                    {
                        if (showTifBar)
                        {
                            if (BuildToolbarPill(S("chart_tif_gtc"), S("GTC"), draft.Tif == Trade::TimeInForce::GTC, true, 18, 5, 9))
                                draft.Tif = Trade::TimeInForce::GTC;
                            if (BuildToolbarPill(S("chart_tif_ioc"), S("IOC"), draft.Tif == Trade::TimeInForce::IOC, true, 18, 5, 9))
                                draft.Tif = Trade::TimeInForce::IOC;
                            if (BuildToolbarPill(S("chart_tif_fok"), S("FOK"), draft.Tif == Trade::TimeInForce::FOK, true, 18, 5, 9))
                                draft.Tif = Trade::TimeInForce::FOK;
                        }
                        if (spec.Type == Trade::InstType::Swap)
                        {
                            UI::MakeElement(S("sp"),
                                            UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));
                            const SChar* roLbl = Trade::Tr(lang, S("只减仓"), S("Reduce-only"));
                            const UI::Checkbox::Result roRes =
                                UI::Checkbox::Build(S("chart_chk_reduce_only"), draft.ReduceOnly, FrameText(roLbl),
                                                    UI::Checkbox::Options{}.KeyboardFocusable(false));
                            if (roRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                            if (roRes.Toggled)
                            {
                                draft.ReduceOnly = !draft.ReduceOnly;
                                if (draft.ReduceOnly && (draft.TpPrice > 0.0 || draft.SlPrice > 0.0))
                                {
                                    draft.TpPrice = 0.0;
                                    draft.SlPrice = 0.0;
                                    ResetNumberFieldState(state->ChartTpField);
                                    ResetNumberFieldState(state->ChartSlField);
                                }
                                state->SyncedDraftRevision = ++draft.Revision;
                            }
                        }
                    }
                    UI::EndContainer();
                }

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
                        UI::Text(S("l"), FrameText(levLbl),
                                 UI::TextOptions{}
                                     .FontSize(Obsidian::HasCjk(levLbl) ? 11 : 10)
                                     .FontFamily(Obsidian::FontForText(levLbl, true))
                                     .FontColor(Obsidian::SteelText()));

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
                             UI::TextOptions{}
                                 .FontSize(Obsidian::HasCjk(pxLbl) ? 11 : 10)
                                 .FontFamily(Obsidian::FontForText(pxLbl, true))
                                 .FontColor(Obsidian::SteelText()));
                    if (draft.Type == Trade::OrderType::Limit)
                    {
                        const UI::NumberField::Result pr = UI::NumberField::Build(
                            S("chart_ord_px"), state->ChartPriceField, draft.Price,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(pxStep).Decimals(pxDec).Width(UI::SizePixels(166)));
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

                const f64 curRefPx = ResolveOrderRefPrice(draft.Type, draft.IsStopOrder, draft.Price, draft.TriggerPrice, spec.LastPrice);

                // Quantity field + [<Base> | USDT] unit toggle + hover-wheel stepping
                UI::Element& qtyRowEl = BeginWheelRow(S("co_qty_row"), 3);
                {
                    UI::BeginContainer(S("q_lhs"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(2));
                    {
                        const SChar* qLbl = I18n::ChartOrderQty(lang);
                        UI::Text(S("l"), FrameText(qLbl),
                                 UI::TextOptions{}
                                     .FontSize(Obsidian::HasCjk(qLbl) ? 11 : 10)
                                     .FontFamily(Obsidian::FontForText(qLbl, true))
                                     .FontColor(Obsidian::SteelText()));
                        const SChar* baseLbl = spec.BaseCcy[0] ? spec.BaseCcy : S("BASE");
                        if (BuildToolbarPill(S("chart_unit_base"), baseLbl, !state->ChartQtyInUsdt, true, 18, 4, 9) &&
                            state->ChartQtyInUsdt)
                        {
                            state->ChartQtyInUsdt = false;
                            if (curRefPx > 0.0)
                                draft.Quantity = Trade::SnapQtyToLot((state->ChartUsdtDraft + 1e-9) / curRefPx, spec.LotSize);
                            ResetNumberFieldState(state->ChartQtyField);
                            state->SyncedDraftRevision = ++draft.Revision;
                        }
                        if (BuildToolbarPill(S("chart_unit_usdt"), S("USDT"), state->ChartQtyInUsdt, true, 18, 4, 9) &&
                            !state->ChartQtyInUsdt)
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

                    const UI::NumberField::Result qr = UI::NumberField::Build(
                        S("chart_ord_qty"), state->ChartQtyField, state->ChartQtyInUsdt ? state->ChartUsdtDraft : draft.Quantity,
                        UI::NumberField::Options{}
                            .Small()
                            .Min(0.0)
                            .Step(state->ChartQtyInUsdt ? 100.0 : qtyStep)
                            .Decimals(state->ChartQtyInUsdt ? (u8)2 : qtyDec)
                            .Width(UI::SizePixels(126)));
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
                        SStr_Format(hintBuf, Trade::IsZh(lang) ? S("≈ %s %s · 最小 %s") : S("≈ %s %s · Min %s"), qBuf, spec.BaseCcy,
                                    minBuf);
                    else
                        SStr_Format(hintBuf, Trade::IsZh(lang) ? S("≈ %s %s (最小 %s)") : S("≈ %s %s (Min %s)"), qBuf, spec.BaseCcy,
                                    minBuf);
                    UI::Text(S("co_unit_hint"), FrameText(hintBuf),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(Obsidian::HasCjk(hintBuf) ? 11 : 10)
                                 .FontFamily(Obsidian::FontForText(hintBuf, true))
                                 .FontColor(belowMinQty ? Obsidian::NegativeText() : Obsidian::CyanText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }

                UI::BeginContainer(
                    S("co_pct_row"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(3, 3));
                {
                    const f64 c_pcts[3] = {0.25, 0.50, 1.0};
                    const SChar* c_pctIds[3] = {S("chart_ord_pct_25"), S("chart_ord_pct_50"), S("chart_ord_pct_100")};
                    const SChar* c_pctLbls[3] = {S("25%"), S("50%"), I18n::TicketMaxBtn(lang)};
                    for (u32 pi = 0; pi < 3; pi++)
                    {
                        if (BuildToolbarPill(c_pctIds[pi], c_pctLbls[pi], false, false, 19, 5, 9))
                        {
                            draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, draft.Type, curRefPx, draft.Leverage,
                                                                    c_pcts[pi], draft.ReduceOnly);
                            state->ChartUsdtDraft = (curRefPx > 0.0) ? (floor(draft.Quantity * curRefPx * 100.0 + 0.5) / 100.0) : 0.0;
                            ResetNumberFieldState(state->ChartQtyField);
                            state->SyncedDraftRevision = ++draft.Revision;
                        }
                    }
                    if (allowTpSl)
                    {
                        auto buildPresetPill =
                            [&](const SChar* id, const SChar* baseTxt, f64& target, f64 mult, UI::NumberField::State*& fld)
                        {
                            SChar preLbl[24];
                            SStr_Format(preLbl, S("+%s"), baseTxt);
                            if (BuildToolbarPill(id, preLbl, target > 0.0, true, 19, 5, 9))
                            {
                                target = (target > 0.0) ? 0.0 : Trade::SnapPriceToTick(curRefPx * mult, spec.TickSize);
                                ResetNumberFieldState(fld);
                                state->SyncedDraftRevision = ++draft.Revision;
                            }
                        };
                        const bool isBuy = (draft.Side == Trade::OrderSide::Buy);
                        buildPresetPill(S("chart_ord_tp_preset"), I18n::ChartOrderTp(lang), draft.TpPrice, isBuy ? 1.02 : 0.98,
                                        state->ChartTpField);
                        buildPresetPill(S("chart_ord_sl_preset"), I18n::ChartOrderSl(lang), draft.SlPrice, isBuy ? 0.99 : 1.01,
                                        state->ChartSlField);
                    }
                }
                UI::EndContainer();

                const bool tpInvalid = allowTpSl && IsTpPriceInvalid(spec.Type, draft.Side, curRefPx, draft.TpPrice);
                const bool slInvalid = allowTpSl && IsSlPriceInvalid(spec.Type, draft.Side, curRefPx, draft.SlPrice);

                if (allowTpSl)
                {
                    const f64 tickGuard = spec.TickSize > 0.0 ? spec.TickSize : pxStep;
                    BuildChartTpSlRow(state, spec, true, S("co_tp_row"), S("chart_ord_tp"), I18n::ChartOrderTp(lang),
                                      Obsidian::PositiveText(), state->ChartTpField, &draft.TpPrice, curRefPx, tpSlStep, tickGuard, pxDec,
                                      tpInvalid, isLive);
                    BuildChartTpSlRow(state, spec, false, S("co_sl_row"), S("chart_ord_sl"), I18n::ChartOrderSl(lang),
                                      Obsidian::NegativeText(), state->ChartSlField, &draft.SlPrice, curRefPx, tpSlStep, tickGuard, pxDec,
                                      slInvalid, isLive);
                    if (spec.Type == Trade::InstType::Swap && (draft.TpPrice > 0.0 || draft.SlPrice > 0.0))
                    {
                        const bool isMark = (draft.TpSlBasis == Trade::TriggerPriceBasis::Mark);
                        if (BuildToolbarPill(S("chart_tpsl_basis"),
                                             isMark ? Trade::Tr(lang, S("触发:标记价"), S("TP/SL: MARK"))
                                                    : Trade::Tr(lang, S("触发:最新价"), S("TP/SL: LAST")),
                                             isMark, true, 18, 6, 9))
                        {
                            draft.TpSlBasis = isMark ? Trade::TriggerPriceBasis::Last : Trade::TriggerPriceBasis::Mark;
                            state->Engine.Prefs.DefaultTpSlBasis = draft.TpSlBasis;
                            Trade::SaveEngineState(&state->Engine);
                        }
                    }
                }

                const bool subPostOnly = !draft.IsStopOrder && (draft.Type == Trade::OrderType::Limit) && state->ChartPostOnly;
                Trade::OrderSubmitParams submitParams = {};
                submitParams.InstIdx = state->Engine.SelectedInstrument;
                submitParams.Side = draft.Side;
                submitParams.OrdType = draft.Type;
                submitParams.Tif = (draft.Type == Trade::OrderType::Limit && !subPostOnly) ? draft.Tif : Trade::TimeInForce::GTC;
                submitParams.LimitPrice = draft.Price;
                submitParams.Quantity = draft.Quantity;
                submitParams.Leverage = (spec.Type == Trade::InstType::Spot) ? 1.0 : draft.Leverage;
                submitParams.TpPrice = allowTpSl ? draft.TpPrice : 0.0;
                submitParams.SlPrice = allowTpSl ? draft.SlPrice : 0.0;
                submitParams.TpSlBasis = draft.TpSlBasis;
                submitParams.TriggerPrice = draft.IsStopOrder ? draft.TriggerPrice : 0.0;
                submitParams.TriggerBasis = draft.TriggerBasis;
                submitParams.ReduceOnly = draft.ReduceOnly;
                submitParams.PostOnly = subPostOnly;
                submitParams.Source = Trade::OrderSource::Manual;
                submitParams.RequireConfirm = state->Engine.Prefs.UseChartOrderConfirm;

                // Live Read-Only notice, TP/SL error feedback, or Pre-Trade Execution Preview
                if (isLive)
                {
                    const SChar* msg =
                        Trade::Tr(lang, S("实盘只读模式 — 切换至「模拟盘」可下单"), S("LIVE READ-ONLY — SWITCH TO SIM TO TRADE"));
                    UI::Text(S("co_rr"), FrameText(msg),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(Obsidian::HasCjk(msg) ? 11 : 10)
                                 .FontFamily(Obsidian::FontForText(msg, true))
                                 .FontColor(Obsidian::CyanText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }
                else if (tpInvalid || slInvalid)
                {
                    const SChar* msg =
                        (draft.Side == Trade::OrderSide::Buy)
                            ? Trade::Tr(lang, S("止盈需高于委托价，止损需低于委托价"), S("BUY: TP must be > entry, SL < entry"))
                            : Trade::Tr(lang, S("做空止盈需低于委托价，止损需高于委托价"), S("SHORT: TP must be < entry, SL > entry"));
                    UI::Text(S("co_rr"), FrameText(msg),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .FontSize(Obsidian::HasCjk(msg) ? 11 : 10)
                                 .FontFamily(Obsidian::FontForText(msg, true))
                                 .FontColor(Obsidian::NegativeText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }
                else
                {
                    BuildOrderExecutionPreviewBox(state, submitParams, true);
                }

                // Cancel & Signal-Yellow Submit buttons
                UI::BeginContainer(S("co_acts"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
                {
                    const UI::Button::Result canRes = UI::Button::Build(S("chart_ord_cancel"), FrameText(I18n::ChartOrderCancel(lang)),
                                                                        UI::Button::Options{}.Small().Secondary().KeyboardFocusable(false));
                    if (canRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                    if (canRes.Activated()) closeChartCard();

                    UI::Button::Begin(S("chart_ord_submit"), UI::Button::Options{}
                                                                 .FlexGrow(1)
                                                                 .Height(UI::SizePixels(27))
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
                        const SChar* subTxt = isLive ? Trade::Tr(lang, S("实盘只读"), S("READ-ONLY")) : I18n::ChartOrderSubmit(lang);
                        UI::Text(S("lbl"), FrameText(subTxt),
                                 UI::TextOptions{}
                                     .FontSize(11)
                                     .FontWeight(Renderer::FontWeight::Medium)
                                     .FontFamily(Obsidian::FontForText(subTxt, false))
                                     .FontColor(isLive ? Obsidian::SteelText() : Obsidian::Tokens::NearBlack));
                    }
                    const UI::ElementResult subRes = UI::Button::End();
                    if (subRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                    if (subRes.Activated() && !isLive)
                    {
                        submitParams.NowSec = NowSeconds();
                        const bool ok = Trade::StageOrSubmitOrderEx(&state->Engine, submitParams);
                        if (ok) closeChartCard();
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
