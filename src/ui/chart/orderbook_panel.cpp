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
            if (effH >= 228) return 4u;
            if (effH >= 182) return 3u;
            return 2u;
        }

        u32 ComputeTradesRowCapacity(i32 effH, bool compact)
        {
            const i32 chromeH = compact ? 52 : 60;
            const i32 pitchH = compact ? 16 : 19;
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
            const Color textCol = active ? Endfield::TitleText() : Endfield::SecondaryText();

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
                                      .PixelSnapping(false)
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

        void RenderOrderBookRowDepth(UI::Element* el, f32 frac, Color barColor)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const f32 w = (f32)(box.Right - box.Left);
            const f32 h = (f32)(box.Bottom - box.Top);
            if (w <= 2.0f || h <= 2.0f) return;

            const f32 hotT = el->State.SampleHotT();
            if (hotT > 0.005f)
            {
                const Color hoverBg = Endfield::IsDark() ? Color(255, 255, 255, (u8)(20.0f * hotT)) : Color(15, 15, 15, (u8)(16.0f * hotT));
                Renderer::FillRect(box, hoverBg);
            }

            const f32 clamped = Internal::ClampF32(frac, 0.03f, 1.0f);
            const f32 barW = w * clamped;
            const f32 x0 = (f32)box.Right - barW;
            const f32 x1 = (f32)box.Right;
            const f32 y0 = (f32)box.Top;
            const f32 y1 = (f32)box.Bottom;

            Renderer::PathBuilder pb(UI::GetArena(), 5);
            pb.MoveTo(x0, y0).LineTo(x1, y0).LineTo(x1, y1).LineTo(x0, y1).Close();
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Fill(barColor.WithOpacity(0.18f + 0.08f * hotT)));

            Renderer::PathBuilder edge(UI::GetArena(), 2);
            edge.MoveTo(x0, y0).LineTo(x0, y1);
            Renderer::DrawPath(edge.View(), Renderer::PathStyle{}.Stroke(barColor.WithOpacity(0.45f + 0.25f * hotT), 1.2f));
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

        void RenderTradeRowBg(UI::Element* el)
        {
            const f32 hotT = el->State.SampleHotT();
            if (hotT <= 0.005f) return;

            const Rect32 box = el->Geometry.BorderRect;
            if (box.Right - box.Left <= 4 || box.Bottom - box.Top <= 2) return;

            const Color hoverBg = Endfield::IsDark() ? Color(255, 255, 255, (u8)(20.0f * hotT)) : Color(15, 15, 15, (u8)(16.0f * hotT));
            Renderer::FillRect(box, hoverBg);

            bool isBuy = true;
            for (u32 i = 0; i < MaxRecentTrades; i++)
            {
                if (g_obAnim.TradeRowId[i] == el->ID.Value)
                {
                    isBuy = (g_obAnim.TradeRowSide[i] == (u8)OrderSide::Buy);
                    break;
                }
            }
            const Color pipCol = (isBuy ? Endfield::PositiveInk() : Endfield::NegativeInk()).WithOpacity(0.85f * hotT);
            Renderer::FillRect({box.Left, box.Top + 2, box.Left + 2, box.Bottom - 2}, pipCol);
        }

        void RenderObiTrackBg(UI::Element* el)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const f32 w = (f32)(box.Right - box.Left);
            const f32 h = (f32)(box.Bottom - box.Top);
            if (w <= 4.0f || h <= 1.0f) return;

            if (!g_obAnim.HasAnyDepth)
            {
                Renderer::FillRect(box, Endfield::SubtleRingColor());
                return;
            }

            const f32 gap = 2.0f;
            const f32 bidW = Internal::ClampF32((w - gap) * g_obAnim.BidShareFrac, 2.0f, Internal::MaxF32(2.0f, w - gap - 2.0f));
            const f32 x0 = (f32)box.Left;
            const f32 xSplit = x0 + bidW;
            const f32 xAsk0 = Internal::MinF32((f32)box.Right, xSplit + gap);
            const f32 y0 = (f32)box.Top;
            const f32 y1 = (f32)box.Bottom;

            Renderer::PathBuilder pbBid(UI::GetArena(), 5);
            pbBid.MoveTo(x0, y0).LineTo(xSplit, y0).LineTo(xSplit, y1).LineTo(x0, y1).Close();
            Renderer::DrawPath(pbBid.View(), Renderer::PathStyle{}.Fill(Endfield::PositiveInk()));

            if ((f32)box.Right > xAsk0)
            {
                Renderer::PathBuilder pbAsk(UI::GetArena(), 5);
                pbAsk.MoveTo(xAsk0, y0).LineTo((f32)box.Right, y0).LineTo((f32)box.Right, y1).LineTo(xAsk0, y1).Close();
                Renderer::DrawPath(pbAsk.View(), Renderer::PathStyle{}.Fill(Endfield::NegativeInk()));
            }
        }
    } // namespace

    f64 BuildOrderBookPanel(const SChar* id, const EngineState* eng, bool useChinese)
    {
        f64 clickedPrice = 0.0;
        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];

        // Adapt visible depth levels (up to 10+10 from 12-level book) or trade tape rows cleanly to actual panel height
        if (g_obAnim.PanelElementId != 0)
        {
            if (const UI::Element* prevPanel = UI::GetElement(UI::ElementID(g_obAnim.PanelElementId)))
            {
                const i32 prevH = prevPanel->Geometry.BorderRect.Bottom - prevPanel->Geometry.BorderRect.Top;
                if (prevH > 40) g_obAnim.LastPanelH = prevH;
            }
        }
        const i32 winH = UI::GetWindowSize().Height;
        const i32 effH = g_obAnim.LastPanelH > 40 ? g_obAnim.LastPanelH : (winH >= 880 ? 305 : (winH >= 760 ? 185 : 150));
        const u32 rawLevels = ComputeOrderBookLevelTier(effH);
        const u32 levels = rawLevels <= MaxBookLevels ? rawLevels : MaxBookLevels;
        const bool compact = (effH < 302);
        const bool ultraTight = (effH < 198);
        const u16 modeBtnH = compact ? 18 : 20;
        const u16 rowH = !compact ? 17 : (ultraTight ? 14 : 15);
        const u16 padV = !compact ? 5 : (ultraTight ? 3 : 4);
        const u16 gapV = compact ? 1 : 2;
        const u16 midPadV = compact ? 2 : 3;
        const i32 obiTopMargin = compact ? 1 : 3;
        const bool showObi = (effH >= 155);

        const bool awaitingLiveBook = (!UI::IsAutomated() && eng->MarketStreamMode != StreamMode::OfflineSim && !eng->HasLiveBook[instIdx]);

        const u32 askShow = awaitingLiveBook ? 0u : (book.AskCount < levels ? book.AskCount : levels);
        const u32 bidShow = awaitingLiveBook ? 0u : (book.BidCount < levels ? book.BidCount : levels);
        const bool hasAsks = (askShow > 0 && book.Asks[0].Price > 0.0);
        const bool hasBids = (bidShow > 0 && book.Bids[0].Price > 0.0);
        const bool hasBothSides = (hasAsks && hasBids);
        const bool hasAnyDepth = (hasAsks || hasBids);

        const f64 maxAskCum = hasAsks ? book.Asks[askShow - 1].CumSize : 0.0;
        const f64 maxBidCum = hasBids ? book.Bids[bidShow - 1].CumSize : 0.0;
        const f64 safeMaxCum = Internal::MaxF(1e-9, Internal::MaxF(maxAskCum, maxBidCum));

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
        }
        else
        {
            const bool snapNow = (!g_obAnim.Initialized || !g_obAnim.WasLiveBook || g_obAnim.BoundInstIdx != instIdx || reduced);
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
                    Internal::DampF32(g_obAnim.AskDepthFrac[i], target, 18.0f, dt, 0.006f, reduced, obMoving);
            }
            for (u32 i = 0; i < bidShow && i < MaxBookLevels; i++)
            {
                const f32 target = Internal::ClampF32((f32)(book.Bids[i].CumSize / safeMaxCum), 0.04f, 1.0f);
                if (snapNow)
                    g_obAnim.BidDepthFrac[i] = target;
                else
                    Internal::DampF32(g_obAnim.BidDepthFrac[i], target, 18.0f, dt, 0.006f, reduced, obMoving);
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
                    Internal::DampF32(g_obAnim.BidShareFrac, targetBidShare, 16.0f, dt, 0.006f, reduced, obMoving);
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
                                                          .BackgroundColor(Endfield::WellBg())
                                                          .Border(UI::Border(1))
                                                          .BorderColor(Endfield::RingColor()));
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
                                                                             .PixelSnapping(false)
                                                                             .RenderBackground(RenderAskDepthRowBg));
                        {
                            UI::Text(S("px"), FrameText(pxTxt),
                                     UI::TextOptions{}
                                         .FontSize(ultraTight ? 10 : 11)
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

                UI::BeginContainer(S("ob_mid"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .Padding(UI::Padding(midPadV, 6))
                                                    .Row()
                                                    .AlignItems(UI::AlignItems::Center)
                                                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                    .BackgroundColor(Endfield::Tokens::CounterBg)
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
                                                                             .PixelSnapping(false)
                                                                             .RenderBackground(RenderBidDepthRowBg));
                        {
                            UI::Text(S("px"), FrameText(pxTxt),
                                     UI::TextOptions{}
                                         .FontSize(ultraTight ? 10 : 11)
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
                        S("obi_box"), UI::ElementOptions{}.Width(UI::SizeFill()).Margin(UI::Margin(obiTopMargin, 0, 0, 0)).Column().Gap(1));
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
                                                        .Height(UI::SizePixels(compact ? 4 : 5))
                                                        .PixelSnapping(false)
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
                // Time & Sales (TRADES) Mode
                UI::BeginContainer(S("tr_hdr"), UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(0, 4)).Row().Gap(4));
                {
                    UI::Text(S("h_px"), FrameText(useChinese ? S("价格") : S("PRICE")),
                             UI::TextOptions{}
                                 .FlexGrow(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(9)
                                 .FontFamily(labelFont)
                                 .FontColor(Endfield::SteelText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                    UI::Text(S("h_sz"), FrameText(useChinese ? S("数量") : S("SIZE")),
                             UI::TextOptions{}
                                 .Width(UI::SizePixels(62))
                                 .FontSize(9)
                                 .FontFamily(labelFont)
                                 .FontColor(Endfield::SteelText())
                                 .TextAlign(Renderer::TextAlign::MiddleRight)
                                 .TextWrap(UI::TextWrap::NoWrap));
                    UI::Text(S("h_tm"), FrameText(useChinese ? S("时间") : S("TIME")),
                             UI::TextOptions{}
                                 .Width(UI::SizePixels(52))
                                 .FontSize(9)
                                 .FontFamily(labelFont)
                                 .FontColor(Endfield::SteelText())
                                 .TextAlign(Renderer::TextAlign::MiddleRight)
                                 .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                const i32 rawTrCount = awaitingLiveBook ? 0 : Internal::MinI32((i32)eng->RecentTradeCounts[instIdx], (i32)MaxRecentTrades);
                const u32 availTrades = rawTrCount > 0 ? (u32)rawTrCount : 0u;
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
                                     .FontColor(Endfield::SteelText())
                                     .TextWrap(UI::TextWrap::NoWrap));
                    }
                    UI::EndContainer();
                }
                else
                {
                    for (u32 i = 0; i < showTrades; i++)
                    {
                        const MarketTradeItem& tr = eng->RecentTrades[instIdx][i];
                        SChar rowId[24], pxTxt[28], szTxt[24], tmTxt[16];
                        SStr_Format(rowId, S("trade_row_%u"), i);
                        FormatPrice(pxTxt, 28, tr.Price, spec.TickSize);
                        FormatQty(szTxt, 24, tr.Size);
                        FormatTradeTimeHms(tmTxt, 16, tr.TimestampMs);

                        const Color pxCol = (tr.Side == OrderSide::Buy) ? Endfield::PositiveText() : Endfield::NegativeText();
                        UI::Element& rowEl = UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                                              .Width(UI::SizeFill())
                                                                                              .Height(UI::SizePixels(trRowH))
                                                                                              .Row()
                                                                                              .AlignItems(UI::AlignItems::Center)
                                                                                              .Padding(UI::Padding(0, 4))
                                                                                              .Gap(4)
                                                                                              .Hoverable()
                                                                                              .Clickable()
                                                                                              .SuppressInteractionOverlays()
                                                                                              .PixelSnapping(false)
                                                                                              .RenderBackground(RenderTradeRowBg));
                        {
                            UI::Text(S("px"), FrameText(pxTxt),
                                     UI::TextOptions{}
                                         .FlexGrow(1)
                                         .MinWidth(UI::SizePixels(0))
                                         .FontSize(compact ? 10 : 11)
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
                                         .FontColor(Endfield::BodyText())
                                         .TextAlign(Renderer::TextAlign::MiddleRight)
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap)
                                         .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            UI::Text(S("tm"), FrameText(tmTxt),
                                     UI::TextOptions{}
                                         .Width(UI::SizePixels(52))
                                         .FontSize(9)
                                         .FontFamily(Endfield::MonoFontFamily())
                                         .FontColor(Endfield::SteelText())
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
        }
        UI::EndContainer();

        g_obAnim.PanelElementId = panelEl.ID.Value;
        const i32 retainedH = panelEl.Geometry.BorderRect.Bottom - panelEl.Geometry.BorderRect.Top;
        if (retainedH > 40) g_obAnim.LastPanelH = retainedH;
        if (clickedPrice > 0.0) UI::RequestNextFrame(UI::FrameReason::Animation);
        return clickedPrice;
    }
} // namespace Trade::Charts
