#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/endfield_theme.h"
#include "ui/chart/chart_canvas.h"
#include <cmath>
#include <time.h>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        constexpr u64 c_minValidEpochMs = 1000000000000ull; // 2001-09-09 UTC (rejects relative uptime ms)
        constexpr u64 c_maxFundingCountdownMs = (99ull * 3600ull + 59ull * 60ull + 59ull) * 1000ull;

        struct RangeBarElement : UI::ElementResult
        {
            static constexpr const SChar* TypeName = S("rangeBar");
            struct Data
            {
                f32 Frac = 0.5f;
            };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        struct StreamDotElement : UI::ElementResult
        {
            static constexpr const SChar* TypeName = S("streamDot");
            struct Data
            {
                Trade::StreamMode Mode = Trade::StreamMode::OfflineSim;
            };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        u64 ResolveFundingCountdownNowMs(AppState* state, u32 instIdx)
        {
            const Trade::EngineState& eng = state->Engine;
            if (UI::IsAutomated()) return eng.LastMarketUpdateMs;

            const time_t utcSec = time(nullptr);
            if (utcSec <= 0) return eng.LastMarketUpdateMs;
            const u64 wallNowMs = (u64)utcSec * 1000ull;

            if (instIdx < eng.InstrumentCount)
            {
                const u64 refExchangeMs = eng.Books[instIdx].UpdatedMs;
                if (refExchangeMs >= c_minValidEpochMs)
                {
                    const i64 currentEstMs = (i64)wallNowMs + (state->ClockOffsetLatched ? state->ClockOffsetMs : 0);
                    const i64 driftFromRefMs = (i64)refExchangeMs - currentEstMs;
                    if (!state->ClockOffsetLatched || driftFromRefMs > 45000 || driftFromRefMs < -45000)
                    {
                        const i64 diffMs = (i64)refExchangeMs - (i64)wallNowMs;
                        state->ClockOffsetMs = (diffMs > 30000 || diffMs < -30000) ? ((diffMs / 1000) * 1000) : 0;
                        state->ClockOffsetLatched = true;
                        state->LastFundingNowMs = 0;
                    }
                }
            }

            const i64 adjusted = (i64)wallNowMs + state->ClockOffsetMs;
            u64 nowMs = adjusted > 0 ? (u64)adjusted : wallNowMs;

            // Clamp minor backward NTP clock adjustments (<=60s) so displayed countdown seconds never jump backwards.
            if (state->LastFundingNowMs > 0 && nowMs < state->LastFundingNowMs && (state->LastFundingNowMs - nowMs) <= 60000ull)
            {
                nowMs = state->LastFundingNowMs;
            }
            else
            {
                state->LastFundingNowMs = nowMs;
            }
            return nowMs;
        }

        void RenderIntradayRangeBarBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w <= 6 || h <= 2) return;

            const bool dark = Endfield::IsDark();
            Renderer::FillRect({r.Left, r.Top + h / 2 - 2, r.Right, r.Top + h / 2 + 2}, Endfield::RingColor());

            const f32 rawFrac = el->DataAs<RangeBarElement>().Frac;
            const f32 t = rawFrac < 0.0f ? 0.0f : (rawFrac > 1.0f ? 1.0f : rawFrac);
            const i32 fillW = (i32)roundf((f32)w * t);
            if (fillW > 0)
            {
                const Color fillCol = t >= 0.5f ? Endfield::PositiveBorder() : Endfield::CyanBorder();
                Renderer::FillRect({r.Left, r.Top + h / 2 - 2, r.Left + fillW, r.Top + h / 2 + 2}, fillCol);
            }
            const i32 pipX = r.Left + (fillW < 2 ? 2 : (fillW > w - 3 ? w - 3 : fillW));
            Renderer::FillRect({pipX - 1, r.Top, pipX + 2, r.Bottom}, dark ? Endfield::Tokens::Yellow : Endfield::Tokens::NearBlack);
        }

        void RenderStreamStatusDot(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 cx = (f32)(r.Left + r.Right) * 0.5f;
            const f32 cy = (f32)(r.Top + r.Bottom) * 0.5f;
            const Trade::StreamMode mode = el->DataAs<StreamDotElement>().Mode;
            Color dotCol = Endfield::SteelText();
            if (mode == Trade::StreamMode::WebSocketLive)
                dotCol = Endfield::PositiveBorder();
            else if (mode == Trade::StreamMode::RestPolling)
                dotCol = Endfield::CyanBorder();
            Renderer::FillEllipse(cx, cy, 3.2f, 3.2f, dotCol);
        }

        void BuildSideStatRow(const SChar* id, const SChar* label, const SChar* value, Color valCol)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                                       .Width(UI::SizeFill())
                                       .Row()
                                       .AlignItems(UI::AlignItems::Center)
                                       .JustifyContent(UI::JustifyContent::SpaceBetween)
                                       .Gap(6));
            {
                UI::Text(S("l"), FrameText(label),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(9)
                             .FontFamily(Endfield::FontForText(label, true))
                             .FontColor(Endfield::SteelText())
                             .TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("v"), FrameText(value),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(10)
                             .Bold()
                             .TabularNums(true)
                             .FontFamily(Endfield::MonoFontFamily())
                             .FontColor(valCol)
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();
        }

        // Compact 24h Market Telemetry Card below OrderBook (preserves generous OrderBook height at 1280x800)
        void BuildOrderBookTelemetryCard(AppState* state, u32 instIdx, const Trade::InstrumentSpec& spec)
        {
            const Trade::UiLang lang = state->Engine.Language;
            const f64 span24 = spec.High24h - spec.Low24h;
            state->ActiveRangeFrac = span24 > 1e-12 ? (f32)((spec.LastPrice - spec.Low24h) / span24) : 0.5f;

            UI::BeginContainer(S("mkt_telemetry_card"), UI::ElementOptions{}
                                                            .FlexShrink(0)
                                                            .Width(UI::SizeFill())
                                                            .Padding(UI::Padding(7, 9))
                                                            .Column()
                                                            .Gap(5)
                                                            .BackgroundColor(Endfield::WellBg())
                                                            .Border(UI::Border(1))
                                                            .BorderColor(Endfield::RingColor()));
            {
                // Crisp mini section header
                const SChar* cardHdr = Trade::Tr(lang, S("24H 市场概况"), S("24H MARKET STATS"));
                UI::BeginContainer(S("tm_hdr"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .Row()
                                                    .AlignItems(UI::AlignItems::Center)
                                                    .JustifyContent(UI::JustifyContent::SpaceBetween));
                {
                    UI::Text(S("t"), FrameText(cardHdr),
                             UI::TextOptions{}
                                 .FontSize(10)
                                 .Bold()
                                 .FontFamily(Endfield::FontForText(cardHdr, true))
                                 .FontColor(Endfield::SecondaryText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                    UI::Text(S("sym"), FrameText(spec.BaseCcy),
                             UI::TextOptions{}
                                 .FontSize(10)
                                 .Bold()
                                 .FontFamily(Endfield::MonoFontFamily())
                                 .FontColor(Endfield::AccentText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                // 24h High / Low + Full-Width Intraday Position Bar
                SChar hiStr[28], loStr[28];
                Trade::FormatPrice(hiStr, 28, spec.High24h, spec.TickSize);
                Trade::FormatPrice(loStr, 28, spec.Low24h, spec.TickSize);

                UI::BeginContainer(S("tm_hl"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(2));
                {
                    UI::BeginContainer(S("hl_lbls"),
                                       UI::ElementOptions{}.Width(UI::SizeFill()).Row().JustifyContent(UI::JustifyContent::SpaceBetween));
                    {
                        const SChar* loLbl = I18n::TelemetryLow24h(lang);
                        const SChar* hiLbl = I18n::TelemetryHigh24h(lang);
                        UI::Text(S("lo_l"), FrameText(loLbl),
                                 UI::TextOptions{}
                                     .FontSize(9)
                                     .FontFamily(Endfield::FontForText(loLbl, true))
                                     .FontColor(Endfield::SteelText())
                                     .TextWrap(UI::TextWrap::NoWrap));
                        UI::Text(S("hi_l"), FrameText(hiLbl),
                                 UI::TextOptions{}
                                     .FontSize(9)
                                     .FontFamily(Endfield::FontForText(hiLbl, true))
                                     .FontColor(Endfield::SteelText())
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    UI::EndContainer();

                    UI::BeginContainer(
                        S("hl_vals"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Row().JustifyContent(UI::JustifyContent::SpaceBetween).Gap(4));
                    {
                        UI::Text(S("lo_v"), FrameText(loStr),
                                 UI::TextOptions{}
                                     .FontSize(11)
                                     .Bold()
                                     .FontFamily(Endfield::MonoFontFamily())
                                     .FontColor(Endfield::NegativeText())
                                     .TextWrap(UI::TextWrap::NoWrap));
                        UI::Text(S("hi_v"), FrameText(hiStr),
                                 UI::TextOptions{}
                                     .FontSize(11)
                                     .Bold()
                                     .FontFamily(Endfield::MonoFontFamily())
                                     .FontColor(Endfield::PositiveText())
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    UI::EndContainer();

                    UI::Element& rbEl = UI::MakeElement<RangeBarElement>(S("range_bar"), UI::ElementOptions{}
                                                                                             .Width(UI::SizeFill())
                                                                                             .Height(UI::SizePixels(6))
                                                                                             .PixelSnapping(false)
                                                                                             .RenderForeground(RenderIntradayRangeBarBg));
                    rbEl.DataAs<RangeBarElement>().Frac = state->ActiveRangeFrac;
                }
                UI::EndContainer();

                // Hairline divider
                UI::MakeElement(
                    S("tm_div"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(1)).BackgroundColor(Endfield::SubtleRingColor()));

                // 24h Volume & Turnover (base ccy shown in tm_hdr; concise pair fits 232px with zero truncation)
                SChar vbStr[24], vuStr[24], volCombo[56];
                I18n::FormatCompactAmount(vbStr, 24, spec.VolBase24h);
                I18n::FormatCompactUsd(vuStr, 24, spec.VolUsd24h);
                SStr_Format(volCombo, S("%s · %s"), vuStr, vbStr);
                BuildSideStatRow(S("tm_vol"), I18n::TelemetryVolUsd24h(lang), volCombo, Endfield::TitleText());

                // Mark / Index Price
                SChar mkStr[28], ixStr[28], miCombo[64];
                Trade::FormatPrice(mkStr, 28, spec.MarkPrice > 0.0 ? spec.MarkPrice : spec.LastPrice, spec.TickSize);
                Trade::FormatPrice(ixStr, 28, spec.IndexPrice > 0.0 ? spec.IndexPrice : spec.LastPrice, spec.TickSize);
                SStr_Format(miCombo, S("%s / %s"), mkStr, ixStr);
                BuildSideStatRow(S("tm_mark"), I18n::TelemetryMarkIndex(lang), miCombo, Endfield::BodyText());

                // SWAP Derivatives Telemetry (Funding Rate + Open Interest)
                if (spec.Type == Trade::InstType::Swap)
                {
                    const u64 fundingNowMs = ResolveFundingCountdownNowMs(state, instIdx);
                    SChar fundStr[48];
                    I18n::FormatFundingRateAndCountdown(fundStr, 48, spec.FundingRate, spec.NextFundingTimeMs, fundingNowMs);
                    const Color fundCol = (spec.FundingRate > -0.0000005) ? Endfield::AccentText() : Endfield::CyanText();
                    BuildSideStatRow(S("tm_funding"), I18n::TelemetryFunding(lang), fundStr, fundCol);

                    if (!UI::IsAutomated() && fundingNowMs >= c_minValidEpochMs && spec.NextFundingTimeMs > fundingNowMs &&
                        (spec.NextFundingTimeMs - fundingNowMs) <= c_maxFundingCountdownMs)
                    {
                        const Time::DateTime localDt = Time::GetLocalDateTime();
                        const u64 msUntilNextSec = (u64)(1000u - (u32)(localDt.Milliseconds % 1000u)) + 25ull;
                        UI::RequestFrameAfter(msUntilNextSec * 1000ull);
                    }

                    SChar oiStr[28];
                    I18n::FormatCompactUsd(oiStr, 28, spec.OpenInterestUsd);
                    BuildSideStatRow(S("tm_oi"), I18n::TelemetryOpenInterest(lang), oiStr, Endfield::TitleText());
                }
            }
            UI::EndContainer();
        }
    } // namespace

    // =========================================================================
    // 4. Center Column: Pure K-Line Stage + OrderBook/24h Stats Rail + Blotter
    // =========================================================================
    void BuildCenterStage(AppState* state)
    {
        RefreshTicketInitialPrice(state);

        const Trade::UiLang lang = state->Engine.Language;
        const u32 instIdx = state->Engine.SelectedInstrument < state->Engine.InstrumentCount ? state->Engine.SelectedInstrument : 0;
        const Trade::InstrumentSpec& spec = state->Engine.Instruments[instIdx];

        state->ActiveStreamMode = state->Engine.MarketStreamMode;

        UI::BeginContainer(S("center_stage"),
                           UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(0)).Height(UI::SizeFill()).Column().Gap(8));
        {
            // Upper Market Stage: Pure K-Line Workspace (Left) + OrderBook & Compact 24h Telemetry Column (Right)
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
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));

                            const SChar* catTag = I18n::InstCategoryTag(lang, spec.Category);
                            if (catTag[0])
                            {
                                UI::BeginContainer(S("sym_cat_pill"), UI::ElementOptions{}
                                                                          .Padding(UI::Padding(1, 5))
                                                                          .BackgroundColor(Endfield::WellBg())
                                                                          .Border(UI::Border(1))
                                                                          .BorderColor(Endfield::CyanBorder()));
                                {
                                    UI::Text(S("t"), FrameText(catTag),
                                             UI::TextOptions{}
                                                 .FontSize(9)
                                                 .Bold()
                                                 .FontFamily(Endfield::FontForText(catTag, true))
                                                 .FontColor(Endfield::CyanText())
                                                 .TextWrap(UI::TextWrap::NoWrap));
                                }
                                UI::EndContainer();
                            }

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
                                             .FontColor(Endfield::AccentText())
                                             .TextWrap(UI::TextWrap::NoWrap));
                            }
                            UI::EndContainer();

                            // Live WebSocket / REST / Sim Stream Mode Pill
                            const SChar* streamLbl = I18n::StreamModePill(lang, state->Engine.MarketStreamMode);
                            const Color streamInk =
                                state->Engine.MarketStreamMode == Trade::StreamMode::WebSocketLive
                                    ? Endfield::PositiveText()
                                    : (state->Engine.MarketStreamMode == Trade::StreamMode::RestPolling ? Endfield::CyanText()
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
                                UI::Element& dotEl =
                                    UI::MakeElement<StreamDotElement>(S("dot"), UI::ElementOptions{}
                                                                                    .Width(UI::SizePixels(7))
                                                                                    .Height(UI::SizePixels(7))
                                                                                    .PixelSnapping(false)
                                                                                    .RenderForeground(RenderStreamStatusDot));
                                dotEl.DataAs<StreamDotElement>().Mode = state->ActiveStreamMode;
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
                                         .FontColor(spec.Change24hPct >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText())
                                         .TextWrap(UI::TextWrap::NoWrap));

                            UI::Text(S("sym_meta"), FrameText(chgStr),
                                     UI::TextOptions{}
                                         .FlexShrink(0)
                                         .FontSize(11)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(spec.Change24hPct >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText())
                                         .TextWrap(UI::TextWrap::NoWrap));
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
                                    Trade::SaveEngineState(&state->Engine);
                                }
                            }
                            if (UI::Button::BuildIcon(S("btn_refresh_mkt"), Icons::Id::Refresh,
                                                      UI::Button::Options{}.Small().Ghost().KeyboardFocusable(false))
                                    .Activated())
                            {
                                Trade::Bridge::RequestMarketRefresh(&state->Engine, true);
                            }
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();

                    // Row 2: Two-Band Chart Toolbar — Modes & Overlays + Sub-Charts, Zoom & Expand
                    UI::BeginContainer(S("chart_toolbar"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(3));
                    {
                        // Band A: 6 Chart Modes + 5 Main-Chart Technical Overlays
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
                                    state->Engine.Prefs.PrimaryChartMode = (u8)modeVal;
                                    Trade::SaveEngineState(&state->Engine);
                                }
                            }

                            UI::MakeElement(S("tb_sep_1"), UI::ElementOptions{}
                                                               .Width(UI::SizePixels(1))
                                                               .Height(UI::SizePixels(13))
                                                               .Margin(UI::Margin(0, 2))
                                                               .BackgroundColor(Endfield::SubtleRingColor()));

                            if (BuildToolbarPill(S("btn_toggle_ema"), I18n::ChartOverlayEma(lang), state->ChartView.ShowEma, true, 20, 6,
                                                 10))
                            {
                                state->ChartView.ShowEma = !state->ChartView.ShowEma;
                                state->Engine.Prefs.ShowEma = state->ChartView.ShowEma;
                                Trade::SaveEngineState(&state->Engine);
                            }

                            if (BuildToolbarPill(S("btn_toggle_ma"), I18n::ChartOverlayMa(lang), state->ChartView.ShowMa, true, 20, 6, 10))
                            {
                                state->ChartView.ShowMa = !state->ChartView.ShowMa;
                                state->Engine.Prefs.ShowMa = state->ChartView.ShowMa;
                                Trade::SaveEngineState(&state->Engine);
                            }

                            if (BuildToolbarPill(S("btn_toggle_boll"), I18n::ChartOverlayBoll(lang), state->ChartView.ShowBollinger, true,
                                                 20, 6, 10))
                            {
                                state->ChartView.ShowBollinger = !state->ChartView.ShowBollinger;
                                state->Engine.Prefs.ShowBoll = state->ChartView.ShowBollinger;
                                Trade::SaveEngineState(&state->Engine);
                            }

                            if (BuildToolbarPill(S("btn_toggle_vwap"), I18n::ChartOverlayVwap(lang), state->ChartView.ShowVwap, true, 20, 6,
                                                 10))
                            {
                                state->ChartView.ShowVwap = !state->ChartView.ShowVwap;
                                state->Engine.Prefs.ShowVwap = state->ChartView.ShowVwap;
                                Trade::SaveEngineState(&state->Engine);
                            }

                            if (BuildToolbarPill(S("btn_toggle_sar"), I18n::ChartOverlaySar(lang), state->ChartView.ShowSar, true, 20, 6,
                                                 10))
                            {
                                state->ChartView.ShowSar = !state->ChartView.ShowSar;
                                state->Engine.Prefs.ShowSar = state->ChartView.ShowSar;
                                Trade::SaveEngineState(&state->Engine);
                            }
                        }
                        UI::EndContainer();

                        // Band B: 5 Sub-Charts (VOL/MACD/RSI/KDJ/ATR) + Chart-Direct Hint | Zoom (- / 64B / +) + Maximize
                        UI::BeginContainer(S("ct_row_sub"), UI::ElementOptions{}
                                                                .Width(UI::SizeFill())
                                                                .Row()
                                                                .FlexWrap(true)
                                                                .AlignItems(UI::AlignItems::Center)
                                                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                .Gap(3, 4));
                        {
                            UI::BeginContainer(S("sub_lhs"), UI::ElementOptions{}
                                                                 .FlexShrink(1)
                                                                 .MinWidth(UI::SizePixels(0))
                                                                 .Row()
                                                                 .FlexWrap(true)
                                                                 .AlignItems(UI::AlignItems::Center)
                                                                 .Gap(3, 3));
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
                                {
                                    state->ChartView.SubVol = !state->ChartView.SubVol;
                                    state->Engine.Prefs.ShowSubVol = state->ChartView.SubVol;
                                    Trade::SaveEngineState(&state->Engine);
                                }
                                if (BuildToolbarPill(S("btn_sub_macd"), I18n::SubChartMacd(lang), state->ChartView.SubMacd, true, 20, 6,
                                                     10))
                                {
                                    state->ChartView.SubMacd = !state->ChartView.SubMacd;
                                    state->Engine.Prefs.ShowSubMacd = state->ChartView.SubMacd;
                                    Trade::SaveEngineState(&state->Engine);
                                }
                                if (BuildToolbarPill(S("btn_sub_rsi"), I18n::SubChartRsi(lang), state->ChartView.SubRsi, true, 20, 6, 10))
                                {
                                    state->ChartView.SubRsi = !state->ChartView.SubRsi;
                                    state->Engine.Prefs.ShowSubRsi = state->ChartView.SubRsi;
                                    Trade::SaveEngineState(&state->Engine);
                                }
                                if (BuildToolbarPill(S("btn_sub_kdj"), I18n::SubChartKdj(lang), state->ChartView.SubKdj, true, 20, 6, 10))
                                {
                                    state->ChartView.SubKdj = !state->ChartView.SubKdj;
                                    state->Engine.Prefs.ShowSubKdj = state->ChartView.SubKdj;
                                    Trade::SaveEngineState(&state->Engine);
                                }
                                if (BuildToolbarPill(S("btn_sub_atr"), I18n::SubChartAtr(lang), state->ChartView.SubAtr, true, 20, 6, 10))
                                {
                                    state->ChartView.SubAtr = !state->ChartView.SubAtr;
                                    state->Engine.Prefs.ShowSubAtr = state->ChartView.SubAtr;
                                    Trade::SaveEngineState(&state->Engine);
                                }

                                UI::MakeElement(S("tb_sep_tact"), UI::ElementOptions{}
                                                                      .Width(UI::SizePixels(1))
                                                                      .Height(UI::SizePixels(13))
                                                                      .Margin(UI::Margin(0, 2))
                                                                      .BackgroundColor(Endfield::SubtleRingColor()));

                                if (BuildToolbarPill(S("btn_chart_fills"), Trade::Tr(lang, S("成交点"), S("FILLS")),
                                                     state->ChartView.ShowFillMarkers, true, 20, 6, 10))
                                {
                                    state->ChartView.ShowFillMarkers = !state->ChartView.ShowFillMarkers;
                                    state->Engine.Prefs.ShowFillMarkers = state->ChartView.ShowFillMarkers;
                                    Trade::SaveEngineState(&state->Engine);
                                }

                                if (BuildToolbarPill(S("btn_chart_ruler"), Trade::Tr(lang, S("测距"), S("RULER")),
                                                     state->ChartView.RulerModeActive, true, 20, 6, 10))
                                {
                                    state->ChartView.RulerModeActive = !state->ChartView.RulerModeActive;
                                }

                                if (!state->Engine.Prefs.ShowRightOrderRail && state->Engine.Mode == Trade::TradingMode::Sim &&
                                    UI::GetWindowSize().Width >= 1460)
                                {
                                    const SChar* ordHint =
                                        Trade::Tr(lang, S("滚轮缩放 · 右键/空格 图上开单"), S("WHEEL ZOOM · R-CLICK / SPACE ORDER"));
                                    UI::Text(S("ord_hint"), FrameText(ordHint),
                                             UI::TextOptions{}
                                                 .FlexShrink(0)
                                                 .Margin(UI::Margin(0, 0, 0, 4))
                                                 .FontSize(9)
                                                 .FontFamily(Endfield::FontForText(ordHint, true))
                                                 .FontColor(Endfield::SteelText())
                                                 .TextWrap(UI::TextWrap::NoWrap));
                                }
                            }
                            UI::EndContainer();

                            UI::BeginContainer(S("zoom_rhs"),
                                               UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(3));
                            {
                                const bool viewModified = (state->ChartView.VisibleBars != 64 || state->ChartView.PanBars > 0);
                                if (BuildToolbarPill(S("btn_zoom_reset"), Trade::Tr(lang, S("重置"), S("RESET")), viewModified, true, 20, 7,
                                                     10))
                                {
                                    Trade::Charts::ResetChartViewport(&state->ChartView);
                                }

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

                // Right inside Center: OrderBook Depth Ladder + Compact 24h Market Telemetry Card Below
                UI::BeginContainer(S("market_side_col"),
                                   UI::ElementOptions{}.FlexShrink(0).Width(UI::SizePixels(252)).Height(UI::SizeFill()).Column().Gap(6));
                {
                    const f64 pickedBookPx =
                        Trade::Charts::BuildOrderBookPanel(S("orderbook_panel"), &state->Engine, state->ChartView.UseChinese);
                    if (pickedBookPx > 0.0)
                    {
                        state->TicketType = Trade::OrderType::Limit;
                        state->TicketPrice = Trade::SnapPriceToTick(pickedBookPx, spec.TickSize);
                        if (state->TicketQtyInUsdt && state->TicketPrice > 0.0)
                        {
                            state->TicketQty = Trade::SnapQtyToLot((state->TicketUsdtDraft + 1e-9) / state->TicketPrice, spec.LotSize);
                        }
                        ResetNumberFieldState(state->PriceField);
                        if (!state->Engine.Prefs.ShowRightOrderRail && state->Engine.Mode == Trade::TradingMode::Sim)
                        {
                            state->ChartPostOnly = false;
                            Trade::Charts::OpenChartOrderAtPrice(&state->Engine, &state->ChartView, pickedBookPx);
                            state->ChartDraftWasActive = state->ChartView.Draft.Active;
                            ResetChartOrderFields(state);
                        }
                    }

                    BuildOrderBookTelemetryCard(state, instIdx, spec);
                }
                UI::EndContainer();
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
