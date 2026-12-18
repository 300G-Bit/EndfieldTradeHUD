#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        struct CivilTimeUtc8
        {
            i32 Year;
            u32 Month;
            u32 Day;
            i32 Hour;
            i32 Minute;
        };

        CivilTimeUtc8 DecomposeUtc8Ms(u64 tsMs)
        {
            if (tsMs == 0) return {1970, 1, 1, 0, 0};
            const i64 totalSec = (i64)(tsMs / 1000ull) + 8ll * 3600ll;
            const i64 days = totalSec >= 0 ? (totalSec / 86400ll) : ((totalSec - 86399ll) / 86400ll);
            const i32 secOfDay = (i32)(totalSec - days * 86400ll);

            const i64 z = days + 719468ll;
            const i64 era = (z >= 0 ? z : z - 146096ll) / 146097ll;
            const u32 doe = (u32)(z - era * 146097ll);
            const u32 yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
            const i32 y = (i32)yoe + (i32)(era * 400ll);
            const u32 doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
            const u32 mp = (5u * doy + 2u) / 153u;
            const u32 d = doy - (153u * mp + 2u) / 5u + 1u;
            const u32 m = mp < 10u ? mp + 3u : mp - 9u;
            const i32 year = y + (m <= 2u ? 1 : 0);

            return {year, m, d, secOfDay / 3600, (secOfDay % 3600) / 60};
        }

        void FormatAxisTimestamp(SChar* out, u32 cap, u64 tsMs, u32 barIdx, bool forceDate)
        {
            if (tsMs == 0)
            {
                SStr_Copy(out, cap, S("--:--"));
                return;
            }
            const CivilTimeUtc8 t = DecomposeUtc8Ms(tsMs);
            if (barIdx >= 5u)
                SStr_Format(out, cap, S("%04d-%02u-%02u"), t.Year, t.Month, t.Day);
            else if (forceDate || barIdx == 4u || (t.Hour == 0 && t.Minute == 0))
                SStr_Format(out, cap, S("%02u-%02u %02d:%02d"), t.Month, t.Day, t.Hour, t.Minute);
            else
                SStr_Format(out, cap, S("%02d:%02d"), t.Hour, t.Minute);
        }

        void FormatDurationSpan(SChar* out, u32 cap, u64 totalMinutes, bool zh)
        {
            const u64 days = totalMinutes / 1440ull;
            const u64 hours = (totalMinutes % 1440ull) / 60ull;
            const u64 mins = totalMinutes % 60ull;
            if (days > 0)
            {
                if (zh)
                    SStr_Format(out, cap, S("%llu天%llu时"), (unsigned long long)days, (unsigned long long)hours);
                else
                    SStr_Format(out, cap, S("%llud %lluh"), (unsigned long long)days, (unsigned long long)hours);
            }
            else if (hours > 0)
            {
                if (zh)
                    SStr_Format(out, cap, S("%llu时%02llu分"), (unsigned long long)hours, (unsigned long long)mins);
                else
                    SStr_Format(out, cap, S("%lluh %02llum"), (unsigned long long)hours, (unsigned long long)mins);
            }
            else
            {
                if (zh)
                    SStr_Format(out, cap, S("%llu分"), (unsigned long long)mins);
                else
                    SStr_Format(out, cap, S("%llum"), (unsigned long long)mins);
            }
        }

        struct DepthViewFrameState
        {
            BookLevel Bids[MaxBookLevels] = {};
            BookLevel Asks[MaxBookLevels] = {};
            u32 BidCount = 0;
            u32 AskCount = 0;
            f64 TickSize = 0.01;
            f64 LastPrice = 0.0;
            f64 MidPrice = 0.0;
            f64 HalfSpan = 1.0;
            Point32 Mouse = {};
            bool Hovered = false;
            bool AwaitingLive = false;
            bool UseChinese = true;
        };

        DepthViewFrameState g_depthFrame = {};

        void RenderDepthCanvasBg(UI::Element* el)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const i32 w = box.Right - box.Left;
            const i32 h = box.Bottom - box.Top;
            if (w < 40 || h < 36) return;

            const bool dark = Endfield::IsDark();
            const Color bg = dark ? Color(0x111215) : Color(0xF1F1EC);
            const Color gridCol = dark ? Color(0x212329) : Color(0xDCDCD5);
            Renderer::FillRect(box, bg);
            Renderer::DrawRect(box, Endfield::SubtleRingColor(), 1);
            Endfield::DrawLCorner(box, Endfield::AccentInk(), 6, false);

            const i32 axisH = 14;
            const Rect32 plot = {box.Left + 2, box.Top + 4, box.Right - 2, box.Bottom - axisH};
            const i32 pw = plot.Right - plot.Left;
            const i32 ph = plot.Bottom - plot.Top;
            if (pw < 24 || ph < 18) return;

            for (i32 g = 1; g <= 2; g++)
            {
                const i32 gy = plot.Top + (ph * g) / 3;
                Renderer::FillRect({plot.Left, gy, plot.Right, gy + 1}, gridCol);
            }
            const i32 midX = plot.Left + pw / 2;
            for (i32 y = plot.Top; y < plot.Bottom; y += 6)
            {
                Renderer::FillRect({midX, y, midX + 1, MinI32(y + 3, plot.Bottom)}, Endfield::RingColor());
            }

            if (g_depthFrame.AwaitingLive || (g_depthFrame.BidCount == 0 && g_depthFrame.AskCount == 0))
            {
                const SChar* msg = g_depthFrame.AwaitingLive ? (g_depthFrame.UseChinese ? S("正在同步深度...") : S("SYNCING DEPTH..."))
                                                             : (g_depthFrame.UseChinese ? S("暂无盘口深度") : S("NO DEPTH DATA"));
                const Font::Family fnt = g_depthFrame.UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                Renderer::DrawString(FrameText(msg), plot, Endfield::SteelText(), TabularFont(fnt, 9), Renderer::TextAlign::Center);
                return;
            }

            const f64 leftPx = g_depthFrame.MidPrice - g_depthFrame.HalfSpan;
            const f64 rightPx = g_depthFrame.MidPrice + g_depthFrame.HalfSpan;
            const f64 fullSpan = MaxF(1e-12, rightPx - leftPx);

            f64 maxCum = 0.0;
            if (g_depthFrame.BidCount > 0) maxCum = MaxF(maxCum, g_depthFrame.Bids[g_depthFrame.BidCount - 1].CumSize);
            if (g_depthFrame.AskCount > 0) maxCum = MaxF(maxCum, g_depthFrame.Asks[g_depthFrame.AskCount - 1].CumSize);
            maxCum = MaxF(1e-9, maxCum * 1.08);

            auto pxToX = [&](f64 px) -> f32
            {
                const f64 t = ClampF64((px - leftPx) / fullSpan, 0.0, 1.0);
                return (f32)plot.Left + (f32)pw * (f32)t;
            };
            auto cumToY = [&](f64 cum) -> f32
            {
                const f64 t = ClampF64(cum / maxCum, 0.0, 1.0);
                return (f32)plot.Bottom - (f32)(ph - 4) * (f32)t;
            };

            const f32 floorY = (f32)plot.Bottom;
            const Color bidCol = Endfield::PositiveInk();
            const Color askCol = Endfield::NegativeInk();

            Renderer::PushClipRect(plot);

            // Stepped Bid cumulative depth wall (center -> left)
            if (g_depthFrame.BidCount > 0)
            {
                Renderer::PathBuilder pbArea(UI::GetArena(), g_depthFrame.BidCount * 2 + 8);
                Renderer::PathBuilder pbTop(UI::GetArena(), g_depthFrame.BidCount * 2 + 4);
                const f32 xBest = pxToX(g_depthFrame.Bids[0].Price);
                const f32 yBest = cumToY(g_depthFrame.Bids[0].CumSize);
                pbArea.MoveTo(xBest, floorY).LineTo(xBest, yBest);
                pbTop.MoveTo(xBest, floorY).LineTo(xBest, yBest);

                f32 minBidY = yBest;
                f32 prevY = yBest;
                for (u32 i = 1; i < g_depthFrame.BidCount; i++)
                {
                    const f32 xi = pxToX(g_depthFrame.Bids[i].Price);
                    const f32 yi = cumToY(g_depthFrame.Bids[i].CumSize);
                    pbArea.LineTo(xi, prevY).LineTo(xi, yi);
                    pbTop.LineTo(xi, prevY).LineTo(xi, yi);
                    prevY = yi;
                    if (yi < minBidY) minBidY = yi;
                }
                pbArea.LineTo((f32)plot.Left, prevY).LineTo((f32)plot.Left, floorY).Close();
                pbTop.LineTo((f32)plot.Left, prevY);

                const i32 topBand = ClampI32((i32)floorf(minBidY) - 1, plot.Top, plot.Bottom);
                DrawLayeredAreaFill(pbArea.View(), {plot.Left, topBand, midX + 2, plot.Bottom}, bidCol, 0.30f, 0.04f, true, 5);
                Renderer::DrawPath(pbTop.View(), Renderer::PathStyle{}.Stroke(bidCol, 1.5f));
            }

            // Stepped Ask cumulative depth wall (center -> right)
            if (g_depthFrame.AskCount > 0)
            {
                Renderer::PathBuilder pbArea(UI::GetArena(), g_depthFrame.AskCount * 2 + 8);
                Renderer::PathBuilder pbTop(UI::GetArena(), g_depthFrame.AskCount * 2 + 4);
                const f32 xBest = pxToX(g_depthFrame.Asks[0].Price);
                const f32 yBest = cumToY(g_depthFrame.Asks[0].CumSize);
                pbArea.MoveTo(xBest, floorY).LineTo(xBest, yBest);
                pbTop.MoveTo(xBest, floorY).LineTo(xBest, yBest);

                f32 minAskY = yBest;
                f32 prevY = yBest;
                for (u32 i = 1; i < g_depthFrame.AskCount; i++)
                {
                    const f32 xi = pxToX(g_depthFrame.Asks[i].Price);
                    const f32 yi = cumToY(g_depthFrame.Asks[i].CumSize);
                    pbArea.LineTo(xi, prevY).LineTo(xi, yi);
                    pbTop.LineTo(xi, prevY).LineTo(xi, yi);
                    prevY = yi;
                    if (yi < minAskY) minAskY = yi;
                }
                pbArea.LineTo((f32)plot.Right, prevY).LineTo((f32)plot.Right, floorY).Close();
                pbTop.LineTo((f32)plot.Right, prevY);

                const i32 topBand = ClampI32((i32)floorf(minAskY) - 1, plot.Top, plot.Bottom);
                DrawLayeredAreaFill(pbArea.View(), {midX - 2, topBand, plot.Right, plot.Bottom}, askCol, 0.30f, 0.04f, true, 5);
                Renderer::DrawPath(pbTop.View(), Renderer::PathStyle{}.Stroke(askCol, 1.5f));
            }

            // Peak cumulative volume label
            SChar peakStr[24];
            FormatCompactVolume(peakStr, 24, maxCum / 1.08);
            Renderer::DrawString(FrameText(peakStr), {plot.Left + 4, plot.Top + 1, plot.Left + 76, plot.Top + 13}, Endfield::SteelText(),
                                 TabularFont(Endfield::MonoFontFamily(), 8), Renderer::TextAlign::MiddleLeft);

            // Interactive hover crosshair & cumulative size badge
            if (g_depthFrame.Hovered && PointInRect32(g_depthFrame.Mouse, box))
            {
                const i32 hx = ClampI32(g_depthFrame.Mouse.X, plot.Left + 1, plot.Right - 1);
                const f64 fracX = ClampF64((f64)(hx - plot.Left) / (f64)MaxI32(1, pw), 0.0, 1.0);
                const f64 rawPx = leftPx + fracX * fullSpan;
                const f64 hPx =
                    MaxF(g_depthFrame.TickSize > 0.0 ? g_depthFrame.TickSize : 1e-10, SnapPriceToTick(rawPx, g_depthFrame.TickSize));
                const bool onBidSide = (hPx <= g_depthFrame.MidPrice);
                f64 cumAtPx = 0.0;
                if (onBidSide)
                {
                    for (u32 i = 0; i < g_depthFrame.BidCount; i++)
                    {
                        if (hPx <= g_depthFrame.Bids[i].Price + g_depthFrame.TickSize * 0.25) cumAtPx = g_depthFrame.Bids[i].CumSize;
                    }
                }
                else
                {
                    for (u32 i = 0; i < g_depthFrame.AskCount; i++)
                    {
                        if (hPx >= g_depthFrame.Asks[i].Price - g_depthFrame.TickSize * 0.25) cumAtPx = g_depthFrame.Asks[i].CumSize;
                    }
                }

                const f32 dotY = cumToY(cumAtPx);
                const Color sideCol = onBidSide ? bidCol : askCol;
                Renderer::FillRect({hx, plot.Top, hx + 1, plot.Bottom}, Endfield::RingColor());
                Renderer::FillEllipse((f32)hx, dotY, 3.0f, 3.0f, sideCol);

                SChar pS[24], cS[24], tip[64];
                FormatPrice(pS, 24, hPx, g_depthFrame.TickSize);
                FormatQty(cS, 24, cumAtPx);
                if (g_depthFrame.UseChinese)
                    SStr_Format(tip, S(" %s %s | Σ %s "), onBidSide ? S("买") : S("卖"), pS, cS);
                else
                    SStr_Format(tip, S(" %s %s | Σ %s "), onBidSide ? S("BID") : S("ASK"), pS, cS);

                const Font::Family tipFont = g_depthFrame.UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                const Renderer::FontSpec tipSpec = TabularFont(tipFont, 8, Renderer::FontStyle_Bold);
                const SString sTip = FrameText(tip);
                const i32 tw = MinI32(pw - 6, (i32)Renderer::MeasureString(sTip, tipSpec).Width + 8);
                const i32 tl = ClampI32(hx - tw / 2, plot.Left + 3, MaxI32(plot.Left + 3, plot.Right - tw - 3));
                const Rect32 tRect = {tl, plot.Top + 3, tl + tw, plot.Top + 17};
                Renderer::FillRect(tRect, Endfield::Tokens::CounterBg);
                Renderer::DrawRect(tRect, sideCol, 1);
                Renderer::DrawString(sTip, tRect, onBidSide ? Color(0x2EEA8B) : Color(0xFF6B6E), tipSpec, Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
            }

            Renderer::PopClipRect();

            // Bottom price axis (left / mid / right)
            Renderer::FillRect({box.Left + 1, plot.Bottom, box.Right - 1, plot.Bottom + 1}, Endfield::SubtleRingColor());
            SChar lLbl[24], mLbl[24], rLbl[24];
            FormatPrice(lLbl, 24, leftPx, g_depthFrame.TickSize);
            FormatPrice(mLbl, 24, g_depthFrame.MidPrice, g_depthFrame.TickSize);
            FormatPrice(rLbl, 24, rightPx, g_depthFrame.TickSize);
            const Renderer::FontSpec axSpec = TabularFont(Endfield::MonoFontFamily(), 8);
            const i32 ay0 = plot.Bottom + 1;
            const i32 ay1 = box.Bottom - 1;
            Renderer::DrawString(FrameText(lLbl), {box.Left + 4, ay0, midX - 24, ay1}, bidCol, axSpec, Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Hidden);
            Renderer::DrawString(FrameText(mLbl), {midX - 34, ay0, midX + 34, ay1}, Endfield::SteelText(), axSpec,
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            Renderer::DrawString(FrameText(rLbl), {midX + 24, ay0, box.Right - 4, ay1}, askCol, axSpec, Renderer::TextAlign::MiddleRight,
                                 Renderer::TextOverflow::Hidden);
        }
    } // namespace

    void DrawSyncingCandlesStatusPlate(Rect32 box, Rect32 fullPlot, Color gridCol, bool dark, bool useChinese)
    {
        const i32 pw = fullPlot.Right - fullPlot.Left;
        const i32 ph = fullPlot.Bottom - fullPlot.Top;
        if (pw > 30 && ph > 30)
        {
            for (i32 g = 1; g <= 3; g++)
            {
                const i32 gy = fullPlot.Top + (ph * g) / 4;
                Renderer::FillRect({fullPlot.Left, gy, fullPlot.Right, gy + 1}, gridCol);
                const i32 gx = fullPlot.Left + (pw * g) / 4;
                Renderer::FillRect({gx, fullPlot.Top, gx + 1, fullPlot.Bottom}, gridCol);
            }
        }

        const i32 cardW = MinI32(256, (box.Right - box.Left) - 24);
        const i32 cardH = 38;
        if (cardW < 80 || (box.Bottom - box.Top) < 60) return;

        const i32 cx = (box.Left + box.Right) / 2;
        const i32 cy = (box.Top + box.Bottom) / 2;
        const Rect32 cardR = {cx - cardW / 2, cy - cardH / 2, cx + cardW / 2, cy + cardH / 2};

        const Color cTop = dark ? Color(0x1C1E22) : Color(0xF6F6F2);
        const Color cBot = dark ? Color(0x15161A) : Color(0xEAEAE4);
        Endfield::DrawChamferPlate(cardR, cTop, cBot, Endfield::RingColor(), 8.0f, true);
        Renderer::FillRect({cardR.Left, cardR.Top + 1, cardR.Left + 3, cardR.Bottom - 1}, Endfield::AccentInk());

        const SChar* txt = useChinese ? S("正在同步 OKX 实时 K 线...") : S("SYNCING OKX LIVE K-LINE...");
        const Font::Family fnt = useChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
        Renderer::DrawString(FrameText(txt), {cardR.Left + 10, cardR.Top, cardR.Right - 8, cardR.Bottom}, Endfield::SecondaryText(),
                             TabularFont(fnt, 10, Renderer::FontStyle_Bold), Renderer::TextAlign::Center, Renderer::TextOverflow::Ellipsis);
    }

    void DrawBarLockedTimeGridAndAxis(const ChartPlotFrame& f)
    {
        if (f.VisEnd <= f.VisStart || f.TotalBars == 0) return;

        // Top 1px separator above 18px bottom timestamp gutter
        Renderer::FillRect({f.TimeGutter.Left, f.TimeGutter.Top, f.TimeGutter.Right, f.TimeGutter.Top + 1}, Endfield::RingColor());

        static constexpr u32 kCleanStrides[] = {4, 6, 8, 10, 12, 15, 20, 24, 30, 40, 48, 60, 80, 96, 120, 160};
        const f32 minBars = 104.0f / MaxF32(0.25f, f.StepX);
        u32 stride = 160u;
        for (u32 s : kCleanStrides)
        {
            if ((f32)s >= minBars)
            {
                stride = s;
                break;
            }
        }

        const Renderer::FontSpec tsSpec = TabularFont(Endfield::MonoFontFamily(), 9);
        const u32 barIntervalIdx = f.Eng->SelectedBarIndex;
        const u32 firstTickBar = (f.DrawStart / stride) * stride;
        i32 lastLabelRight = f.TimeGutter.Left - 20;

        for (u32 b = firstTickBar; b < f.DrawEnd; b += stride)
        {
            const f32 rawX = f.BarOriginX + (((f32)b + 0.5f) - f.StartF) * f.StepX;
            const i32 gx = (i32)roundf(rawX);
            if (gx <= f.FullPlot.Left + 1 || gx >= f.FullPlot.Right - 1) continue;

            Renderer::FillRect({gx, f.FullPlot.Top, gx + 1, f.FullPlot.Bottom}, f.GridCol);
            Renderer::FillRect({gx, f.TimeGutter.Top, gx + 1, f.TimeGutter.Top + 3}, Endfield::RingColor());

            if (f.HoverVisible && f.Vs->CrosshairAlpha > 0.30f && fabsf((f32)gx - f.Vs->AnimCrossX) < 58.0f) continue;

            SChar tsLbl[24];
            FormatAxisTimestamp(tsLbl, 24, f.Bars[b].TimestampMs, barIntervalIdx, false);
            const SString sLbl = FrameText(tsLbl);
            const i32 halfW = ((i32)Renderer::MeasureString(sLbl, tsSpec).Width + 4) / 2;
            const i32 lx0 = gx - halfW;
            const i32 lx1 = gx + halfW;
            if (lx0 < f.TimeGutter.Left + 2 || lx1 > f.TimeGutter.Right - 2 || lx0 < lastLabelRight + 10) continue;

            Renderer::DrawString(sLbl, {lx0, f.TimeGutter.Top + 2, lx1, f.TimeGutter.Bottom}, f.AxisTextCol, tsSpec,
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            lastLabelRight = lx1;
        }
    }

    void DrawCrosshairTimePill(const ChartPlotFrame& f)
    {
        if (!f.HoverVisible || f.InspectIdx >= f.TotalBars) return;

        SChar tsTxt[28];
        FormatAxisTimestamp(tsTxt, 28, f.Bars[f.InspectIdx].TimestampMs, f.Eng->SelectedBarIndex, true);
        const SString sTxt = FrameText(tsTxt);
        const Renderer::FontSpec spec = TabularFont(Endfield::MonoFontFamily(), 9, Renderer::FontStyle_Bold);
        const i32 pillW = MinI32(f.PlotW - 4, (i32)Renderer::MeasureString(sTxt, spec).Width + 12);
        const i32 cx = (i32)roundf(f.Vs->AnimCrossX);
        const i32 left = ClampI32(cx - pillW / 2, f.TimeGutter.Left + 1, MaxI32(f.TimeGutter.Left + 1, f.TimeGutter.Right - pillW - 1));
        const Rect32 pillR = {left, f.TimeGutter.Top + 1, left + pillW, f.TimeGutter.Bottom - 1};

        Renderer::PushOpacity(f.Vs->CrosshairAlpha);
        Renderer::FillRect(pillR, Endfield::Tokens::CounterBg);
        Renderer::DrawRect(pillR, f.Dark ? Endfield::Tokens::Yellow : Endfield::Tokens::NearBlack, 1);
        Renderer::DrawString(sTxt, pillR, Endfield::Tokens::Yellow, spec, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
        Renderer::PopOpacity();
    }

    void DrawLiveCandleCountdownBadge(const ChartPlotFrame& f)
    {
        if (UI::IsAutomated() || f.Eng->LiveServerEpochMs == 0 || f.TotalBars == 0 || !f.HasLiveAxisBadge) return;
        if (f.Eng->MarketStreamMode == StreamMode::OfflineSim) return;

        const u64 tipTs = f.Bars[f.TotalBars - 1].TimestampMs;
        if (tipTs == 0) return;

        const u64 durMs = BarDurationMsForIndex(f.Eng->SelectedBarIndex);
        const u64 nowMs = f.Eng->LiveServerEpochMs;
        u64 remMs = 0;
        if (nowMs < tipTs + durMs)
            remMs = (tipTs + durMs) - nowMs;
        else
            remMs = durMs - ((nowMs - tipTs) % durMs);

        const u64 remSec = (remMs + 999ull) / 1000ull;
        SChar cdTxt[20];
        if (remSec >= 3600ull)
        {
            const u32 hh = (u32)(remSec / 3600ull);
            const u32 mm = (u32)((remSec % 3600ull) / 60ull);
            const u32 ss = (u32)(remSec % 60ull);
            SStr_Format(cdTxt, 20, S("%02u:%02u:%02u"), hh, mm, ss);
        }
        else
        {
            const u32 mm = (u32)(remSec / 60ull);
            const u32 ss = (u32)(remSec % 60ull);
            SStr_Format(cdTxt, 20, S("⏱ %02u:%02u"), mm, ss);
        }

        i32 cdTop = f.LiveAxisBadgeY + 10;
        if (cdTop + 14 > f.PricePlot.Bottom) cdTop = f.LiveAxisBadgeY - 23;
        if (cdTop >= f.PricePlot.Top && cdTop + 13 <= f.PricePlot.Bottom)
        {
            const bool occludedByHover = (f.HasHoverPriceBadge && f.Vs->CrosshairAlpha > 0.55f && abs(f.HoverBadgeY - (cdTop + 6)) < 15);
            if (!occludedByHover)
            {
                const Rect32 cdR = {f.PricePlot.Right + 2, cdTop, f.Box.Right - 3, cdTop + 13};
                Renderer::FillRect(cdR, Endfield::Tokens::CounterBg);
                Renderer::DrawRect(cdR, Endfield::Tokens::DarkRing, 1);
                Renderer::DrawString(FrameText(cdTxt), cdR, Endfield::Tokens::Cyan, TabularFont(Endfield::MonoFontFamily(), 8),
                                     Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            }
        }

        const u64 remSubSecMs = remMs % 1000ull;
        const u64 wakeAfterUs = (remSubSecMs > 40ull ? remSubSecMs : 1000ull) * 1000ull;
        UI::RequestFrameAfter(wakeAfterUs);
    }

    void DrawHistoricalFillMarkers(const ChartPlotFrame& f)
    {
        if (!f.Vs->ShowFillMarkers || f.Eng->Mode != TradingMode::Sim || f.DrawEnd <= f.DrawStart || f.TotalBars == 0) return;

        const PaperLedger& ledger = f.Eng->SimLedger;
        if (ledger.FillCount == 0) return;

        const u32 dCount = f.DrawEnd - f.DrawStart;
        u8* buyStack = SArena_PushArray<u8>(f.Scratch, dCount);
        u8* sellStack = SArena_PushArray<u8>(f.Scratch, dCount);

        const PaperOrder* inspectFill = nullptr;
        u32 inspectFillCount = 0;

        const u64 firstBarTs = f.Bars[0].TimestampMs;
        const u64 barDurMs = BarDurationMsForIndex(f.Eng->SelectedBarIndex);

        for (u32 i = 0; i < ledger.FillCount; i++)
        {
            const PaperOrder& ord = ledger.FillHistory[i];
            if (ord.Status != OrderStatus::Filled || ord.Source == OrderSource::Funding || ord.FilledTsMs == 0) continue;
            if (SStr_Compare(ord.InstId, f.Spec->InstId) != 0) continue;
            if (ord.FilledTsMs + barDurMs < firstBarTs) continue;

            // Binary search candle containing ord.FilledTsMs
            u32 lo = 0;
            u32 hi = f.TotalBars - 1u;
            while (lo < hi)
            {
                const u32 mid = lo + (hi - lo + 1u) / 2u;
                if (f.Bars[mid].TimestampMs <= ord.FilledTsMs)
                    lo = mid;
                else
                    hi = mid - 1u;
            }
            const u32 barIdx = lo;
            if (barIdx < f.DrawStart || barIdx >= f.DrawEnd) continue;

            if (barIdx == f.InspectIdx)
            {
                inspectFill = &ord;
                inspectFillCount++;
            }

            const u32 localIdx = barIdx - f.DrawStart;
            const bool isBuy = (ord.Side == OrderSide::Buy);
            u8& stk = isBuy ? buyStack[localIdx] : sellStack[localIdx];
            if (stk >= 4u) continue;

            const f32 hw = 4.4f;
            const f32 hh = 5.8f;
            const f32 cx = BarIndexToCenterX(f.BarOriginX, f.StartF, f.StepX, barIdx, f.SubpixelHoriz);
            if (!IsBarGlyphIntact(cx, hw + 0.5f, f.PricePlot.Left, f.PricePlot.Right)) continue;
            const f64 fillPx = ord.FilledPrice > 0.0 ? ord.FilledPrice : ord.Price;
            const f32 yFill = ClampF32(PriceToY(f, fillPx), (f32)f.PricePlot.Top + 4.0f, (f32)f.PricePlot.Bottom - 4.0f);
            const Color col = isBuy ? f.BullCol : f.BearCol;

            // Exact fill price execution pip
            Renderer::FillEllipse(cx, yFill, 1.8f, 1.8f, col);

            Renderer::PathBuilder tri(UI::GetArena(), 5);
            if (isBuy)
            {
                const f32 yLow = PriceToY(f, f.Bars[barIdx].Low);
                const f32 tipY = ClampF32(MaxF32(yLow + 4.0f, yFill + 3.0f) + (f32)stk * 7.0f, (f32)f.PricePlot.Top + 4.0f,
                                          (f32)f.PricePlot.Bottom - 8.0f);
                tri.MoveTo(cx, tipY).LineTo(cx + hw, tipY + hh).LineTo(cx - hw, tipY + hh).Close();
            }
            else
            {
                const f32 yHigh = PriceToY(f, f.Bars[barIdx].High);
                const f32 tipY = ClampF32(MinF32(yHigh - 4.0f, yFill - 3.0f) - (f32)stk * 7.0f, (f32)f.PricePlot.Top + 8.0f,
                                          (f32)f.PricePlot.Bottom - 4.0f);
                tri.MoveTo(cx, tipY).LineTo(cx + hw, tipY - hh).LineTo(cx - hw, tipY - hh).Close();
            }
            Renderer::DrawPath(tri.View(), Renderer::PathStyle{}.Fill(col).Stroke(Endfield::Tokens::NearBlack, 1.0f));
            stk++;
        }

        // Hovered candle fill execution telemetry badge
        if (f.HoverVisible && inspectFill != nullptr)
        {
            const bool isBuy = (inspectFill->Side == OrderSide::Buy);
            const f64 fillPx = inspectFill->FilledPrice > 0.0 ? inspectFill->FilledPrice : inspectFill->Price;
            SChar qS[24], pS[24], pnlS[24], badge[112];
            FormatQty(qS, 24, inspectFill->Quantity);
            FormatPrice(pS, 24, fillPx, f.Spec->TickSize);

            if (fabs(inspectFill->RealizedPnl) > 1e-4)
            {
                FormatSignedUsdt(pnlS, 24, inspectFill->RealizedPnl);
                if (f.Vs->UseChinese)
                    SStr_Format(badge, S(" %s 成交%s %s @ %s (%sU)%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("买入") : S("卖出"), qS, pS,
                                pnlS, inspectFillCount > 1 ? S(" +") : S(""));
                else
                    SStr_Format(badge, S(" %s FILL %s %s @ %s (%sU)%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("BUY") : S("SELL"), qS, pS,
                                pnlS, inspectFillCount > 1 ? S(" +") : S(""));
            }
            else
            {
                if (f.Vs->UseChinese)
                    SStr_Format(badge, S(" %s 成交%s %s @ %s%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("买入") : S("卖出"), qS, pS,
                                inspectFillCount > 1 ? S(" +") : S(""));
                else
                    SStr_Format(badge, S(" %s FILL %s %s @ %s%s "), isBuy ? S("▲") : S("▼"), isBuy ? S("BUY") : S("SELL"), qS, pS,
                                inspectFillCount > 1 ? S(" +") : S(""));
            }

            const Font::Family bFont = f.Vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
            const Renderer::FontSpec bSpec = TabularFont(bFont, 9, Renderer::FontStyle_Bold);
            const SString sBadge = FrameText(badge);
            const i32 bw = MinI32(f.PlotW - 16, (i32)Renderer::MeasureString(sBadge, bSpec).Width + 10);
            const i32 bx = f.HasHoverCard ? f.HoverCardRect.Left : MaxI32(f.PricePlot.Left + 8, f.PricePlot.Right - bw - 8);
            const i32 by = f.HasHoverCard ? MinI32(f.PricePlot.Bottom - 19, f.HoverCardRect.Bottom + 3) : (f.PricePlot.Top + 8);
            const Rect32 bRect = {bx, by, MinI32(f.PricePlot.Right - 6, bx + bw), by + 16};
            const Color accent = isBuy ? Color(0x2EEA8B) : Color(0xFF6B6E);

            Renderer::PushOpacity(f.Vs->CrosshairAlpha);
            Renderer::FillRect(bRect, Endfield::Tokens::CounterBg);
            Renderer::DrawRect(bRect, isBuy ? f.BullCol : f.BearCol, 1);
            Renderer::FillRect({bRect.Left, bRect.Top, bRect.Left + 3, bRect.Bottom}, accent);
            Renderer::DrawString(sBadge, {bRect.Left + 3, bRect.Top, bRect.Right - 2, bRect.Bottom}, accent, bSpec,
                                 Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Hidden);
            Renderer::PopOpacity();
        }
    }

    void DrawTacticalPriceRuler(const ChartPlotFrame& f)
    {
        const RulerState& rul = RuntimeState().Ruler;
        if (!rul.HasBox || rul.InstIdx != f.InstIdx || rul.BarIdx != f.Eng->SelectedBarIndex) return;

        const f32 xA = f.BarOriginX + (((f32)rul.StartBar + 0.5f) - f.StartF) * f.StepX;
        const f32 xB = f.BarOriginX + (((f32)rul.EndBar + 0.5f) - f.StartF) * f.StepX;
        const f32 yA = PriceToY(f, rul.StartPx);
        const f32 yB = PriceToY(f, rul.EndPx);

        const i32 rx0 = ClampI32((i32)roundf(MinF32(xA, xB)), f.PricePlot.Left, f.PricePlot.Right);
        const i32 rx1 = ClampI32((i32)roundf(MaxF32(xA, xB)), rx0 + 1, f.PricePlot.Right);
        const i32 ry0 = ClampI32((i32)roundf(MinF32(yA, yB)), f.PricePlot.Top, f.PricePlot.Bottom);
        const i32 ry1 = ClampI32((i32)roundf(MaxF32(yA, yB)), ry0 + 1, f.PricePlot.Bottom);
        const Rect32 boxR = {rx0, ry0, rx1, ry1};

        const f64 dPx = rul.EndPx - rul.StartPx;
        const bool up = (dPx >= 0.0);
        const Color col = up ? f.BullCol : f.BearCol;
        const Color brightCol = up ? Color(0x2EEA8B) : Color(0xFF6B6E);

        Renderer::FillRect(boxR, col.WithOpacity(f.Dark ? 0.14f : 0.11f));
        Renderer::DrawRect(boxR, col.WithOpacity(0.85f), 1);
        Endfield::DrawLCorner(boxR, col, 7, true);

        Renderer::PathBuilder diag(UI::GetArena(), 3);
        diag.MoveTo(xA, yA).LineTo(xB, yB);
        Renderer::DrawPath(diag.View(), Renderer::PathStyle{}.Stroke(col.WithOpacity(0.70f), 1.15f));
        Renderer::FillEllipse(xA, yA, 2.4f, 2.4f, col);
        Renderer::FillEllipse(xB, yB, 2.8f, 2.8f, col);

        // Tactical range telemetry readout card
        const f64 dPct = rul.StartPx > 1e-12 ? (dPx / rul.StartPx) * 100.0 : 0.0;
        const i32 dBars = abs(rul.EndBar - rul.StartBar);
        const u64 durMins = (u64)dBars * (BarDurationMsForIndex(f.Eng->SelectedBarIndex) / 60000ull);

        f64 refQty = 0.0;
        if (f.Eng->Mode == TradingMode::Sim)
        {
            const PaperLedger& ledger = f.Eng->SimLedger;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (SStr_Compare(ledger.Positions[i].InstId, f.Spec->InstId) == 0)
                {
                    refQty = ledger.Positions[i].Quantity;
                    break;
                }
            }
        }
        if (refQty <= 0.0 && f.Vs->Draft.Active && f.Vs->Draft.Quantity > 0.0) refQty = f.Vs->Draft.Quantity;
        if (refQty <= 0.0) refQty = 1000.0 / MaxF(1e-9, rul.StartPx);

        const f64 simPnl = dPx * refQty;
        SChar dPxAbs[24], durS[24], pnlS[24], line1[80], line2[96];
        FormatPrice(dPxAbs, 24, fabs(dPx), f.Spec->TickSize);
        FormatDurationSpan(durS, 24, durMins, f.Vs->UseChinese);
        FormatSignedUsdt(pnlS, 24, simPnl);

        SStr_Format(line1, S("Δ %s%s  (%s%.2f%%)"), up ? S("+") : S("-"), dPxAbs, up ? S("+") : S(""), dPct);
        if (f.Vs->UseChinese)
            SStr_Format(line2, S("%d 根 · %s  |  模拟 %sU"), dBars, durS, pnlS);
        else
            SStr_Format(line2, S("%d BARS · %s  |  EST %sU"), dBars, durS, pnlS);

        const Font::Family rFont = f.Vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
        const Renderer::FontSpec spec1 = TabularFont(Endfield::MonoFontFamily(), 9, Renderer::FontStyle_Bold);
        const Renderer::FontSpec spec2 = TabularFont(rFont, 8);
        const SString s1 = FrameText(line1);
        const SString s2 = FrameText(line2);
        const i32 cardW =
            MinI32(f.PlotW - 12, MaxI32((i32)Renderer::MeasureString(s1, spec1).Width, (i32)Renderer::MeasureString(s2, spec2).Width) + 18);
        const i32 cardH = 34;

        const i32 cx = (rx0 + rx1) / 2;
        const i32 cl = ClampI32(cx - cardW / 2, f.PricePlot.Left + 6, MaxI32(f.PricePlot.Left + 6, f.PricePlot.Right - cardW - 6));
        i32 ct = (ry0 - cardH - 6 >= f.PricePlot.Top + 4) ? (ry0 - cardH - 6) : (ry1 + 6);
        ct = ClampI32(ct, f.PricePlot.Top + 4, MaxI32(f.PricePlot.Top + 4, f.PricePlot.Bottom - cardH - 4));
        const Rect32 cardR = {cl, ct, cl + cardW, ct + cardH};

        Renderer::FillRect(cardR, Endfield::Tokens::CounterBg);
        Renderer::DrawRect(cardR, col, 1);
        Renderer::FillRect({cardR.Left, cardR.Top, cardR.Left + 3, cardR.Bottom}, brightCol);
        Renderer::DrawString(s1, {cardR.Left + 7, cardR.Top + 2, cardR.Right - 4, cardR.Top + 17}, brightCol, spec1,
                             Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
        Renderer::DrawString(s2, {cardR.Left + 7, cardR.Top + 17, cardR.Right - 4, cardR.Bottom - 2}, Endfield::Tokens::MicroTagText, spec2,
                             Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
    }

    f64 BuildOrderBookDepthView(const InstrumentSpec& spec, const OrderBookSnapshot& book, bool awaitingLiveBook, bool useChinese)
    {
        f64 clickedPrice = 0.0;
        const Font::Family labelFont = useChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();

        const u32 askCount =
            (!awaitingLiveBook && book.AskCount <= MaxBookLevels) ? book.AskCount : (!awaitingLiveBook ? MaxBookLevels : 0u);
        const u32 bidCount =
            (!awaitingLiveBook && book.BidCount <= MaxBookLevels) ? book.BidCount : (!awaitingLiveBook ? MaxBookLevels : 0u);
        const bool hasAsks = (askCount > 0 && book.Asks[0].Price > 0.0);
        const bool hasBids = (bidCount > 0 && book.Bids[0].Price > 0.0);
        const bool hasBoth = (hasAsks && hasBids);

        // Compact Mid / Spread header
        UI::BeginContainer(S("ob_depth_hdr"), UI::ElementOptions{}
                                                  .Width(UI::SizeFill())
                                                  .Padding(UI::Padding(2, 6))
                                                  .Row()
                                                  .AlignItems(UI::AlignItems::Center)
                                                  .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                  .BackgroundColor(Endfield::Tokens::CounterBg)
                                                  .Border(UI::Border(1))
                                                  .BorderColor(Endfield::Tokens::DarkRing));
        {
            SChar midTxt[32], sprTxt[40];
            if (!awaitingLiveBook && spec.LastPrice > 0.0)
                FormatPrice(midTxt, 32, spec.LastPrice, spec.TickSize);
            else
                SStr_Copy(midTxt, 32, S("--"));

            if (hasBoth)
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

            UI::Text(S("last"), FrameText(midTxt),
                     UI::TextOptions{}
                         .FontSize(12)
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

        const f64 midPx = hasBoth ? (0.5 * (book.Bids[0].Price + book.Asks[0].Price))
                                  : (hasBids ? book.Bids[0].Price : (hasAsks ? book.Asks[0].Price : spec.LastPrice));
        const f64 bidSpan = hasBids ? MaxF(0.0, midPx - book.Bids[bidCount - 1].Price) : 0.0;
        const f64 askSpan = hasAsks ? MaxF(0.0, book.Asks[askCount - 1].Price - midPx) : 0.0;
        const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
        const f64 halfSpan = MaxF(tick * 5.0, MaxF(bidSpan, askSpan) * 1.06);

        g_depthFrame = {};
        g_depthFrame.BidCount = bidCount;
        g_depthFrame.AskCount = askCount;
        for (u32 i = 0; i < bidCount; i++)
            g_depthFrame.Bids[i] = book.Bids[i];
        for (u32 i = 0; i < askCount; i++)
            g_depthFrame.Asks[i] = book.Asks[i];
        g_depthFrame.TickSize = tick;
        g_depthFrame.LastPrice = spec.LastPrice;
        g_depthFrame.MidPrice = midPx > 0.0 ? midPx : 100.0;
        g_depthFrame.HalfSpan = halfSpan;
        g_depthFrame.Mouse = UI::GetMousePosition();
        g_depthFrame.AwaitingLive = awaitingLiveBook;
        g_depthFrame.UseChinese = useChinese;

        UI::Element& depthEl = UI::MakeElement(S("ob_depth_canvas"), UI::ElementOptions{}
                                                                         .Width(UI::SizeFill())
                                                                         .FlexGrow(1)
                                                                         .MinHeight(UI::SizePixels(48))
                                                                         .Hoverable()
                                                                         .Clickable()
                                                                         .SuppressInteractionOverlays()
                                                                         .PixelSnapping(false)
                                                                         .SetCursor(UI::Cursor::Hand)
                                                                         .RenderBackground(RenderDepthCanvasBg));
        const UI::ElementResult depthRes = UI::ResultFromElement(&depthEl);
        g_depthFrame.Hovered = depthRes.MouseOver();

        if (!awaitingLiveBook && (hasBids || hasAsks) && depthRes.Activated())
        {
            const Rect32 box = depthEl.Geometry.BorderRect;
            const i32 pw = (box.Right - 2) - (box.Left + 2);
            if (pw > 16)
            {
                const f64 fracX = ClampF64((f64)(depthRes.PressPosition.X - (box.Left + 2)) / (f64)pw, 0.0, 1.0);
                const f64 leftPx = g_depthFrame.MidPrice - halfSpan;
                const f64 rawPx = leftPx + fracX * (2.0 * halfSpan);
                clickedPrice = MaxF(tick, SnapPriceToTick(rawPx, tick));
            }
        }
        return clickedPrice;
    }
} // namespace Trade::Charts::Internal
