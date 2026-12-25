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
            u8 AskOwnMask[MaxBookLevels] = {};
            u8 BidOwnMask[MaxBookLevels] = {};
            f32 AskDepthFrac[MaxBookLevels] = {};
            f32 BidDepthFrac[MaxBookLevels] = {};
            f32 BidShareFrac = 0.5f;
            f64 LatchedMaxCum = 0.0;
        };

        OrderBookAnimState g_obAnim = {};

        u32 ComputeOrderBookLevelTier(i32 effH)
        {
            if (effH >= 500) return 10u;
            if (effH >= 462) return 9u;
            if (effH >= 424) return 8u;
            if (effH >= 386) return 7u;
            if (effH >= 348) return 6u;
            if (effH >= 270) return 5u;
            if (effH >= 224) return 4u;
            if (effH >= 182) return 3u;
            return 2u;
        }

        bool BuildOrderBookModeTab(const SChar* id, const SChar* label, bool active, u16 heightPx)
        {
            const Color idleCol = Obsidian::SecondaryText();
            const Color actCol = Obsidian::ActivePlateText();
            UI::Element& btnEl = UI::Button::Begin(id, UI::Button::Options{}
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
                                                           .RenderBackground(Obsidian::RenderToolbarPillAnimatedBg));
            const f32 activeT = Obsidian::Motion::SampleState(btnEl.ID.Value ^ 0x0B7A0303ull, active ? 1.0f : 0.0f, 167.0f);
            Obsidian::Detail::RecordPillVisual(btnEl.ID.Value, activeT, active, false, false);
            {
                const u8 sz = Obsidian::HasCjk(label) ? 11 : 10;
                UI::TextOptions txtOpts{};
                txtOpts.FontSize(sz)
                    .FontFamily(Obsidian::FontForText(label, false))
                    .FontColor(Color::Lerp(idleCol, actCol, activeT))
                    .TextWrap(UI::TextWrap::NoWrap);
                if (active || activeT > 0.55f) txtOpts.FontWeight(Obsidian::EmphasisWeight(sz));
                UI::Text(S("lbl"), FrameText(label), txtOpts);
            }
            return UI::Button::End().Activated();
        }

        // Approved Style-A Clarity: subpixel floating-point 0.17 Alpha Fill + Sharp 2px Leading Edge (clear of left PRICE digits)
        void RenderOrderBookRowDepth(UI::Element* el, f32 frac, Color barColor, u8 ownMask)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const i32 w = box.Right - box.Left;
            const i32 h = box.Bottom - box.Top;
            if (w <= 2 || h <= 2) return;

            const f32 hotT = Obsidian::Motion::SampleHover(el);
            if (hotT > 0.005f)
            {
                const Color hoverBg = Obsidian::IsDark() ? Color(255, 255, 255, (u8)(18.0f * hotT)) : Color(16, 18, 16, (u8)(14.0f * hotT));
                Renderer::FillRect(box, hoverBg);
            }

            const f32 maxBarW = Internal::MaxF32(12.0f, (f32)w * 0.58f);
            const f32 clamped = Internal::ClampF32(frac, 0.04f, 1.0f);
            const f32 barWf = Internal::ClampF32(maxBarW * clamped, 3.0f, maxBarW);
            const f32 x0 = Internal::MaxF32((f32)box.Left, (f32)box.Right - barWf);
            const f32 x1 = (f32)box.Right;
            const f32 y0 = (f32)(box.Top + 1);
            const f32 y1 = (f32)(box.Bottom - 1);

            Renderer::PathBuilder fillPb(UI::GetArena(), 6);
            fillPb.MoveTo(x0, y0).LineTo(x1, y0).LineTo(x1, y1).LineTo(x0, y1).Close();
            Renderer::DrawPath(fillPb.View(), Renderer::PathStyle{}.Fill(barColor.WithOpacity(0.17f + 0.07f * hotT)));

            const f32 e1 = Internal::MinF32(x1, x0 + 2.0f);
            Renderer::PathBuilder edgePb(UI::GetArena(), 6);
            edgePb.MoveTo(x0, y0).LineTo(e1, y0).LineTo(e1, y1).LineTo(x0, y1).Close();
            Renderer::DrawPath(edgePb.View(), Renderer::PathStyle{}.Fill(barColor));

            if (ownMask != 0u)
            {
                const bool hasLim = (ownMask & 1u) != 0u;
                const bool hasStop = (ownMask & 2u) != 0u;
                const i32 midY = (box.Top + box.Bottom) / 2;
                if (hasLim && hasStop)
                {
                    Renderer::FillRect({box.Left, box.Top + 1, box.Left + 2, midY}, Obsidian::Tokens::Yellow);
                    Renderer::FillRect({box.Left, midY, box.Left + 2, box.Bottom - 1}, Obsidian::Tokens::Cyan);
                }
                else
                {
                    const Color pinCol = hasLim ? Obsidian::Tokens::Yellow : Obsidian::Tokens::Cyan;
                    Renderer::FillRect({box.Left, box.Top + 1, box.Left + 2, box.Bottom - 1}, pinCol);
                }
                const Color pipCol = hasLim ? Obsidian::Tokens::Yellow : Obsidian::Tokens::Cyan;
                Renderer::FillRect({box.Left, midY - 1, box.Left + 3, midY + 2}, pipCol);
            }
        }

        void RenderAskDepthRowBg(UI::Element* el)
        {
            f32 frac = 0.05f;
            u8 ownMask = 0u;
            for (u32 i = 0; i < MaxBookLevels; i++)
            {
                if (g_obAnim.AskRowId[i] == el->ID.Value)
                {
                    frac = g_obAnim.AskDepthFrac[i];
                    ownMask = g_obAnim.AskOwnMask[i];
                    break;
                }
            }
            RenderOrderBookRowDepth(el, frac, Obsidian::NegativeInk(), ownMask);
        }

        void RenderBidDepthRowBg(UI::Element* el)
        {
            f32 frac = 0.05f;
            u8 ownMask = 0u;
            for (u32 i = 0; i < MaxBookLevels; i++)
            {
                if (g_obAnim.BidRowId[i] == el->ID.Value)
                {
                    frac = g_obAnim.BidDepthFrac[i];
                    ownMask = g_obAnim.BidOwnMask[i];
                    break;
                }
            }
            RenderOrderBookRowDepth(el, frac, Obsidian::PositiveInk(), ownMask);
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
                    !g_obAnim.HasAnyDepth ? Color(0x252927) : (c < bidCells ? Obsidian::PositiveInk() : Obsidian::NegativeInk());
                Renderer::FillRect({c0, box.Top, c1, box.Bottom}, cellCol);
            }
        }
    } // namespace

    f64 BuildOrderBookPanel(const SChar* id, const EngineState* eng, bool useChinese)
    {
        f64 clickedPrice = 0.0;
        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        OrderBookSnapshot effBook = {};
        bool activeDepletion = false;
        Trade::BuildEffectiveOrderBook(eng, instIdx, 0, &effBook, &activeDepletion);
        const OrderBookSnapshot& book = effBook;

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
        const u16 modeBtnH = compact ? 20 : 22;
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
        }
        else
        {
            const bool instSwitched = (g_obAnim.BoundInstIdx != instIdx);
            const bool snapNow = (!g_obAnim.Initialized || !g_obAnim.WasLiveBook || instSwitched || reduced);
            if (instSwitched) Internal::ResetOrderBookTapeAnim(instIdx);
            if (snapNow || g_obAnim.LatchedMaxCum <= 1e-9 || rawMaxCum > g_obAnim.LatchedMaxCum * 1.02 ||
                rawMaxCum < g_obAnim.LatchedMaxCum * 0.93)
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
                    Internal::DampF32(g_obAnim.AskDepthFrac[i], target, 22.0f, dt, 0.0012f, reduced, obMoving);
            }
            for (u32 i = 0; i < bidShow && i < MaxBookLevels; i++)
            {
                const f32 target = Internal::ClampF32((f32)(book.Bids[i].CumSize / safeMaxCum), 0.04f, 1.0f);
                if (snapNow)
                    g_obAnim.BidDepthFrac[i] = target;
                else
                    Internal::DampF32(g_obAnim.BidDepthFrac[i], target, 22.0f, dt, 0.0012f, reduced, obMoving);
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
                    Internal::DampF32(g_obAnim.BidShareFrac, targetBidShare, 20.0f, dt, 0.0012f, reduced, obMoving);
            }
        }

        if ((g_obAnim.PanelMode == 0 && obMoving) ||
            (activeDepletion && (g_obAnim.PanelMode == 0 || g_obAnim.PanelMode == 1) && !UI::IsAutomated()))
            UI::RequestNextFrame(UI::FrameReason::Animation);

        const Font::Family labelFont = useChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();

        UI::Element& panelEl = UI::BeginContainer(id, UI::ElementOptions{}
                                                          .Width(UI::SizeFill())
                                                          .FlexGrow(1)
                                                          .MinHeight(UI::SizePixels(0))
                                                          .Overflow(UI::Overflow::Hidden)
                                                          .Column()
                                                          .Gap(gapV)
                                                          .Padding(UI::Padding(padV, 8))
                                                          .BackgroundColor(Obsidian::PanelBg())
                                                          .Border(UI::Border(1))
                                                          .BorderColor(Obsidian::CadLineColor()));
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
                                 .FontSize(useChinese ? 11 : 10)
                                 .FontFamily(labelFont)
                                 .FontColor(Obsidian::SteelText())
                                 .TextWrap(UI::TextWrap::NoWrap));
                    UI::Text(S("h_sz"), FrameText(useChinese ? S("数量 / 深度") : S("SIZE / DEPTH")),
                             UI::TextOptions{}
                                 .FontSize(useChinese ? 11 : 10)
                                 .FontFamily(labelFont)
                                 .FontColor(Obsidian::SteelText())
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
                                         .FontWeight(Renderer::FontWeight::Medium)
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::NegativeText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(szTxt),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::BodyText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        const UI::ElementResult rowRes = UI::EndContainer();
                        if ((u32)i < MaxBookLevels)
                        {
                            g_obAnim.AskRowId[(u32)i] = rowEl.ID.Value;
                            const f64 prevCloser = (i > 0) ? book.Asks[i - 1].Price : 0.0;
                            g_obAnim.AskOwnMask[(u32)i] =
                                Internal::ClassifyOwnOrdersAtBookRow(eng, spec, true, book.Asks[i].Price, prevCloser);
                        }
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
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::SteelText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(S("--")),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::SteelText())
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
                                                    .BackgroundColor(Obsidian::Tokens::ObsidianBezel)
                                                    .Border(UI::Border(1))
                                                    .BorderColor(Obsidian::Tokens::DarkRing));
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
                                 .FontWeight(Renderer::FontWeight::Medium)
                                 .FontFamily(Obsidian::MonoFontFamily())
                                 .FontColor(Obsidian::Tokens::Yellow)
                                 .TabularNums(true)
                                 .TextWrap(UI::TextWrap::NoWrap));
                    UI::Text(S("spr"), FrameText(sprTxt),
                             UI::TextOptions{}
                                 .FontSize(useChinese ? 11 : 10)
                                 .FontFamily(labelFont)
                                 .FontColor(Obsidian::Tokens::DarkSteel)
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
                                         .FontWeight(Renderer::FontWeight::Medium)
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::PositiveText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(szTxt),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::BodyText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                        }
                        const UI::ElementResult rowRes = UI::EndContainer();
                        if (i < MaxBookLevels)
                        {
                            g_obAnim.BidRowId[i] = rowEl.ID.Value;
                            const f64 prevCloser = (i > 0) ? book.Bids[i - 1].Price : 0.0;
                            g_obAnim.BidOwnMask[i] = Internal::ClassifyOwnOrdersAtBookRow(eng, spec, false, book.Bids[i].Price, prevCloser);
                        }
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
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::SteelText())
                                         .TabularNums(true)
                                         .TextWrap(UI::TextWrap::NoWrap));
                            UI::Text(S("sz"), FrameText(S("--")),
                                     UI::TextOptions{}
                                         .FontSize(10)
                                         .FontFamily(Obsidian::MonoFontFamily())
                                         .FontColor(Obsidian::SteelText())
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
                                     .FontSize(useChinese ? 11 : 10)
                                     .FontFamily(labelFont)
                                     .FontColor(Obsidian::SteelText())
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
                clickedPrice = Internal::BuildOrderBookDepthView(eng, spec, book, awaitingLiveBook, useChinese);
            }
            else
            {
                clickedPrice = Internal::BuildOrderBookTradesView(eng, spec, instIdx, effH, compact, awaitingLiveBook, useChinese);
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
