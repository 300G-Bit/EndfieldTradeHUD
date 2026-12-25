#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/obsidian_theme.h"

namespace Trade::Panels
{
    void OpenCommandPalette(AppState* state)
    {
        if (!state) return;
        state->CmdPaletteOpen = true;
        state->CmdPaletteSelected = 0;
        state->CmdPaletteQueryRev = UINT64_MAX;
        state->CmdPaletteCacheValid = false;
        DismissConfirmBand(state);
        if (state->CmdPaletteInput)
        {
            UI::TextInput::Clear(state->CmdPaletteInput);
            UI::TextInput::RequestFocus(state->CmdPaletteInput, true);
        }
        if (state->CmdPaletteListView)
        {
            UI::ListView::SetCursorKey(state->CmdPaletteListView, 1);
            UI::ListView::RevealKey(state->CmdPaletteListView, 1);
        }
    }

    void CloseCommandPalette(AppState* state)
    {
        if (!state) return;
        state->CmdPaletteOpen = false;
        if (state->CmdPaletteScopeId.IsValid())
        {
            UI::PopFocusScope(state->CmdPaletteScopeId);
            state->CmdPaletteScopeId = {};
        }
        if (state->CmdPaletteInput) UI::TextInput::Clear(state->CmdPaletteInput);
        UI::ClearKeyboardFocus();
    }

    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        enum class CmdActionId : u8
        {
            Timeframe1m = 0,
            Timeframe5m = 1,
            Timeframe15m = 2,
            Timeframe1H = 3,
            Timeframe4H = 4,
            Timeframe1D = 5,
            ToggleTheme = 6,
            ToggleLang = 7,
            SwitchSim = 8,
            SwitchLive = 9,
            ToggleExpandChart = 10,
            ToggleRuler = 11,
            ToggleFillMarkers = 12,
            ToggleOrderRail = 13,
            DockAllIndicators = 14,
            ToggleSubObv = 15,
            ToggleSubCci = 16,
            ToggleSubWr = 17,
            ToggleSubCvd = 18,
            ToggleSubRoc = 19,
            ToggleSettings = 20,
            Count = 21
        };

        struct QuickActionDef
        {
            CmdActionId Action;
            const SChar* SemanticId;
            const SChar* TitleZh;
            const SChar* TitleEn;
            const SChar* TagZh;
            const SChar* TagEn;
            const SChar* Keywords;
        };

