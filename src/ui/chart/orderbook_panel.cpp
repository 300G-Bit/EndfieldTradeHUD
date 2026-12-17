#include "ui/chart/chart_internal.h"

namespace Trade::Charts
{
    namespace
    {
        struct OrderBookAnimState
        {
            u32 BoundInstIdx = 0xFFFFFFFFu;
            bool Initialized = false;
            bool HasAnyDepth = false;
            u64 PanelElementId = 0;
            i32 LastPanelH = 0;
            u64 AskRowId[MaxBookLevels] = {};
            u64 BidRowId[MaxBookLevels] = {};
            f32 AskDepthFrac[MaxBookLevels] = {};
            f32 BidDepthFrac[MaxBookLevels] = {};
            f32 BidShareFrac = 0.5f;
        };

        OrderBookAnimState g_obAnim = {};

        u32 ComputeOrderBookLevelTier(i32 effH)
        {
            if (effH >= 268) return 5u;
            if (effH >= 224) return 4u;
            if (effH >= 166) return 3u;
            return 2u;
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

        // Adapt visible depth levels cleanly to tighter viewports (e.g. 1280x800) while showing full 5+5 at 1480x920+
        if (g_obAnim.PanelElementId != 0)
        {
            if (const UI::Element* prevPanel = UI::GetElement(UI::ElementID(g_obAnim.PanelElementId)))
            {
                const i32 prevH = prevPanel->Geometry.BorderRect.Bottom - prevPanel->Geometry.BorderRect.Top;
                if (prevH > 40) g_obAnim.LastPanelH = prevH;
            }
        }
        const i32 winH = UI::GetWindowSize().Height;
        const i32 effH = g_obAnim.LastPanelH > 40 ? g_obAnim.LastPanelH : (winH >= 880 ? 285 : (winH >= 760 ? 185 : 150));
        const u32 levels = ComputeOrderBookLevelTier(effH);
        const bool compact = (levels < 5u);
        const u16 rowH = levels >= 5u ? 18 : (levels == 4u ? 16 : (levels == 3u ? 15 : 14));
        const u16 padV = compact ? 4 : 6;
        const u16 gapV = compact ? 1 : 2;
        const u16 midPadV = compact ? 2 : 4;
        const i32 obiTopMargin = compact ? 2 : 4;
        const bool showObi = (effH >= 136);

        const u32 askShow = book.AskCount < levels ? book.AskCount : levels;
        const u32 bidShow = book.BidCount < levels ? book.BidCount : levels;
        const bool hasAsks = (askShow > 0 && book.Asks[0].Price > 0.0);
        const bool hasBids = (bidShow > 0 && book.Bids[0].Price > 0.0);
        const bool hasBothSides = (hasAsks && hasBids);
        const bool hasAnyDepth = (hasAsks || hasBids);

        const f64 maxAskCum = hasAsks ? book.Asks[askShow - 1].CumSize : 0.0;
        const f64 maxBidCum = hasBids ? book.Bids[bidShow - 1].CumSize : 0.0;
        const f64 safeMaxCum = Internal::MaxF(1e-9, Internal::MaxF(maxAskCum, maxBidCum));

        const f32 dt = Internal::SampleFrameDt();
        const bool reduced = Internal::IsMotionReduced();
        const bool snapNow = (!g_obAnim.Initialized || g_obAnim.BoundInstIdx != instIdx || reduced);
        bool obMoving = false;

        g_obAnim.BoundInstIdx = instIdx;
        g_obAnim.Initialized = true;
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

        f64 bidSharePct = 50.0;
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

        if (obMoving) UI::RequestNextFrame(UI::FrameReason::Animation);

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
            UI::BeginContainer(S("ob_hdr"),
                               UI::ElementOptions{}.Width(UI::SizeFill()).Row().JustifyContent(UI::JustifyContent::SpaceBetween));
            {
                UI::Text(
                    S("h_px"), FrameText(useChinese ? S("价格 (USDT)") : S("PRICE (USDT)")),
                    UI::TextOptions{}.FontSize(9).FontFamily(labelFont).FontColor(Endfield::SteelText()).TextWrap(UI::TextWrap::NoWrap));
                UI::Text(
                    S("h_sz"), FrameText(useChinese ? S("数量 / 深度") : S("SIZE / DEPTH")),
                    UI::TextOptions{}.FontSize(9).FontFamily(labelFont).FontColor(Endfield::SteelText()).TextWrap(UI::TextWrap::NoWrap));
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

                    UI::Element& rowEl = UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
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
                                     .FontSize(11)
                                     .FontFamily(Endfield::MonoFontFamily())
                                     .FontColor(Endfield::NegativeInk())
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
                    UI::EndContainer();
                    if ((u32)i < MaxBookLevels) g_obAnim.AskRowId[(u32)i] = rowEl.ID.Value;
                    if (UI::ResultFromElement(&rowEl).Activated()) clickedPrice = book.Asks[i].Price;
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
                                     .FontSize(11)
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
                if (spec.LastPrice > 0.0)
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

                    UI::Element& rowEl = UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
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
                                     .FontSize(11)
                                     .FontFamily(Endfield::MonoFontFamily())
                                     .FontColor(Endfield::PositiveInk())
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
                    UI::EndContainer();
                    if (i < MaxBookLevels) g_obAnim.BidRowId[i] = rowEl.ID.Value;
                    if (UI::ResultFromElement(&rowEl).Activated()) clickedPrice = book.Bids[i].Price;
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
                                     .FontSize(11)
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
                UI::BeginContainer(S("obi_box"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).Margin(UI::Margin(obiTopMargin, 0, 0, 0)).Column().Gap(gapV));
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
                                                    .PixelSnapping(false)
                                                    .RenderBackground(RenderObiTrackBg));
                }
                UI::EndContainer();
            }
        }
        UI::EndContainer();

        g_obAnim.PanelElementId = panelEl.ID.Value;
        const i32 retainedH = panelEl.Geometry.BorderRect.Bottom - panelEl.Geometry.BorderRect.Top;
        if (retainedH > 40) g_obAnim.LastPanelH = retainedH;
        return clickedPrice;
    }
} // namespace Trade::Charts
