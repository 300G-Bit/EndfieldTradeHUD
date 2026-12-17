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

        const Trade::UiLang lang = state->Engine.Language;
        const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&state->Engine);
        const u8 pxDec = PriceDecimalsForTick(spec.TickSize);
        const u8 qtyDec = QtyDecimalsForLot(spec.LotSize);

        if (draft.Revision != state->SyncedDraftRevision)
        {
            state->SyncedDraftRevision = draft.Revision;
            if (UI::NumberField::IsFocused(state->ChartPriceField) || UI::NumberField::IsFocused(state->ChartQtyField) ||
                UI::NumberField::IsFocused(state->ChartTpField) || UI::NumberField::IsFocused(state->ChartSlField))
            {
                UI::ClearKeyboardFocus();
            }
        }

        UI::BeginContainer(S("chart_ord_card"), UI::ElementOptions{}
                                                    .Position(UI::Position::Absolute)
                                                    .Inset(UI::Inset(24, 66, UI::InsetAuto, UI::InsetAuto))
                                                    .Layer(UI::Layer::Overlay)
                                                    .Width(UI::SizePixels(262))
                                                    .Padding(UI::Padding(8, 10))
                                                    .Column()
                                                    .Gap(4)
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
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));

                if (BuildToolbarPill(S("chart_ord_close"), S("×"), false, false, 18, 6, 11))
                {
                    Trade::Charts::DismissChartOrder(&state->ChartView);
                }
            }
            UI::EndContainer();

            // Side selector: chart_ord_buy / chart_ord_sell
            UI::BeginContainer(S("co_side"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
            {
                const bool isBuy = (draft.Side == Trade::OrderSide::Buy);
                if (UI::Button::Build(S("chart_ord_buy"), FrameText(I18n::ChartOrderBuyLong(lang, spec.Type)),
                                      isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false)
                                            : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false))
                        .Activated())
                {
                    draft.Side = Trade::OrderSide::Buy;
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (UI::Button::Build(S("chart_ord_sell"), FrameText(I18n::ChartOrderSellShort(lang, spec.Type)),
                                      !isBuy ? UI::Button::Options{}.Small().FlexGrow(1).Danger().KeyboardFocusable(false)
                                             : UI::Button::Options{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false))
                        .Activated())
                {
                    draft.Side = Trade::OrderSide::Sell;
                    state->SyncedDraftRevision = ++draft.Revision;
                }
            }
            UI::EndContainer();

            // Order Type (chart_ord_limit / chart_ord_mkt) + SWAP Leverage pills
            UI::BeginContainer(S("co_type"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(3));
            {
                const bool isLim = (draft.Type == Trade::OrderType::Limit);
                if (BuildToolbarPill(S("chart_ord_limit"), I18n::ChartOrderLimit(lang), isLim, false, 20, 6, 10))
                {
                    draft.Type = Trade::OrderType::Limit;
                    if (draft.Price <= 0.0) draft.Price = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_mkt"), I18n::ChartOrderMarket(lang), !isLim, false, 20, 6, 10))
                {
                    draft.Type = Trade::OrderType::Market;
                    state->SyncedDraftRevision = ++draft.Revision;
                }

                if (spec.Type == Trade::InstType::Swap)
                {
                    UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(1)).Height(UI::SizePixels(1)));
                    constexpr f64 c_levs[] = {1.0, 3.0, 5.0, 10.0, 20.0};
                    for (u32 li = 0; li < 5; li++)
                    {
                        SChar lid[20], llbl[10];
                        SStr_Format(lid, S("chart_lev_%u"), li);
                        SStr_Format(llbl, S("%.0fx"), c_levs[li]);
                        const bool sel = fabs(draft.Leverage - c_levs[li]) < 0.1;
                        if (BuildToolbarPill(UI::CopyFrameText(lid), llbl, sel, true, 19, 4, 9))
                        {
                            draft.Leverage = c_levs[li];
                            state->SyncedDraftRevision = ++draft.Revision;
                        }
                    }
                }
            }
            UI::EndContainer();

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
                        UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize).Decimals(pxDec).Width(UI::SizePixels(178)));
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
                    UI::NumberField::Options{}.Small().Min(0.0).Step(spec.LotSize).Decimals(qtyDec).Width(UI::SizePixels(178)));
                if (qr.Changed)
                {
                    draft.Quantity = Trade::SnapQtyToLot(qr.Value, spec.LotSize);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
            }
            UI::EndContainer();

            const f64 refPx = (draft.Type == Trade::OrderType::Limit && draft.Price > 0.0) ? draft.Price : spec.LastPrice;

            UI::BeginContainer(S("co_pct_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
            {
                if (BuildToolbarPill(S("chart_ord_pct_25"), S("25%"), false, false, 19, 8, 9))
                {
                    draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, refPx, draft.Leverage, 0.25);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_pct_50"), S("50%"), false, false, 19, 8, 9))
                {
                    draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, refPx, draft.Leverage, 0.50);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_pct_100"), I18n::TicketMaxBtn(lang), false, false, 19, 8, 9))
                {
                    draft.Quantity = ComputePercentOrderQty(state, spec, draft.Side, refPx, draft.Leverage, 0.98);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_tp_preset"), S("+TP"), draft.TpPrice > 0.0, true, 19, 6, 9))
                {
                    if (draft.TpPrice > 0.0)
                        draft.TpPrice = 0.0;
                    else
                        draft.TpPrice = Trade::SnapPriceToTick(refPx * (draft.Side == Trade::OrderSide::Buy ? 1.02 : 0.98), spec.TickSize);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
                if (BuildToolbarPill(S("chart_ord_sl_preset"), S("+SL"), draft.SlPrice > 0.0, true, 19, 6, 9))
                {
                    if (draft.SlPrice > 0.0)
                        draft.SlPrice = 0.0;
                    else
                        draft.SlPrice = Trade::SnapPriceToTick(refPx * (draft.Side == Trade::OrderSide::Buy ? 0.99 : 1.01), spec.TickSize);
                    state->SyncedDraftRevision = ++draft.Revision;
                }
            }
            UI::EndContainer();

            // Full-width TP & SL rows (178px NumberFields so 6-8 digit prices like 96161.00 / 0.000018 never clip)
            UI::BeginContainer(S("co_tp_row"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .Row()
                                                   .AlignItems(UI::AlignItems::Center)
                                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                   .Gap(4));
            {
                const SChar* tpLbl = I18n::ChartOrderTp(lang);
                UI::Text(S("l"), FrameText(tpLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(tpLbl, true)).FontColor(Endfield::PositiveInk()));
                const UI::NumberField::Result tr = UI::NumberField::Build(
                    S("chart_ord_tp"), state->ChartTpField, draft.TpPrice,
                    UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize * 10.0).Decimals(pxDec).Width(UI::SizePixels(178)));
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
                UI::Text(S("l"), FrameText(slLbl),
                         UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(slLbl, true)).FontColor(Endfield::NegativeInk()));
                const UI::NumberField::Result sr = UI::NumberField::Build(
                    S("chart_ord_sl"), state->ChartSlField, draft.SlPrice,
                    UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize * 10.0).Decimals(pxDec).Width(UI::SizePixels(178)));
                if (sr.Changed)
                {
                    draft.SlPrice = sr.Value > 0.0 ? Trade::SnapPriceToTick(sr.Value, spec.TickSize) : 0.0;
                    state->SyncedDraftRevision = ++draft.Revision;
                }
            }
            UI::EndContainer();

            // Live R:R or Est Margin telemetry line
            SChar rrLine[112];
            if (draft.TpPrice > 0.0 && draft.SlPrice > 0.0 && refPx > 0.0)
            {
                const f64 dir = draft.Side == Trade::OrderSide::Buy ? 1.0 : -1.0;
                const f64 tpDist = (draft.TpPrice - refPx) * dir;
                const f64 slDist = (refPx - draft.SlPrice) * dir;
                const f64 tpUsdt = (tpDist > 0.0 ? tpDist : 0.0) * draft.Quantity;
                const f64 slUsdt = (slDist > 0.0 ? slDist : 0.0) * draft.Quantity;
                const f64 rr = slUsdt > 1e-6 ? (tpUsdt / slUsdt) : 0.0;
                I18n::FormatChartRrSummary(rrLine, 112, lang, tpUsdt, slUsdt, rr);
            }
            else
            {
                const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : (draft.Leverage > 1.0 ? draft.Leverage : 1.0);
                I18n::FormatEstMargin(rrLine, 112, lang, (refPx * draft.Quantity) / lev);
            }
            UI::Text(S("co_rr"), FrameText(rrLine),
                     UI::TextOptions{}
                         .Width(UI::SizeFill())
                         .FontSize(9)
                         .FontFamily(Endfield::FontForText(rrLine, true))
                         .FontColor(Endfield::AccentInk())
                         .TextWrap(UI::TextWrap::NoWrap)
                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

            // Cancel & Signal-Yellow Submit buttons
            UI::BeginContainer(S("co_acts"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
            {
                if (UI::Button::Build(S("chart_ord_cancel"), FrameText(I18n::ChartOrderCancel(lang)),
                                      UI::Button::Options{}.Small().Secondary().KeyboardFocusable(false))
                        .Activated())
                {
                    Trade::Charts::DismissChartOrder(&state->ChartView);
                }

                UI::Button::Begin(S("chart_ord_submit"), UI::Button::Options{}
                                                             .FlexGrow(1)
                                                             .Height(UI::SizePixels(28))
                                                             .Border(UI::Border(0))
                                                             .JustifyContent(UI::JustifyContent::Center)
                                                             .AlignItems(UI::AlignItems::Center)
                                                             .KeyboardFocusable(false)
                                                             .PixelSnapping(false)
                                                             .SuppressInteractionOverlays()
                                                             .RenderBackground(Endfield::RenderPrimaryYellowBtnBg));
                {
                    const SChar* subTxt = I18n::ChartOrderSubmit(lang);
                    UI::Text(S("lbl"), FrameText(subTxt),
                             UI::TextOptions{}
                                 .FontSize(11)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(subTxt, false))
                                 .FontColor(Endfield::Tokens::NearBlack));
                }
                if (UI::Button::End().Activated())
                {
                    const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : draft.Leverage;
                    const bool ok = Trade::ExecuteOrderNow(&state->Engine, state->Engine.SelectedInstrument, draft.Side, draft.Type,
                                                           draft.Price, draft.Quantity, lev, draft.TpPrice, draft.SlPrice, false,
                                                           Trade::OrderSource::Manual, NowSeconds());
                    if (ok)
                    {
                        Trade::Charts::DismissChartOrder(&state->ChartView);
                    }
                }
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
