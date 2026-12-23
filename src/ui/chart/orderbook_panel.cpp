#include "ui/chart/chart_internal.h"

namespace Trade::Charts
{
    namespace
    {
        struct OrderBookAnimState
        {
            u32 BoundInstIdx = 0xFFFFFFFFu;
            bool Initialized = false;
            bool WasLiveBook = false;
            bool HasAnyDepth = false;
            u8 PanelMode = 0; // 0 = Book, 1 = Depth, 2 = Trades
            u64 PanelElementId = 0;
            i32 LastPanelH = 0;
            u64 AskRowId[MaxBookLevels] = {};
            u64 BidRowId[MaxBookLevels] = {};
            u64 TradeRowId[MaxRecentTrades] = {};
            u8 TradeRowSide[MaxRecentTrades] = {};
            f32 AskDepthFrac[MaxBookLevels] = {};
            f32 BidDepthFrac[MaxBookLevels] = {};
            f32 BidShareFrac = 0.5f;
            f64 LatchedMaxCum = 0.0;
            f32 TopTradePulseT = 0.0f;

            // Clean 120ms decayed highlight pulse on new top trade arrival (zero glyph/width scrambling, 0% idle CPU when settled)
            u64 LastTopTradeTsMs = 0;
            u64 DecodeStartUs = 0;
        };

        OrderBookAnimState g_obAnim = {};

        u32 ComputeOrderBookLevelTier(i32 effH)
        {
            if (effH >= 492) return 10u;
            if (effH >= 454) return 9u;
            if (effH >= 416) return 8u;
            if (effH >= 378) return 7u;
            if (effH >= 340) return 6u;
            if (effH >= 262) return 5u;
            if (effH >= 216) return 4u;
            if (effH >= 174) return 3u;
            return 2u;
        }

        u32 ComputeTradesRowCapacity(i32 effH, bool compact)
        {
            const i32 chromeH = compact ? 64 : 72;
            const i32 pitchH = compact ? 17 : 19;
            const i32 fit = (effH - chromeH) / pitchH;
            return (u32)Internal::ClampI32(fit, 3, (i32)MaxRecentTrades);
        }

        void FormatTradeTimeHms(SChar* out, u32 cap, u64 tsMs)
        {
            if (tsMs == 0)
            {
                SStr_Copy(out, cap, S("--:--:--"));
                return;
            }
            const i64 totalSec = (i64)((tsMs + (u64)Trade::kDisplayUtcOffsetMs) / 1000ull);
            const i64 modSec = totalSec % 86400LL;
            const u64 secOfDay = (u64)(modSec >= 0 ? modSec : modSec + 86400LL);
            const u32 hh = (u32)(secOfDay / 3600ull);
            const u32 mm = (u32)((secOfDay % 3600ull) / 60ull);
            const u32 ss = (u32)(secOfDay % 60ull);
            SStr_Format(out, cap, S("%02u:%02u:%02u"), hh, mm, ss);
        }

        bool BuildOrderBookModeTab(const SChar* id, const SChar* label, bool active, u16 heightPx)
        {
            const UI::ElementRenderFn bgFn = active ? Endfield::RenderActiveModeBtnBg : Endfield::RenderToolbarPillBg;
            const Color textCol = active ? Endfield::ActivePlateText() : Endfield::SecondaryText();

            UI::Button::Begin(id, UI::Button::Options{}
                                      .FlexGrow(1)
                                      .MinWidth(UI::SizePixels(0))
                                      .Height(UI::SizePixels(heightPx))
                                      .Padding(UI::Padding(0, 4))
                                      .Border(UI::Border(0))
                                      .BackgroundColor(Color(0, 0, 0, 0))
                                      .JustifyContent(UI::JustifyContent::Center)
                                      .AlignItems(UI::AlignItems::Center)
                                      .KeyboardFocusable(false)
                                      .SuppressInteractionOverlays()
                                      .RenderBackground(bgFn));
            {
                UI::TextOptions txtOpts{};
                txtOpts.FontSize(9).FontFamily(Endfield::FontForText(label, false)).FontColor(textCol).TextWrap(UI::TextWrap::NoWrap);
                if (active) txtOpts.Bold();
                UI::Text(S("lbl"), FrameText(label), txtOpts);
            }
            return UI::Button::End().Activated();
        }

