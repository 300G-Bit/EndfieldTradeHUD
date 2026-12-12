#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/endfield_theme.h"

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;
    } // namespace

    // =========================================================================
    // Lower Blotter Panel: Positions / Open Orders / Sim Fills / OKX Real Assets
    // =========================================================================
    void BuildBlotterPanel(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);

        UI::BeginContainer(S("blotter_panel"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .Height(UI::SizePixels(206))
                                                   .Column()
                                                   .Gap(5)
                                                   .Padding(UI::Padding(8, 10))
                                                   .PixelSnapping(false)
                                                   .RenderBackground(Endfield::RenderDarkChamferPanel));
        {
            // Sleek tactile tab bar row (<3% focal Signal Yellow underline on active tab)
            UI::BeginContainer(S("blotter_tabs"),
                               UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(5));
            {
                SChar t0[40], t1[40], t2[40], t3[48];
                I18n::FormatTabPositions(t0, 40, lang, ledger.PositionCount);
                I18n::FormatTabOrders(t1, 40, lang, ledger.OpenOrderCount);
                I18n::FormatTabFills(t2, 40, lang, ledger.FillCount);
                I18n::FormatTabRealOkx(t3, 48, lang, state->Engine.RealOkx.BalanceCount + state->Engine.RealOkx.PositionCount);

                if (BuildToolbarPill(S("tab_positions"), t0, state->BlotterTab == 0, false, 24, 10, 11)) state->BlotterTab = 0;
                if (BuildToolbarPill(S("tab_orders"), t1, state->BlotterTab == 1, false, 24, 10, 11)) state->BlotterTab = 1;
                if (BuildToolbarPill(S("tab_fills"), t2, state->BlotterTab == 2, false, 24, 10, 11)) state->BlotterTab = 2;
                if (BuildToolbarPill(S("tab_real_okx"), t3, state->BlotterTab == 3, false, 24, 10, 11)) state->BlotterTab = 3;

                UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(4)).Height(UI::SizePixels(1)));
                UI::Text(S("blotter_note"), FrameText(state->Engine.RealOkx.StatusNote),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(10)
                             .FontFamily(Endfield::FontForText(state->Engine.RealOkx.StatusNote, true))
                             .FontColor(Endfield::SteelText())
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();

            // Scrollable tabular content
            UI::BeginContainer(S("blotter_body"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .FlexGrow(1)
                                                      .MinHeight(UI::SizePixels(0))
                                                      .Column()
                                                      .Gap(4)
                                                      .Padding(UI::Padding(5))
                                                      .BackgroundColor(Endfield::WellBg())
                                                      .Border(UI::Border(1))
                                                      .BorderColor(Endfield::RingColor())
                                                      .Overflow(UI::Overflow::Auto));
            {
                if (state->BlotterTab == 0)
                {
                    if (ledger.PositionCount == 0)
                    {
                        const SChar* emptyTxt = I18n::EmptyPositions(lang);
                        UI::Text(S("empty_pos"), FrameText(emptyTxt),
                                 UI::TextOptions{}
                                     .FontSize(11)
                                     .FontFamily(Endfield::FontForText(emptyTxt, true))
                                     .FontColor(Endfield::SteelText()));
                    }
                    u64 pendingClosePosId = 0;
                    for (u32 i = 0; i < ledger.PositionCount; i++)
                    {
                        const Trade::PaperPosition p = ledger.Positions[i];
                        const bool isLong = (p.Type == Trade::InstType::Spot || p.Side == Trade::PosSide::Long);
                        SChar rowId[32], closeId[32], infoLine[220], pnlLine[80];
                        SStr_Format(rowId, S("pos_row_%u"), i);
                        SStr_Format(closeId, S("close_pos_%u"), i);

                        SChar qStr[24], eStr[24], mStr[24], lStr[24];
                        Trade::FormatQty(qStr, 24, p.Quantity);
                        Trade::FormatPrice(eStr, 24, p.AvgEntry);
                        Trade::FormatPrice(mStr, 24, p.MarkPrice);
                        Trade::FormatPrice(lStr, 24, p.EstLiqPrice);

                        I18n::FormatPositionRowInfo(infoLine, 220, lang, p.InstId, p.Type, isLong, p.Leverage, qStr, eStr, mStr,
                                                    p.EstLiqPrice > 0.0 ? lStr : S("--"), p.RealBaseQty > 0.0);

                        SChar upnlTxt[28];
                        Trade::FormatSignedUsdt(upnlTxt, 28, p.UnrealizedPnl);
                        SStr_Format(pnlLine, S("%s USDT (%s%.1f%%)"), upnlTxt, p.UnrealizedRoePct >= 0.0 ? S("+") : S(""),
                                    p.UnrealizedRoePct);

                        UI::BeginContainer(UI::CopyFrameText(rowId),
                                           UI::ElementOptions{}
                                               .Width(UI::SizeFill())
                                               .Padding(UI::Padding(5, 10))
                                               .Row()
                                               .AlignItems(UI::AlignItems::Center)
                                               .JustifyContent(UI::JustifyContent::SpaceBetween)
                                               .Gap(8)
                                               .BackgroundColor(Endfield::PanelBg())
                                               .Border(UI::Border(1, 1, 1, 3))
                                               .BorderColor(isLong ? Endfield::Tokens::Green : Endfield::Tokens::Red));
                        {
                            UI::Text(S("info"), FrameText(infoLine),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(11)
                                         .FontFamily(Endfield::FontForText(infoLine, true))
                                         .FontColor(Endfield::BodyText())
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

                            UI::BeginContainer(S("rhs"),
                                               UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(8));
                            {
                                UI::Text(S("pnl"), FrameText(pnlLine),
                                         UI::TextOptions{}
                                             .FontSize(11)
                                             .Bold()
                                             .FontFamily(Endfield::MonoFontFamily())
                                             .FontColor(p.UnrealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));
                                if (UI::Button(UI::CopyFrameText(closeId), FrameText(I18n::MktCloseBtn(lang)),
                                               UI::ButtonOptions{}.Small().Danger().KeyboardFocusable(false))
                                        .Activated())
                                {
                                    pendingClosePosId = p.Id;
                                }
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();
                    }
                    if (pendingClosePosId != 0) Trade::CloseSimPositionMarket(&state->Engine, pendingClosePosId, NowSeconds());
                }
                else if (state->BlotterTab == 1)
                {
                    if (ledger.OpenOrderCount == 0)
                    {
                        const SChar* emptyTxt = I18n::EmptyOrders(lang);
                        UI::Text(S("empty_ord"), FrameText(emptyTxt),
                                 UI::TextOptions{}
                                     .FontSize(11)
                                     .FontFamily(Endfield::FontForText(emptyTxt, true))
                                     .FontColor(Endfield::SteelText()));
                    }
                    u64 pendingCancelOrdId = 0;
                    for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                    {
                        const Trade::PaperOrder o = ledger.OpenOrders[i];
                        SChar rowId[32], canId[32], line[200], qStr[24], pStr[24];
                        SStr_Format(rowId, S("ord_row_%u"), i);
                        SStr_Format(canId, S("cancel_ord_%u"), i);
                        Trade::FormatQty(qStr, 24, o.Quantity);
                        Trade::FormatPrice(pStr, 24, o.Price);
                        I18n::FormatOpenOrderRow(line, 200, lang, o.OrderId, o.InstId, o.Side, qStr, pStr, o.Leverage);

                        UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                         .Width(UI::SizeFill())
                                                                         .Padding(UI::Padding(5, 10))
                                                                         .Row()
                                                                         .AlignItems(UI::AlignItems::Center)
                                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                         .Gap(8)
                                                                         .BackgroundColor(Endfield::PanelBg())
                                                                         .Border(UI::Border(1, 1, 1, 3))
                                                                         .BorderColor(Endfield::Tokens::Yellow));
                        {
                            UI::Text(S("txt"), FrameText(line),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(11)
                                         .FontFamily(Endfield::FontForText(line, true))
                                         .FontColor(Endfield::BodyText())
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            if (UI::Button(UI::CopyFrameText(canId), FrameText(I18n::CancelOrderBtn(lang)),
                                           UI::ButtonOptions{}.Small().Secondary().KeyboardFocusable(false))
                                    .Activated())
                            {
                                pendingCancelOrdId = o.OrderId;
                            }
                        }
                        UI::EndContainer();
                    }
                    if (pendingCancelOrdId != 0) Trade::CancelSimOrder(&state->Engine, pendingCancelOrdId);
                }
                else if (state->BlotterTab == 2)
                {
                    if (ledger.FillCount == 0)
                    {
                        const SChar* emptyTxt = I18n::EmptyFills(lang);
                        UI::Text(S("empty_fills"), FrameText(emptyTxt),
                                 UI::TextOptions{}
                                     .FontSize(11)
                                     .FontFamily(Endfield::FontForText(emptyTxt, true))
                                     .FontColor(Endfield::SteelText()));
                    }
                    for (i32 i = (i32)ledger.FillCount - 1; i >= 0; i--)
                    {
                        const Trade::PaperOrder& f = ledger.FillHistory[i];
                        SChar rowId[32], line[220], qStr[24], pStr[24], pnlStr[28];
                        SStr_Format(rowId, S("fill_row_%d"), i);
                        Trade::FormatQty(qStr, 24, f.Quantity);
                        Trade::FormatPrice(pStr, 24, f.FilledPrice);
                        Trade::FormatSignedUsdt(pnlStr, 28, f.RealizedPnl);
                        I18n::FormatFillRow(line, 220, lang, f.OrderId, f.Source, f.InstId, f.Side, qStr, pStr, f.FeeUsdt);

                        UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                         .Width(UI::SizeFill())
                                                                         .Padding(UI::Padding(5, 10))
                                                                         .Row()
                                                                         .AlignItems(UI::AlignItems::Center)
                                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                         .Gap(8)
                                                                         .BackgroundColor(Endfield::PanelBg())
                                                                         .Border(UI::Border(1))
                                                                         .BorderColor(Endfield::SubtleRingColor()));
                        {
                            UI::Text(S("txt"), FrameText(line),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(11)
                                         .FontFamily(Endfield::FontForText(line, true))
                                         .FontColor(Endfield::BodyText())
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            UI::Text(S("pnl"), FrameText(pnlStr),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(11)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(f.RealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));
                        }
                        UI::EndContainer();
                    }
                }
                else // Tab 3: OKX Real Read-Only Assets & Positions
                {
                    const Trade::OkxRealSnapshot& real = state->Engine.RealOkx;
                    if (!real.Synced)
                    {
                        const SChar* hintTxt = I18n::EmptyRealOkxHint(lang);
                        UI::Text(
                            S("real_hint"), FrameText(hintTxt),
                            UI::TextOptions{}.FontSize(11).FontFamily(Endfield::FontForText(hintTxt, true)).FontColor(Endfield::CyanInk()));
                    }
                    for (u32 i = 0; i < real.BalanceCount; i++)
                    {
                        const Trade::RealAssetItem& b = real.Balances[i];
                        SChar rowId[32], line[200];
                        SStr_Format(rowId, S("real_bal_%u"), i);
                        I18n::FormatRealBalanceRow(line, 200, lang, b.Ccy, b.TotalBal, b.AvailBal, b.FrozenBal);

                        UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                         .Width(UI::SizeFill())
                                                                         .Padding(UI::Padding(5, 10))
                                                                         .Row()
                                                                         .AlignItems(UI::AlignItems::Center)
                                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                         .Gap(8)
                                                                         .BackgroundColor(Endfield::PanelBg())
                                                                         .Border(UI::Border(1, 1, 1, 3))
                                                                         .BorderColor(Endfield::Tokens::Cyan));
                        {
                            UI::Text(S("txt"), FrameText(line),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(11)
                                         .FontFamily(Endfield::FontForText(line, true))
                                         .FontColor(Endfield::BodyText())
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            SChar usdTxt[32];
                            SStr_Format(usdTxt, S("~%.2f USD"), b.UsdValue);
                            UI::Text(S("usd"), FrameText(usdTxt),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(11)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::CyanInk()));
                        }
                        UI::EndContainer();
                    }
                    for (u32 i = 0; i < real.PositionCount; i++)
                    {
                        const Trade::RealPositionItem& rp = real.Positions[i];
                        SChar rowId[32], line[200], upnl[32];
                        SStr_Format(rowId, S("real_pos_%u"), i);
                        I18n::FormatRealPositionRow(line, 200, lang, rp.InstId, rp.Side, rp.Leverage, rp.Quantity, rp.AvgEntry,
                                                    rp.MarkPrice);
                        Trade::FormatSignedUsdt(upnl, 32, rp.UnrealizedPnl);

                        UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                         .Width(UI::SizeFill())
                                                                         .Padding(UI::Padding(5, 10))
                                                                         .Row()
                                                                         .AlignItems(UI::AlignItems::Center)
                                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                         .Gap(8)
                                                                         .BackgroundColor(Endfield::PanelBg())
                                                                         .Border(UI::Border(1, 1, 1, 3))
                                                                         .BorderColor(Endfield::Tokens::Yellow));
                        {
                            UI::Text(S("txt"), FrameText(line),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(11)
                                         .FontFamily(Endfield::FontForText(line, true))
                                         .FontColor(Endfield::BodyText())
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            UI::Text(S("upl"), FrameText(upnl),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(11)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(rp.UnrealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));
                        }
                        UI::EndContainer();
                    }
                }
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