        constexpr QuickActionDef c_quickActions[(u32)CmdActionId::Count] = {
            {CmdActionId::Timeframe1m, S("cmd_act_tf_1m"), S("切换 K 线周期 · 1m"), S("Switch Timeframe · 1m"), S("快捷键 1"), S("KEY 1"),
             S("1m timeframe bar 周期 一分钟")},
            {CmdActionId::Timeframe5m, S("cmd_act_tf_5m"), S("切换 K 线周期 · 5m"), S("Switch Timeframe · 5m"), S("快捷键 2"), S("KEY 2"),
             S("5m timeframe bar 周期 五分钟")},
            {CmdActionId::Timeframe15m, S("cmd_act_tf_15m"), S("切换 K 线周期 · 15m"), S("Switch Timeframe · 15m"), S("快捷键 3"),
             S("KEY 3"), S("15m timeframe bar 周期 十五分钟")},
            {CmdActionId::Timeframe1H, S("cmd_act_tf_1h"), S("切换 K 线周期 · 1H"), S("Switch Timeframe · 1H"), S("快捷键 4"), S("KEY 4"),
             S("1h hour timeframe bar 周期 一小时")},
            {CmdActionId::Timeframe4H, S("cmd_act_tf_4h"), S("切换 K 线周期 · 4H"), S("Switch Timeframe · 4H"), S("快捷键 5"), S("KEY 5"),
             S("4h hour timeframe bar 周期 四小时")},
            {CmdActionId::Timeframe1D, S("cmd_act_tf_1d"), S("切换 K 线周期 · 1D"), S("Switch Timeframe · 1D"), S("快捷键 6"), S("KEY 6"),
             S("1d day daily timeframe bar 周期 日线")},
            {CmdActionId::ToggleTheme, S("cmd_act_theme"), S("切换视觉主题 · 墨黑 / 纸白"), S("Switch Visual Theme · Ink / Paper"),
             S("外观"), S("THEME"), S("theme dark light ink paper 主题 墨黑 纸白 深色 浅色")},
            {CmdActionId::ToggleLang, S("cmd_act_lang"), S("切换界面语言 · 中文 / English"), S("Switch Language · 中文 / English"),
             S("语言"), S("LANG"), S("lang language zh en chinese english 语言 中文 英文")},
            {CmdActionId::SwitchSim, S("cmd_act_sim"), S("切换至模拟盘交易模式"), S("Switch Mode · Paper Simulation"), S("模拟盘"),
             S("SIM"), S("sim paper mode 模拟 模拟盘")},
            {CmdActionId::SwitchLive, S("cmd_act_live"), S("切换至 OKX 实盘只读模式"), S("Switch Mode · OKX Live Read-Only"), S("只读"),
             S("LIVE RO"), S("live okx readonly account 实盘 只读")},
            {CmdActionId::ToggleExpandChart, S("cmd_act_expand"), S("扩大 / 还原主图表视口"), S("Toggle Expanded Chart Stage"), S("视口"),
             S("VIEW"), S("expand maximize restore chart 扩大 还原 全屏 图表")},
            {CmdActionId::ToggleRuler, S("cmd_act_ruler"), S("开启 / 关闭图上测距尺"), S("Toggle Tactical Price & Time Ruler"),
             S("快捷键 R"), S("KEY R"), S("ruler measure distance range 测距 测距尺 测量")},
            {CmdActionId::ToggleFillMarkers, S("cmd_act_fills"), S("显示 / 隐藏图上历史成交标记"), S("Toggle Chart Trade Fill Markers"),
             S("成交点"), S("FILLS"), S("fills markers history execution 成交点 成交标记")},
            {CmdActionId::ToggleOrderRail, S("cmd_act_order_rail"), S("显示 / 隐藏右侧下单栏"), S("Toggle Right Order Ticket Rail"),
             S("侧栏"), S("RAIL"), S("order rail ticket sidebar 侧栏 下单 面板")},
            {CmdActionId::DockAllIndicators, S("cmd_act_dock_all"), S("全部独立指标窗口归位主图"), S("Dock All Detached Indicator Windows"),
             S("多窗口"), S("DOCK"), S("dock redock window indicator 归位 独立窗口 指标")},
            {CmdActionId::ToggleSubObv, S("cmd_act_sub_obv"), S("切换副图指标 · OBV 能量潮"), S("Toggle Sub-Chart · OBV"), S("副图"),
             S("SUB"), S("obv sub indicator 能量潮 副图")},
            {CmdActionId::ToggleSubCci, S("cmd_act_sub_cci"), S("切换副图指标 · CCI 顺势指标"), S("Toggle Sub-Chart · CCI(20)"), S("副图"),
             S("SUB"), S("cci sub indicator 顺势 副图")},
            {CmdActionId::ToggleSubWr, S("cmd_act_sub_wr"), S("切换副图指标 · WR 威廉指标"), S("Toggle Sub-Chart · Williams %R(14)"),
             S("副图"), S("SUB"), S("wr williams sub indicator 威廉 副图")},
            {CmdActionId::ToggleSubCvd, S("cmd_act_sub_cvd"), S("切换副图指标 · CVD 累计成交差"), S("Toggle Sub-Chart · CVD"), S("副图"),
             S("SUB"), S("cvd delta volume sub indicator 累计成交差 副图")},
            {CmdActionId::ToggleSubRoc, S("cmd_act_sub_roc"), S("切换副图指标 · ROC 变动率"), S("Toggle Sub-Chart · ROC(12)"), S("副图"),
             S("SUB"), S("roc rate of change sub indicator 变动率 副图")},
            {CmdActionId::ToggleSettings, S("cmd_act_settings"), S("打开 / 返回系统设置页面"), S("Open / Close System Settings"), S("设置"),
             S("CONFIG"), S("settings preferences config api key 设置 配置")},
        };

        enum class PaletteEntryKind : u8
        {
            QuickAction = 0,
            WatchlistSymbol = 1,
            CatalogSymbol = 2
        };

        using PaletteEntry = CmdPaletteEntry;

        u64 ComputePaletteWatchHash(const Trade::EngineState& eng)
        {
            u64 h = 14695981039346656037ull;
            for (u32 i = 0; i < eng.InstrumentCount; i++)
            {
                const Trade::InstrumentSpec& s = eng.Instruments[i];
                const u64 flags = (s.InWatchlist ? 1ull : 0ull) | (s.IsFavorite ? 2ull : 0ull);
                h = (h ^ flags) * 1099511628211ull;
                for (u32 k = 0; s.InstId[k] != u'\0' && k < 24; k++)
                    h = (h ^ (u64)s.InstId[k]) * 1099511628211ull;
            }
            if (eng.CatalogCount > 0)
            {
                const SChar* firstId = eng.Catalog[0].InstId;
                const SChar* lastId = eng.Catalog[eng.CatalogCount - 1].InstId;
                for (u32 k = 0; firstId[k] != u'\0' && k < 16; k++)
                    h = (h ^ (u64)firstId[k]) * 1099511628211ull;
                for (u32 k = 0; lastId[k] != u'\0' && k < 16; k++)
                    h = (h ^ (u64)lastId[k]) * 1099511628211ull;
            }
            return h;
        }

        bool MatchesQuickAction(const QuickActionDef& def, const SChar* q)
        {
            if (!q || q[0] == u'\0') return true;
            return ContainsSubstringIgnoreCase(def.TitleZh, q) || ContainsSubstringIgnoreCase(def.TitleEn, q) ||
                   ContainsSubstringIgnoreCase(def.Keywords, q);
        }