        // Approved Style-A Clarity: 0.17 Alpha Fill + Sharp 2px Leading Edge (capped to 58% width clear of left PRICE digits)
        void RenderOrderBookRowDepth(UI::Element* el, f32 frac, Color barColor)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const i32 w = box.Right - box.Left;
            const i32 h = box.Bottom - box.Top;
            if (w <= 2 || h <= 2) return;

            const f32 hotT = el->State.SampleHotT();
            if (hotT > 0.005f)
            {
                const Color hoverBg = Endfield::IsDark() ? Color(255, 255, 255, (u8)(18.0f * hotT)) : Color(16, 18, 16, (u8)(14.0f * hotT));
                Renderer::FillRect(box, hoverBg);
            }

            const i32 maxBarW = Internal::MaxI32(12, (w * 58) / 100);
            const f32 clamped = Internal::ClampF32(frac, 0.04f, 1.0f);
            const i32 barW = Internal::ClampI32((i32)roundf((f32)maxBarW * clamped), 3, maxBarW);
            const i32 x0 = Internal::MaxI32(box.Left, box.Right - barW);

            Renderer::FillRect({x0, box.Top + 1, box.Right, box.Bottom - 1}, barColor.WithOpacity(0.17f + 0.07f * hotT));
            Renderer::FillRect({x0, box.Top + 1, Internal::MinI32(box.Right, x0 + 2), box.Bottom - 1}, barColor);
        }

        void RenderAskDepthRowBg(UI::Element* el)
        {
            f32 frac = 0.05f;
            for (u32 i = 0; i < MaxBookLevels; i++)
            {
                if (g_obAnim.AskRowId[i] == el->ID.Value)
                {
                    frac = g_obAnim.AskDepthFrac[i];
                    break;
                }
            }
            RenderOrderBookRowDepth(el, frac, Endfield::NegativeInk());
        }

        void RenderBidDepthRowBg(UI::Element* el)
        {
            f32 frac = 0.05f;
            for (u32 i = 0; i < MaxBookLevels; i++)
            {
                if (g_obAnim.BidRowId[i] == el->ID.Value)
                {
                    frac = g_obAnim.BidDepthFrac[i];
                    break;
                }
            }
            RenderOrderBookRowDepth(el, frac, Endfield::PositiveInk());
        }

