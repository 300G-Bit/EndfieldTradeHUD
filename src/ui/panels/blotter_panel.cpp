#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/endfield_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        f64 LookupTickForSymbol(const Trade::EngineState& eng, const SChar* instId)
        {
            const i32 idx = Trade::FindInstrumentIndex(&eng, instId);
            return (idx >= 0 && eng.Instruments[(u32)idx].TickSize > 0.0) ? eng.Instruments[(u32)idx].TickSize : 0.0;
        }
    } // namespace

    // =========================================================================
    // Lower Blotter Panel: Sim (Positions / Orders / Fills) or Live (Positions / Assets)
    // =========================================================================
    void BuildBlotterPanel(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isLive = (state->Engine.Mode == Trade::TradingMode::Live);
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);
        const Trade::OkxRealSnapshot& live = state->Engine.RealOkx;

        if (isLive && state->BlotterTab > 1) state->BlotterTab = 0;
        if (!isLive && state->BlotterTab > 2) state->BlotterTab = 0;

        UI::BeginContainer(S("blotter_panel"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .Height(UI::SizePixels(196))
                                                   .Column()
                                                   .Gap(5)
                                                   .Padding(UI::Padding(8, 10))
                                                   .PixelSnapping(false)
                                                   .RenderBackground(Endfield::RenderDarkChamferPanel));
        {
            // Tab bar row
            UI::BeginContainer(S("blotter_tabs"),
                               UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(5));
            {
                if (isLive)
                {
                    SChar t0[44], t1[44];
                    I18n::FormatTabLivePositions(t0, 44, lang, live.PositionCount);
                    I18n::FormatTabLiveAssets(t1, 44, lang, live.BalanceCount);

                    if (BuildToolbarPill(S("tab_live_positions"), t0, state->BlotterTab == 0, true, 24, 10, 11)) state->BlotterTab = 0;
                    if (BuildToolbarPill(S("tab_live_assets"), t1, state->BlotterTab == 1, true, 24, 10, 11)) state->BlotterTab = 1;

                    const bool compactNote = state->Engine.Prefs.ShowRightOrderRail || (UI::GetWindowSize().Width < 1560);
                    SChar noteBuf[96];
                    const SChar* tabNote = live.StatusNote;
                    if (!live.Synced)
                    {
                        tabNote = live.OAuthLoginPending ? Trade::Tr(lang, S("OKX: 等待授权"), S("OKX: AWAITING AUTH"))
                                                         : Trade::Tr(lang, S("OKX: 未连接"), S("OKX: DISCONNECTED"));
                    }
                    else if (compactNote)
                    {
                        SStr_Format(noteBuf, Trade::IsZh(lang) ? S("OKX 已连接 · %.2f USDT") : S("OKX SYNCED · %.2f USDT"),
                                    live.TotalValuationUsdt);
                        tabNote = noteBuf;
                    }

                    UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(4)).Height(UI::SizePixels(1)));
                    UI::Text(S("blotter_note"), FrameText(tabNote),
                             UI::TextOptions{}
                                 .FlexShrink(0)
                                 .FontSize(10)
                                 .FontFamily(Endfield::FontForText(tabNote, true))
                                 .FontColor(Endfield::SteelText())
                                 .TextWrap(UI::TextWrap::NoWrap));

                    const bool syncing = Trade::Bridge::IsOkxSyncInFlight();
                    const SChar* syncLbl =
                        syncing ? Trade::Tr(lang, S("同步中..."), S("SYNCING...")) : Trade::Tr(lang, S("刷新实盘"), S("SYNC OKX"));
                    if (UI::Button::Build(
                            S("btn_blotter_live_sync"), FrameText(syncLbl),
                            UI::Button::Options{}.FlexShrink(0).Small().Outline().KeyboardFocusable(false).Disabled(syncing).Leading(
                                UI::Button::Affix{}.Icon(Icons::Id::Sync)))
                            .Activated())
                    {
                        Trade::Bridge::RequestOkxAccountSync(&state->Engine);
                    }
                }
                else
                {
                    SChar t0[40], t1[40], t2[40];
                    I18n::FormatTabPositions(t0, 40, lang, ledger.PositionCount);
                    I18n::FormatTabOrders(t1, 40, lang, ledger.OpenOrderCount);
                    I18n::FormatTabFills(t2, 40, lang, ledger.FillCount);

                    if (BuildToolbarPill(S("tab_positions"), t0, state->BlotterTab == 0, false, 24, 10, 11)) state->BlotterTab = 0;
                    if (BuildToolbarPill(S("tab_orders"), t1, state->BlotterTab == 1, false, 24, 10, 11)) state->BlotterTab = 1;
                    if (BuildToolbarPill(S("tab_fills"), t2, state->BlotterTab == 2, false, 24, 10, 11)) state->BlotterTab = 2;
                }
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
                if (isLive)
                {
                    if (!live.Synced)
                    {
                        UI::BeginContainer(S("live_empty_row"), UI::ElementOptions{}
                                                                    .Width(UI::SizeFill())
                                                                    .Padding(UI::Padding(6, 8))
                                                                    .Row()
                                                                    .AlignItems(UI::AlignItems::Center)
                                                                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                    .Gap(10));
                        {
                            const SChar* hintTxt = I18n::EmptyLiveAccountHint(lang);
                            UI::Text(S("live_hint"), FrameText(hintTxt),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(11)
                                         .FontFamily(Endfield::FontForText(hintTxt, true))
                                         .FontColor(Endfield::CyanInk())
                                         .TextWrap(UI::TextWrap::Wrap));
                            if (UI::Button::Build(S("btn_blotter_open_live_settings"),
                                                  FrameText(Trade::Tr(lang, S("前往配置 OKX"), S("Configure OKX"))),
                                                  UI::Button::Options{}.FlexShrink(0).Small().Outline().KeyboardFocusable(false).Leading(
                                                      UI::Button::Affix{}.Icon(Icons::Id::Settings)))
                                    .Activated())
                            {
                                state->Engine.Confirm.Active = false;
                                state->SimCapitalDraft = state->Engine.Prefs.SimInitialUsdt;
                                ResetNumberFieldState(state->SimCapitalField);
                                state->SettingsTab = 2;
                                state->SettingsOpen = true;
                            }
                        }
                        UI::EndContainer();
                    }
                    else if (state->BlotterTab == 0)
                    {
                        if (live.PositionCount == 0)
                        {
                            const SChar* emptyTxt = Trade::Tr(lang, S("[ 当前无实盘合约持仓 ]"), S("[ NO LIVE POSITIONS ]"));
                            UI::Text(S("empty_live_pos"), FrameText(emptyTxt),
                                     UI::TextOptions{}
                                         .FontSize(11)
                                         .FontFamily(Endfield::FontForText(emptyTxt, true))
                                         .FontColor(Endfield::SteelText()));
                        }
                        for (u32 i = 0; i < live.PositionCount; i++)
                        {
                            const Trade::RealPositionItem& rp = live.Positions[i];
                            SChar rowId[32], line[200], upnl[32];
                            SStr_Format(rowId, S("live_pos_%u"), i);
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
                                             .TextWrap(UI::TextWrap::Wrap));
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
                    else
                    {
                        for (u32 i = 0; i < live.BalanceCount; i++)
                        {
                            const Trade::RealAssetItem& b = live.Balances[i];
                            SChar rowId[32], line[200];
                            SStr_Format(rowId, S("live_bal_%u"), i);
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
                                             .TextWrap(UI::TextWrap::Wrap));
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
                    }
                }
                else if (state->BlotterTab == 0)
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

                        const f64 pTick = LookupTickForSymbol(state->Engine, p.InstId);
                        SChar qStr[24], eStr[28], mStr[28], lStr[28];
                        Trade::FormatQty(qStr, 24, p.Quantity);
                        Trade::FormatPrice(eStr, 28, p.AvgEntry, pTick);
                        Trade::FormatPrice(mStr, 28, p.MarkPrice, pTick);
                        Trade::FormatPrice(lStr, 28, p.EstLiqPrice, pTick);

                        I18n::FormatPositionRowInfo(infoLine, 220, lang, p.InstId, p.Type, isLong, p.Leverage, qStr, eStr, mStr,
                                                    p.EstLiqPrice > 0.0 ? lStr : S("--"));
                        if (p.TpPrice > 0.0 || p.SlPrice > 0.0)
                        {
                            SChar tpBuf[28], slBuf[28], tpslTag[72];
                            if (p.TpPrice > 0.0)
                                Trade::FormatPrice(tpBuf, 28, p.TpPrice, pTick);
                            else
                                SStr_Copy(tpBuf, S("--"));
                            if (p.SlPrice > 0.0)
                                Trade::FormatPrice(slBuf, 28, p.SlPrice, pTick);
                            else
                                SStr_Copy(slBuf, S("--"));
                            SStr_Format(tpslTag, S("   TP %s / SL %s"), tpBuf, slBuf);
                            SStr_Append(infoLine, 220, tpslTag);
                        }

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
                                         .TextWrap(UI::TextWrap::Wrap));

                            UI::BeginContainer(S("rhs"),
                                               UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(8));
                            {
                                UI::Text(S("pnl"), FrameText(pnlLine),
                                         UI::TextOptions{}
                                             .FontSize(11)
                                             .Bold()
                                             .FontFamily(Endfield::MonoFontFamily())
                                             .FontColor(p.UnrealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));
                                if (UI::Button::Build(UI::CopyFrameText(closeId), FrameText(I18n::MktCloseBtn(lang)),
                                                      UI::Button::Options{}.Small().Danger().KeyboardFocusable(false))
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
                        const f64 oTick = LookupTickForSymbol(state->Engine, o.InstId);
                        SChar rowId[32], canId[32], line[200], qStr[24], pStr[28];
                        SStr_Format(rowId, S("ord_row_%u"), i);
                        SStr_Format(canId, S("cancel_ord_%u"), i);
                        Trade::FormatQty(qStr, 24, o.Quantity);
                        Trade::FormatPrice(pStr, 28, o.Price, oTick);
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
                                         .TextWrap(UI::TextWrap::Wrap));
                            if (UI::Button::Build(UI::CopyFrameText(canId), FrameText(I18n::CancelOrderBtn(lang)),
                                                  UI::Button::Options{}.FlexShrink(0).Small().Secondary().KeyboardFocusable(false))
                                    .Activated())
                            {
                                pendingCancelOrdId = o.OrderId;
                            }
                        }
                        UI::EndContainer();
                    }
                    if (pendingCancelOrdId != 0) Trade::CancelSimOrder(&state->Engine, pendingCancelOrdId);
                }
                else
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
                        const f64 fTick = LookupTickForSymbol(state->Engine, f.InstId);
                        const bool hasRealizedPnl = (fabs(f.RealizedPnl) >= 1e-8);
                        SChar rowId[32], line[220], qStr[24], pStr[28], pnlStr[28];
                        SStr_Format(rowId, S("fill_row_%d"), i);
                        Trade::FormatQty(qStr, 24, f.Quantity);
                        Trade::FormatPrice(pStr, 28, f.FilledPrice, fTick);
                        if (hasRealizedPnl)
                            Trade::FormatSignedUsdt(pnlStr, 28, f.RealizedPnl);
                        else
                            SStr_Copy(pnlStr, S("--"));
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
                                         .TextWrap(UI::TextWrap::Wrap));
                            const Color fillPnlCol = !hasRealizedPnl
                                                         ? Endfield::SteelText()
                                                         : (f.RealizedPnl > 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk());
                            UI::Text(S("pnl"), FrameText(pnlStr),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(11)
                                         .Bold(hasRealizedPnl)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(fillPnlCol));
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