        void ExitSettingsViewIfOpen(AppState* state)
        {
            if (!state->SettingsOpen) return;
            state->SettingsOpen = false;
            ClearApiCredentialInputs(state);
        }

        u32 BuildPaletteEntries(const AppState* state, const SChar* rawQuery, bool* outActionOnly, SChar* outCleanQuery, u32 cleanCap,
                                PaletteEntry* outEntries, u32 maxEntries)
        {
            SChar trimmed[128];
            const u32 tLen = TrimSearchQuery(rawQuery, trimmed, 128);
            const bool actionOnly = (tLen > 0 && trimmed[0] == u'>');
            if (outActionOnly) *outActionOnly = actionOnly;
            const u32 qLen = TrimSearchQuery(actionOnly ? (trimmed + 1) : trimmed, outCleanQuery, cleanCap);
            const bool qHasCjk = TextHasNonAscii(outCleanQuery);

            u32 count = 0;
            if (actionOnly)
            {
                for (u32 a = 0; a < (u32)CmdActionId::Count && count < maxEntries; a++)
                {
                    if (MatchesQuickAction(c_quickActions[a], outCleanQuery))
                        outEntries[count++] = {(u8)PaletteEntryKind::QuickAction, 0, (u16)a};
                }
                return count;
            }

            const Trade::EngineState& eng = state->Engine;
            const u32 instCount = eng.InstrumentCount;
            const u32 catCount = eng.CatalogCount < Trade::MaxCatalogItems ? eng.CatalogCount : Trade::MaxCatalogItems;

            if (qLen == 0)
            {
                for (u32 pass = 0; pass < 2; pass++)
                {
                    const bool wantFav = (pass == 0);
                    for (u32 i = 0; i < instCount && count < maxEntries; i++)
                    {
                        const Trade::InstrumentSpec& s = eng.Instruments[i];
                        if (s.InWatchlist && s.IsFavorite == wantFav)
                            outEntries[count++] = {(u8)PaletteEntryKind::WatchlistSymbol, 0, (u16)i};
                    }
                }
                for (u32 a = 0; a < (u32)CmdActionId::Count && count < maxEntries; a++)
                    outEntries[count++] = {(u8)PaletteEntryKind::QuickAction, 0, (u16)a};
                for (u32 c = 0; c < catCount && count < maxEntries; c++)
                {
                    const i32 ex = Trade::FindInstrumentIndex(&eng, eng.Catalog[c].InstId);
                    if (ex >= 0 && eng.Instruments[(u32)ex].InWatchlist) continue;
                    outEntries[count++] = {(u8)PaletteEntryKind::CatalogSymbol, 1, (u16)c};
                }
                return count;
            }

            i8 watchRanks[Trade::MaxInstruments];
            for (u32 i = 0; i < instCount; i++)
            {
                const Trade::InstrumentSpec& s = eng.Instruments[i];
                watchRanks[i] =
                    s.InWatchlist ? (i8)RankCatalogSymbolMatch(s.InstId, s.BaseCcy, s.Category, outCleanQuery, qLen, qHasCjk) : (i8)-1;
            }

            i8 catRanks[Trade::MaxCatalogItems];
            for (u32 c = 0; c < catCount; c++)
            {
                const Trade::CatalogInstrument& cat = eng.Catalog[c];
                const i32 ex = Trade::FindInstrumentIndex(&eng, cat.InstId);
                catRanks[c] = (ex >= 0 && eng.Instruments[(u32)ex].InWatchlist)
                                  ? (i8)-1
                                  : (i8)RankCatalogSymbolMatch(cat.InstId, cat.BaseCcy, cat.Category, outCleanQuery, qLen, qHasCjk);
            }

            for (i32 tier = 0; tier <= 2; tier++)
            {
                for (u32 i = 0; i < instCount && count < maxEntries; i++)
                    if (watchRanks[i] == (i8)tier) outEntries[count++] = {(u8)PaletteEntryKind::WatchlistSymbol, (u8)tier, (u16)i};
                for (u32 c = 0; c < catCount && count < maxEntries; c++)
                    if (catRanks[c] == (i8)tier) outEntries[count++] = {(u8)PaletteEntryKind::CatalogSymbol, (u8)tier, (u16)c};
            }
            for (u32 a = 0; a < (u32)CmdActionId::Count && count < maxEntries; a++)
            {
                if (MatchesQuickAction(c_quickActions[a], outCleanQuery))
                    outEntries[count++] = {(u8)PaletteEntryKind::QuickAction, 2, (u16)a};
            }
            for (u32 i = 0; i < instCount && count < maxEntries; i++)
                if (watchRanks[i] == 3) outEntries[count++] = {(u8)PaletteEntryKind::WatchlistSymbol, 3, (u16)i};
            for (u32 c = 0; c < catCount && count < maxEntries; c++)
                if (catRanks[c] == 3) outEntries[count++] = {(u8)PaletteEntryKind::CatalogSymbol, 3, (u16)c};
            return count;
        }