        void RenderRecessedTermWellFg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            if (r.Right - r.Left > 20 && r.Bottom - r.Top > 20)
            {
                Endfield::DrawLCorner({r.Left + 2, r.Top + 2, r.Right - 2, r.Bottom - 2}, Color(0x5A625E), 7, true);
            }
        }

        void RenderTradeRowBg(UI::Element* el)
        {
            const Rect32 box = el->Geometry.BorderRect;
            if (box.Right - box.Left <= 4 || box.Bottom - box.Top <= 2) return;

            bool isBuy = true;
            bool isTopRow = false;
            for (u32 i = 0; i < MaxRecentTrades; i++)
            {
                if (g_obAnim.TradeRowId[i] == el->ID.Value)
                {
                    isBuy = (g_obAnim.TradeRowSide[i] == (u8)OrderSide::Buy);
                    isTopRow = (i == 0);
                    break;
                }
            }

            if (isTopRow && g_obAnim.TopTradePulseT > 0.01f)
            {
                const Color pulseCol = isBuy ? Endfield::Tokens::Green : Endfield::Tokens::Red;
                Renderer::FillRect(box, pulseCol.WithOpacity(0.14f * g_obAnim.TopTradePulseT));
            }

            const f32 hotT = el->State.SampleHotT();
            if (hotT > 0.005f)
            {
                Renderer::FillRect(box, Color(255, 255, 255, (u8)(18.0f * hotT)));
            }

            const Color sideCol = isBuy ? Endfield::Tokens::Green : Endfield::Tokens::Red;
            Renderer::FillRect({box.Left, box.Top + 2, box.Left + 2, box.Bottom - 2}, sideCol.WithOpacity(0.68f + 0.32f * hotT));
        }

        // Prototype v3 Signature 24-Cell 1-Bit PWM OBI Barcode Spread Gauge
        void RenderObiTrackBg(UI::Element* el)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const i32 w = box.Right - box.Left;
            const i32 h = box.Bottom - box.Top;
            if (w <= 24 || h <= 1) return;

            constexpr i32 kCells = 24;
            constexpr i32 kGap = 2;
            const i32 bidCells =
                g_obAnim.HasAnyDepth ? Internal::ClampI32((i32)roundf(g_obAnim.BidShareFrac * (f32)kCells), 1, kCells - 1) : 0;
            const i32 usableW = Internal::MaxI32(kCells, w - (kCells - 1) * kGap);

            for (i32 c = 0; c < kCells; c++)
            {
                const i32 c0 = box.Left + (usableW * c) / kCells + c * kGap;
                const i32 c1 = (c + 1 == kCells) ? box.Right : (box.Left + (usableW * (c + 1)) / kCells + c * kGap);
                if (c1 <= c0) continue;
                const Color cellCol =
                    !g_obAnim.HasAnyDepth ? Color(0x252927) : (c < bidCells ? Endfield::PositiveInk() : Endfield::NegativeInk());
                Renderer::FillRect({c0, box.Top, c1, box.Bottom}, cellCol);
            }
        }
    } // namespace

    f64 BuildOrderBookPanel(const SChar* id, const EngineState* eng, bool useChinese)
    {
        f64 clickedPrice = 0.0;
        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];

        if (g_obAnim.PanelElementId != 0)
        {
            if (const UI::Element* prevPanel = UI::GetElement(UI::ElementID(g_obAnim.PanelElementId)))
            {
                const i32 prevH = prevPanel->Geometry.BorderRect.Bottom - prevPanel->Geometry.BorderRect.Top;
                if (prevH > 40) g_obAnim.LastPanelH = prevH;
            }
        }
        const i32 winH = UI::GetWindowSize().Height;
        const i32 effH = g_obAnim.LastPanelH > 40 ? g_obAnim.LastPanelH : (winH >= 880 ? 280 : (winH >= 760 ? 190 : 155));
        const u32 rawLevels = ComputeOrderBookLevelTier(effH);
        const u32 levels = rawLevels <= MaxBookLevels ? rawLevels : MaxBookLevels;
        const bool compact = (effH < 302);
        const bool ultraTight = (effH < 198);
        const u16 modeBtnH = compact ? 18 : 20;
        const u16 rowH = !compact ? 17 : (ultraTight ? 14 : 15);
        const u16 padV = !compact ? 5 : (ultraTight ? 3 : 4);
        const u16 gapV = compact ? 1 : 2;
        const u16 midPadV = compact ? 2 : 3;
        const i32 obiTopMargin = compact ? 1 : 2;
        const bool showObi = (effH >= 150);

        const bool awaitingLiveBook = (!UI::IsAutomated() && eng->MarketStreamMode != StreamMode::OfflineSim && !eng->HasLiveBook[instIdx]);

        const u32 askShow = awaitingLiveBook ? 0u : (book.AskCount < levels ? book.AskCount : levels);
        const u32 bidShow = awaitingLiveBook ? 0u : (book.BidCount < levels ? book.BidCount : levels);
        const bool hasAsks = (askShow > 0 && book.Asks[0].Price > 0.0);
        const bool hasBids = (bidShow > 0 && book.Bids[0].Price > 0.0);
        const bool hasBothSides = (hasAsks && hasBids);
        const bool hasAnyDepth = (hasAsks || hasBids);

        const f64 maxAskCum = hasAsks ? book.Asks[askShow - 1].CumSize : 0.0;
        const f64 maxBidCum = hasBids ? book.Bids[bidShow - 1].CumSize : 0.0;
        const f64 rawMaxCum = Internal::MaxF(1e-9, Internal::MaxF(maxAskCum, maxBidCum));

        const f32 dt = Internal::SampleFrameDt();
        const bool reduced = Internal::IsMotionReduced();
        bool obMoving = false;
        f64 bidSharePct = 50.0;

        if (awaitingLiveBook)
        {
            g_obAnim.BoundInstIdx = instIdx;
            g_obAnim.Initialized = false;
            g_obAnim.WasLiveBook = false;
            g_obAnim.HasAnyDepth = false;
            g_obAnim.LatchedMaxCum = 0.0;
            g_obAnim.TopTradePulseT = 0.0f;
        }
        else
        {
            const bool instSwitched = (g_obAnim.BoundInstIdx != instIdx);
            const bool snapNow = (!g_obAnim.Initialized || !g_obAnim.WasLiveBook || instSwitched || reduced);
            if (instSwitched)
            {
                g_obAnim.LastTopTradeTsMs = 0;
                g_obAnim.DecodeStartUs = 0;
                g_obAnim.TopTradePulseT = 0.0f;
            }
            if (snapNow || g_obAnim.LatchedMaxCum <= 1e-9 || rawMaxCum > g_obAnim.LatchedMaxCum * 1.02 ||
                rawMaxCum < g_obAnim.LatchedMaxCum * 0.82)
            {
                g_obAnim.LatchedMaxCum = rawMaxCum;
            }
            const f64 safeMaxCum = Internal::MaxF(1e-9, g_obAnim.LatchedMaxCum);

            g_obAnim.BoundInstIdx = instIdx;
            g_obAnim.Initialized = true;
            g_obAnim.WasLiveBook = true;
            g_obAnim.HasAnyDepth = hasAnyDepth;

            for (u32 i = 0; i < askShow && i < MaxBookLevels; i++)
            {
                const f32 target = Internal::ClampF32((f32)(book.Asks[i].CumSize / safeMaxCum), 0.04f, 1.0f);
                if (snapNow)
                    g_obAnim.AskDepthFrac[i] = target;
                else
                    Internal::DampF32(g_obAnim.AskDepthFrac[i], target, 28.0f, dt, 0.0012f, reduced, obMoving);
            }
            for (u32 i = 0; i < bidShow && i < MaxBookLevels; i++)
            {
                const f32 target = Internal::ClampF32((f32)(book.Bids[i].CumSize / safeMaxCum), 0.04f, 1.0f);
                if (snapNow)
                    g_obAnim.BidDepthFrac[i] = target;
                else
                    Internal::DampF32(g_obAnim.BidDepthFrac[i], target, 28.0f, dt, 0.0012f, reduced, obMoving);
            }

            if (hasBothSides)
                bidSharePct = Internal::MinF(95.0, Internal::MaxF(5.0, 50.0 + book.ImbalancePct * 0.5));
            else if (hasBids)
                bidSharePct = 95.0;
            else if (hasAsks)
                bidSharePct = 5.0;

            if (hasAnyDepth)
            {
                const f32 targetBidShare = (f32)(bidSharePct * 0.01);
                if (snapNow)
                    g_obAnim.BidShareFrac = targetBidShare;
                else
                    Internal::DampF32(g_obAnim.BidShareFrac, targetBidShare, 24.0f, dt, 0.0012f, reduced, obMoving);
            }
        }

        if (g_obAnim.PanelMode == 0 && obMoving) UI::RequestNextFrame(UI::FrameReason::Animation);

        const Font::Family labelFont = useChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();

        UI::Element& panelEl = UI::BeginContainer(id, UI::ElementOptions{}
                                                          .Width(UI::SizeFill())
                                                          .FlexGrow(1)
                                                          .MinHeight(UI::SizePixels(0))
                                                          .Overflow(UI::Overflow::Hidden)
                                                          .Column()
                                                          .Gap(gapV)
                                                          .Padding(UI::Padding(padV, 8))
                                                          .BackgroundColor(Endfield::PanelBg())
                                                          .Border(UI::Border(1))
                                                          .BorderColor(Endfield::CadLineColor()));
        {
            // Tri-Mode Switch: [盘口 | 深度 | 逐笔] / [BOOK | DEPTH | TRADES]
            UI::BeginContainer(S("ob_mode_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(3));
            {
                if (BuildOrderBookModeTab(S("tab_ob_book"), useChinese ? S("盘口") : S("BOOK"), g_obAnim.PanelMode == 0, modeBtnH))
                {
                    g_obAnim.PanelMode = 0;
                }
                if (BuildOrderBookModeTab(S("tab_ob_depth"), useChinese ? S("深度") : S("DEPTH"), g_obAnim.PanelMode == 1, modeBtnH))
                {
                    g_obAnim.PanelMode = 1;
                }
                if (BuildOrderBookModeTab(S("tab_ob_trades"), useChinese ? S("逐笔") : S("TRADES"), g_obAnim.PanelMode == 2, modeBtnH))
                {
                    g_obAnim.PanelMode = 2;
                    if (!UI::IsAutomated() && !reduced) g_obAnim.DecodeStartUs = UI::GetFrameTimeUs();
                }
            }
            UI::EndContainer();

            if (g_obAnim.PanelMode == 0)
            {
                UI::BeginContainer(S("ob_hdr"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).Row().JustifyContent(UI::JustifyContent::SpaceBetween));
                {
                    UI::Text(S("h_px"), FrameText(useChinese ? S("价格 (USDT)") : S("PRICE (USDT)")),
                             UI::TextOptions{}
                                 .FontSize(9)
                                 .FontFamily(labelFont)
                                 .FontColor(Endfield::SteelText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                    UI::Text(S("h_sz"), FrameText(useChinese ? S("数量 / 深度") : S("SIZE / DEPTH")),
                             UI::TextOptions{}
                                 .FontSize(9)
                                 .FontFamily(labelFont)
                                 .FontColor(Endfield::SteelText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                for (i32 i = (i32)levels - 1; i >= 0; i--)
                {
                    const bool validLvl = ((u32)i < askShow && book.Asks[i].Price > 0.0);
                    SChar rowId[24], pxTxt[28], szTxt[28];
                    SStr_Format(rowId, S("ask_%d"), i);
                    if (validLvl)
                    {
                        FormatPrice(pxTxt, 28, book.Asks[i].Price, spec.TickSize);
                        FormatQty(szTxt, 28, book.Asks[i].Size);

                        UI::Element& rowEl =
                            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                             .Width(UI::SizeFill())
                                                                             .Height(UI::SizePixels(rowH))
                                                                             .Row()
                                                                             .AlignItems(UI::AlignItems::Center)
                                                                             .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                             .Padding(UI::Padding(0, 4))
                                                                             .Hoverable()
                                                                             .Clickable()
                                                                             .SuppressInteractionOverlays()
                                                                             .RenderBackground(RenderAskDepthRowBg));
                        {
                            UI::Text(S("px"), FrameText(pxTxt),
                                     UI::TextOptions{}
                                         .FontSize(ultraTight ? 10 : 11)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::NegativeText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(szTxt),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::BodyText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        const UI::ElementResult rowRes = UI::EndContainer();
                        if ((u32)i < MaxBookLevels) g_obAnim.AskRowId[(u32)i] = rowEl.ID.Value;
                        if (rowRes.Activated()) clickedPrice = book.Asks[i].Price;
                    }
                    else
                    {
                        UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                         .Width(UI::SizeFill())
                                                                         .Height(UI::SizePixels(rowH))
                                                                         .Row()
                                                                         .AlignItems(UI::AlignItems::Center)
                                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                         .Padding(UI::Padding(0, 4)));
                        {
                            UI::Text(S("px"), FrameText(S("--")),
                                     UI::TextOptions{}
                                         .FontSize(ultraTight ? 10 : 11)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::SteelText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(S("--")),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::SteelText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        UI::EndContainer();
                    }
                }

                // Central Spread & Mid Price Plate
                UI::BeginContainer(S("ob_mid"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .Padding(UI::Padding(midPadV, 6))
                                                    .Row()
                                                    .AlignItems(UI::AlignItems::Center)
                                                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                    .BackgroundColor(Endfield::Tokens::ObsidianBezel)
                                                    .Border(UI::Border(1))
                                                    .BorderColor(Endfield::Tokens::DarkRing));
                {
                    SChar midPx[32], sprTxt[40];
                    if (!awaitingLiveBook && spec.LastPrice > 0.0)
                        FormatPrice(midPx, 32, spec.LastPrice, spec.TickSize);
                    else
                        SStr_Copy(midPx, 32, S("--"));

                    if (hasBothSides)
                    {
                        if (useChinese)
                            SStr_Format(sprTxt, S("点差 %.1f bps"), book.SpreadBps);
                        else
                            SStr_Format(sprTxt, S("SPR %.1f bps"), book.SpreadBps);
                    }
                    else
                    {
                        SStr_Copy(sprTxt, 40, useChinese ? S("点差 --") : S("SPR --"));
                    }
                    UI::Text(S("last"), FrameText(midPx),
                             UI::TextOptions{}
                                 .FontSize(compact ? 12 : 13)
                                 .Bold()
                                 .FontFamily(Endfield::MonoFontFamily())
                                 .FontColor(Endfield::Tokens::Yellow)
                                 .TabularNums(true)
                                 .TextWrap(UI::TextWrap::NoWrap));
                    UI::Text(S("spr"), FrameText(sprTxt),
                             UI::TextOptions{}
                                 .FontSize(9)
                                 .FontFamily(labelFont)
                                 .FontColor(Endfield::Tokens::DarkSteel)
                                 .TabularNums(true)
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                for (u32 i = 0; i < levels; i++)
                {
                    const bool validLvl = (i < bidShow && book.Bids[i].Price > 0.0);
                    SChar rowId[24], pxTxt[28], szTxt[28];
                    SStr_Format(rowId, S("bid_%u"), i);
                    if (validLvl)
                    {
                        FormatPrice(pxTxt, 28, book.Bids[i].Price, spec.TickSize);
                        FormatQty(szTxt, 28, book.Bids[i].Size);

                        UI::Element& rowEl =
                            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                             .Width(UI::SizeFill())
                                                                             .Height(UI::SizePixels(rowH))
                                                                             .Row()
                                                                             .AlignItems(UI::AlignItems::Center)
                                                                             .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                             .Padding(UI::Padding(0, 4))
                                                                             .Hoverable()
                                                                             .Clickable()
                                                                             .SuppressInteractionOverlays()
                                                                             .RenderBackground(RenderBidDepthRowBg));
                        {
                            UI::Text(S("px"), FrameText(pxTxt),
                                     UI::TextOptions{}
                                         .FontSize(ultraTight ? 10 : 11)
                                         .Bold()
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::PositiveText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(szTxt),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::BodyText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        const UI::ElementResult rowRes = UI::EndContainer();
                        if (i < MaxBookLevels) g_obAnim.BidRowId[i] = rowEl.ID.Value;
                        if (rowRes.Activated()) clickedPrice = book.Bids[i].Price;
                    }
                    else
                    {
                        UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                         .Width(UI::SizeFill())
                                                                         .Height(UI::SizePixels(rowH))
                                                                         .Row()
                                                                         .AlignItems(UI::AlignItems::Center)
                                                                         .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                         .Padding(UI::Padding(0, 4)));
                        {
                            UI::Text(S("px"), FrameText(S("--")),
                                     UI::TextOptions{}
                                         .FontSize(ultraTight ? 10 : 11)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::SteelText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(S("--")),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::SteelText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        UI::EndContainer();
                    }
                }

                if (showObi)
                {
                    UI::BeginContainer(
                        S("obi_box"), UI::ElementOptions{}.Width(UI::SizeFill()).Margin(UI::Margin(obiTopMargin, 0, 0, 0)).Column().Gap(2));
                    {
                        SChar obiLbl[64];
                        if (hasAnyDepth)
                        {
                            if (useChinese)
                                SStr_Format(obiLbl, S("盘口失衡  买 %.0f%% / 卖 %.0f%%"), bidSharePct, 100.0 - bidSharePct);
                            else
                                SStr_Format(obiLbl, S("OBI  B %.0f%%  /  A %.0f%%"), bidSharePct, 100.0 - bidSharePct);
                        }
                        else
                        {
                            SStr_Copy(obiLbl, 64, useChinese ? S("盘口失衡  买 -- / 卖 --") : S("OBI  B --  /  A --"));
                        }

                        UI::Text(S("lbl"), FrameText(obiLbl),
                                 UI::TextOptions{}
                                     .FontSize(9)
                                     .FontFamily(labelFont)
                                     .FontColor(Endfield::SteelText())
                                     .TabularNums(true)
                                     .TextWrap(UI::TextWrap::NoWrap));
                        UI::MakeElement(S("track"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Height(UI::SizePixels(compact ? 5 : 6))
                                                        .RenderBackground(RenderObiTrackBg));
                    }
                    UI::EndContainer();
                }
            }
            else if (g_obAnim.PanelMode == 1)
            {
                clickedPrice = Internal::BuildOrderBookDepthView(spec, book, awaitingLiveBook, useChinese);
            }
            else
            {
                // PulseCard Recessed #0D0F0E TERM // RECENT_TRADES with 7px 4-corner L-ticks & finite 45ms printhead decode
                const i32 rawTrCount = awaitingLiveBook ? 0 : Internal::MinI32((i32)eng->RecentTradeCounts[instIdx], (i32)MaxRecentTrades);
                const u32 availTrades = rawTrCount > 0 ? (u32)rawTrCount : 0u;
                const u64 nowUs = UI::GetFrameTimeUs();

                if (availTrades > 0)
                {
                    const u64 topTs = eng->RecentTrades[instIdx][0].TimestampMs;
                    if (g_obAnim.LastTopTradeTsMs != 0 && topTs != g_obAnim.LastTopTradeTsMs && !UI::IsAutomated() && !reduced)
                    {
                        g_obAnim.DecodeStartUs = nowUs;
                    }
                    g_obAnim.LastTopTradeTsMs = topTs;
                }

                const bool pulsingTop = (!UI::IsAutomated() && !reduced && g_obAnim.DecodeStartUs > 0 && nowUs >= g_obAnim.DecodeStartUs &&
                                         (nowUs - g_obAnim.DecodeStartUs) < 120000ull);
                g_obAnim.TopTradePulseT =
                    pulsingTop ? Internal::ClampF32(1.0f - (f32)(nowUs - g_obAnim.DecodeStartUs) / 120000.0f, 0.0f, 1.0f) : 0.0f;
                if (pulsingTop) UI::RequestNextFrame(UI::FrameReason::Animation);

                UI::BeginContainer(S("term_well"), UI::ElementOptions{}
                                                       .Width(UI::SizeFill())
                                                       .FlexGrow(1)
                                                       .MinHeight(UI::SizePixels(0))
                                                       .Padding(UI::Padding(5, 6))
                                                       .Column()
                                                       .Gap(2)
                                                       .BackgroundColor(Endfield::Tokens::TapeWellDark)
                                                       .Border(UI::Border(1))
                                                       .BorderColor(Color(0x262A28))
                                                       .RenderForeground(RenderRecessedTermWellFg));
                {
                    UI::BeginContainer(S("tr_hdr"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Padding(UI::Padding(0, 4, 3, 4))
                                                        .Row()
                                                        .Gap(4)
                                                        .Border(UI::Border(0, 0, 1, 0))
                                                        .BorderColor(Color(0x1F2422)));
                    {
                        UI::Text(S("h_px"), FrameText(useChinese ? S("ASR-TAPE // 价格") : S("ASR-TAPE // PRICE")),
                                 UI::TextOptions{}
                                     .FlexGrow(1)
                                     .MinWidth(UI::SizePixels(0))
                                     .FontSize(9)
                                     .FontFamily(labelFont)
                                     .FontColor(Color(0x848C88))
                                     .TextWrap(UI::TextWrap::NoWrap));
                        UI::Text(S("h_sz"), FrameText(useChinese ? S("数量") : S("SIZE")),
                                 UI::TextOptions{}
                                     .Width(UI::SizePixels(62))
                                     .FontSize(9)
                                     .FontFamily(labelFont)
                                     .FontColor(Color(0x848C88))
                                     .TextAlign(Renderer::TextAlign::MiddleRight)
                                     .TextWrap(UI::TextWrap::NoWrap));
                        UI::Text(S("h_tm"), FrameText(useChinese ? S("时间") : S("TIME")),
                                 UI::TextOptions{}
                                     .Width(UI::SizePixels(54))
                                     .FontSize(9)
                                     .FontFamily(labelFont)
                                     .FontColor(Color(0x848C88))
                                     .TextAlign(Renderer::TextAlign::MiddleRight)
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    UI::EndContainer();

                    const u32 maxRows = ComputeTradesRowCapacity(effH, compact);
                    const u32 showTrades = availTrades < maxRows ? availTrades : maxRows;
                    const u16 trRowH = compact ? 15 : 17;

                    if (showTrades == 0)
                    {
                        UI::BeginContainer(S("tr_empty"), UI::ElementOptions{}
                                                              .Width(UI::SizeFill())
                                                              .Padding(UI::Padding(10, 4))
                                                              .Row()
                                                              .JustifyContent(UI::JustifyContent::Center));
                        {
                            UI::Text(S("msg"), FrameText(useChinese ? S("暂无逐笔成交数据") : S("NO RECENT TRADES")),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(labelFont)
                                         .FontColor(Color(0x848C88))
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        UI::EndContainer();
                    }
                    else
                    {
                        for (u32 i = 0; i < showTrades; i++)
                        {
                            const MarketTradeItem& tr = eng->RecentTrades[instIdx][i];
                            SChar rowId[24], pxTxt[32], szTxt[28], tmTxt[16];
                            SStr_Format(rowId, S("trade_row_%u"), i);
                            FormatPrice(pxTxt, 32, tr.Price, spec.TickSize);
                            FormatQty(szTxt, 28, tr.Size);
                            FormatTradeTimeHms(tmTxt, 16, tr.TimestampMs);

                            const Color pxCol = (tr.Side == OrderSide::Buy) ? Endfield::Tokens::Green : Endfield::Tokens::RedTextDark;
                            const Color szCol = (i == 0 && pulsingTop)
                                                    ? Color::Lerp(Color(0xECEFEA), Endfield::Tokens::Yellow, g_obAnim.TopTradePulseT)
                                                    : Color(0xECEFEA);

                            UI::Element& rowEl = UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                                                  .Width(UI::SizeFill())
                                                                                                  .Height(UI::SizePixels(trRowH))
                                                                                                  .Row()
                                                                                                  .AlignItems(UI::AlignItems::Center)
                                                                                                  .Padding(UI::Padding(0, 5))
                                                                                                  .Gap(4)
                                                                                                  .Hoverable()
                                                                                                  .Clickable()
                                                                                                  .SuppressInteractionOverlays()
                                                                                                  .RenderBackground(RenderTradeRowBg));
                            {
                                UI::Text(S("px"), FrameText(pxTxt),
                                         UI::TextOptions{}
                                             .FlexGrow(1)
                                             .MinWidth(UI::SizePixels(0))
                                             .FontSize(compact ? 10 : 11)
                                             .Bold()
                                             .FontFamily(Endfield::MonoFontFamily())
                                             .FontColor(pxCol)
                                             .TabularNums(true)
                                             .TextWrap(UI::TextWrap::NoWrap)
                                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                UI::Text(S("sz"), FrameText(szTxt),
                                         UI::TextOptions{}
                                             .Width(UI::SizePixels(62))
                                             .FontSize(10)
                                             .FontFamily(Endfield::MonoFontFamily())
                                             .FontColor(szCol)
                                             .TextAlign(Renderer::TextAlign::MiddleRight)
                                             .TabularNums(true)
                                             .TextWrap(UI::TextWrap::NoWrap)
                                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                UI::Text(S("tm"), FrameText(tmTxt),
                                         UI::TextOptions{}
                                             .Width(UI::SizePixels(54))
                                             .FontSize(9)
                                             .FontFamily(Endfield::MonoFontFamily())
                                             .FontColor(Color(0x747C78))
                                             .TextAlign(Renderer::TextAlign::MiddleRight)
                                             .TabularNums(true)
                                             .TextWrap(UI::TextWrap::NoWrap));
                            }
                            const UI::ElementResult rowRes = UI::EndContainer();

                            g_obAnim.TradeRowId[i] = rowEl.ID.Value;
                            g_obAnim.TradeRowSide[i] = (u8)tr.Side;
                            if (rowRes.Activated() && tr.Price > 0.0) clickedPrice = tr.Price;
                        }
                    }
                }
                UI::EndContainer();
            }
        }
        UI::EndContainer();

        g_obAnim.PanelElementId = panelEl.ID.Value;
        const i32 retainedH = panelEl.Geometry.BorderRect.Bottom - panelEl.Geometry.BorderRect.Top;
        if (retainedH > 40) g_obAnim.LastPanelH = retainedH;
        if (clickedPrice > 0.0) UI::RequestNextFrame(UI::FrameReason::Animation);
        return clickedPrice;
    }
} // namespace Trade::Charts
