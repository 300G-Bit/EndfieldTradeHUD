#include "ui/chart/chart_internal.h"
#include <cstring>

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
            const i64 totalSec = (i64)(tsMs / 1000ull) + Trade::kDisplayUtcOffsetSec;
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
            const u64 barDurMs = Trade::BarDurationMs((i32)barIdx);
            if (barDurMs >= 86400000ull)
                SStr_Format(out, cap, S("%04d-%02u-%02u"), t.Year, t.Month, t.Day);
            else if (forceDate || barDurMs >= 14400000ull || (t.Hour == 0 && t.Minute == 0))
                SStr_Format(out, cap, S("%02u-%02u %02d:%02d"), t.Month, t.Day, t.Hour, t.Minute);
            else
                SStr_Format(out, cap, S("%02d:%02d"), t.Hour, t.Minute);
        }

        inline constexpr u32 kDepthCurveSamples = 64;

        struct DepthViewFrameState
        {
            SChar InstId[32] = {};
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

        struct DepthSmoothState
        {
            SChar BoundInstId[32] = {};
            bool Initialized = false;
            f64 LatchedMid = 0.0;
            f64 LatchedHalf = 1.0;
            f64 LatchedMaxCum = 1.0;
            f64 AnimMidPrice = 0.0;
            f64 AnimHalfSpan = 1.0;
            f64 AnimMaxCum = 1.0;
            f32 AnimBidCum[kDepthCurveSamples] = {};
            f32 AnimAskCum[kDepthCurveSamples] = {};
        };
        static_assert(std::is_trivially_destructible_v<DepthSmoothState>, "DepthSmoothState must remain trivially destructible");

        DepthViewFrameState g_depthFrame = {};
        DepthSmoothState g_depthSmooth = {};

        // Piecewise-linear cumulative depth resampling so liquidity walls stay crisp while sparse levels connect smoothly
        f64 SampleBookSideCumLinear(const BookLevel* lvls, u32 count, f64 midPx, f64 offsetMag, bool isBid)
        {
            if (count == 0 || offsetMag <= 1e-15) return 0.0;

            auto distAt = [&](u32 idx) -> f64
            {
                const f64 px = lvls[idx].Price;
                return MaxF(0.0, isBid ? (midPx - px) : (px - midPx));
            };

            const f64 d0 = distAt(0);
            if (offsetMag < d0)
            {
                return d0 > 1e-12 ? (lvls[0].CumSize * (offsetMag / d0)) : lvls[0].CumSize;
            }

            f64 prevD = d0;
            f64 prevC = lvls[0].CumSize;
            for (u32 i = 1; i < count; i++)
            {
                const f64 curD = MaxF(prevD, distAt(i));
                const f64 curC = MaxF(prevC, lvls[i].CumSize);
                if (offsetMag <= curD)
                {
                    const f64 seg = curD - prevD;
                    if (seg <= 1e-12) return curC;
                    const f64 t = ClampF64((offsetMag - prevD) / seg, 0.0, 1.0);
                    return prevC + t * (curC - prevC);
                }
                prevD = curD;
                prevC = curC;
            }
            return prevC;
        }

        f32 EvalMonotoneSplineAtX(const f32* xs, const f32* ys, const f32* tangents, u32 count, f32 x)
        {
            if (count == 0) return 0.0f;
            if (x <= xs[0]) return ys[0];
            if (x >= xs[count - 1]) return ys[count - 1];
            u32 seg = 0;
            for (u32 i = 0; i + 1 < count; i++)
            {
                if (x <= xs[i + 1])
                {
                    seg = i;
                    break;
                }
            }
            const f32 x0 = xs[seg];
            const f32 x1 = xs[seg + 1];
            const f32 span = MaxF32(1e-4f, x1 - x0);
            const f32 t = ClampF32((x - x0) / span, 0.0f, 1.0f);
            const f32 y0 = ys[seg];
            const f32 y1 = ys[seg + 1];
            const f32 third = span / 3.0f;
            const f32 lo = MinF32(y0, y1);
            const f32 hi = MaxF32(y0, y1);
            const f32 c1 = ClampF32(y0 + tangents[seg] * third, lo, hi);
            const f32 c2 = ClampF32(y1 - tangents[seg + 1] * third, lo, hi);
            const f32 u = 1.0f - t;
            return u * u * u * y0 + 3.0f * u * u * t * c1 + 3.0f * u * t * t * c2 + t * t * t * y1;
        }

        void RenderDepthCanvasBg(UI::Element* el)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const i32 w = box.Right - box.Left;
            const i32 h = box.Bottom - box.Top;
            if (w < 40 || h < 36) return;

            ScratchScope scratch(UI::GetArena());

            const bool darkWell = Endfield::IsChartWellDark();
            const Color bg = darkWell ? Endfield::Tokens::ChartWellDark : Endfield::Tokens::ChartWellPaper;
            const Color gridCol = darkWell ? Color(155, 164, 160, 29) : Color(72, 78, 76, 42);
            const Color sepCol = darkWell ? Color(0x262B29) : Color(0xAEB4B2);
            const Color axisCol = darkWell ? Color(0x8E9591) : Color(0x484D4A);

            Renderer::FillRect(box, bg);
            Renderer::DrawRect(box, sepCol, 1);
            Endfield::DrawLCorner({box.Left + 2, box.Top + 2, box.Right - 2, box.Bottom - 2}, Color(0x5A625E), 6, true);

            const i32 axisH = 14;
            const Rect32 plot = {box.Left + 2, box.Top + 4, box.Right - 2, box.Bottom - axisH};
            const i32 pw = plot.Right - plot.Left;
            const i32 ph = plot.Bottom - plot.Top;
            if (pw < 24 || ph < 18) return;

            for (i32 g = 1; g <= 3; g++)
            {
                const i32 gy = plot.Top + (ph * g) / 4;
                Renderer::FillRect({plot.Left, gy, plot.Right, gy + 1}, gridCol);
            }
            for (i32 g = 1; g <= 3; g++)
            {
                if (g == 2) continue;
                const i32 gx = plot.Left + (pw * g) / 4;
                Renderer::FillRect({gx, plot.Top, gx + 1, plot.Bottom}, gridCol.WithOpacity(0.55f));
            }
            const i32 midX = plot.Left + pw / 2;
            DrawDashedVertRule(midX, plot.Top, plot.Bottom, sepCol, 3, 2);

            if (g_depthFrame.AwaitingLive || (g_depthFrame.BidCount == 0 && g_depthFrame.AskCount == 0))
            {
                g_depthSmooth.Initialized = false;
                const SChar* msg = g_depthFrame.AwaitingLive ? (g_depthFrame.UseChinese ? S("正在同步深度...") : S("SYNCING DEPTH..."))
                                                             : (g_depthFrame.UseChinese ? S("暂无盘口深度") : S("NO DEPTH DATA"));
                const Font::Family fnt = g_depthFrame.UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                Renderer::DrawString(FrameText(msg), plot, axisCol, TabularFont(fnt, 9), Renderer::TextAlign::Center);
                return;
            }

            f64 rawPeakCum = 0.0;
            if (g_depthFrame.BidCount > 0)
                rawPeakCum = MaxF(rawPeakCum, SampleBookSideCumLinear(g_depthFrame.Bids, g_depthFrame.BidCount, g_depthFrame.MidPrice,
                                                                      g_depthFrame.HalfSpan, true));
            if (g_depthFrame.AskCount > 0)
                rawPeakCum = MaxF(rawPeakCum, SampleBookSideCumLinear(g_depthFrame.Asks, g_depthFrame.AskCount, g_depthFrame.MidPrice,
                                                                      g_depthFrame.HalfSpan, false));
            const f64 rawTargetMaxCum = MaxF(1e-9, rawPeakCum * 1.08);
            const f64 rawMid = g_depthFrame.MidPrice;
            const f64 rawHalf = MaxF(1e-9, g_depthFrame.HalfSpan);

            const f32 dt = SampleFrameDt();
            const bool reduced = IsMotionReduced();
            const bool instChanged = (SStr_Compare(g_depthSmooth.BoundInstId, g_depthFrame.InstId) != 0);
            const bool snapNow = (!g_depthSmooth.Initialized || instChanged || reduced);
            if (instChanged) SStr_Copy(g_depthSmooth.BoundInstId, 32, g_depthFrame.InstId);

            if (snapNow)
            {
                g_depthSmooth.LatchedMid = rawMid;
                g_depthSmooth.LatchedHalf = rawHalf;
                g_depthSmooth.LatchedMaxCum = rawTargetMaxCum;
            }
            else
            {
                if (fabs(rawMid - g_depthSmooth.LatchedMid) > g_depthSmooth.LatchedHalf * 0.025) g_depthSmooth.LatchedMid = rawMid;
                if (fabs(rawHalf - g_depthSmooth.LatchedHalf) > g_depthSmooth.LatchedHalf * 0.05) g_depthSmooth.LatchedHalf = rawHalf;
                if (rawTargetMaxCum > g_depthSmooth.LatchedMaxCum * 1.02 || rawTargetMaxCum < g_depthSmooth.LatchedMaxCum * 0.84)
                    g_depthSmooth.LatchedMaxCum = rawTargetMaxCum;
            }

            bool depthMoving = false;
            DampF64(g_depthSmooth.AnimMidPrice, g_depthSmooth.LatchedMid, 26.0, dt, MaxF(1e-11, g_depthSmooth.LatchedHalf * 0.0003),
                    snapNow, depthMoving);
            DampF64(g_depthSmooth.AnimHalfSpan, g_depthSmooth.LatchedHalf, 26.0, dt, MaxF(1e-11, g_depthSmooth.LatchedHalf * 0.0003),
                    snapNow, depthMoving);
            DampF64(g_depthSmooth.AnimMaxCum, g_depthSmooth.LatchedMaxCum, 26.0, dt, MaxF(1e-11, g_depthSmooth.LatchedMaxCum * 0.0003),
                    snapNow, depthMoving);

            const f64 sampleMid = g_depthSmooth.AnimMidPrice;
            const f64 sampleHalf = MaxF(1e-10, g_depthSmooth.AnimHalfSpan);
            const f64 sampleMaxCum = MaxF(1e-9, g_depthSmooth.AnimMaxCum);

            g_depthSmooth.AnimBidCum[0] = 0.0f;
            g_depthSmooth.AnimAskCum[0] = 0.0f;
            for (u32 s = 1; s < kDepthCurveSamples; s++)
            {
                const f64 offsetFrac = (f64)s / (f64)(kDepthCurveSamples - 1u);
                const f64 offsetPx = offsetFrac * sampleHalf;
                const f64 rawBid = SampleBookSideCumLinear(g_depthFrame.Bids, g_depthFrame.BidCount, sampleMid, offsetPx, true);
                const f64 rawAsk = SampleBookSideCumLinear(g_depthFrame.Asks, g_depthFrame.AskCount, sampleMid, offsetPx, false);
                const f32 tBid = (f32)ClampF64(rawBid / sampleMaxCum, 0.0, 1.0);
                const f32 tAsk = (f32)ClampF64(rawAsk / sampleMaxCum, 0.0, 1.0);
                DampF32(g_depthSmooth.AnimBidCum[s], tBid, 26.0f, dt, 0.0003f, snapNow, depthMoving);
                DampF32(g_depthSmooth.AnimAskCum[s], tAsk, 26.0f, dt, 0.0003f, snapNow, depthMoving);
            }
            g_depthSmooth.Initialized = true;

            const f64 animMid = g_depthSmooth.AnimMidPrice;
            const f64 animHalf = MaxF(1e-10, g_depthSmooth.AnimHalfSpan);
            const f64 leftPx = animMid - animHalf;
            const f64 rightPx = animMid + animHalf;
            const f64 fullSpan = MaxF(1e-12, rightPx - leftPx);
            const f64 animMaxCum = MaxF(1e-9, g_depthSmooth.AnimMaxCum);

            const f32 floorY = (f32)plot.Bottom;
            const f32 usableH = (f32)(ph - 4);
            const Color bidCol = darkWell ? Endfield::Tokens::Green : Endfield::Tokens::GreenInkLight;
            const Color askCol = darkWell ? Endfield::Tokens::Red : Endfield::Tokens::RedInkLight;

            f32* bidXs = SArena_PushArray<f32>(scratch.Arena(), kDepthCurveSamples);
            f32* bidYs = SArena_PushArray<f32>(scratch.Arena(), kDepthCurveSamples);
            f32* bidTan = SArena_PushArray<f32>(scratch.Arena(), kDepthCurveSamples);
            f32* askXs = SArena_PushArray<f32>(scratch.Arena(), kDepthCurveSamples);
            f32* askYs = SArena_PushArray<f32>(scratch.Arena(), kDepthCurveSamples);
            f32* askTan = SArena_PushArray<f32>(scratch.Arena(), kDepthCurveSamples);

            const f32 leftSpanW = MaxF32(1.0f, (f32)(midX - plot.Left));
            const f32 rightSpanW = MaxF32(1.0f, (f32)(plot.Right - midX));
            for (u32 i = 0; i < kDepthCurveSamples; i++)
            {
                const f32 t = (f32)i / (f32)(kDepthCurveSamples - 1u);
                // Bid: strictly increasing X from plot.Left (deepest sample 63) -> midX (sample 0 == floorY)
                bidXs[i] = (f32)plot.Left + leftSpanW * t;
                bidYs[i] = floorY - usableH * ClampF32(g_depthSmooth.AnimBidCum[kDepthCurveSamples - 1u - i], 0.0f, 1.0f);

                // Ask: strictly increasing X from midX (sample 0 == floorY) -> plot.Right (deepest sample 63)
                askXs[i] = (f32)midX + rightSpanW * t;
                askYs[i] = floorY - usableH * ClampF32(g_depthSmooth.AnimAskCum[i], 0.0f, 1.0f);
            }

            ComputeMonotoneTangents(scratch.Arena(), bidXs, bidYs, kDepthCurveSamples, bidTan);
            ComputeMonotoneTangents(scratch.Arena(), askXs, askYs, kDepthCurveSamples, askTan);

            Renderer::PushClipRect(plot);

            if (g_depthFrame.BidCount > 0)
            {
                const Renderer::PathView bidArea =
                    BuildFlattenedMonotoneAreaPoly(UI::GetArena(), bidXs, bidYs, bidTan, kDepthCurveSamples, floorY);
                DrawLayeredAreaFill(bidArea, {plot.Left, plot.Top, midX + 1, plot.Bottom}, bidCol, 0.32f, 0.03f, true, 14);

                Renderer::PathBuilder pbBid(UI::GetArena(), kDepthCurveSamples * 2 + 4);
                AppendMonotoneCubicForward(pbBid, bidXs, bidYs, bidTan, kDepthCurveSamples, true);
                Renderer::DrawPath(
                    pbBid.View(),
                    Renderer::PathStyle{}.Stroke(bidCol, 1.65f).Join(Renderer::PathStrokeJoin::Round).Cap(Renderer::PathStrokeCap::Round));
            }

            if (g_depthFrame.AskCount > 0)
            {
                const Renderer::PathView askArea =
                    BuildFlattenedMonotoneAreaPoly(UI::GetArena(), askXs, askYs, askTan, kDepthCurveSamples, floorY);
                DrawLayeredAreaFill(askArea, {midX - 1, plot.Top, plot.Right, plot.Bottom}, askCol, 0.32f, 0.03f, true, 14);

                Renderer::PathBuilder pbAsk(UI::GetArena(), kDepthCurveSamples * 2 + 4);
                AppendMonotoneCubicForward(pbAsk, askXs, askYs, askTan, kDepthCurveSamples, true);
                Renderer::DrawPath(
                    pbAsk.View(),
                    Renderer::PathStyle{}.Stroke(askCol, 1.65f).Join(Renderer::PathStrokeJoin::Round).Cap(Renderer::PathStrokeCap::Round));
            }

            SChar peakStr[24];
            FormatCompactVolume(peakStr, 24, animMaxCum / 1.08);
            Renderer::DrawString(FrameText(peakStr), {plot.Left + 4, plot.Top + 1, plot.Left + 76, plot.Top + 13}, axisCol,
                                 TabularFont(Endfield::MonoFontFamily(), 8), Renderer::TextAlign::MiddleLeft);

            if (g_depthFrame.Hovered && PointInRect32(g_depthFrame.Mouse, box))
            {
                const i32 hx = ClampI32(g_depthFrame.Mouse.X, plot.Left + 1, plot.Right - 1);
                const f64 fracX = ClampF64((f64)(hx - plot.Left) / (f64)MaxI32(1, pw), 0.0, 1.0);
                const f64 rawPx = leftPx + fracX * fullSpan;
                const f64 hPx =
                    MaxF(g_depthFrame.TickSize > 0.0 ? g_depthFrame.TickSize : 1e-10, SnapPriceToTick(rawPx, g_depthFrame.TickSize));
                const bool onBidSide = (hx <= midX);
                const f32 dotY = onBidSide ? EvalMonotoneSplineAtX(bidXs, bidYs, bidTan, kDepthCurveSamples, (f32)hx)
                                           : EvalMonotoneSplineAtX(askXs, askYs, askTan, kDepthCurveSamples, (f32)hx);
                const f64 normCum = ClampF64((f64)(floorY - dotY) / (f64)MaxF32(1.0f, usableH), 0.0, 1.0);
                const f64 cumAtPx = normCum * animMaxCum;
                const f64 deltaPct = animMid > 1e-12 ? ((hPx - animMid) / animMid) * 100.0 : 0.0;

                const Color sideCol = onBidSide ? bidCol : askCol;
                DrawDashedVertRule(hx, plot.Top, plot.Bottom, sepCol, 3, 2);
                DrawDashedHorizRule(plot.Left, plot.Right, (i32)roundf(dotY), sepCol.WithOpacity(0.75f), 3, 2);
                Endfield::DrawDiamondFiducial((f32)hx, dotY, 3.4f, Endfield::Tokens::ObsidianBezel, sideCol);

                SChar pS[24], cS[24], tip[80];
                FormatPrice(pS, 24, hPx, g_depthFrame.TickSize);
                FormatCompactVolume(cS, 24, cumAtPx);
                if (g_depthFrame.UseChinese)
                    SStr_Format(tip, S(" %s %s · %s%.2f%% · Σ %s "), onBidSide ? S("买") : S("卖"), pS, deltaPct >= 0.0 ? S("+") : S(""),
                                deltaPct, cS);
                else
                    SStr_Format(tip, S(" %s %s · %s%.2f%% · Σ %s "), onBidSide ? S("BID") : S("ASK"), pS, deltaPct >= 0.0 ? S("+") : S(""),
                                deltaPct, cS);

                const Font::Family tipFont = g_depthFrame.UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                const Renderer::FontSpec tipSpec = TabularFont(tipFont, 8, Renderer::FontStyle_Bold);
                const SString sTip = FrameText(tip);
                const i32 tw = MinI32(pw - 6, (i32)Renderer::MeasureString(sTip, tipSpec).Width + 10);
                const i32 tl = ClampI32(hx - tw / 2, plot.Left + 3, MaxI32(plot.Left + 3, plot.Right - tw - 3));
                const Rect32 tRect = {tl, plot.Top + 3, tl + tw, plot.Top + 17};
                Endfield::DrawClosedChamferTag(tRect, 4.0f, 0, Endfield::Tokens::ObsidianBezel, sideCol);
                Renderer::DrawString(sTip, tRect, onBidSide ? Endfield::Tokens::Green : Endfield::Tokens::RedTextDark, tipSpec,
                                     Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            }

            Renderer::PopClipRect();

            Renderer::FillRect({box.Left + 1, plot.Bottom, box.Right - 1, plot.Bottom + 1}, sepCol);
            SChar lLbl[24], mLbl[24], rLbl[24];
            FormatPrice(lLbl, 24, leftPx, g_depthFrame.TickSize);
            FormatPrice(mLbl, 24, animMid, g_depthFrame.TickSize);
            FormatPrice(rLbl, 24, rightPx, g_depthFrame.TickSize);
            const Renderer::FontSpec axSpec = TabularFont(Endfield::MonoFontFamily(), 8);
            const i32 ay0 = plot.Bottom + 1;
            const i32 ay1 = box.Bottom - 1;
            Renderer::DrawString(FrameText(lLbl), {box.Left + 4, ay0, midX - 24, ay1}, WellPositiveText(darkWell), axSpec,
                                 Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Hidden);
            Renderer::DrawString(FrameText(mLbl), {midX - 34, ay0, midX + 34, ay1}, axisCol, axSpec, Renderer::TextAlign::Center,
                                 Renderer::TextOverflow::Hidden);
            Renderer::DrawString(FrameText(rLbl), {midX + 24, ay0, box.Right - 4, ay1}, WellNegativeText(darkWell), axSpec,
                                 Renderer::TextAlign::MiddleRight, Renderer::TextOverflow::Hidden);

            if (depthMoving) UI::RequestNextFrame(UI::FrameReason::Animation);
        }
    } // namespace

    void DrawSyncingCandlesStatusPlate(Rect32 box, Rect32 fullPlot, Color gridCol, bool dark, bool useChinese)
    {
        const i32 pw = fullPlot.Right - fullPlot.Left;
        const i32 ph = fullPlot.Bottom - fullPlot.Top;
        if (pw > 30 && ph > 30)
        {
            for (i32 g = 1; g <= 5; g++)
            {
                const i32 gy = fullPlot.Top + (ph * g) / 6;
                Renderer::FillRect({fullPlot.Left, gy, fullPlot.Right, gy + 1}, gridCol);
                const i32 gx = fullPlot.Left + (pw * g) / 6;
                Renderer::FillRect({gx, fullPlot.Top, gx + 1, fullPlot.Bottom}, gridCol);
            }
        }

        const i32 cardW = MinI32(256, (box.Right - box.Left) - 24);
        const i32 cardH = 36;
        if (cardW < 80 || (box.Bottom - box.Top) < 60) return;

        const i32 cx = (box.Left + box.Right) / 2;
        const i32 cy = (box.Top + box.Bottom) / 2;
        const Rect32 cardR = {cx - cardW / 2, cy - cardH / 2, cx + cardW / 2, cy + cardH / 2};

        Endfield::DrawClosedChamferTag(cardR, 7.0f, 0, Endfield::Tokens::ObsidianBezel,
                                       dark ? Endfield::Tokens::Yellow : Endfield::Tokens::NearBlack);
        Renderer::FillRect({cardR.Left, cardR.Top + 1, cardR.Left + 3, cardR.Bottom - 1}, Endfield::Tokens::Yellow);

        const SChar* txt = useChinese ? S("正在同步 OKX 实时 K 线...") : S("SYNCING OKX LIVE K-LINE...");
        const Font::Family fnt = useChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
        Renderer::DrawString(FrameText(txt), {cardR.Left + 10, cardR.Top, cardR.Right - 8, cardR.Bottom}, Endfield::Tokens::MicroTagText,
                             TabularFont(fnt, 10, Renderer::FontStyle_Bold), Renderer::TextAlign::Center, Renderer::TextOverflow::Ellipsis);
    }

    void DrawBarLockedTimeGridAndAxis(const ChartPlotFrame& f)
    {
        if (f.VisEnd <= f.VisStart || f.TotalBars == 0) return;

        // Dense Dual-Tier Bar-Locked Vertical Time Grid (~74px major timestamp + ~37px midpoint sub-grid)
        static constexpr u32 kCleanStrides[] = {2, 4, 6, 8, 10, 12, 15, 20, 24, 30, 40, 48, 60, 80, 96, 120, 160};
        const f32 minBars = 74.0f / MaxF32(0.25f, f.StepX);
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
        const u32 barIntervalIdx = f.BarIntervalIdx;
        const u32 firstTickBar = (f.DrawStart / stride) * stride;
        const u32 halfStride = stride >= 2u ? (stride / 2u) : 0u;
        i32 lastLabelRight = f.TimeGutter.Left - 20;

        for (u32 b = firstTickBar; b < f.DrawEnd; b += stride)
        {
            if (halfStride > 0u)
            {
                const u32 subBar = b + halfStride;
                if (subBar < f.DrawEnd)
                {
                    const i32 sgx = (i32)roundf(f.BarOriginX + (((f32)subBar + 0.5f) - f.StartF) * f.StepX);
                    if (sgx > f.FullPlot.Left + 1 && sgx < f.FullPlot.Right - 1)
                    {
                        Renderer::FillRect({sgx, f.FullPlot.Top, sgx + 1, f.FullPlot.Bottom}, f.MinorGridCol);
                    }
                }
            }

            const f32 rawX = f.BarOriginX + (((f32)b + 0.5f) - f.StartF) * f.StepX;
            const i32 gx = (i32)roundf(rawX);
            if (gx <= f.FullPlot.Left + 1 || gx >= f.FullPlot.Right - 1) continue;

            Renderer::FillRect({gx, f.FullPlot.Top, gx + 1, f.FullPlot.Bottom}, f.GridCol);

            if (f.HoverVisible && f.Vs->CrosshairAlpha > 0.30f && fabsf((f32)gx - f.Vs->AnimCrossX) < 52.0f) continue;

            SChar tsLbl[24];
            FormatAxisTimestamp(tsLbl, 24, f.Bars[b].TimestampMs, barIntervalIdx, false);
            const SString sLbl = FrameText(tsLbl);
            const i32 halfW = ((i32)Renderer::MeasureString(sLbl, tsSpec).Width + 4) / 2;
            const i32 lx0 = gx - halfW;
            const i32 lx1 = gx + halfW;
            if (lx0 < f.TimeGutter.Left + 2 || lx1 > f.TimeGutter.Right - 2 || lx0 < lastLabelRight + 8) continue;

            Renderer::DrawString(sLbl, {lx0, f.TimeGutter.Top + 4, lx1, f.TimeGutter.Bottom}, f.AxisTextCol, tsSpec,
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            lastLabelRight = lx1;
        }
    }

    void DrawCrosshairTimePill(const ChartPlotFrame& f)
    {
        if (!f.HoverVisible || f.InspectIdx >= f.TotalBars) return;

        SChar tsTxt[28];
        FormatAxisTimestamp(tsTxt, 28, f.Bars[f.InspectIdx].TimestampMs, f.BarIntervalIdx, true);
        const SString sTxt = FrameText(tsTxt);
        const Renderer::FontSpec spec = TabularFont(Endfield::MonoFontFamily(), 9, Renderer::FontStyle_Bold);
        const i32 pillW = MinI32(f.PlotW - 4, (i32)Renderer::MeasureString(sTxt, spec).Width + 14);
        const i32 cx = (i32)roundf(f.Vs->AnimCrossX);
        const i32 left = ClampI32(cx - pillW / 2, f.TimeGutter.Left + 1, MaxI32(f.TimeGutter.Left + 1, f.TimeGutter.Right - pillW - 1));
        const Rect32 pillR = {left, f.TimeGutter.Top + 1, left + pillW, f.TimeGutter.Bottom};

        Endfield::DrawClosedChamferTag(pillR, 4.0f, 2, Endfield::Tokens::ObsidianBezel, Endfield::Tokens::Yellow);
        Renderer::DrawString(sTxt, pillR, Endfield::Tokens::Yellow, spec, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
    }

    void DrawLiveCandleCountdownBadge(const ChartPlotFrame& f)
    {
        if (!f.Eng || UI::IsAutomated() || f.Eng->LiveServerEpochMs == 0 || f.TotalBars == 0 || !f.HasLiveAxisBadge) return;
        if (f.Eng->MarketStreamMode == StreamMode::OfflineSim) return;

        const u64 tipTs = f.Bars[f.TotalBars - 1].TimestampMs;
        if (tipTs == 0) return;

        ChartRuntimeState& rt = RuntimeState();
        const u64 rawServerMs = f.Eng->LiveServerEpochMs;
        const u64 frameUs = UI::GetFrameTimeUs();
        if (rawServerMs != rt.LastObservedServerEpochMs)
        {
            rt.LastObservedServerEpochMs = rawServerMs;
            rt.LastServerTickFrameUs = frameUs;
        }
        const u64 elapsedMs = (frameUs > rt.LastServerTickFrameUs) ? ((frameUs - rt.LastServerTickFrameUs) / 1000ull) : 0ull;
        const u64 nowMs = rawServerMs + elapsedMs;

        const u64 durMs = Trade::BarDurationMs((i32)f.BarIntervalIdx);
        u64 remMs = (nowMs < tipTs + durMs) ? ((tipTs + durMs) - nowMs) : (durMs - ((nowMs - tipTs) % durMs));

        const u64 remSec = (remMs + 999ull) / 1000ull;
        SChar cdTxt[24];
        if (remSec >= 3600ull)
        {
            SStr_Format(cdTxt, 24, S("T-%02u:%02u:%02u"), (u32)(remSec / 3600ull), (u32)((remSec % 3600ull) / 60ull),
                        (u32)(remSec % 60ull));
        }
        else
        {
            SStr_Format(cdTxt, 24, S("T-%02u:%02u"), (u32)(remSec / 60ull), (u32)(remSec % 60ull));
        }

        auto canPlaceCountdownAt = [&](i32 candTop, i32 extraPad) -> bool
        {
            if (candTop < f.PricePlot.Top + extraPad || candTop + 13 > f.PricePlot.Bottom - extraPad) return false;
            if (f.HasHoverPriceBadge && f.Vs->CrosshairAlpha > 0.55f && abs(f.HoverBadgeY - (candTop + 6)) < (16 + extraPad)) return false;
            const Rect32 padR = {f.PricePlot.Right + 1, candTop - 1 - extraPad, f.Box.Right - 2, candTop + 14 + extraPad};
            for (u32 i = 0; i < rt.PlacedAxisPillCount; i++)
            {
                if (RectsIntersect(padR, rt.PlacedAxisPills[i])) return false;
            }
            return true;
        };

        const i32 belowTop = f.LiveAxisBadgeY + 10;
        const i32 aboveTop = f.LiveAxisBadgeY - 23;
        i32 cdTop = -10000;
        if (rt.CountdownAbove)
        {
            if (canPlaceCountdownAt(aboveTop, 0))
                cdTop = aboveTop;
            else if (canPlaceCountdownAt(belowTop, 3))
            {
                cdTop = belowTop;
                rt.CountdownAbove = false;
            }
            else if (canPlaceCountdownAt(belowTop, 0))
                cdTop = belowTop;
        }
        else
        {
            if (canPlaceCountdownAt(belowTop, 0))
                cdTop = belowTop;
            else if (canPlaceCountdownAt(aboveTop, 3))
            {
                cdTop = aboveTop;
                rt.CountdownAbove = true;
            }
            else if (canPlaceCountdownAt(aboveTop, 0))
                cdTop = aboveTop;
        }

        if (cdTop >= f.PricePlot.Top)
        {
            const Rect32 cdR = {f.PricePlot.Right + 2, cdTop, f.Box.Right - 3, cdTop + 13};
            Renderer::FillRect(cdR, Endfield::Tokens::ObsidianBezel);
            Renderer::DrawRect(cdR, Color(0x2C312F), 1);
            Renderer::DrawString(FrameText(cdTxt), cdR, Endfield::Tokens::Cyan, TabularFont(Endfield::MonoFontFamily(), 8),
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
        }

        const u64 remSubSecMs = remMs % 1000ull;
        const u64 toBoundaryMs = (remSubSecMs == 0ull) ? 1000ull : remSubSecMs;
        UI::RequestFrameAfter((toBoundaryMs + 20ull) * 1000ull);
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

        UI::BeginContainer(S("ob_depth_hdr"), UI::ElementOptions{}
                                                  .Width(UI::SizeFill())
                                                  .Padding(UI::Padding(2, 6))
                                                  .Row()
                                                  .AlignItems(UI::AlignItems::Center)
                                                  .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                  .BackgroundColor(Endfield::Tokens::ObsidianBezel)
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
        f64 bidSpan = hasBids ? MaxF(0.0, midPx - book.Bids[bidCount - 1].Price) : 0.0;
        f64 askSpan = hasAsks ? MaxF(0.0, book.Asks[askCount - 1].Price - midPx) : 0.0;
        const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
        if (bidCount >= 10u)
        {
            const f64 p80Bid = MaxF(tick * 4.0, midPx - book.Bids[(bidCount * 4u) / 5u].Price);
            if (bidSpan > p80Bid * 3.5) bidSpan = p80Bid * 3.5;
        }
        if (askCount >= 10u)
        {
            const f64 p80Ask = MaxF(tick * 4.0, book.Asks[(askCount * 4u) / 5u].Price - midPx);
            if (askSpan > p80Ask * 3.5) askSpan = p80Ask * 3.5;
        }
        const f64 halfSpan = MaxF(tick * 5.0, MaxF(bidSpan, askSpan) * 1.04);

        memset(&g_depthFrame, 0, sizeof(g_depthFrame));
        SStr_Copy(g_depthFrame.InstId, 32, spec.InstId);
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
                const f64 clickMid = g_depthSmooth.Initialized ? g_depthSmooth.AnimMidPrice : g_depthFrame.MidPrice;
                const f64 clickHalf = g_depthSmooth.Initialized ? g_depthSmooth.AnimHalfSpan : halfSpan;
                const f64 fracX = ClampF64((f64)(depthRes.PressPosition.X - (box.Left + 2)) / (f64)pw, 0.0, 1.0);
                const f64 leftPx = clickMid - clickHalf;
                const f64 rawPx = leftPx + fracX * (2.0 * clickHalf);
                clickedPrice = MaxF(tick, SnapPriceToTick(rawPx, tick));
            }
        }
        return clickedPrice;
    }
} // namespace Trade::Charts::Internal