        void EnsurePaletteEntriesCached(AppState* state, const SChar* rawQuery)
        {
            const SChar* safeQuery = rawQuery ? rawQuery : S("");
            const Trade::EngineState& eng = state->Engine;
            const u32 catCount = eng.CatalogCount < Trade::MaxCatalogItems ? eng.CatalogCount : Trade::MaxCatalogItems;
            const u64 watchHash = ComputePaletteWatchHash(eng);

            if (state->CmdPaletteCacheValid && SStr_Compare(state->CachedCmdPaletteQuery, safeQuery) == 0 &&
                state->CachedCmdPaletteCatalogCount == catCount && state->CachedCmdPaletteInstCount == eng.InstrumentCount &&
                state->CachedCmdPaletteMode == eng.Mode && state->CachedCmdPaletteSelectedInst == eng.SelectedInstrument &&
                state->CachedCmdPaletteWatchHash == watchHash)
            {
                return;
            }

            SStr_Copy(state->CachedCmdPaletteQuery, 128, safeQuery);
            state->CachedCmdPaletteCatalogCount = catCount;
            state->CachedCmdPaletteInstCount = eng.InstrumentCount;
            state->CachedCmdPaletteMode = eng.Mode;
            state->CachedCmdPaletteSelectedInst = eng.SelectedInstrument;
            state->CachedCmdPaletteWatchHash = watchHash;
            state->CachedCmdPaletteCount =
                BuildPaletteEntries(state, safeQuery, &state->CachedCmdPaletteActionOnly, state->CachedCmdPaletteCleanQuery, 128,
                                    state->CachedCmdPaletteEntries, MaxCmdPaletteEntries);
            state->CmdPaletteCacheValid = true;
        }

        void ExecuteQuickAction(AppState* state, CmdActionId action)
        {
            if ((u32)action <= (u32)CmdActionId::Timeframe1D)
            {
                ExitSettingsViewIfOpen(state);
                SelectBarInterval(state, (u32)action);
                return;
            }

            switch (action)
            {
            case CmdActionId::ToggleTheme:
                UI::Settings::SetTheme(Obsidian::IsDark() ? UI::Theme::Light : UI::Theme::Dark);
                break;
            case CmdActionId::ToggleLang:
            {
                const bool nextZh = !Trade::IsZh(state->Engine.Language);
                Trade::SetLanguage(&state->Engine, nextZh ? Trade::UiLang::ZhCN : Trade::UiLang::EnUS);
                state->ChartView.UseChinese = nextZh;
                UI::RequestNextFrame(UI::FrameReason::Layout);
                break;
            }
            case CmdActionId::SwitchSim:
                ExitSettingsViewIfOpen(state);
                state->Engine.Mode = Trade::TradingMode::Sim;
                state->BlotterTab = 0;
                Trade::SaveEngineState(&state->Engine);
                break;
            case CmdActionId::SwitchLive:
                ExitSettingsViewIfOpen(state);
                state->Engine.Mode = Trade::TradingMode::Live;
                state->BlotterTab = 0;
                state->ChartPostOnly = false;
                state->ChartDraftWasActive = false;
                ResetChartOrderFields(state);
                Trade::Charts::DismissChartOrder(&state->ChartView);
                Trade::SaveEngineState(&state->Engine);
                break;
            case CmdActionId::ToggleExpandChart:
                ExitSettingsViewIfOpen(state);
                state->ChartView.ChartMaximized = !state->ChartView.ChartMaximized;
                break;
            case CmdActionId::ToggleRuler:
                ExitSettingsViewIfOpen(state);
                state->ChartView.RulerModeActive = !state->ChartView.RulerModeActive;
                break;
            case CmdActionId::ToggleFillMarkers:
                state->ChartView.ShowFillMarkers = !state->ChartView.ShowFillMarkers;
                state->Engine.Prefs.ShowFillMarkers = state->ChartView.ShowFillMarkers;
                Trade::SaveEngineState(&state->Engine);
                break;
            case CmdActionId::ToggleOrderRail:
                ExitSettingsViewIfOpen(state);
                state->Engine.Prefs.ShowRightOrderRail = !state->Engine.Prefs.ShowRightOrderRail;
                Trade::SaveEngineState(&state->Engine);
                break;
            case CmdActionId::DockAllIndicators:
                ExitSettingsViewIfOpen(state);
                DockAllDetachedWindows(state);
                break;
            case CmdActionId::ToggleSubObv:
                ExitSettingsViewIfOpen(state);
                ToggleSubIndicatorPill(state, (u8)Trade::SubIndicatorId::Obv);
                break;
            case CmdActionId::ToggleSubCci:
                ExitSettingsViewIfOpen(state);
                ToggleSubIndicatorPill(state, (u8)Trade::SubIndicatorId::Cci);
                break;
            case CmdActionId::ToggleSubWr:
                ExitSettingsViewIfOpen(state);
                ToggleSubIndicatorPill(state, (u8)Trade::SubIndicatorId::Wr);
                break;
            case CmdActionId::ToggleSubCvd:
                ExitSettingsViewIfOpen(state);
                ToggleSubIndicatorPill(state, (u8)Trade::SubIndicatorId::Cvd);
                break;
            case CmdActionId::ToggleSubRoc:
                ExitSettingsViewIfOpen(state);
                ToggleSubIndicatorPill(state, (u8)Trade::SubIndicatorId::Roc);
                break;
            case CmdActionId::ToggleSettings:
                state->SettingsOpen = !state->SettingsOpen;
                if (state->SettingsOpen)
                {
                    state->SimCapitalDraft = state->Engine.Prefs.SimInitialUsdt;
                    ResetNumberFieldState(state->SimCapitalField);
                }
                else
                    ClearApiCredentialInputs(state);
                break;
            default:
                break;
            }
        }

