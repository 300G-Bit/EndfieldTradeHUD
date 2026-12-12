#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/endfield_theme.h"
#include "ui/chart/chart_canvas.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        // Updated each frame during BuildCenterStage before render callbacks execute
        f32 s_activeRangeFrac = 0.5f;
        Trade::StreamMode s_streamMode = Trade::StreamMode::OfflineSim;

        void RenderIntradayRangeBarBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w <= 6 || h <= 2) return;

            const bool dark = Endfield::IsDark();
            const Color track = dark ? Color(0x282B32) : Color(0xD2D1C9);
            Renderer::FillRect({r.Left, r.Top + h / 2 - 1, r.Right, r.Top + h / 2 + 2}, track);

            const f32 t = s_activeRangeFrac < 0.0f ? 0.0f : (s_activeRangeFrac > 1.0f ? 1.0f : s_activeRangeFrac);
            const i32 fillW = (i32)roundf((f32)w * t);
            if (fillW > 0)
            {
                const Color fillCol = t >= 0.5f ? Endfield::PositiveInk() : Endfield::Tokens::Cyan;
                Renderer::FillRect({r.Left, r.Top + h / 2 - 1, r.Left + fillW, r.Top + h / 2 + 2}, fillCol);
            }
            const i32 pipX = r.Left + (fillW < 1 ? 1 : (fillW > w - 2 ? w - 2 : fillW));
            Renderer::FillRect({pipX - 1, r.Top, pipX + 2, r.Bottom}, dark ? Endfield::Tokens::Yellow : Endfield::Tokens::NearBlack);
        }

        void RenderStreamStatusDot(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 cx = (f32)(r.Left + r.Right) * 0.5f;
            const f32 cy = (f32)(r.Top + r.Bottom) * 0.5f;
            Color dotCol = Endfield::SteelText();
            if (s_streamMode == Trade::StreamMode::WebSocketLive)
                dotCol = Endfield::Tokens::Green;
            else if (s_streamMode == Trade::StreamMode::RestPolling)
                dotCol = Endfield::Tokens::Cyan;
            Renderer::FillEllipse(cx, cy, 3.2f, 3.2f, dotCol);
        }

        void BuildTelemetryCell(const SChar* id, const SChar* label, const SChar* value, Color valCol)
        {
            UI::BeginContainer(id, UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(4));
            {
                UI::Text(S("l"), FrameText(label),
                         UI::TextOptions{}
                             .FontSize(9)
                             .FontFamily(Endfield::FontForText(label, true))
                             .FontColor(Endfield::SteelText())
                             .TextWrap(UI::TextWrap::NoWrap));
                UI::Text(
                    S("v"), FrameText(value),
                    UI::TextOptions{}.FontSize(10).FontFamily(Endfield::MonoFontFamily()).FontColor(valCol).TextWrap(UI::TextWrap::NoWrap));
            }
            UI::EndContainer();
        }
    } // namespace

    // =========================================================================
    // 4. Center Column: Extended Telemetry + Chart + Inline Chart Order Card + Blotter
    // =========================================================================
    void BuildCenterStage(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const u32 instIdx = state->Engine.SelectedInstrument < state->Engine.InstrumentCount ? state->Engine.SelectedInstrument : 0;
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[instIdx];
        const u32 totalBars = state->Engine.CandleCounts[instIdx];

        s_streamMode = state->Engine.MarketStreamMode;

        UI::BeginContainer(S("center_stage"),
                           UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(0)).Height(UI::SizeFill()).Column().Gap(8));
        {
            // Upper Market Stage: Extended Header + Multi-Pane K-Line Stage + OrderBook Depth Pane
            UI::BeginContainer(S("market_upper"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .FlexGrow(1)
                                                      .MinHeight(UI::SizePixels(0))
                                                      .Row()
                                                      .Gap(8)
                                                      .Padding(UI::Padding(8, 10))
                                                      .PixelSnapping(false)
                                                      .RenderBackground(Endfield::RenderDarkChamferPanel));
            {
                UI::BeginContainer(S("chart_col"),
                                   UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(0)).Height(UI::SizeFill()).Column().Gap(4));
                {
                    // Row 1: Symbol + Perp/Spot Tag + Stream Pill + Live Price & 24h % (Left) | Timeframes + Refresh (Right)
                    UI::BeginContainer(S("sym_bar"), UI::ElementOptions{}
                                                         .Width(UI::SizeFill())
                                                         .Row()
                                                         .FlexWrap(true)
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                         .Gap(4, 6));
                    {
                        UI::BeginContainer(
                            S("sym_lhs"),
                            UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(6));
                        {
                            UI::Text(S("sym_name"), FrameText(spec.InstId),
                                     UI::TextOptions{}
                                         .FontSize(15)
                                         .Bold()
                                         .FontFamily(Endfield::DisplayFontFamily())
                                         .FontColor(Endfield::TitleText())
                                         .TextWrap(UI::TextWrap::NoWrap));

                            const SChar* instTag = I18n::InstPerpOrSpot(lang, spec.Type);
                            UI::BeginContainer(S("sym_type_pill"), UI::ElementOptions{}
                                                                       .Padding(UI::Padding(1, 5))
                                                                       .BackgroundColor(Endfield::WellBg())
                                                                       .Border(UI::Border(1))
                                                                       .BorderColor(Endfield::SubtleRingColor()));
                            {
                                UI::Text(S("t"), FrameText(instTag),
                                         UI::TextOptions{}
                                             .FontSize(9)
                                             .Bold()
                                             .FontFamily(Endfield::FontForText(instTag, true))
                                             .FontColor(Endfield::AccentInk())
                                             .TextWrap(UI::TextWrap::NoWrap));
                            }
                            UI::EndContainer();

                            // Live WebSocket / REST / Sim Stream Mode Pill
                            const SChar* streamLbl = I18n::StreamModePill(lang, state->Engine.MarketStreamMode);
                            const Color streamInk =
                                state->Engine.MarketStreamMode == Trade::StreamMode::WebSocketLive
                                    ? Endfield::PositiveInk()
                                    : (state->Engine.MarketStreamMode == Trade::StreamMode::RestPolling ? Endfield::CyanInk()
                                                                                                        : Endfield::SteelText());

                            UI::BeginContainer(S("stream_mode_pill"), UI::ElementOptions{}
                                                                          .Padding(UI::Padding(1, 6))
                                                                          .Row()
                                                                          .AlignItems(UI::AlignItems::Center)
                                                                          .Gap(4)
                                                                          .BackgroundColor(Endfield::WellBg())
                                                                          .Border(UI::Border(1))
                                                                          .BorderColor(Endfield::SubtleRingColor()));
                            {
                                UI::MakeElement(S("dot"), UI::ElementOptions{}
                                                              .Width(UI::SizePixels(7))
                                                              .Height(UI::SizePixels(7))
                                                              .PixelSnapping(false)
                                                              .RenderForeground(RenderStreamStatusDot));
                                UI::Text(S("lbl"), FrameText(streamLbl),
                                         UI::TextOptions{}
                                             .FontSize(9)
                                             .Bold()
                                             .FontFamily(Endfield::FontForText(streamLbl, true))
                                             .FontColor(streamInk)
                                             .TextWrap(UI::TextWrap::NoWrap));
                            }
                            UI::EndContainer();

                            SChar pxStr[32], chgStr[24];
                            Trade::FormatPrice(pxStr, 32, spec.LastPrice, spec.TickSize);
                            SStr_Format(chgStr, S("%s%.2f%%"), spec.Change24hPct >= 0.0 ? S("+") : S(""), spec.Change24hPct);

                            UI::Text(S("sym_px"), FrameText(pxStr),
                                     UI::TextOptions{}
                                         .FontSize(15)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(spec.Change24hPct >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk())
                                         .TextWrap(UI::TextWrap::NoWrap));

                            UI::Text(S("sym_meta"), FrameText(chgStr),
                                     UI::TextOptions{}
                                         .FlexShrink(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(11)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(spec.Change24hPct >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk())
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
                        }
                        UI::EndContainer();

                        // Timeframe Strip + Market Refresh
                        UI::BeginContainer(S("tf_row"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(3));
                        {
                            for (u32 b = 0; b < 6; b++)
                            {
                                SChar bid[16];
                                SStr_Format(bid, S("bar_%u"), b);
                                const bool sel = (state->Engine.SelectedBarIndex == b);
                                if (BuildToolbarPill(UI::CopyFrameText(bid), Trade::BarIntervalName(b), sel, false, 21, 5, 10))
                                {
                                    state->Engine.SelectedBarIndex = b;
                                    Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
                                }
                            }
                            if (UI::IconButton(S("btn_refresh_mkt"), Icons::Id::Refresh,
                                               UI::ButtonOptions{}.Small().Ghost().KeyboardFocusable(false))
                                    .Activated())
                            {
                                Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
                            }
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();

                    // Row 2: Rich Intraday 24h High/Low Range + Volume/Turnover + Mark/Index + Funding/Countdown/OI Strip
                    const f64 span24 = spec.High24h - spec.Low24h;
                    state->ActiveRangeFrac = span24 > 1e-12 ? (f32)((spec.LastPrice - spec.Low24h) / span24) : 0.5f;
                    s_activeRangeFrac = state->ActiveRangeFrac;

                    UI::BeginContainer(S("mkt_telemetry_strip"), UI::ElementOptions{}
                                                                     .Width(UI::SizeFill())
                                                                     .Padding(UI::Padding(3, 8))
                                                                     .Row()
                                                                     .FlexWrap(true)
                                                                     .AlignItems(UI::AlignItems::Center)
                                                                     .Gap(3, 10)
                                                                     .BackgroundColor(Endfield::WellBg())
                                                                     .Border(UI::Border(1))
                                                                     .BorderColor(Endfield::SubtleRingColor()));
                    {
                        SChar hiStr[28], loStr[28], hlCombo[64];
                        Trade::FormatPrice(hiStr, 28, spec.High24h, spec.TickSize);
                        Trade::FormatPrice(loStr, 28, spec.Low24h, spec.TickSize);
                        SStr_Format(hlCombo, S("%s / %s"), hiStr, loStr);

                        UI::BeginContainer(S("tm_hl"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(4));
                        {
                            const SChar* hlLbl = Trade::Tr(lang, S("24h高/低"), S("24H H/L"));
                            UI::Text(S("l"), FrameText(hlLbl),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(9)
                                         .FontFamily(Endfield::FontForText(hlLbl, true))
                                         .FontColor(Endfield::SteelText())
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("v"), FrameText(hlCombo),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(10)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::BodyText())
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::MakeElement(S("range_bar"), UI::ElementOptions{}
                                                                .FlexShrink(0)
                                                                .Width(UI::SizePixels(30))
                                                                .Height(UI::SizePixels(7))
                                                                .PixelSnapping(false)
                                                                .RenderForeground(RenderIntradayRangeBarBg));
                        }
                        UI::EndContainer();

                        SChar vbStr[24], vuStr[24], volCombo[64];
                        I18n::FormatCompactAmount(vbStr, 24, spec.VolBase24h);
                        I18n::FormatCompactUsd(vuStr, 24, spec.VolUsd24h);
                        SStr_Format(volCombo, S("%s %s · %s"), vbStr, spec.BaseCcy, vuStr);
                        BuildTelemetryCell(S("tm_vol"), I18n::TelemetryVolUsd24h(lang), volCombo, Endfield::BodyText());

                        SChar mkStr[28], ixStr[28], miCombo[64];
                        Trade::FormatPrice(mkStr, 28, spec.MarkPrice > 0.0 ? spec.MarkPrice : spec.LastPrice, spec.TickSize);
                        Trade::FormatPrice(ixStr, 28, spec.IndexPrice > 0.0 ? spec.IndexPrice : spec.LastPrice, spec.TickSize);
                        SStr_Format(miCombo, S("%s / %s"), mkStr, ixStr);
                        BuildTelemetryCell(S("tm_mark"), I18n::TelemetryMarkIndex(lang), miCombo, Endfield::SecondaryText());

                        if (spec.Type == Trade::InstType::Swap)
                        {
                            SChar fundStr[48];
                            I18n::FormatFundingRateAndCountdown(fundStr, 48, spec.FundingRate, spec.NextFundingTimeMs,
                                                                state->Engine.LastMarketUpdateMs);
                            BuildTelemetryCell(S("tm_funding"), I18n::TelemetryFunding(lang), fundStr,
                                               spec.FundingRate >= 0.0 ? Endfield::AccentInk() : Endfield::CyanInk());

                            SChar oiStr[28];
                            I18n::FormatCompactUsd(oiStr, 28, spec.OpenInterestUsd);
                            BuildTelemetryCell(S("tm_oi"), I18n::TelemetryOpenInterest(lang), oiStr, Endfield::BodyText());
                        }
                    }
                    UI::EndContainer();

                    // Row 3: Two-Band Chart Toolbar — Modes & Main Overlays + Sub-Charts, Zoom & Expand
                    UI::BeginContainer(S("chart_toolbar"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(3));
                    {
                        // Band A: 6 Chart Modes + 6 Main-Chart Overlays
                        UI::BeginContainer(
                            S("ct_row_main"),
                            UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).AlignItems(UI::AlignItems::Center).Gap(3));
                        {
                            for (u32 m = 0; m < (u32)Trade::Charts::ChartMode::Count; m++)
                            {
                                SChar mid[16];
                                SStr_Format(mid, S("mode_%u"), m);
                                const auto modeVal = (Trade::Charts::ChartMode)m;
                                const bool activeMode = (state->ChartView.Mode == modeVal);
                                if (BuildToolbarPill(UI::CopyFrameText(mid), I18n::ChartModeName(lang, m), activeMode, false, 20, 6, 10))
                                {
                                    state->ChartView.Mode = modeVal;
                                }
                            }

                            UI::MakeElement(S("tb_sep_1"), UI::ElementOptions{}
                                                               .Width(UI::SizePixels(1))
                                                               .Height(UI::SizePixels(13))
                                                               .Margin(UI::Margin(0, 2))
                                                               .BackgroundColor(Endfield::SubtleRingColor()));

                            if (BuildToolbarPill(S("btn_toggle_ema"), I18n::ChartOverlayEma(lang), state->ChartView.ShowEma, true, 20, 6,
                                                 10))
                                state->ChartView.ShowEma = !state->ChartView.ShowEma;

                            if (BuildToolbarPill(S("btn_toggle_ma"), I18n::ChartOverlayMa(lang), state->ChartView.ShowMa, true, 20, 6, 10))
                                state->ChartView.ShowMa = !state->ChartView.ShowMa;

                            if (BuildToolbarPill(S("btn_toggle_boll"), I18n::ChartOverlayBoll(lang), state->ChartView.ShowBollinger, true,
                                                 20, 6, 10))
                                state->ChartView.ShowBollinger = !state->ChartView.ShowBollinger;

                            if (BuildToolbarPill(S("btn_toggle_vwap"), I18n::ChartOverlayVwap(lang), state->ChartView.ShowVwap, true, 20, 6,
                                                 10))
                                state->ChartView.ShowVwap = !state->ChartView.ShowVwap;

                            if (BuildToolbarPill(S("btn_toggle_sar"), I18n::ChartOverlaySar(lang), state->ChartView.ShowSar, true, 20, 6,
                                                 10))
                                state->ChartView.ShowSar = !state->ChartView.ShowSar;

                            if (BuildToolbarPill(S("btn_toggle_pat"), I18n::ChartOverlayPat(lang), state->ChartView.ShowPatterns, true, 20,
                                                 6, 10))
                                state->ChartView.ShowPatterns = !state->ChartView.ShowPatterns;
                        }
                        UI::EndContainer();

                        // Band B: 5 Sub-Charts (VOL/MACD/RSI/KDJ/ATR) + Chart-Direct Hint | Zoom (- / 64B / +) + Maximize (扩大/还原)
                        UI::BeginContainer(S("ct_row_sub"), UI::ElementOptions{}
                                                                .Width(UI::SizeFill())
                                                                .Row()
                                                                .AlignItems(UI::AlignItems::Center)
                                                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                .Gap(4));
                        {
                            UI::BeginContainer(S("sub_lhs"), UI::ElementOptions{}
                                                                 .FlexShrink(1)
                                                                 .MinWidth(UI::SizePixels(0))
                                                                 .Row()
                                                                 .AlignItems(UI::AlignItems::Center)
                                                                 .Gap(3));
                            {
                                const SChar* subGrp = I18n::SubChartGroup(lang);
                                UI::Text(S("sub_lbl"), FrameText(subGrp),
                                         UI::TextOptions{}
                                             .FlexShrink(0)
                                             .FontSize(9)
                                             .FontFamily(Endfield::FontForText(subGrp, true))
                                             .FontColor(Endfield::SteelText())
                                             .TextWrap(UI::TextWrap::NoWrap)
                                             .Margin(UI::Margin(0, 2, 0, 0)));

                                if (BuildToolbarPill(S("btn_sub_vol"), I18n::SubChartVol(lang), state->ChartView.SubVol, true, 20, 6, 10))
                                    state->ChartView.SubVol = !state->ChartView.SubVol;
                                if (BuildToolbarPill(S("btn_sub_macd"), I18n::SubChartMacd(lang), state->ChartView.SubMacd, true, 20, 6,
                                                     10))
                                    state->ChartView.SubMacd = !state->ChartView.SubMacd;
                                if (BuildToolbarPill(S("btn_sub_rsi"), I18n::SubChartRsi(lang), state->ChartView.SubRsi, true, 20, 6, 10))
                                    state->ChartView.SubRsi = !state->ChartView.SubRsi;
                                if (BuildToolbarPill(S("btn_sub_kdj"), I18n::SubChartKdj(lang), state->ChartView.SubKdj, true, 20, 6, 10))
                                    state->ChartView.SubKdj = !state->ChartView.SubKdj;
                                if (BuildToolbarPill(S("btn_sub_atr"), I18n::SubChartAtr(lang), state->ChartView.SubAtr, true, 20, 6, 10))
                                    state->ChartView.SubAtr = !state->ChartView.SubAtr;

                                const SChar* ordHint = I18n::ChartOrderHintTag(lang);
                                UI::Text(S("ord_hint"), FrameText(ordHint),
                                         UI::TextOptions{}
                                             .FlexShrink(1)
                                             .MinWidth(UI::SizePixels(0))
                                             .Margin(UI::Margin(0, 0, 0, 4))
                                             .FontSize(9)
                                             .FontFamily(Endfield::FontForText(ordHint, true))
                                             .FontColor(Endfield::SteelText())
                                             .TextWrap(UI::TextWrap::NoWrap)
                                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            }
                            UI::EndContainer();

                            UI::BeginContainer(S("zoom_rhs"),
                                               UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(3));
                            {
                                if (BuildToolbarPill(S("btn_zoom_out"), I18n::ZoomOutBtn(), false, false, 20, 6, 11))
                                    Trade::Charts::ZoomChart(&state->ChartView, 1.35f, totalBars);

                                SChar zoomCnt[20];
                                I18n::FormatZoomBarCount(zoomCnt, 20, lang, state->ChartView.VisibleBars);
                                if (BuildToolbarPill(S("btn_zoom_reset"), zoomCnt, false, false, 20, 6, 9))
                                    Trade::Charts::ResetChartViewport(&state->ChartView);

                                if (BuildToolbarPill(S("btn_zoom_in"), I18n::ZoomInBtn(), false, false, 20, 6, 11))
                                    Trade::Charts::ZoomChart(&state->ChartView, 0.74f, totalBars);

                                UI::MakeElement(S("tb_sep_2"), UI::ElementOptions{}
                                                                   .Width(UI::SizePixels(1))
                                                                   .Height(UI::SizePixels(13))
                                                                   .Margin(UI::Margin(0, 2))
                                                                   .BackgroundColor(Endfield::SubtleRingColor()));

                                if (BuildToolbarPill(S("btn_chart_expand"), I18n::ChartExpandBtn(lang, state->ChartView.ChartMaximized),
                                                     state->ChartView.ChartMaximized, false, 20, 7, 10))
                                {
                                    state->ChartView.ChartMaximized = !state->ChartView.ChartMaximized;
                                }
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();

                    // Chart Stage Container (hosts kline_canvas + absolute floating chart_ord_card)
                    UI::BeginContainer(S("chart_stage"),
                                       UI::ElementOptions{}.Width(UI::SizeFill()).FlexGrow(1).MinHeight(UI::SizePixels(0)).Column());
                    {
                        Trade::Charts::BuildCandlestickCanvas(S("kline_canvas"), &state->Engine, &state->ChartView);
                        BuildFloatingChartOrderCard(state);
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                // Right inside Center: Visual OrderBook Depth Ladder (bilingual)
                const f64 pickedBookPx =
                    Trade::Charts::BuildOrderBookPanel(S("orderbook_panel"), &state->Engine, state->ChartView.UseChinese);
                if (pickedBookPx > 0.0)
                {
                    state->TicketType = Trade::OrderType::Limit;
                    state->TicketPrice = pickedBookPx;
                }
            }
            UI::EndContainer();

            // Lower Blotter Stage (hidden when ChartMaximized is active so main K-line covers both sub-charts & blotter!)
            if (!state->ChartView.ChartMaximized)
            {
                BuildBlotterPanel(state);
            }
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
