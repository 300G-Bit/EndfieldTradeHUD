#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/obsidian_theme.h"
#include "ui/chart/chart_canvas.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        struct CadJunctionState
        {
            u64 SplitterId = 0;
            u64 BottomDeckId = 0;
            u32 DockedCount = 0;
            bool SplitterActive = false;
        };
        CadJunctionState g_cadJunction = {};

        struct StreamDotElement : UI::ElementResult
        {
            static constexpr const SChar* TypeName = S("streamDot");
            struct Data
            {
                Trade::StreamMode Mode = Trade::StreamMode::OfflineSim;
            };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        void RenderStreamStatusDot(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 cx = (f32)(r.Left + r.Right) * 0.5f;
            const f32 cy = (f32)(r.Top + r.Bottom) * 0.5f;
            const Trade::StreamMode mode = el->DataAs<StreamDotElement>().Mode;
            Color dotCol = Color(0x8E9591);
            if (mode == Trade::StreamMode::WebSocketLive)
                dotCol = Obsidian::Tokens::Green;
            else if (mode == Trade::StreamMode::RestPolling)
                dotCol = Obsidian::Tokens::Cyan;
            Renderer::FillEllipse(cx, cy, 3.1f, 3.1f, dotCol);
        }

        void RenderChartBezelTicksFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w < 9 || h < 4) return;
            for (i32 x = r.Left, idx = 0; x < r.Right; x += 9, idx++)
            {
                const bool major = (idx % 5 == 0);
                const i32 tickH = major ? (h < 9 ? h : 9) : (h < 5 ? h : 5);
                const Color col = major ? Color(255, 250, 0, 145) : Color(164, 172, 168, 92);
                Renderer::FillRect({x, r.Bottom - tickH, x + 1, r.Bottom}, col);
            }
        }

        void RenderBezelIconBtnBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 rawHot = el->State.SampleHotT();
            const f32 hot = rawHot < 0.0f ? 0.0f : (rawHot > 1.0f ? 1.0f : rawHot);
            if (hot <= 0.01f) return;
            Renderer::FillRect(r, Color::Lerp(Color(0, 0, 0, 0), Color(0x282D2B), hot));
            Renderer::DrawRect(r, Color(0x525A56), 1);
        }

        void BuildCmdSep(const SChar* id)
        {
            UI::MakeElement(id, UI::ElementOptions{}
                                    .FlexShrink(0)
                                    .Width(UI::SizePixels(1))
                                    .Height(UI::SizePixels(12))
                                    .Margin(UI::Margin(0, 1))
                                    .BackgroundColor(Obsidian::CadLineColor()));
        }

        void RenderDeckSplitterBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 midY = (r.Top + r.Bottom) / 2;
            const bool hot = el->State.SampleHotT() > 0.08f || g_cadJunction.SplitterActive;
            Renderer::FillRect(r, Obsidian::PanelBg());
            Renderer::FillRect({r.Left, midY, r.Right, midY + 1}, hot ? Obsidian::Tokens::Yellow : Obsidian::CadLineColor());
            if (hot)
            {
                const i32 midX = (r.Left + r.Right) / 2;
                Renderer::FillRect({midX - 18, midY - 1, midX + 18, midY + 2}, Obsidian::Tokens::Yellow);
                if (!Obsidian::IsDark())
                {
                    Renderer::DrawRect({midX - 19, midY - 2, midX + 19, midY + 3}, Obsidian::Tokens::NearBlack, 1);
                }
            }
        }

        // Renders 11x11px '+' Réseau CAD junction crosses on top of the 3-way horizontal/vertical CAD rail intersections
        void RenderCenterStageCadCrossesFg(UI::Element* el)
        {
            (void)el;
            if (g_cadJunction.SplitterId == 0 || g_cadJunction.BottomDeckId == 0 || g_cadJunction.DockedCount < 2u) return;
            const UI::Element* spEl = UI::GetElement(UI::ElementID(g_cadJunction.SplitterId));
            const UI::Element* deckEl = UI::GetElement(UI::ElementID(g_cadJunction.BottomDeckId));
            if (!spEl || !deckEl) return;

            const i32 midY = (spEl->Geometry.BorderRect.Top + spEl->Geometry.BorderRect.Bottom) / 2;
            const UI::Element* col1 = UI::FirstChildOf(deckEl);
            if (!col1) return;
            const i32 cutX1 = col1->Geometry.BorderRect.Right - 1;
            if (cutX1 > deckEl->Geometry.BorderRect.Left + 20 && cutX1 < deckEl->Geometry.BorderRect.Right - 20)
            {
                Obsidian::DrawReseauCross({cutX1, midY}, 5);
            }

            if (g_cadJunction.DockedCount < 3u) return;
            const UI::Element* col2 = UI::NextSiblingOf(col1);
            if (!col2) return;
            const i32 cutX2 = col2->Geometry.BorderRect.Right - 1;
            if (cutX2 > cutX1 + 20 && cutX2 < deckEl->Geometry.BorderRect.Right - 20)
            {
                Obsidian::DrawReseauCross({cutX2, midY}, 5);
            }
        }
    } // namespace

    // =========================================================================
    // Zero-Gap 1px CAD Manifold: 100% Full-Width Top Chart + Bottom 3-Module Deck
    // =========================================================================
    void BuildCenterStage(AppState* state)
    {
        RefreshTicketInitialPrice(state);
        UpdateDeckHeaderDrag(state);

        const Trade::UiLang lang = state->Engine.Language;
        const u32 instIdx = state->Engine.SelectedInstrument < state->Engine.InstrumentCount ? state->Engine.SelectedInstrument : 0;
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[instIdx];

        const bool watchDocked = !state->Engine.Prefs.IsDeckDetached(Trade::DeckModuleId::Watchlist);
        const bool blotterDocked = !state->Engine.Prefs.IsDeckDetached(Trade::DeckModuleId::Blotter);
        const bool bookDocked = !state->Engine.Prefs.IsDeckDetached(Trade::DeckModuleId::OrderBook);
        const u32 dockedCount = (u32)watchDocked + (u32)blotterDocked + (u32)bookDocked;
        const bool showBottomDeck = !state->ChartView.ChartMaximized && (dockedCount > 0u);

        state->ActiveStreamMode = state->Engine.MarketStreamMode;
        g_cadJunction.SplitterId = 0;
        g_cadJunction.BottomDeckId = 0;
        g_cadJunction.DockedCount = dockedCount;
        g_cadJunction.SplitterActive = state->DeckSplitterDragging;

        const Size32 winSz = UI::GetWindowSize();
        const i32 availW = winSz.Width - (state->Engine.Prefs.ShowRightOrderRail ? 268 : 0);
        const i32 fullCenterH =
            (winSz.Height - (i32)UI::AppBar::Height() - 26) > 365 ? (winSz.Height - (i32)UI::AppBar::Height() - 26) : 365;
        const i32 availDeckH = (fullCenterH - 5) > 360 ? (fullCenterH - 5) : 360;
        const f32 rawRatio = state->Engine.Prefs.ChartDeckRatio;
        const f32 clampedRatio = (std::isfinite(rawRatio) && rawRatio >= 0.42f && rawRatio <= 0.80f) ? rawRatio : 0.60f;
        const i32 minTopH = 220;
        const i32 maxTopH = (availDeckH - 224) > minTopH ? (availDeckH - 224) : minTopH;
        i32 topStageH = (i32)roundf((f32)availDeckH * clampedRatio);
        if (topStageH < minTopH) topStageH = minTopH;
        if (topStageH > maxTopH) topStageH = maxTopH;

        UI::BeginContainer(S("center_stage"), UI::ElementOptions{}
                                                  .FlexGrow(1)
                                                  .MinWidth(UI::SizePixels(0))
                                                  .Height(UI::SizeFill())
                                                  .Column()
                                                  .Gap(0)
                                                  .RenderForeground(RenderCenterStageCadCrossesFg));
        {
            // 1. UPPER STAGE — 100% Full-Width Tactical K-Line & 10-Indicator Stack (46px 2-Row Compact Header)
            UI::ElementOptions upperOpts = UI::ElementOptions{}
                                               .Width(UI::SizeFill())
                                               .MinHeight(UI::SizePixels(0))
                                               .Column()
                                               .Gap(0)
                                               .BackgroundColor(Obsidian::PanelBg());
            if (!showBottomDeck)
                upperOpts.FlexGrow(1);
            else
                upperOpts.Height(UI::SizePixels((u16)topStageH)).FlexShrink(0);

            UI::BeginContainer(S("upper_chart_stage"), upperOpts);
            {
                // Row 1 (24px): Integrated #181A19 Obsidian Bezel & Active Ticker / Momentum / Timeframe Bar
                UI::BeginContainer(S("sym_bar"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Height(UI::SizePixels(24))
                                                     .FlexShrink(0)
                                                     .Padding(UI::Padding(0, 6, 0, 8))
                                                     .Row()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                     .Gap(6)
                                                     .BackgroundColor(Obsidian::Tokens::ObsidianBezel)
                                                     .Border(UI::Border(0, 0, 1, 0))
                                                     .BorderColor(Obsidian::Tokens::NearBlack));
                {
                    UI::BeginContainer(
                        S("sym_lhs"),
                        UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(5));
                    {
                        UI::MakeElement(S("pip"), UI::ElementOptions{}
                                                      .FlexShrink(0)
                                                      .Width(UI::SizePixels(3))
                                                      .Height(UI::SizePixels(10))
                                                      .BackgroundColor(Obsidian::Tokens::Yellow));

                        SChar symDisplay[40];
                        bool scrambleAnimating = false;
                        const u64 scrambleStart = (state->ScrambleInstIdx == instIdx) ? state->ScrambleStartUs : 0ull;
                        Obsidian::FormatScrambleDecode(symDisplay, 40, spec.InstId, scrambleStart, UI::GetFrameTimeUs(),
                                                       &scrambleAnimating);
                        if (scrambleAnimating) UI::RequestNextFrame(UI::FrameReason::Animation);

                        UI::Text(S("sym_name"), FrameText(symDisplay),
                                 UI::TextOptions{}
                                     .FontSize(13)
                                     .Bold()
                                     .TabularNums(true)
                                     .FontFamily(Obsidian::DisplayFontFamily())
                                     .FontColor(Color(0xF0F2F0))
                                     .TextWrap(UI::TextWrap::NoWrap)
                                     .TextOverflow(Renderer::TextOverflow::Ellipsis));

                        const SChar* catTag = I18n::InstCategoryTag(lang, spec.Category);
                        if (catTag[0])
                        {
                            UI::BeginContainer(S("sym_cat_pill"), UI::ElementOptions{}
                                                                      .FlexShrink(0)
                                                                      .Padding(UI::Padding(1, 4))
                                                                      .BackgroundColor(Color(0x101211))
                                                                      .Border(UI::Border(1))
                                                                      .BorderColor(Obsidian::Tokens::Cyan.WithOpacity(0.58f)));
                            {
                                UI::Text(S("t"), FrameText(catTag),
                                         UI::TextOptions{}
                                             .FontSize(9)
                                             .Bold()
                                             .FontFamily(Obsidian::FontForText(catTag, true))
                                             .FontColor(Obsidian::Tokens::Cyan)
                                             .TextWrap(UI::TextWrap::NoWrap));
                            }
                            UI::EndContainer();
                        }

                        const SChar* instTag = I18n::InstPerpOrSpot(lang, spec.Type);
                        UI::BeginContainer(S("sym_type_pill"), UI::ElementOptions{}
                                                                   .FlexShrink(0)
                                                                   .Padding(UI::Padding(1, 4))
                                                                   .BackgroundColor(Color(0x101211))
                                                                   .Border(UI::Border(1))
                                                                   .BorderColor(Color(0x363C39)));
                        {
                            UI::Text(S("t"), FrameText(instTag),
                                     UI::TextOptions{}
                                         .FontSize(9)
                                         .Bold()
                                         .FontFamily(Obsidian::FontForText(instTag, true))
                                         .FontColor(Obsidian::Tokens::Yellow)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        UI::EndContainer();

                        const SChar* streamLbl = I18n::StreamModePill(lang, state->Engine.MarketStreamMode);
                        const Color streamInk =
                            state->Engine.MarketStreamMode == Trade::StreamMode::WebSocketLive
                                ? Obsidian::Tokens::Green
                                : (state->Engine.MarketStreamMode == Trade::StreamMode::RestPolling ? Obsidian::Tokens::Cyan
                                                                                                    : Color(0xB4B8B5));

                        UI::BeginContainer(S("stream_mode_pill"), UI::ElementOptions{}
                                                                      .FlexShrink(0)
                                                                      .Padding(UI::Padding(1, 5))
                                                                      .Row()
                                                                      .AlignItems(UI::AlignItems::Center)
                                                                      .Gap(4)
                                                                      .BackgroundColor(Color(0x101211))
                                                                      .Border(UI::Border(1))
                                                                      .BorderColor(Color(0x363C39)));
                        {
                            UI::Element& dotEl = UI::MakeElement<StreamDotElement>(S("dot"), UI::ElementOptions{}
                                                                                                 .Width(UI::SizePixels(7))
                                                                                                 .Height(UI::SizePixels(7))
                                                                                                 .RenderForeground(RenderStreamStatusDot));
                            dotEl.DataAs<StreamDotElement>().Mode = state->ActiveStreamMode;
                            UI::Text(S("lbl"), FrameText(streamLbl),
                                     UI::TextOptions{}
                                         .FontSize(9)
                                         .Bold()
                                         .FontFamily(Obsidian::FontForText(streamLbl, true))
                                         .FontColor(streamInk)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        UI::EndContainer();

                        SChar pxStr[32], chgStr[24];
                        Trade::FormatPrice(pxStr, 32, spec.LastPrice, spec.TickSize);
                        SStr_Format(chgStr, S("%s%.2f%%"), spec.Change24hPct >= 0.0 ? S("+") : S(""), spec.Change24hPct);
                        const Color bezelDeltaCol = spec.Change24hPct >= 0.0 ? Obsidian::Tokens::Green : Obsidian::Tokens::RedTextDark;

                        UI::Text(S("sym_px"), FrameText(pxStr),
                                 UI::TextOptions{}
                                     .FlexShrink(0)
                                     .FontSize(14)
                                     .Bold()
                                     .TabularNums(true)
                                     .FontFamily(Obsidian::MonoFontFamily())
                                     .FontColor(bezelDeltaCol)
                                     .TextWrap(UI::TextWrap::NoWrap));

                        UI::Text(S("sym_meta"), FrameText(chgStr),
                                 UI::TextOptions{}
                                     .FlexShrink(0)
                                     .FontSize(10)
                                     .Bold()
                                     .TabularNums(true)
                                     .FontFamily(Obsidian::MonoFontFamily())
                                     .FontColor(bezelDeltaCol)
                                     .TextWrap(UI::TextWrap::NoWrap));

                        const u64 nowUs = UI::GetFrameTimeUs();
                        if (!state->MomLatchInit || state->MomLatchInst != instIdx)
                        {
                            state->MomLatchInit = true;
                            state->MomLatchInst = instIdx;
                            state->MomPillVisible = false;
                            state->MomPillHoldUntilUs = 0;
                            state->MomPillBull = (spec.MomentumBps >= 0.0f && (spec.MomentumBps > 0.0f || spec.LastTickDir >= 0));
                        }

                        const f32 absMomBps = fabsf(spec.MomentumBps);
                        if (absMomBps >= 0.15f || spec.TradeRateTps >= 0.40f)
                        {
                            if (!state->MomPillVisible)
                            {
                                state->MomPillBull = (spec.MomentumBps >= 0.0f && (spec.MomentumBps > 0.0f || spec.LastTickDir >= 0));
                            }
                            state->MomPillVisible = true;
                            state->MomPillHoldUntilUs = nowUs + 800000ull;
                        }
                        else if (state->MomPillVisible && nowUs >= state->MomPillHoldUntilUs && absMomBps < 0.05f &&
                                 spec.TradeRateTps < 0.15f)
                        {
                            state->MomPillVisible = false;
                        }

                        if (spec.MomentumBps >= 0.06f)
                            state->MomPillBull = true;
                        else if (spec.MomentumBps <= -0.06f)
                            state->MomPillBull = false;

                        if (state->MomPillVisible)
                        {
                            const bool momUp = state->MomPillBull;
                            const Color momCol = momUp ? Obsidian::Tokens::Green : Obsidian::Tokens::RedTextDark;
                            const Color momBorder = momUp ? Color(140, 224, 60, 115) : Color(255, 122, 125, 120);
                            SChar momStr[40];
                            if (spec.TradeRateTps >= 100.0f)
                                SStr_Format(momStr, 40, S("%s %+.1fbps · %.0f/s"), momUp ? S("↑") : S("↓"), (double)spec.MomentumBps,
                                            (double)spec.TradeRateTps);
                            else
                                SStr_Format(momStr, 40, S("%s %+.1fbps · %.1f/s"), momUp ? S("↑") : S("↓"), (double)spec.MomentumBps,
                                            (double)spec.TradeRateTps);

                            UI::BeginContainer(S("sym_mom_pill"), UI::ElementOptions{}
                                                                      .FlexShrink(0)
                                                                      .MinWidth(UI::SizePixels(98))
                                                                      .Padding(UI::Padding(1, 5))
                                                                      .Row()
                                                                      .JustifyContent(UI::JustifyContent::Center)
                                                                      .AlignItems(UI::AlignItems::Center)
                                                                      .BackgroundColor(Color(0x101211))
                                                                      .Border(UI::Border(1))
                                                                      .BorderColor(momBorder));
                            {
                                UI::Text(S("t"), FrameText(momStr),
                                         UI::TextOptions{}
                                             .FontSize(9)
                                             .Bold()
                                             .TabularNums(true)
                                             .FontFamily(Obsidian::MonoFontFamily())
                                             .FontColor(momCol)
                                             .TextAlign(Renderer::TextAlign::Center)
                                             .TextWrap(UI::TextWrap::NoWrap));
                            }
                            UI::EndContainer();
                        }
                    }
                    UI::EndContainer();

                    UI::BeginContainer(S("sym_rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(5));
                    {
                        UI::BeginContainer(S("tf_row"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(2));
                        {
                            for (u32 b = 0; b < 6; b++)
                            {
                                SChar bid[16];
                                SStr_Format(bid, S("bar_%u"), b);
                                const bool sel = (state->Engine.SelectedBarIndex == b);
                                if (BuildBezelPill(UI::CopyFrameText(bid), Trade::BarIntervalName(b), sel, false, 18, 5, 10))
                                {
                                    state->Engine.SelectedBarIndex = b;
                                    Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
                                    Trade::SaveEngineState(&state->Engine);
                                }
                            }

                            UI::Button::Begin(S("btn_refresh_mkt"), UI::Button::Options{}
                                                                        .FlexShrink(0)
                                                                        .Width(UI::SizePixels(18))
                                                                        .Height(UI::SizePixels(18))
                                                                        .Padding(UI::Padding(0))
                                                                        .Border(UI::Border(0))
                                                                        .BackgroundColor(Color(0, 0, 0, 0))
                                                                        .JustifyContent(UI::JustifyContent::Center)
                                                                        .AlignItems(UI::AlignItems::Center)
                                                                        .KeyboardFocusable(false)
                                                                        .SuppressInteractionOverlays()
                                                                        .RenderBackground(RenderBezelIconBtnBg));
                            {
                                UI::Icon(S("ico"), Icons::Id::Refresh, UI::IconOptions{}.FontSize(11).FontColor(Color(0xD0D5D2)));
                            }
                            if (UI::Button::End().Activated())
                            {
                                Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
                            }
                        }
                        UI::EndContainer();

                        if (availW >= 920)
                        {
                            UI::MakeElement(S("ticks"), UI::ElementOptions{}
                                                            .FlexShrink(0)
                                                            .Width(UI::SizePixels(36))
                                                            .Height(UI::SizePixels(10))
                                                            .RenderForeground(RenderChartBezelTicksFg));
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                // Row 2 (22px): Unified Single-Line Flush CAD Command Strip (Modes | Overlays | 10 Sub-Indicators | Tactical | Viewport)
                UI::BeginContainer(S("chart_toolbar"), UI::ElementOptions{}
                                                           .Width(UI::SizeFill())
                                                           .MinHeight(UI::SizePixels(22))
                                                           .FlexShrink(0)
                                                           .Padding(UI::Padding(1, 6, 2, 6))
                                                           .Row()
                                                           .AlignItems(UI::AlignItems::Center)
                                                           .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                           .Gap(4)
                                                           .BackgroundColor(Obsidian::WellBg())
                                                           .Border(UI::Border(0, 0, 1, 0))
                                                           .BorderColor(Obsidian::CadLineColor()));
                {
                    UI::BeginContainer(S("ct_lhs"), UI::ElementOptions{}
                                                        .FlexShrink(1)
                                                        .MinWidth(UI::SizePixels(0))
                                                        .Row()
                                                        .FlexWrap(true)
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .Gap(2, 2));
                    {
                        for (u32 m = 0; m < (u32)Trade::Charts::ChartMode::Count; m++)
                        {
                            SChar mid[16];
                            SStr_Format(mid, S("mode_%u"), m);
                            const auto modeVal = (Trade::Charts::ChartMode)m;
                            const bool activeMode = (state->ChartView.Mode == modeVal);
                            if (BuildToolbarPill(UI::CopyFrameText(mid), I18n::ChartModeName(lang, m), activeMode, false, 18, 5, 10))
                            {
                                state->ChartView.Mode = modeVal;
                                state->Engine.Prefs.PrimaryChartMode = (u8)modeVal;
                                Trade::SaveEngineState(&state->Engine);
                            }
                        }

                        BuildCmdSep(S("tb_sep_1"));

                        if (BuildToolbarPill(S("btn_toggle_ema"), I18n::ChartOverlayEma(lang), state->ChartView.ShowEma, true, 18, 5, 10))
                        {
                            state->ChartView.ShowEma = !state->ChartView.ShowEma;
                            state->Engine.Prefs.ShowEma = state->ChartView.ShowEma;
                            Trade::SaveEngineState(&state->Engine);
                        }
                        if (BuildToolbarPill(S("btn_toggle_ma"), I18n::ChartOverlayMa(lang), state->ChartView.ShowMa, true, 18, 5, 10))
                        {
                            state->ChartView.ShowMa = !state->ChartView.ShowMa;
                            state->Engine.Prefs.ShowMa = state->ChartView.ShowMa;
                            Trade::SaveEngineState(&state->Engine);
                        }
                        if (BuildToolbarPill(S("btn_toggle_boll"), I18n::ChartOverlayBoll(lang), state->ChartView.ShowBollinger, true, 18,
                                             5, 10))
                        {
                            state->ChartView.ShowBollinger = !state->ChartView.ShowBollinger;
                            state->Engine.Prefs.ShowBoll = state->ChartView.ShowBollinger;
                            Trade::SaveEngineState(&state->Engine);
                        }
                        if (BuildToolbarPill(S("btn_toggle_vwap"), I18n::ChartOverlayVwap(lang), state->ChartView.ShowVwap, true, 18, 5,
                                             10))
                        {
                            state->ChartView.ShowVwap = !state->ChartView.ShowVwap;
                            state->Engine.Prefs.ShowVwap = state->ChartView.ShowVwap;
                            Trade::SaveEngineState(&state->Engine);
                        }
                        if (BuildToolbarPill(S("btn_toggle_sar"), I18n::ChartOverlaySar(lang), state->ChartView.ShowSar, true, 18, 5, 10))
                        {
                            state->ChartView.ShowSar = !state->ChartView.ShowSar;
                            state->Engine.Prefs.ShowSar = state->ChartView.ShowSar;
                            Trade::SaveEngineState(&state->Engine);
                        }

                        BuildCmdSep(S("tb_sep_sub"));

                        for (u32 si = 0; si < Trade::MaxSubIndicators; si++)
                        {
                            const bool active = state->Engine.Prefs.IsSubActive(si);
                            const bool detached = state->Engine.Prefs.IsSubDetached(si);
                            const SChar* baseLbl = I18n::SubChartShortName(lang, si);
                            SChar pillLbl[32];
                            if (detached)
                                SStr_Format(pillLbl, S("%s↗"), baseLbl);
                            else
                                SStr_Copy(pillLbl, 32, baseLbl);

                            if (BuildToolbarPill(SubIndicatorBtnId(si), pillLbl, active, !detached, 18, 4, 10))
                            {
                                ToggleSubIndicatorPill(state, (u8)si);
                            }
                        }

                        BuildCmdSep(S("tb_sep_tact"));

                        if (BuildToolbarPill(S("btn_chart_fills"), Trade::Tr(lang, S("成交点"), S("FILLS")),
                                             state->ChartView.ShowFillMarkers, true, 18, 5, 10))
                        {
                            state->ChartView.ShowFillMarkers = !state->ChartView.ShowFillMarkers;
                            state->Engine.Prefs.ShowFillMarkers = state->ChartView.ShowFillMarkers;
                            Trade::SaveEngineState(&state->Engine);
                        }

                        if (BuildToolbarPill(S("btn_chart_ruler"), Trade::Tr(lang, S("测距"), S("RULER")), state->ChartView.RulerModeActive,
                                             true, 18, 5, 10))
                        {
                            state->ChartView.RulerModeActive = !state->ChartView.RulerModeActive;
                        }
                    }
                    UI::EndContainer();

                    UI::BeginContainer(S("zoom_rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(2));
                    {
                        const bool viewModified = (state->ChartView.VisibleBars != 64 || state->ChartView.PanBars > 0);
                        if (BuildToolbarPill(S("btn_zoom_reset"), I18n::ZoomResetBtn(lang), viewModified, true, 18, 6, 10))
                        {
                            Trade::Charts::ResetChartViewport(&state->ChartView);
                        }

                        if (BuildToolbarPill(S("btn_chart_expand"), I18n::ChartExpandBtn(lang, state->ChartView.ChartMaximized),
                                             state->ChartView.ChartMaximized, false, 18, 6, 10))
                        {
                            state->ChartView.ChartMaximized = !state->ChartView.ChartMaximized;
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                // Full-Width Chart Stage (flush zero-gap K-line canvas + draggable right-of-cursor chart_ord_card)
                const i32 estStageH = !showBottomDeck ? (fullCenterH - 46) : (topStageH - 46);
                state->LastChartStageHeight = estStageH;
                UI::Element& stageEl = UI::BeginContainer(
                    S("chart_stage"), UI::ElementOptions{}.Width(UI::SizeFill()).FlexGrow(1).MinHeight(UI::SizePixels(0)).Column());
                {
                    const Rect32 resolvedRect = stageEl.Geometry.BorderRect;
                    const i32 prevResolvedW = resolvedRect.Right - resolvedRect.Left;
                    const i32 prevResolvedH = resolvedRect.Bottom - resolvedRect.Top;
                    const i32 wDiff = prevResolvedW > availW ? (prevResolvedW - availW) : (availW - prevResolvedW);
                    const i32 hDiff = prevResolvedH > estStageH ? (prevResolvedH - estStageH) : (estStageH - prevResolvedH);
                    if (prevResolvedW > 200 && prevResolvedH > 120 && wDiff <= 4 && hDiff <= 8)
                    {
                        state->LastChartStageRect = resolvedRect;
                        state->LastChartStageHeight = prevResolvedH;
                    }
                    else
                    {
                        const i32 stageLeft = prevResolvedW > 200 ? resolvedRect.Left : 0;
                        const i32 fallbackTop = (i32)UI::AppBar::Height() + 26 + 46;
                        state->LastChartStageRect = {stageLeft, fallbackTop, stageLeft + availW, fallbackTop + estStageH};
                    }
                    Trade::Satellite::UpdateMasterChartStageClientRect(state->LastChartStageRect.Left, state->LastChartStageRect.Top,
                                                                       state->LastChartStageRect.Right, state->LastChartStageRect.Bottom);

                    const bool preDraftActive = state->ChartView.Draft.Active;
                    const u32 preDraftRev = state->ChartView.Draft.Revision;
                    const bool rightPressedNow = UI::IsMouseButtonDown(::Input::PointerButton::Right);
                    Trade::Charts::BuildCandlestickCanvas(S("kline_canvas"), &state->Engine, &state->ChartView);
                    if (!preDraftActive || (rightPressedNow && state->ChartView.Draft.Revision != preDraftRev))
                    {
                        state->ChartPostOnly = false;
                    }
                    BuildFloatingChartOrderCard(state);
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            // 2. DRAGGABLE HORIZONTAL CAD SPLITTER + ADAPTIVE LOWER 1..3-MODULE DECK
            if (showBottomDeck)
            {
                UI::Element& splitEl = UI::MakeElement(S("deck_splitter"), UI::ElementOptions{}
                                                                               .Width(UI::SizeFill())
                                                                               .Height(UI::SizePixels(5))
                                                                               .FlexShrink(0)
                                                                               .Hoverable()
                                                                               .Clickable()
                                                                               .SetCursor(UI::Cursor::SizeNS)
                                                                               .SuppressInteractionOverlays()
                                                                               .RenderBackground(RenderDeckSplitterBg));
                g_cadJunction.SplitterId = splitEl.ID.Value;
                const UI::ElementResult splitRes = UI::ResultFromElement(&splitEl);
                if (splitRes.MousePressed(::Input::PointerButton::Left))
                {
                    state->DeckSplitterDragging = true;
                    state->DeckDragStartY = UI::GetMousePosition().Y;
                    state->DeckDragStartRatio = clampedRatio;
                }
                if (state->DeckSplitterDragging)
                {
                    if (UI::IsMouseButtonDown(::Input::PointerButton::Left))
                    {
                        const f32 deltaRatio = (f32)(UI::GetMousePosition().Y - state->DeckDragStartY) / (f32)availDeckH;
                        f32 nextRatio = state->DeckDragStartRatio + deltaRatio;
                        if (nextRatio < 0.42f) nextRatio = 0.42f;
                        if (nextRatio > 0.80f) nextRatio = 0.80f;
                        state->Engine.Prefs.ChartDeckRatio = nextRatio;
                    }
                    else
                    {
                        state->DeckSplitterDragging = false;
                        Trade::SaveEngineState(&state->Engine);
                    }
                }

                UI::Element& deckEl = UI::BeginContainer(
                    S("bottom_deck"), UI::ElementOptions{}.Width(UI::SizeFill()).FlexGrow(1).MinHeight(UI::SizePixels(0)).Row().Gap(0));
                g_cadJunction.BottomDeckId = deckEl.ID.Value;
                {
                    const bool splitTwoWings = (dockedCount == 2u && !blotterDocked);

                    if (watchDocked)
                    {
                        BuildLeftWatchlistRail(state, dockedCount == 1u || splitTwoWings, dockedCount == 1u, false);
                    }

                    if (blotterDocked)
                    {
                        BuildBlotterPanel(state, !bookDocked, false);
                    }

                    if (bookDocked)
                    {
                        const u16 bookW = (u16)(availW >= 1360 ? 336 : (availW >= 1160 ? 308 : 296));
                        UI::ElementOptions bookOpts =
                            UI::ElementOptions{}.Height(UI::SizeFill()).Column().Gap(0).BackgroundColor(Obsidian::PanelBg());
                        if (dockedCount == 1u || splitTwoWings)
                            bookOpts.Width(UI::SizeFill()).FlexGrow(1).MinWidth(UI::SizePixels(0));
                        else
                            bookOpts.FlexShrink(0).Width(UI::SizePixels(bookW));

                        UI::BeginContainer(S("bottom_book_col"), bookOpts);
                        {
                            SChar tickTag[24];
                            Trade::FormatPrice(tickTag, 24, spec.TickSize, spec.TickSize);
                            BuildDetachableDeckBezel(state, Trade::DeckModuleId::OrderBook, S("bezel_book"),
                                                     S("BOOK // 03 · L2_DEPTH_&_TAPE"), tickTag, S("btn_popout_orderbook"));

                            const f64 pickedBookPx =
                                Trade::Charts::BuildOrderBookPanel(S("orderbook_panel"), &state->Engine, state->ChartView.UseChinese);
                            if (pickedBookPx > 0.0)
                            {
                                ApplyPickedOrderBookPrice(state, pickedBookPx);
                            }

                            BuildOrderBookTelemetryCard(state, instIdx, spec);
                        }
                        UI::EndContainer();
                    }
                }
                UI::EndContainer();
            }
            else if (state->DeckSplitterDragging)
            {
                state->DeckSplitterDragging = false;
            }
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