        void ExecutePaletteEntry(AppState* state, const PaletteEntry& entry)
        {
            const auto kind = (PaletteEntryKind)entry.Kind;
            if (kind == PaletteEntryKind::QuickAction && entry.Index < (u32)CmdActionId::Count)
            {
                ExecuteQuickAction(state, c_quickActions[entry.Index].Action);
            }
            else if (kind == PaletteEntryKind::WatchlistSymbol && entry.Index < state->Engine.InstrumentCount)
            {
                ExitSettingsViewIfOpen(state);
                SelectInstrumentByIndex(state, entry.Index);
            }
            else if (kind == PaletteEntryKind::CatalogSymbol && entry.Index < state->Engine.CatalogCount)
            {
                const i32 addedIdx = Trade::AddCatalogInstrumentToWatchlist(&state->Engine, entry.Index, true, true);
                if (addedIdx >= 0)
                {
                    ExitSettingsViewIfOpen(state);
                    state->CatalogCacheValid = false;
                    state->CmdPaletteCacheValid = false;
                    SelectInstrumentByIndex(state, (u32)addedIdx);
                }
            }
        }

        void RenderPaletteRowContent(const AppState* state, const PaletteEntry& e, bool isHighlighted, Trade::UiLang lang, bool isZh)
        {
            const auto kind = (PaletteEntryKind)e.Kind;
            if (kind == PaletteEntryKind::QuickAction && e.Index < (u32)CmdActionId::Count)
            {
                const QuickActionDef& act = c_quickActions[e.Index];
                const SChar* actTitle = isZh ? act.TitleZh : act.TitleEn;
                const SChar* actTag = isZh ? act.TagZh : act.TagEn;

                UI::Text(S("ttl"), FrameText(actTitle),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .FontWeight(isHighlighted ? Renderer::FontWeight::Medium : Renderer::FontWeight::Regular)
                             .FontFamily(Obsidian::FontForText(actTitle, false))
                             .FontColor(isHighlighted ? Obsidian::TitleText() : Obsidian::BodyText())
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));

                UI::BeginContainer(act.SemanticId, UI::ElementOptions{}
                                                       .FlexShrink(0)
                                                       .Padding(UI::Padding(2, 6))
                                                       .BackgroundColor(Obsidian::WellBg())
                                                       .Border(UI::Border(1))
                                                       .BorderColor(Obsidian::CyanBorder()));
                {
                    UI::Text(S("tag"), FrameText(actTag),
                             UI::TextOptions{}
                                 .FontSize(Obsidian::HasCjk(actTag) ? 11 : 10)
                                 .FontFamily(Obsidian::FontForText(actTag, true))
                                 .FontColor(Obsidian::CyanText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();
                return;
            }

            const bool fromWatch = (kind == PaletteEntryKind::WatchlistSymbol);
            const SChar* instId = fromWatch ? state->Engine.Instruments[e.Index].InstId : state->Engine.Catalog[e.Index].InstId;
            const Trade::InstType iType = fromWatch ? state->Engine.Instruments[e.Index].Type : state->Engine.Catalog[e.Index].Type;
            const Trade::InstCategory iCat =
                fromWatch ? state->Engine.Instruments[e.Index].Category : state->Engine.Catalog[e.Index].Category;
            const f64 lastPx = fromWatch ? state->Engine.Instruments[e.Index].LastPrice : state->Engine.Catalog[e.Index].LastPrice;
            const f64 tickSz = fromWatch ? state->Engine.Instruments[e.Index].TickSize : state->Engine.Catalog[e.Index].TickSize;

            SChar pxBuf[28], rhsMeta[64];
            Trade::FormatPrice(pxBuf, 28, lastPx, tickSz);
            const SChar* catTag = I18n::InstCategoryTag(lang, iCat);
            if (catTag[0])
                SStr_Format(rhsMeta, S("[%s]  %s  ·  %s"), catTag, I18n::InstPerpOrSpot(lang, iType), pxBuf);
            else
                SStr_Format(rhsMeta, S("%s  ·  %s"), I18n::InstPerpOrSpot(lang, iType), pxBuf);

            UI::BeginContainer(
                S("lhs"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(6));
            {
                UI::Text(S("id"), FrameText(instId),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .FontFamily(Obsidian::DisplayFontFamily())
                             .FontColor(Obsidian::TitleText())
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                if (fromWatch)
                {
                    const SChar* wTag = Trade::Tr(lang, S("自选"), S("WATCH"));
                    UI::Text(S("w"), FrameText(wTag),
                             UI::TextOptions{}
                                 .FlexShrink(0)
                                 .FontSize(isZh ? 11 : 10)
                                 .FontFamily(Obsidian::FontForText(wTag, true))
                                 .FontColor(Obsidian::AccentText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
            }
            UI::EndContainer();

            UI::Text(S("meta"), FrameText(rhsMeta),
                     UI::TextOptions{}
                         .FlexShrink(0)
                         .FontSize(10)
                         .TabularNums(true)
                         .FontFamily(Obsidian::FontForText(rhsMeta, true))
                         .FontColor(iCat == Trade::InstCategory::UsStock ? Obsidian::CyanText() : Obsidian::SteelText())
                         .TextWrap(UI::TextWrap::NoWrap));
        }
    } // namespace

    // =========================================================================
    // Global Ctrl+K / `/` Command & 2,048-Symbol Fuzzy/Alias Search Palette
    // =========================================================================
    void BuildCommandPaletteOverlay(AppState* state)
    {
        if (!state) return;
        if (!state->CmdPaletteOpen)
        {
            if (state->CmdPaletteScopeId.IsValid())
            {
                UI::PopFocusScope(state->CmdPaletteScopeId);
                state->CmdPaletteScopeId = {};
            }
            return;
        }
        if (UI::CancelPressed())
        {
            CloseCommandPalette(state);
            return;
        }

        const Trade::UiLang lang = state->Engine.Language;
        const bool isZh = Trade::IsZh(lang);
        const Size32 winSz = UI::GetWindowSize();
        const u16 boxW = (u16)(winSz.Width > 560 ? 520 : (winSz.Width > 280 ? (winSz.Width - 40) : 240));
        const u16 maxListH = (u16)(winSz.Height > 540 ? 342 : (winSz.Height > 380 ? (winSz.Height - 200) : 190));

        u32 entryCount = 0;
        bool actionOnlyMode = false;
        const PaletteEntry* entries = state->CachedCmdPaletteEntries;
        const SChar* cleanQuery = state->CachedCmdPaletteCleanQuery;
        bool closeRequested = false;
        i32 activatedEntryIdx = -1;
        bool directSymbolSubmitted = false;

        const f32 palT = Obsidian::Motion::SampleEntrance(0xC9A1E001ull, 1ull, 155.0f, false);
        UI::BeginFloatingLayer(UI::Layer::Modal);
        UI::BeginContainer(S("cmd_palette_scrim"), UI::ElementOptions{}
                                                       .Position(UI::Position::Absolute)
                                                       .Inset(UI::Inset(0))
                                                       .Width(UI::SizeFill())
                                                       .Height(UI::SizeFill())
                                                       .Column()
                                                       .JustifyContent(UI::JustifyContent::Start)
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .Padding(UI::Padding(54, 16, 16, 16))
                                                       .Hoverable()
                                                       .Clickable()
                                                       .SuppressInteractionOverlays()
                                                       .BackgroundColor(Obsidian::ModalScrim().ScaleAlpha(palT)));
        {
            UI::Element& boxEl = UI::BeginContainer(S("cmd_palette_box"), UI::ElementOptions{}
                                                                              .Width(UI::SizePixels(boxW))
                                                                              .Padding(UI::Padding(10))
                                                                              .Column()
                                                                              .Gap(7)
                                                                              .Hoverable()
                                                                              .Clickable()
                                                                              .FocusScope(true)
                                                                              .SuppressInteractionOverlays()
                                                                              .RenderBackground(Obsidian::RenderDarkChamferPanel));
            Obsidian::Motion::ApplySlideEntrance(boxEl, palT, -6.0f, 0.0f, 0.45f);
            state->CmdPaletteScopeId = boxEl.ID;
            UI::PushFocusScope(boxEl.ID, {.HoldsCancel = true});
            {
                if (state->CmdPaletteQueryRev == UINT64_MAX) UI::TextInput::RequestFocus(state->CmdPaletteInput, true);

                UI::BeginContainer(S("cp_hdr"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .Row()
                                                    .AlignItems(UI::AlignItems::Center)
                                                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                    .Gap(8));
                {
                    const SChar* hdrTxt = Trade::Tr(lang, S("00 // 全市场标的与快捷命令面板"), S("00 // SYMBOL & COMMAND PALETTE"));
                    UI::Text(S("ttl"), FrameText(hdrTxt),
                             UI::TextOptions{}
                                 .FlexShrink(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(isZh ? 11 : 10)
                                 .FontWeight(Renderer::FontWeight::Medium)
                                 .FontFamily(Obsidian::FontForText(hdrTxt, true))
                                 .FontColor(Obsidian::AccentText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                    if (BuildToolbarPill(S("btn_close_cmd_palette"), S("ESC"), false, false, 20, 6, 10)) closeRequested = true;
                }
                UI::EndContainer();

                const SChar* ph = Trade::Tr(lang, S("输入代号/中英别名 (如 BTC、英伟、黄金) 或 > 快捷命令..."),
                                            S("Search 2,048 symbols (BTC, Nvidia, Gold) or > commands..."));
                const UI::TextInput::Result sRes = UI::TextInput::Build(
                    S("cmd_palette_input"), state->CmdPaletteInput,
                    UI::TextInput::Options{}.Width(UI::SizeFill()).AutoFocus().LeadingIcon(Icons::Id::Search).Clearable().Placeholder(ph));
                if (sRes.Cancelled) closeRequested = true;

                const SString qStr = UI::TextInput::Text(state->CmdPaletteInput);
                const SChar* rawQuery = qStr.Data ? qStr.Data->Base : S("");
                EnsurePaletteEntriesCached(state, rawQuery);
                entryCount = state->CachedCmdPaletteCount;
                actionOnlyMode = state->CachedCmdPaletteActionOnly;
                cleanQuery = state->CachedCmdPaletteCleanQuery;

                bool revealCursorThisFrame = false;
                const u64 curRev = UI::TextInput::Revision(state->CmdPaletteInput);
                if (curRev != state->CmdPaletteQueryRev)
                {
                    state->CmdPaletteQueryRev = curRev;
                    state->CmdPaletteSelected = 0;
                    if (entryCount > 0)
                    {
                        UI::ListView::SetCursorKey(state->CmdPaletteListView, 1);
                        revealCursorThisFrame = true;
                    }
                }

                if (entryCount == 0)
                {
                    if (sRes.Submitted && !actionOnlyMode && cleanQuery[0] != u'\0') directSymbolSubmitted = true;
                    const SChar* emptyMsg = actionOnlyMode ? Trade::Tr(lang, S("未找到匹配的快捷命令"), S("No matching quick command"))
                                                           : Trade::Tr(lang, S("未找到匹配标的 — 按 Enter 可直接尝试添加该交易对"),
                                                                       S("No catalog match — press Enter to add symbol directly"));
                    UI::Text(S("cmd_palette_empty"), FrameText(emptyMsg),
                             UI::TextOptions{}
                                 .Width(UI::SizeFill())
                                 .Padding(UI::Padding(6, 4))
                                 .FontSize(11)
                                 .FontFamily(Obsidian::FontForText(emptyMsg, false))
                                 .FontColor(Obsidian::SteelText())
                                 .TextWrap(UI::TextWrap::Wrap));
                }
                else
                {
                    if (state->CmdPaletteSelected < 0 || (u32)state->CmdPaletteSelected >= entryCount)
                    {
                        state->CmdPaletteSelected = 0;
                    }
                    const i64 preCursor = UI::ListView::CursorIndex(state->CmdPaletteListView);
                    if (preCursor != (i64)state->CmdPaletteSelected)
                    {
                        UI::ListView::SetCursorKey(state->CmdPaletteListView, (u64)(state->CmdPaletteSelected + 1));
                    }

                    auto navKeys = SArray_Make<UI::KeyboardOp>(UI::GetArena());
                    UI::ConsumeKeys(sRes,
                                    [&](const UI::KeyboardOp& op)
                                    {
                                        if (op.Kind != UI::KeyboardOpKind::Navigate || op.Navigate.DeltaY == 0) return false;
                                        SArray_Push(&navKeys, op);
                                        return true;
                                    });

                    UI::ListView::Params lvParams = {};
                    lvParams.Rows = {.Rows = nullptr, .Count = (i64)entryCount, .UniformRowHeight = 38.0f};
                    lvParams.FilterKeyboard = {navKeys.Data, (u32)navKeys.Count};
                    lvParams.Submit = sRes.Submitted;
                    lvParams.RevealCursor = revealCursorThisFrame;

                    UI::ListView::Begin(S("cmd_palette_list"), state->CmdPaletteListView, lvParams,
                                        UI::ListView::Options{}
                                            .Width(UI::SizeFill())
                                            .Height(UI::SizeFit())
                                            .MaxHeight(UI::SizePixels(maxListH))
                                            .Padding(UI::Padding(0))
                                            .Border(UI::Border(0))
                                            .BackgroundColor(Color(0, 0, 0, 0))
                                            .KeyboardFocusable(false)
                                            .SuppressKeyboardFocusRing());
                    {
                        i64 cursorIdx = UI::ListView::CursorIndex(state->CmdPaletteListView);
                        if (cursorIdx < 0 || cursorIdx >= (i64)entryCount) cursorIdx = (i64)state->CmdPaletteSelected;
                        state->CmdPaletteSelected = (i32)cursorIdx;

                        const i64 visCount = UI::ListView::VisibleRowCount(state->CmdPaletteListView);
                        for (i64 bi = 0; bi < visCount; bi++)
                        {
                            const i64 ri = UI::ListView::VisibleRowIndex(state->CmdPaletteListView, bi);
                            if (ri < 0 || ri >= (i64)entryCount) continue;

                            const bool isHighlighted = (ri == cursorIdx);
                            SChar rowId[28];
                            SStr_Format(rowId, S("cmd_row_%u"), (u32)ri);

                            UI::ListView::BeginRow(state->CmdPaletteListView, ri,
                                                   UI::ElementOptions{}
                                                       .Padding(UI::Padding(1, 0))
                                                       .BackgroundColor(Color(0, 0, 0, 0))
                                                       .SuppressInteractionOverlays());
                            {
                                UI::BeginContainer(
                                    UI::CopyFrameText(rowId),
                                    UI::ElementOptions{}
                                        .Width(UI::SizeFill())
                                        .Height(UI::SizeFill())
                                        .Padding(UI::Padding(4, 10))
                                        .Row()
                                        .AlignItems(UI::AlignItems::Center)
                                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                                        .Gap(8)
                                        .BackgroundColor(isHighlighted ? Obsidian::WellBg() : Obsidian::PanelBg())
                                        .Border(UI::Border(1, 1, 1, isHighlighted ? 3 : 1))
                                        .BorderColor(isHighlighted ? Obsidian::AccentBorder() : Obsidian::SubtleRingColor()));
                                {
                                    RenderPaletteRowContent(state, entries[(u32)ri], isHighlighted, lang, isZh);
                                }
                                UI::EndContainer();
                            }
                            if (UI::ListView::EndRow(state->CmdPaletteListView).Activated()) activatedEntryIdx = (i32)ri;
                        }
                    }
                    const UI::ListView::Result lvRes = UI::ListView::End(state->CmdPaletteListView);
                    if (lvRes.Cancelled) closeRequested = true;
                    if (activatedEntryIdx < 0 && lvRes.ActivatedIndex >= 0 && lvRes.ActivatedIndex < (i64)entryCount)
                        activatedEntryIdx = (i32)lvRes.ActivatedIndex;
                    if (activatedEntryIdx < 0 && sRes.Submitted && entryCount > 0)
                    {
                        activatedEntryIdx =
                            (state->CmdPaletteSelected >= 0 && (u32)state->CmdPaletteSelected < entryCount) ? state->CmdPaletteSelected : 0;
                    }
                }
            }
            UI::EndContainer();
        }
        const UI::ElementResult scrimRes = UI::EndContainer();
        UI::EndFloatingLayer();

        if (!closeRequested && activatedEntryIdx < 0 && !directSymbolSubmitted && entryCount > 0)
        {
            for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
            {
                if (evt->Kind != UI::EventKind::Key || evt->KeyPhase != ::Input::KeyPhase::Press) continue;
                if (evt->Key == ::Input::Keys::ArrowDown)
                {
                    UI::ConsumeEvent(evt);
                    const i32 nextIdx = (state->CmdPaletteSelected + 1 < (i32)entryCount) ? (state->CmdPaletteSelected + 1) : 0;
                    state->CmdPaletteSelected = nextIdx;
                    UI::ListView::SetCursorKey(state->CmdPaletteListView, (u64)(nextIdx + 1));
                    UI::ListView::RevealKey(state->CmdPaletteListView, (u64)(nextIdx + 1));
                }
                else if (evt->Key == ::Input::Keys::ArrowUp)
                {
                    UI::ConsumeEvent(evt);
                    const i32 prevIdx = (state->CmdPaletteSelected > 0) ? (state->CmdPaletteSelected - 1) : ((i32)entryCount - 1);
                    state->CmdPaletteSelected = prevIdx;
                    UI::ListView::SetCursorKey(state->CmdPaletteListView, (u64)(prevIdx + 1));
                    UI::ListView::RevealKey(state->CmdPaletteListView, (u64)(prevIdx + 1));
                }
                else if (evt->Key == ::Input::Keys::Enter || evt->Key == ::Input::Key::FromCode(::Input::KeyCode::NumpadEnter))
                {
                    UI::ConsumeEvent(evt);
                    activatedEntryIdx =
                        (state->CmdPaletteSelected >= 0 && (u32)state->CmdPaletteSelected < entryCount) ? state->CmdPaletteSelected : 0;
                    break;
                }
            }
        }

        if (!closeRequested && activatedEntryIdx < 0 && !directSymbolSubmitted && scrimRes.Activated()) closeRequested = true;

        if (activatedEntryIdx >= 0 && (u32)activatedEntryIdx < entryCount)
        {
            const PaletteEntry chosen = entries[(u32)activatedEntryIdx];
            CloseCommandPalette(state);
            ExecutePaletteEntry(state, chosen);
        }
        else if (directSymbolSubmitted)
        {
            const i32 added = Trade::AddSymbolByIdToWatchlist(&state->Engine, cleanQuery, true, true);
            if (added >= 0)
            {
                ExitSettingsViewIfOpen(state);
                state->CatalogCacheValid = false;
                state->CmdPaletteCacheValid = false;
                CloseCommandPalette(state);
                SelectInstrumentByIndex(state, (u32)added);
            }
        }
        else if (closeRequested)
        {
            CloseCommandPalette(state);
        }
    }
} // namespace Trade::Panels
