#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/obsidian_theme.h"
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
            return (idx >= 0 && eng.Instruments[(u32)idx].TickSize > 0.0) ? eng.Instruments[(u32)idx].TickSize : 0.01;
        }

        void FormatSyncAgeTag(SChar* outBuf, u32 cap, Trade::UiLang lang, u64 lastSyncSec, u64 nowSec)
        {
            if (!outBuf || cap == 0) return;
            if (lastSyncSec == 0)
            {
                SStr_Copy(outBuf, cap, Trade::Tr(lang, S("未同步"), S("UNSYNCED")));
                return;
            }
            const u64 age = (nowSec >= lastSyncSec) ? (nowSec - lastSyncSec) : 0;
            if (age < 60)
                SStr_Format(outBuf, cap, Trade::IsZh(lang) ? S("同步于 %llus 前") : S("SYNCED %llus AGO"), (unsigned long long)age);
            else
                SStr_Format(outBuf, cap, Trade::IsZh(lang) ? S("同步于 %llum 前") : S("SYNCED %llum AGO"), (unsigned long long)(age / 60));
        }
    } // namespace

    // =========================================================================
    // Lower Blotter Panel: Sim (Positions / Orders / Fills / Analytics) or Live (Positions / Assets)
    // =========================================================================
    void BuildBlotterPanel(AppState* state, bool omitRightBorder, bool standaloneWindow)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isLive = (state->Engine.Mode == Trade::TradingMode::Live);
        const bool isDeckSat = Trade::Satellite::IsDeckSatelliteProcess();
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);
        const Trade::OkxRealSnapshot& live = state->Engine.RealOkx;
        const Trade::InstrumentSpec& activeInst = Trade::ActiveInstrument(&state->Engine);
        const u64 nowSec = NowSeconds();

        if (isLive && state->BlotterTab > 1) state->BlotterTab = 0;
        if (!isLive && state->BlotterTab > 3) state->BlotterTab = 0;

        UI::ElementOptions panelOpts = UI::ElementOptions{}
                                           .Width(UI::SizeFill())
                                           .FlexGrow(1)
                                           .MinWidth(UI::SizePixels(0))
                                           .Height(UI::SizeFill())
                                           .Column()
                                           .Gap(0)
                                           .BackgroundColor(Obsidian::PanelBg());
        if (!omitRightBorder) panelOpts.Border(UI::Border(0, 1, 0, 0)).BorderColor(Obsidian::CadLineColor());

        UI::BeginContainer(S("blotter_panel"), panelOpts);
        {
            if (!standaloneWindow)
            {
                SChar bezelCnt[28];
                if (isLive)
                    SStr_Format(bezelCnt, S("RO · %u POS"), live.PositionCount);
                else
                    SStr_Format(bezelCnt, S("POS %02u · ORD %02u"), ledger.PositionCount, ledger.OpenOrderCount);
                BuildDetachableDeckBezel(state, Trade::DeckModuleId::Blotter, S("bezel_blotter"), S("LEDGER // 02 · EXEC_BLOTTER"),
                                         bezelCnt, S("btn_popout_blotter"));
            }

            UI::BeginContainer(S("blotter_inner"), UI::ElementOptions{}
                                                       .Width(UI::SizeFill())
                                                       .FlexGrow(1)
                                                       .MinHeight(UI::SizePixels(0))
                                                       .Padding(UI::Padding(5, 8))
                                                       .Column()
                                                       .Gap(4));
            {
                // Tab bar row
                UI::BeginContainer(
                    S("blotter_tabs"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(4, 4));
                {
                    if (isLive)
                    {
                        SChar t0[44], t1[44];
                        I18n::FormatTabLivePositions(t0, 44, lang, live.PositionCount);
                        I18n::FormatTabLiveAssets(t1, 44, lang, live.BalanceCount);

                        if (BuildToolbarPill(S("tab_live_positions"), t0, state->BlotterTab == 0, false, 23, 9, 10)) state->BlotterTab = 0;
                        if (BuildToolbarPill(S("tab_live_assets"), t1, state->BlotterTab == 1, false, 23, 9, 10)) state->BlotterTab = 1;

                        const bool compactNote = state->Engine.Prefs.ShowRightOrderRail || (UI::GetWindowSize().Width < 1560);
                        SChar ageTag[40], noteBuf[128];
                        FormatSyncAgeTag(ageTag, 40, lang, live.LastSyncEpochSec, nowSec);
                        const SChar* tabNote = nullptr;
                        if (!live.Synced)
                        {
                            tabNote = live.OAuthLoginPending ? Trade::Tr(lang, S("OKX: 等待授权"), S("OKX: AWAITING AUTH"))
                                                             : Trade::Tr(lang, S("OKX: 未连接"), S("OKX: DISCONNECTED"));
                        }
                        else if (compactNote)
                        {
                            SStr_Format(noteBuf, S("OKX · %s"), ageTag);
                            tabNote = noteBuf;
                        }
                        else
                        {
                            SStr_Format(noteBuf, Trade::IsZh(lang) ? S("OKX 只读 · 净值 %.2f USDT · %s") : S("OKX RO · NET %.2f USDT · %s"),
                                        live.TotalValuationUsdt, ageTag);
                            tabNote = noteBuf;
                        }

                        UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(4)).Height(UI::SizePixels(1)));
                        UI::Text(S("blotter_note"), FrameText(tabNote),
                                 UI::TextOptions{}
                                     .FlexShrink(1)
                                     .MinWidth(UI::SizePixels(0))
                                     .FontSize(Obsidian::HasCjk(tabNote) ? 11 : 10)
                                     .TabularNums(true)
                                     .FontFamily(Obsidian::FontForText(tabNote, true))
                                     .FontColor(Obsidian::SteelText())
                                     .TextWrap(UI::TextWrap::NoWrap)
                                     .TextOverflow(Renderer::TextOverflow::Ellipsis));

                        const bool syncing = isDeckSat ? state->SatOkxSyncInFlight : Trade::Bridge::IsOkxSyncInFlight();
                        const SChar* syncLbl =
                            syncing ? Trade::Tr(lang, S("同步中..."), S("SYNCING...")) : Trade::Tr(lang, S("刷新实盘"), S("SYNC OKX"));
                        if (UI::Button::Build(
                                S("btn_blotter_live_sync"), FrameText(syncLbl),
                                UI::Button::Options{}.FlexShrink(0).Small().Outline().KeyboardFocusable(false).Disabled(syncing).Leading(
                                    UI::Button::Affix{}.Icon(Icons::Id::Sync)))
                                .Activated())
                        {
                            if (isDeckSat)
                            {
                                state->SatOkxSyncInFlight = true;
                                Trade::Satellite::SatelliteDeckCmd cmd = {};
                                cmd.Kind = Trade::Satellite::SatelliteCmdKind::RequestOkxLiveSync;
                                Trade::Satellite::PushClientDeckCommand(cmd);
                            }
                            else
                            {
                                Trade::Bridge::RequestOkxAccountSync(&state->Engine);
                            }
                        }
                    }
                    else
                    {
                        SChar t0[40], t1[40], t2[40];
                        I18n::FormatTabPositions(t0, 40, lang, ledger.PositionCount);
                        I18n::FormatTabOrders(t1, 40, lang, ledger.OpenOrderCount);
                        I18n::FormatTabFills(t2, 40, lang, ledger.FillCount);

                        if (BuildToolbarPill(S("tab_positions"), t0, state->BlotterTab == 0, false, 23, 8, 10)) state->BlotterTab = 0;
                        if (BuildToolbarPill(S("tab_orders"), t1, state->BlotterTab == 1, false, 23, 8, 10)) state->BlotterTab = 1;
                        if (BuildToolbarPill(S("tab_fills"), t2, state->BlotterTab == 2, false, 23, 8, 10)) state->BlotterTab = 2;
                        if (BuildToolbarPill(S("tab_analytics"), Trade::Tr(lang, S("盈亏分析"), S("ANALYTICS")), state->BlotterTab == 3,
                                             false, 23, 8, 10))
                        {
                            state->BlotterTab = 3;
                        }

                        if (ledger.OpenOrderCount > 0)
                        {
                            UI::MakeElement(S("sp"),
                                            UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(4)).Height(UI::SizePixels(1)));
                            if (UI::Button::Build(S("btn_cancel_all_orders"), FrameText(Trade::Tr(lang, S("全部撤单"), S("CANCEL ALL"))),
                                                  UI::Button::Options{}.FlexShrink(0).Small().Secondary().KeyboardFocusable(false))
                                    .Activated())
                            {
                                state->EditingAmendOrderId = 0;
                                if (isDeckSat)
                                {
                                    Trade::Satellite::SatelliteDeckCmd cmd = {};
                                    cmd.Kind = Trade::Satellite::SatelliteCmdKind::CancelAllOrders;
                                    Trade::Satellite::PushClientDeckCommand(cmd);
                                }
                                else
                                {
                                    Trade::CancelAllSimOrders(&state->Engine);
                                }
                            }
                        }
                    }
                }
                UI::EndContainer();

                // Scrollable tabular content
                const f32 bltT =
                    Obsidian::Motion::SampleEntrance(0xB1077E01ull, (u64)(state->BlotterTab + 1 + (isLive ? 10 : 0)), 145.0f, true);
                UI::Element& bodyEl = UI::BeginContainer(S("blotter_body"), UI::ElementOptions{}
                                                                                .Width(UI::SizeFill())
                                                                                .FlexGrow(1)
                                                                                .MinHeight(UI::SizePixels(0))
                                                                                .Column()
                                                                                .Gap(4)
                                                                                .Padding(UI::Padding(5))
                                                                                .BackgroundColor(Obsidian::WellBg())
                                                                                .Border(UI::Border(1))
                                                                                .BorderColor(Obsidian::RingColor())
                                                                                .Overflow(UI::Overflow::Auto));
                Obsidian::Motion::ApplySlideEntrance(bodyEl, bltT, 4.0f, 0.0f, 0.50f);
                {
                    if (isLive)
                    {
                        BuildBlotterLiveBody(state);
                    }
                    else if (state->BlotterTab == 0)
                    {
                        bool editingPosFound = false;
                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            if (ledger.Positions[i].Id == state->EditingTpSlPosId) editingPosFound = true;
                        }
                        if (!editingPosFound) state->EditingTpSlPosId = 0;
                        bool editingMarginFound = false;
                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            if (ledger.Positions[i].Id == state->EditingMarginPosId && ledger.Positions[i].Type == Trade::InstType::Swap)
                                editingMarginFound = true;
                        }
                        if (!editingMarginFound) state->EditingMarginPosId = 0;

                        if (ledger.PositionCount == 0)
                        {
                            Obsidian::BuildHatchedWireframeEmpty(S("empty_pos"), I18n::EmptyPositions(lang), 72);
                        }
                        u64 pendingClosePosId = 0;
                        u64 pendingHalfClosePosId = 0;
                        u64 pendingSaveTpSlPosId = 0;
                        u64 pendingClearTpSlPosId = 0;
                        u64 pendingSaveMarginPosId = 0;
                        f64 pendingSaveMarginDelta = 0.0;
                        bool pendingSaveInvalid = false;
                        bool pendingSaveLong = true;
                        i32 pendingFocusPosInst = -1;

                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            const Trade::PaperPosition p = ledger.Positions[i];
                            const bool isLong = (p.Type == Trade::InstType::Spot || p.Side == Trade::PosSide::Long);
                            SChar rowId[32], focusId[32], marginBtnId[32], tpslBtnId[32], halfId[32], closeId[32], infoLine[220],
                                pnlLine[80];
                            SStr_Format(rowId, S("pos_row_%u"), i);
                            SStr_Format(focusId, S("focus_pos_%u"), i);
                            SStr_Format(marginBtnId, S("pos_margin_%u"), i);
                            SStr_Format(tpslBtnId, S("pos_tpsl_%u"), i);
                            SStr_Format(halfId, S("close_half_%u"), i);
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
                                if (p.Type == Trade::InstType::Swap && p.TpSlBasis == Trade::TriggerPriceBasis::Mark)
                                    SStr_Append(tpslTag, 72, Trade::Tr(lang, S("(标记)"), S("(MARK)")));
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
                                                   .BackgroundColor(Obsidian::PanelBg())
                                                   .Border(UI::Border(1, 1, 1, 3))
                                                   .BorderColor(isLong ? Obsidian::PositiveBorder() : Obsidian::NegativeBorder()));
                            {
                                UI::Text(S("info"), FrameText(infoLine),
                                         UI::TextOptions{}
                                             .FlexShrink(1)
                                             .MinWidth(UI::SizePixels(0))
                                             .FontSize(11)
                                             .TabularNums(true)
                                             .FontFamily(Obsidian::FontForText(infoLine, true))
                                             .FontColor(Obsidian::BodyText())
                                             .TextWrap(UI::TextWrap::Wrap));

                                UI::BeginContainer(S("rhs"),
                                                   UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(5));
                                {
                                    UI::Text(S("pnl"), FrameText(pnlLine),
                                             UI::TextOptions{}
                                                 .MinWidth(UI::SizePixels(136))
                                                 .FontSize(11)
                                                 .FontWeight(Renderer::FontWeight::Medium)
                                                 .TabularNums(true)
                                                 .FontFamily(Obsidian::MonoFontFamily())
                                                 .FontColor(p.UnrealizedPnl >= 0.0 ? Obsidian::PositiveText() : Obsidian::NegativeText())
                                                 .TextAlign(Renderer::TextAlign::MiddleRight)
                                                 .TextWrap(UI::TextWrap::NoWrap));

                                    const i32 pInstIdx = Trade::FindInstrumentIndex(&state->Engine, p.InstId);
                                    if (pInstIdx >= 0 && SStr_Compare(p.InstId, activeInst.InstId) != 0)
                                    {
                                        if (BuildToolbarPill(UI::CopyFrameText(focusId), Trade::Tr(lang, S("定位"), S("FOCUS")), false,
                                                             true, 22, 6, 10))
                                        {
                                            pendingFocusPosInst = pInstIdx;
                                        }
                                    }

                                    if (p.Type == Trade::InstType::Swap)
                                    {
                                        const bool editingMargin = (state->EditingMarginPosId == p.Id);
                                        if (BuildToolbarPill(UI::CopyFrameText(marginBtnId), Trade::Tr(lang, S("保证金"), S("MARGIN")),
                                                             editingMargin, true, 22, 6, 10))
                                        {
                                            if (editingMargin)
                                                state->EditingMarginPosId = 0;
                                            else
                                            {
                                                state->EditingMarginPosId = p.Id;
                                                state->EditingTpSlPosId = 0;
                                                state->BlotterMarginIsReduce = false;
                                                state->BlotterMarginDeltaDraft = floor(p.MarginUsed * 0.10 * 100.0 + 0.5) / 100.0;
                                                ResetNumberFieldState(state->BlotterMarginField);
                                            }
                                        }
                                    }

                                    const bool editingThis = (state->EditingTpSlPosId == p.Id);
                                    if (BuildToolbarPill(UI::CopyFrameText(tpslBtnId),
                                                         I18n::OrderSourceLabel(lang, Trade::OrderSource::TpSl), editingThis, true, 22, 6,
                                                         10))
                                    {
                                        if (editingThis)
                                        {
                                            state->EditingTpSlPosId = 0;
                                        }
                                        else
                                        {
                                            state->EditingTpSlPosId = p.Id;
                                            state->EditingMarginPosId = 0;
                                            state->BlotterTpDraft = p.TpPrice;
                                            state->BlotterSlDraft = p.SlPrice;
                                            state->BlotterTpSlBasisDraft = p.TpSlBasis;
                                            ResetNumberFieldState(state->BlotterTpField);
                                            ResetNumberFieldState(state->BlotterSlField);
                                        }
                                    }

                                    if (UI::Button::Build(UI::CopyFrameText(halfId), FrameText(S("50%")),
                                                          UI::Button::Options{}.Small().Secondary().KeyboardFocusable(false))
                                            .Activated())
                                    {
                                        pendingHalfClosePosId = p.Id;
                                    }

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

                            if (state->EditingTpSlPosId == p.Id)
                            {
                                const u8 pxDec = PriceDecimalsForTick(pTick);
                                const f64 tpSlStep = EffectiveNumberFieldStep(pTick * 10.0, pxDec);
                                const f64 refPx = p.MarkPrice > 0.0 ? p.MarkPrice : p.AvgEntry;
                                const Trade::OrderSide entrySide = isLong ? Trade::OrderSide::Buy : Trade::OrderSide::Sell;
                                const bool tpBad = IsTpPriceInvalid(p.Type, entrySide, refPx, state->BlotterTpDraft);
                                const bool slBad = IsSlPriceInvalid(p.Type, entrySide, refPx, state->BlotterSlDraft);

                                UI::BeginContainer(S("pos_tpsl_editor"), UI::ElementOptions{}
                                                                             .Width(UI::SizeFill())
                                                                             .Padding(UI::Padding(5, 10))
                                                                             .Row()
                                                                             .FlexWrap(true)
                                                                             .AlignItems(UI::AlignItems::Center)
                                                                             .Gap(6, 4)
                                                                             .BackgroundColor(Obsidian::PanelBg())
                                                                             .Border(UI::Border(1, 1, 1, 2))
                                                                             .BorderColor(Obsidian::CyanBorder()));
                                {
                                    const SChar* tpLbl = I18n::ChartOrderTp(lang);
                                    UI::Text(S("tp_l"), FrameText(tpLbl),
                                             UI::TextOptions{}
                                                 .FontSize(Obsidian::HasCjk(tpLbl) ? 11 : 10)
                                                 .FontWeight(Renderer::FontWeight::Medium)
                                                 .FontFamily(Obsidian::FontForText(tpLbl, true))
                                                 .FontColor(Obsidian::PositiveText()));
                                    const UI::NumberField::Result tr =
                                        UI::NumberField::Build(S("blotter_tp_field"), state->BlotterTpField, state->BlotterTpDraft,
                                                               UI::NumberField::Options{}
                                                                   .Small()
                                                                   .Min(0.0)
                                                                   .Step(tpSlStep)
                                                                   .Decimals(pxDec)
                                                                   .Status(tpBad ? UI::ValidationState::Error : UI::ValidationState::None)
                                                                   .Width(UI::SizePixels(108)));
                                    if (tr.Changed) state->BlotterTpDraft = tr.Value > 0.0 ? Trade::SnapPriceToTick(tr.Value, pTick) : 0.0;

                                    if (BuildToolbarPill(S("btn_blotter_tp_preset"), isLong ? S("+1.5%") : S("-1.5%"), false, true, 20, 5,
                                                         9) &&
                                        refPx > 0.0)
                                    {
                                        state->BlotterTpDraft = Trade::SnapPriceToTick(refPx * (isLong ? 1.015 : 0.985), pTick);
                                        ResetNumberFieldState(state->BlotterTpField);
                                    }

                                    const SChar* slLbl = I18n::ChartOrderSl(lang);
                                    UI::Text(S("sl_l"), FrameText(slLbl),
                                             UI::TextOptions{}
                                                 .FontSize(Obsidian::HasCjk(slLbl) ? 11 : 10)
                                                 .FontWeight(Renderer::FontWeight::Medium)
                                                 .FontFamily(Obsidian::FontForText(slLbl, true))
                                                 .FontColor(Obsidian::NegativeText()));
                                    const UI::NumberField::Result sr =
                                        UI::NumberField::Build(S("blotter_sl_field"), state->BlotterSlField, state->BlotterSlDraft,
                                                               UI::NumberField::Options{}
                                                                   .Small()
                                                                   .Min(0.0)
                                                                   .Step(tpSlStep)
                                                                   .Decimals(pxDec)
                                                                   .Status(slBad ? UI::ValidationState::Error : UI::ValidationState::None)
                                                                   .Width(UI::SizePixels(108)));
                                    if (sr.Changed) state->BlotterSlDraft = sr.Value > 0.0 ? Trade::SnapPriceToTick(sr.Value, pTick) : 0.0;

                                    if (BuildToolbarPill(S("btn_blotter_sl_preset"), isLong ? S("-1.0%") : S("+1.0%"), false, true, 20, 5,
                                                         9) &&
                                        refPx > 0.0)
                                    {
                                        state->BlotterSlDraft = Trade::SnapPriceToTick(refPx * (isLong ? 0.99 : 1.01), pTick);
                                        ResetNumberFieldState(state->BlotterSlField);
                                    }

                                    if (p.Type == Trade::InstType::Swap)
                                    {
                                        const bool isMark = (state->BlotterTpSlBasisDraft == Trade::TriggerPriceBasis::Mark);
                                        if (BuildToolbarPill(S("btn_blotter_tpsl_basis"),
                                                             isMark ? Trade::Tr(lang, S("触发:标记"), S("TRIG:MARK"))
                                                                    : Trade::Tr(lang, S("触发:最新"), S("TRIG:LAST")),
                                                             isMark, true, 20, 6, 9))
                                        {
                                            state->BlotterTpSlBasisDraft =
                                                isMark ? Trade::TriggerPriceBasis::Last : Trade::TriggerPriceBasis::Mark;
                                        }
                                    }

                                    const UI::Button::Result saveRes =
                                        UI::Button::Build(S("btn_blotter_tpsl_save"), FrameText(Trade::Tr(lang, S("保存"), S("SAVE"))),
                                                          UI::Button::Options{}.Small().Primary().KeyboardFocusable(false));
                                    if (saveRes.MousePressed(::Input::PointerButton::Left)) UI::ClearKeyboardFocus();
                                    if (saveRes.Activated())
                                    {
                                        pendingSaveTpSlPosId = p.Id;
                                        pendingSaveInvalid = (tpBad || slBad);
                                        pendingSaveLong = isLong;
                                    }

                                    if (UI::Button::Build(S("btn_blotter_tpsl_clear"), FrameText(Trade::Tr(lang, S("清除"), S("CLEAR"))),
                                                          UI::Button::Options{}.Small().Secondary().KeyboardFocusable(false))
                                            .Activated())
                                    {
                                        pendingClearTpSlPosId = p.Id;
                                    }

                                    if (UI::Button::Build(S("btn_blotter_tpsl_cancel"), FrameText(Trade::Tr(lang, S("取消"), S("CANCEL"))),
                                                          UI::Button::Options{}.Small().Ghost().KeyboardFocusable(false))
                                            .Activated())
                                    {
                                        state->EditingTpSlPosId = 0;
                                    }
                                }
                                UI::EndContainer();
                            }

                            if (state->EditingMarginPosId == p.Id && p.Type == Trade::InstType::Swap)
                            {
                                const f64 maxAdd = ledger.CashUsdt > 0.0 ? ledger.CashUsdt : 0.0;
                                const f64 maxSub = Trade::ComputeMaxRemovablePositionMargin(&state->Engine, p.Id);
                                const f64 capAmt = state->BlotterMarginIsReduce ? maxSub : maxAdd;
                                UI::BeginContainer(S("pos_margin_editor"), UI::ElementOptions{}
                                                                               .Width(UI::SizeFill())
                                                                               .Padding(UI::Padding(5, 10))
                                                                               .Row()
                                                                               .FlexWrap(true)
                                                                               .AlignItems(UI::AlignItems::Center)
                                                                               .Gap(6, 4)
                                                                               .BackgroundColor(Obsidian::PanelBg())
                                                                               .Border(UI::Border(1, 1, 1, 2))
                                                                               .BorderColor(Obsidian::AccentBorder()));
                                {
                                    if (BuildToolbarPill(S("btn_margin_mode_add"), Trade::Tr(lang, S("+追加"), S("+ADD")),
                                                         !state->BlotterMarginIsReduce, true, 20, 6, 9))
                                        state->BlotterMarginIsReduce = false;
                                    if (BuildToolbarPill(S("btn_margin_mode_sub"), Trade::Tr(lang, S("-提取"), S("-SUB")),
                                                         state->BlotterMarginIsReduce, true, 20, 6, 9))
                                        state->BlotterMarginIsReduce = true;
                                    const UI::NumberField::Result mr = UI::NumberField::Build(
                                        S("blotter_margin_field"), state->BlotterMarginField, state->BlotterMarginDeltaDraft,
                                        UI::NumberField::Options{}.Small().Min(0.0).Step(50.0).Decimals(2).Width(UI::SizePixels(110)));
                                    if (mr.Changed) state->BlotterMarginDeltaDraft = mr.Value >= 0.0 ? mr.Value : 0.0;
                                    if (BuildToolbarPill(S("btn_margin_pct_10"), S("10%"), false, true, 20, 5, 9))
                                    {
                                        state->BlotterMarginDeltaDraft = floor(capAmt * 0.10 * 100.0) / 100.0;
                                        ResetNumberFieldState(state->BlotterMarginField);
                                    }
                                    if (BuildToolbarPill(S("btn_margin_pct_25"), S("25%"), false, true, 20, 5, 9))
                                    {
                                        state->BlotterMarginDeltaDraft = floor(capAmt * 0.25 * 100.0) / 100.0;
                                        ResetNumberFieldState(state->BlotterMarginField);
                                    }
                                    if (BuildToolbarPill(S("btn_margin_pct_max"), S("MAX"), false, true, 20, 5, 9))
                                    {
                                        state->BlotterMarginDeltaDraft = floor(capAmt * 100.0) / 100.0;
                                        ResetNumberFieldState(state->BlotterMarginField);
                                    }
                                    SChar capLbl[48];
                                    SStr_Format(capLbl, Trade::IsZh(lang) ? S("上限 %.2fU") : S("MAX %.2fU"), capAmt);
                                    UI::Text(S("cap"), FrameText(capLbl),
                                             UI::TextOptions{}
                                                 .FontSize(Obsidian::HasCjk(capLbl) ? 11 : 10)
                                                 .TabularNums(true)
                                                 .FontFamily(Obsidian::FontForText(capLbl, true))
                                                 .FontColor(Obsidian::SteelText()));
                                    if (UI::Button::Build(S("btn_blotter_margin_save"), FrameText(Trade::Tr(lang, S("应用"), S("APPLY"))),
                                                          UI::Button::Options{}.Small().Primary().KeyboardFocusable(false))
                                            .Activated())
                                    {
                                        pendingSaveMarginPosId = p.Id;
                                        pendingSaveMarginDelta =
                                            state->BlotterMarginIsReduce ? -state->BlotterMarginDeltaDraft : state->BlotterMarginDeltaDraft;
                                    }
                                    if (UI::Button::Build(S("btn_blotter_margin_cancel"),
                                                          FrameText(Trade::Tr(lang, S("取消"), S("CANCEL"))),
                                                          UI::Button::Options{}.Small().Ghost().KeyboardFocusable(false))
                                            .Activated())
                                    {
                                        state->EditingMarginPosId = 0;
                                    }
                                }
                                UI::EndContainer();
                            }
                        }

                        if (pendingSaveMarginPosId != 0)
                        {
                            if (isDeckSat)
                            {
                                Trade::Satellite::SatelliteDeckCmd cmd = {};
                                cmd.Kind = Trade::Satellite::SatelliteCmdKind::AdjustPositionMargin;
                                cmd.U64Arg = pendingSaveMarginPosId;
                                cmd.F64Arg1 = pendingSaveMarginDelta;
                                Trade::Satellite::PushClientDeckCommand(cmd);
                                state->EditingMarginPosId = 0;
                            }
                            else if (Trade::AdjustIsolatedPositionMargin(&state->Engine, pendingSaveMarginPosId, pendingSaveMarginDelta))
                            {
                                state->EditingMarginPosId = 0;
                            }
                        }

                        if (pendingSaveTpSlPosId != 0)
                        {
                            if (pendingSaveInvalid)
                            {
                                const SChar* msg = pendingSaveLong ? Trade::Tr(lang, S("多仓止盈需高于标记价，止损需低于标记价"),
                                                                               S("LONG: TP must be > mark, SL < mark"))
                                                                   : Trade::Tr(lang, S("空仓止盈需低于标记价，止损需高于标记价"),
                                                                               S("SHORT: TP must be < mark, SL > mark"));
                                UI::Toast::Clear(state->Toasts);
                                UI::Toast::Show(state->Toasts, {.Title = FrameText(Trade::Tr(lang, S("止盈止损无效"), S("INVALID TP/SL"))),
                                                                .Message = FrameText(msg),
                                                                .Kind = UI::Toast::Kind::Warning,
                                                                .DurationMs = 2200});
                            }
                            else if (isDeckSat)
                            {
                                Trade::Satellite::SatelliteDeckCmd cmd = {};
                                cmd.Kind = Trade::Satellite::SatelliteCmdKind::UpdatePositionTpSl;
                                cmd.U64Arg = pendingSaveTpSlPosId;
                                cmd.U32Arg = (u32)state->BlotterTpSlBasisDraft;
                                cmd.F64Arg1 = state->BlotterTpDraft;
                                cmd.F64Arg2 = state->BlotterSlDraft;
                                Trade::Satellite::PushClientDeckCommand(cmd);
                                state->EditingTpSlPosId = 0;
                            }
                            else if (Trade::UpdatePositionTpSl(&state->Engine, pendingSaveTpSlPosId, state->BlotterTpDraft,
                                                               state->BlotterSlDraft, state->BlotterTpSlBasisDraft))
                            {
                                state->EditingTpSlPosId = 0;
                            }
                        }
                        if (pendingClearTpSlPosId != 0)
                        {
                            if (isDeckSat)
                            {
                                Trade::Satellite::SatelliteDeckCmd cmd = {};
                                cmd.Kind = Trade::Satellite::SatelliteCmdKind::UpdatePositionTpSl;
                                cmd.U64Arg = pendingClearTpSlPosId;
                                Trade::Satellite::PushClientDeckCommand(cmd);
                            }
                            else
                            {
                                Trade::UpdatePositionTpSl(&state->Engine, pendingClearTpSlPosId, 0.0, 0.0);
                            }
                            state->EditingTpSlPosId = 0;
                        }
                        if (pendingHalfClosePosId != 0)
                        {
                            if (isDeckSat)
                            {
                                Trade::Satellite::SatelliteDeckCmd cmd = {};
                                cmd.Kind = Trade::Satellite::SatelliteCmdKind::ClosePositionPartial;
                                cmd.U64Arg = pendingHalfClosePosId;
                                cmd.F64Arg1 = 0.5;
                                Trade::Satellite::PushClientDeckCommand(cmd);
                            }
                            else
                                Trade::CloseSimPositionPartial(&state->Engine, pendingHalfClosePosId, 0.5, nowSec);
                        }
                        if (pendingClosePosId != 0)
                        {
                            if (isDeckSat)
                            {
                                Trade::Satellite::SatelliteDeckCmd cmd = {};
                                cmd.Kind = Trade::Satellite::SatelliteCmdKind::ClosePositionMarket;
                                cmd.U64Arg = pendingClosePosId;
                                Trade::Satellite::PushClientDeckCommand(cmd);
                            }
                            else
                                Trade::CloseSimPositionMarket(&state->Engine, pendingClosePosId, nowSec);
                        }
                        if (pendingFocusPosInst >= 0)
                        {
                            if (isDeckSat)
                            {
                                Trade::Satellite::SatelliteDeckCmd cmd = {};
                                cmd.Kind = Trade::Satellite::SatelliteCmdKind::SelectInstrument;
                                cmd.U32Arg = (u32)pendingFocusPosInst;
                                Trade::Satellite::PushClientDeckCommand(cmd);
                            }
                            else
                                SelectInstrumentByIndex(state, (u32)pendingFocusPosInst);
                        }
                    }
                    else if (state->BlotterTab == 1)
                    {
                        BuildBlotterOrdersTab(state);
                    }
                    else if (state->BlotterTab == 2)
                    {
                        BuildBlotterFillsTab(state);
                    }
                    else
                    {
                        BuildBlotterAnalyticsTab(state);
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
