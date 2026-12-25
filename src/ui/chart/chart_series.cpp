#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    void DampF32(f32& cur, f32 target, f32 rate, f32 dt, f32 eps, bool reduced, bool& outMoving)
    {
        if (reduced || fabsf(target - cur) <= eps)
        {
            cur = target;
            return;
        }
        const f32 alpha = 1.0f - expf(-rate * dt);
        cur += (target - cur) * alpha;
        if (fabsf(target - cur) <= eps)
            cur = target;
        else
            outMoving = true;
    }

    void DampF64(f64& cur, f64 target, f64 rate, f32 dt, f64 eps, bool reduced, bool& outMoving)
    {
        if (reduced || fabs(target - cur) <= eps)
        {
            cur = target;
            return;
        }
        const f64 alpha = 1.0 - exp(-rate * (f64)dt);
        cur += (target - cur) * alpha;
        if (fabs(target - cur) <= eps)
            cur = target;
        else
            outMoving = true;
    }

    void ComputeMonotoneTangents(SArena* scratchArena, const f32* xs, const f32* ys, u32 count, f32* outTangents)
    {
        if (count == 0) return;
        if (count == 1)
        {
            outTangents[0] = 0.0f;
            return;
        }

        f32* dx = SArena_PushArray<f32>(scratchArena, count);
        f32* slopes = SArena_PushArray<f32>(scratchArena, count);
        for (u32 i = 0; i + 1 < count; i++)
        {
            dx[i] = MaxF32(1e-4f, xs[i + 1] - xs[i]);
            slopes[i] = (ys[i + 1] - ys[i]) / dx[i];
        }

        outTangents[0] = slopes[0];
        outTangents[count - 1] = slopes[count - 2];
        for (u32 i = 1; i + 1 < count; i++)
        {
            const f32 s0 = slopes[i - 1];
            const f32 s1 = slopes[i];
            if (s0 * s1 > 0.0f)
            {
                const f32 w1 = 2.0f * dx[i] + dx[i - 1];
                const f32 w2 = dx[i] + 2.0f * dx[i - 1];
                outTangents[i] = (w1 + w2) / (w1 / s0 + w2 / s1);
            }
            else
            {
                outTangents[i] = 0.0f;
            }
        }
    }

    void AppendMonotoneCubicForward(Renderer::PathBuilder& pb, const f32* xs, const f32* ys, const f32* tangents, u32 count,
                                    bool moveToFirst)
    {
        if (count == 0) return;
        if (moveToFirst)
            pb.MoveTo(xs[0], ys[0]);
        else
            pb.LineTo(xs[0], ys[0]);

        for (u32 i = 0; i + 1 < count; i++)
        {
            const f32 x0 = xs[i];
            const f32 y0 = ys[i];
            const f32 x1 = xs[i + 1];
            const f32 y1 = ys[i + 1];
            const f32 third = (x1 - x0) / 3.0f;
            const f32 lo = MinF32(y0, y1);
            const f32 hi = MaxF32(y0, y1);
            const f32 c1 = ClampF32(y0 + tangents[i] * third, lo, hi);
            const f32 c2 = ClampF32(y1 - tangents[i + 1] * third, lo, hi);
            pb.CubicTo(x0 + third, c1, x1 - third, c2, x1, y1);
        }
    }

    void AppendMonotoneCubicReverse(Renderer::PathBuilder& pb, const f32* xs, const f32* ys, const f32* tangents, u32 count)
    {
        if (count == 0) return;
        pb.LineTo(xs[count - 1], ys[count - 1]);
        for (i32 i = (i32)count - 2; i >= 0; i--)
        {
            const f32 x0 = xs[i];
            const f32 y0 = ys[i];
            const f32 x1 = xs[i + 1];
            const f32 y1 = ys[i + 1];
            const f32 third = (x1 - x0) / 3.0f;
            const f32 lo = MinF32(y0, y1);
            const f32 hi = MaxF32(y0, y1);
            const f32 c1 = ClampF32(y0 + tangents[i] * third, lo, hi);
            const f32 c2 = ClampF32(y1 - tangents[i + 1] * third, lo, hi);
            pb.CubicTo(x1 - third, c2, x0 + third, c1, x0, y0);
        }
    }

    void DrawSmoothSeriesLine(SArena* scratchArena, const f32* xs, const f32* ys, u32 count, Color color, f32 width)
    {
        if (count < 2) return;
        f32* tangents = SArena_PushArray<f32>(scratchArena, count);
        ComputeMonotoneTangents(scratchArena, xs, ys, count, tangents);
        Renderer::PathBuilder pb(UI::GetArena(), count * 2 + 4);
        AppendMonotoneCubicForward(pb, xs, ys, tangents, count, true);
        Renderer::DrawPath(pb.View(), Renderer::PathStyle{}.Stroke(color, width).Join(Renderer::PathStrokeJoin::Round));
    }

    Renderer::PathView BuildFlattenedMonotoneAreaPoly(SArena* arena, const f32* xs, const f32* ys, const f32* tangents, u32 count,
                                                      f32 baselineY)
    {
        if (count < 2) return {};
        const f32 totalSpanX = fabsf(xs[count - 1] - xs[0]);
        const u32 avgSteps = (u32)ClampI32((i32)ceilf((totalSpanX / (f32)(count - 1)) * 0.22f), 1, 6);
        Renderer::PathBuilder pb(arena, count * avgSteps + 6);
        pb.MoveTo(xs[0], ys[0]);
        for (u32 i = 0; i + 1 < count; i++)
        {
            const f32 x0 = xs[i];
            const f32 y0 = ys[i];
            const f32 x1 = xs[i + 1];
            const f32 y1 = ys[i + 1];
            const u32 subSteps = (u32)ClampI32((i32)ceilf(fabsf(x1 - x0) * 0.22f), 1, 6);
            if (subSteps <= 1)
            {
                pb.LineTo(x1, y1);
                continue;
            }
            const f32 third = (x1 - x0) / 3.0f;
            const f32 lo = MinF32(y0, y1);
            const f32 hi = MaxF32(y0, y1);
            const f32 c1 = ClampF32(y0 + tangents[i] * third, lo, hi);
            const f32 c2 = ClampF32(y1 - tangents[i + 1] * third, lo, hi);
            for (u32 s = 1; s < subSteps; s++)
            {
                const f32 t = (f32)s / (f32)subSteps;
                const f32 u = 1.0f - t;
                const f32 u2 = u * u;
                const f32 t2 = t * t;
                const f32 px = x0 + (x1 - x0) * t;
                const f32 py = u2 * u * y0 + 3.0f * u2 * t * c1 + 3.0f * u * t2 * c2 + t2 * t * y1;
                pb.LineTo(px, py);
            }
            pb.LineTo(x1, y1);
        }
        pb.LineTo(xs[count - 1], baselineY).LineTo(xs[0], baselineY).Close();
        return pb.View();
    }

    void DrawLayeredAreaFill(Renderer::PathView closedPoly, Rect32 bandBounds, Color color, f32 denseAlpha, f32 faintAlpha, bool denseAtTop,
                             i32 stripCount)
    {
        const i32 totalH = bandBounds.Bottom - bandBounds.Top;
        if (totalH <= 1 || bandBounds.Right <= bandBounds.Left) return;
        const i32 strips = ClampI32(stripCount, 4, 24);
        for (i32 s = 0; s < strips; s++)
        {
            const i32 y0 = bandBounds.Top + (totalH * s) / strips;
            const i32 y1 = bandBounds.Top + (totalH * (s + 1)) / strips;
            if (y1 <= y0) continue;

            f32 t = ((f32)s + 0.5f) / (f32)strips;
            if (!denseAtTop) t = 1.0f - t;
            const f32 weight = (1.0f - t) * (1.0f - 0.45f * t);
            const f32 alpha = faintAlpha + (denseAlpha - faintAlpha) * weight;
            if (alpha <= 0.003f) continue;

            Renderer::PushClipRect({bandBounds.Left, y0, bandBounds.Right, y1});
            Renderer::DrawPath(closedPoly, Renderer::PathStyle{}.Fill(color.WithOpacity(alpha)));
            Renderer::PopClipRect();
        }
    }

    void DrawDashedHorizRule(i32 x0, i32 x1, i32 y, Color col, i32 dashLen, i32 gapLen)
    {
        if (x1 <= x0 || col.A == 0) return;
        const i32 dLen = MaxI32(1, dashLen);
        const i32 step = MaxI32(2, dLen + MaxI32(1, gapLen));
        for (i32 x = x0; x < x1; x += step)
        {
            const i32 xe = MinI32(x + dLen, x1);
            Renderer::FillRect({x, y, xe, y + 1}, col);
        }
    }

    void DrawDashedVertRule(i32 x, i32 y0, i32 y1, Color col, i32 dashLen, i32 gapLen)
    {
        if (y1 <= y0 || col.A == 0) return;
        const i32 dLen = MaxI32(1, dashLen);
        const i32 step = MaxI32(2, dLen + MaxI32(1, gapLen));
        for (i32 y = y0; y < y1; y += step)
        {
            const i32 ye = MinI32(y + dLen, y1);
            Renderer::FillRect({x, y, x + 1, ye}, col);
        }
    }

    void DrawOpticalAxisRulers(Rect32 plotRect, Rect32 timeGutter, bool darkWell)
    {
        const Color sepCol = darkWell ? Color(0x262B29) : Color(0xAEB4B2);
        const Color tickMinor = darkWell ? Color(154, 164, 158, 86) : Color(70, 76, 74, 108);
        const Color tickMajor = darkWell ? Color(0x9AA49E) : Color(0x323634);

        Renderer::FillRect({plotRect.Right, plotRect.Top, plotRect.Right + 1, plotRect.Bottom}, sepCol);
        Renderer::FillRect({timeGutter.Left, timeGutter.Top, timeGutter.Right, timeGutter.Top + 1}, sepCol);

        // EP.17 9px-pitch right Y-axis optical coordinate ruler
        for (i32 ry = plotRect.Top, idx = 0; ry <= plotRect.Bottom; ry += 9, idx++)
        {
            const bool major = (idx % 5 == 0);
            Renderer::FillRect({plotRect.Right + 1, ry, plotRect.Right + (major ? 6 : 3), ry + 1}, major ? tickMajor : tickMinor);
        }

        // EP.17 9px-pitch bottom X-axis optical coordinate ruler
        for (i32 rx = timeGutter.Left, idx = 0; rx <= timeGutter.Right; rx += 9, idx++)
        {
            const bool major = (idx % 5 == 0);
            Renderer::FillRect({rx, timeGutter.Top + 1, rx + 1, timeGutter.Top + (major ? 5 : 3)}, major ? tickMajor : tickMinor);
        }
    }

    void FormatTimestampShort(SChar* out, u32 cap, u64 tsMs)
    {
        if (tsMs == 0)
        {
            SStr_Copy(out, cap, S("--:--"));
            return;
        }
        const i64 totalSec = (i64)(tsMs / 1000ull) + Trade::kDisplayUtcOffsetSec;
        const i64 days = totalSec >= 0 ? (totalSec / 86400ll) : ((totalSec - 86399ll) / 86400ll);
        const i32 secOfDay = (i32)(totalSec - days * 86400ll);
        const i32 hh = secOfDay / 3600;
        const i32 mm = (secOfDay % 3600) / 60;

        const i64 z = days + 719468ll;
        const i64 era = (z >= 0 ? z : z - 146096ll) / 146097ll;
        const u32 doe = (u32)(z - era * 146097ll);
        const u32 yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
        const u32 doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
        const u32 mp = (5u * doy + 2u) / 153u;
        const u32 d = doy - (153u * mp + 2u) / 5u + 1u;
        const u32 m = mp < 10u ? mp + 3u : mp - 9u;
        SStr_Format(out, cap, S("%02u-%02u %02d:%02d"), m, d, hh, mm);
    }

    void FormatCompactVolume(SChar* out, u32 cap, f64 vol)
    {
        const f64 av = fabs(vol);
        const SChar* sign = vol < 0.0 ? S("-") : S("");
        if (av >= 1e9)
            SStr_Format(out, cap, S("%s%.2fB"), sign, av / 1e9);
        else if (av >= 1e6)
            SStr_Format(out, cap, S("%s%.2fM"), sign, av / 1e6);
        else if (av >= 1e3)
            SStr_Format(out, cap, S("%s%.1fK"), sign, av / 1e3);
        else
            SStr_Format(out, cap, S("%s%.2f"), sign, av);
    }

    void DrawChartGridAndAxis(const ChartPlotFrame& f)
    {
        const bool simDraftActive = (f.Eng != nullptr && f.Eng->Mode == TradingMode::Sim && f.Vs->Draft.Active);
        const bool allowDraftTpSl = simDraftActive && !(f.Spec->Type == InstType::Spot && f.Vs->Draft.Side == OrderSide::Sell);
        const i32 draftTpY = (allowDraftTpSl && f.Vs->Draft.TpPrice >= f.MinPx && f.Vs->Draft.TpPrice <= f.MaxPx)
                                 ? ClampI32((i32)roundf(PriceToY(f, f.Vs->Draft.TpPrice)), f.PricePlot.Top + 8, f.PricePlot.Bottom - 8)
                                 : -10000;
        const i32 draftSlY = (allowDraftTpSl && f.Vs->Draft.SlPrice >= f.MinPx && f.Vs->Draft.SlPrice <= f.MaxPx)
                                 ? ClampI32((i32)roundf(PriceToY(f, f.Vs->Draft.SlPrice)), f.PricePlot.Top + 8, f.PricePlot.Bottom - 8)
                                 : -10000;

        // Adaptive Dense Dual-Tier CAD Price Calibration Grid (~40px major + ~20px minor half-step)
        const i32 targetMajorCount = ClampI32(f.PriceH / 40, 6, 15);
        const f64 rawStep = f.SpanPx / (f64)targetMajorCount;
        const f64 tick = f.Spec->TickSize > 0.0 ? f.Spec->TickSize : 1e-8;
        const f64 mag = pow(10.0, floor(log10(MaxF(tick, rawStep))));
        static constexpr f64 kNiceMults[] = {1.0, 2.0, 2.5, 5.0, 10.0};
        f64 majorStep = mag * 10.0;
        for (f64 m : kNiceMults)
        {
            if (m * mag >= rawStep * 0.88)
            {
                majorStep = m * mag;
                break;
            }
        }
        if (majorStep < tick) majorStep = tick;
        const f64 halfStep = majorStep * 0.5;

        const i64 firstHalfIdx = (i64)floor(f.MinPx / halfStep);
        const i64 lastHalfIdx = (i64)ceil(f.MaxPx / halfStep);
        const i64 maxSteps = firstHalfIdx + 64;

        for (i64 hIdx = firstHalfIdx; hIdx <= lastHalfIdx && hIdx <= maxSteps; hIdx++)
        {
            const f64 lvlPx = (f64)hIdx * halfStep;
            if (lvlPx < f.MinPx || lvlPx > f.MaxPx) continue;
            const i32 gy = (i32)roundf(PriceToY(f, lvlPx));
            if (gy <= f.PricePlot.Top + 1 || gy >= f.PricePlot.Bottom - 1) continue;

            const bool isMajor = ((hIdx & 1LL) == 0LL);
            Renderer::FillRect({f.PricePlot.Left, gy, f.PricePlot.Right, gy + 1}, isMajor ? f.GridCol : f.MinorGridCol);
            if (!isMajor) continue;

            f32 fade = 1.0f;
            auto applyPillFade = [&](bool active, i32 pillY)
            {
                if (!active) return;
                const i32 dist = abs(gy - pillY);
                if (dist < 18) fade = MinF32(fade, ClampF32((f32)(dist - 11) / 7.0f, 0.0f, 1.0f));
            };
            applyPillFade(f.HasLiveAxisBadge, f.LiveAxisBadgeY);
            applyPillFade(f.HasDraftAxisBadge, f.DraftAxisBadgeY);
            applyPillFade(draftTpY > -5000, draftTpY);
            applyPillFade(draftSlY > -5000, draftSlY);
            applyPillFade(f.HasHoverPriceBadge && f.Vs->CrosshairAlpha > 0.35f, f.HoverBadgeY);
            if (fade <= 0.02f) continue;

            const Color lblCol = f.AxisTextCol.WithOpacity(((f32)f.AxisTextCol.A / 255.0f) * fade);
            SChar pxLbl[32];
            FormatPrice(pxLbl, 32, lvlPx, f.Spec->TickSize);
            const i32 lblY = ClampI32(gy, f.PricePlot.Top + 9, f.PricePlot.Bottom - 8);
            Renderer::DrawString(FrameText(pxLbl), {f.PricePlot.Right + 8, lblY - 7, f.Box.Right - 3, lblY + 7}, lblCol,
                                 TabularFont(Obsidian::MonoFontFamily(), 9), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Hidden);
        }

        DrawOpticalAxisRulers(f.FullPlot, f.TimeGutter, f.Dark);
    }

    namespace
    {
        struct SeriesRenderCtx
        {
            SArena* Scratch;
            Rect32 Plot;
            i32 PriceH;
            f32 BarOriginX;
            f32 StartF;
            f32 StepX;
            f64 MinPx;
            f64 SpanPx;
            u32 DrawStart;
            u32 DrawEnd;
            u32 TotalBars;
            const CandleBar* Bars;
            const f64* HaOpen;
            const f64* HaHigh;
            const f64* HaLow;
            const f64* HaClose;
            f64 AnimTipClose;
            f64 AnimTipHigh;
            f64 AnimTipLow;
            bool HasAnimTip;
            f64 BaselinePx;
            Color BullCol;
            Color BearCol;
            Color BgCol;
            bool Dark;
            bool SubpixelGlide;
            bool UseChinese;
            f64 TickSize;
        };

        inline f32 MapPriceToY(const SeriesRenderCtx& ctx, f64 px)
        {
            const f64 norm = (px - ctx.MinPx) / ctx.SpanPx;
            return (f32)ctx.Plot.Top + (f32)ctx.PriceH * (1.0f - (f32)norm);
        }

        void DrawPriceSeriesForMode(ChartMode mode, const SeriesRenderCtx& ctx)
        {
            if (ctx.DrawEnd <= ctx.DrawStart) return;
            const u32 count = ctx.DrawEnd - ctx.DrawStart;
            const AdaptiveBarMetrics bm = ComputeAdaptiveBarMetrics(ctx.StepX);
            const f32 bodyHalfW = bm.HalfWidth;
            const f32 priceFloorY = (f32)(ctx.Plot.Top + ctx.PriceH);
            const f64 dojiEps = MaxF(1e-12, ctx.TickSize * 0.25);

            if (mode == ChartMode::Candlestick || mode == ChartMode::HeikinAshi)
            {
                const bool useHa = (mode == ChartMode::HeikinAshi);
                Renderer::PathBuilder bullWicks(UI::GetArena(), count * 2 + 4);
                Renderer::PathBuilder bearWicks(UI::GetArena(), count * 2 + 4);
                Renderer::PathBuilder bullBodies(UI::GetArena(), count * 5 + 4);
                Renderer::PathBuilder bearBodies(UI::GetArena(), count * 5 + 4);

                for (u32 i = ctx.DrawStart; i < ctx.DrawEnd; i++)
                {
                    const f32 rawCx = ctx.BarOriginX + (((f32)i + 0.5f) - ctx.StartF) * ctx.StepX;
                    const BarHorizontalSpan span = ComputeBarHorizontalSpanFromCenter(rawCx, ctx.StepX, bodyHalfW, ctx.SubpixelGlide);
                    if (span.Left < (f32)ctx.Plot.Left + 1.0f || span.Right > (f32)ctx.Plot.Right - 1.0f) continue;

                    const bool isLiveTip = (ctx.HasAnimTip && i + 1u == ctx.TotalBars);
                    f64 o = useHa ? ctx.HaOpen[i] : ctx.Bars[i].Open;
                    f64 h = useHa ? ctx.HaHigh[i] : ctx.Bars[i].High;
                    f64 l = useHa ? ctx.HaLow[i] : ctx.Bars[i].Low;
                    f64 c = useHa ? ctx.HaClose[i] : ctx.Bars[i].Close;
                    if (isLiveTip)
                    {
                        const f64 rawH = MaxF(ctx.Bars[i].High, ctx.AnimTipHigh);
                        const f64 rawL = ctx.Bars[i].Low > 0.0 ? MinF(ctx.Bars[i].Low, ctx.AnimTipLow) : ctx.AnimTipLow;
                        if (useHa)
                        {
                            c = 0.25 * (ctx.Bars[i].Open + rawH + rawL + ctx.AnimTipClose);
                            h = MaxF(h, MaxF(o, c));
                            l = MinF(l, MinF(o, c));
                        }
                        else
                        {
                            c = ctx.AnimTipClose;
                            h = rawH;
                            l = rawL;
                        }
                    }
                    const bool bull = (c >= o);
                    const bool isDoji = (fabs(c - o) < dojiEps);

                    const f32 yHigh = MapPriceToY(ctx, h);
                    const f32 yLow = MapPriceToY(ctx, l);
                    const f32 yOpen = MapPriceToY(ctx, o);
                    const f32 yClose = MapPriceToY(ctx, c);

                    f32 bTop = MinF32(yOpen, yClose);
                    f32 bBot = MaxF32(yOpen, yClose);
                    const f32 minH = isDoji ? 1.0f : 1.6f;
                    if (bBot - bTop < minH)
                    {
                        const f32 midY = 0.5f * (bTop + bBot);
                        bTop = midY - 0.5f * minH;
                        bBot = bTop + minH;
                    }

                    Renderer::PathBuilder& wicks = bull ? bullWicks : bearWicks;
                    Renderer::PathBuilder& bodies = bull ? bullBodies : bearBodies;

                    wicks.MoveTo(span.Center, yHigh).LineTo(span.Center, yLow);
                    bodies.MoveTo(span.Left, bTop).LineTo(span.Right, bTop).LineTo(span.Right, bBot).LineTo(span.Left, bBot).Close();
                }

                Renderer::DrawPath(bullWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.0f));
                Renderer::DrawPath(bearWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BearCol, 1.0f));
                Renderer::DrawPath(bullBodies.View(), Renderer::PathStyle{}.Fill(ctx.BullCol));
                Renderer::DrawPath(bearBodies.View(), Renderer::PathStyle{}.Fill(ctx.BearCol));
                return;
            }

            if (mode == ChartMode::HollowCandle)
            {
                Renderer::PathBuilder bullWicks(UI::GetArena(), count * 4 + 4);
                Renderer::PathBuilder bearWicks(UI::GetArena(), count * 2 + 4);
                Renderer::PathBuilder bullHollow(UI::GetArena(), count * 5 + 4);
                Renderer::PathBuilder bullSolidThin(UI::GetArena(), count * 5 + 4);
                Renderer::PathBuilder bearFilled(UI::GetArena(), count * 5 + 4);

                for (u32 i = ctx.DrawStart; i < ctx.DrawEnd; i++)
                {
                    const f32 rawCx = ctx.BarOriginX + (((f32)i + 0.5f) - ctx.StartF) * ctx.StepX;
                    const BarHorizontalSpan span = ComputeBarHorizontalSpanFromCenter(rawCx, ctx.StepX, bodyHalfW, ctx.SubpixelGlide);
                    if (span.Left < (f32)ctx.Plot.Left + 1.0f || span.Right > (f32)ctx.Plot.Right - 1.0f) continue;

                    const CandleBar& b = ctx.Bars[i];
                    const bool isLiveTip = (ctx.HasAnimTip && i + 1u == ctx.TotalBars);
                    const f64 tipO = b.Open;
                    const f64 tipC = isLiveTip ? ctx.AnimTipClose : b.Close;
                    const f64 tipH = isLiveTip ? MaxF(b.High, ctx.AnimTipHigh) : b.High;
                    const f64 tipL = isLiveTip ? (b.Low > 0.0 ? MinF(b.Low, ctx.AnimTipLow) : ctx.AnimTipLow) : b.Low;
                    const bool bull = (tipC >= tipO);
                    const bool isDoji = (fabs(tipC - tipO) < dojiEps);

                    const f32 yHigh = MapPriceToY(ctx, tipH);
                    const f32 yLow = MapPriceToY(ctx, tipL);
                    const f32 yOpen = MapPriceToY(ctx, tipO);
                    const f32 yClose = MapPriceToY(ctx, tipC);

                    f32 bTop = MinF32(yOpen, yClose);
                    f32 bBot = MaxF32(yOpen, yClose);
                    const f32 minH = isDoji ? 1.0f : 1.6f;
                    if (bBot - bTop < minH)
                    {
                        const f32 midY = 0.5f * (bTop + bBot);
                        bTop = midY - 0.5f * minH;
                        bBot = bTop + minH;
                    }

                    if (bull)
                    {
                        if (isDoji || (span.Right - span.Left) < 2.8f || (bBot - bTop) < 2.2f)
                        {
                            bullWicks.MoveTo(span.Center, yHigh).LineTo(span.Center, yLow);
                            bullSolidThin.MoveTo(span.Left, bTop)
                                .LineTo(span.Right, bTop)
                                .LineTo(span.Right, bBot)
                                .LineTo(span.Left, bBot)
                                .Close();
                        }
                        else
                        {
                            if (yHigh < bTop) bullWicks.MoveTo(span.Center, yHigh).LineTo(span.Center, bTop);
                            if (yLow > bBot) bullWicks.MoveTo(span.Center, bBot).LineTo(span.Center, yLow);
                            // Inset stroked path by 0.5px so 1.0px stroke lands on exact integer pixel centers inside [span.Left, span.Right]
                            const f32 hL = span.Left + 0.5f;
                            const f32 hR = MaxF32(hL + 0.5f, span.Right - 0.5f);
                            bullHollow.MoveTo(hL, bTop).LineTo(hR, bTop).LineTo(hR, bBot).LineTo(hL, bBot).Close();
                        }
                    }
                    else
                    {
                        bearWicks.MoveTo(span.Center, yHigh).LineTo(span.Center, yLow);
                        bearFilled.MoveTo(span.Left, bTop)
                            .LineTo(span.Right, bTop)
                            .LineTo(span.Right, bBot)
                            .LineTo(span.Left, bBot)
                            .Close();
                    }
                }

                Renderer::DrawPath(bullWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.0f));
                Renderer::DrawPath(bearWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BearCol, 1.0f));
                Renderer::DrawPath(bullHollow.View(), Renderer::PathStyle{}.Fill(ctx.BgCol).Stroke(ctx.BullCol, 1.0f));
                Renderer::DrawPath(bullSolidThin.View(), Renderer::PathStyle{}.Fill(ctx.BullCol));
                Renderer::DrawPath(bearFilled.View(), Renderer::PathStyle{}.Fill(ctx.BearCol));
                return;
            }

            if (mode == ChartMode::OhlcBar)
            {
                const f32 tickHalfW = MaxF32(1.2f, bodyHalfW);
                Renderer::PathBuilder bullBars(UI::GetArena(), count * 6 + 4);
                Renderer::PathBuilder bearBars(UI::GetArena(), count * 6 + 4);

                for (u32 i = ctx.DrawStart; i < ctx.DrawEnd; i++)
                {
                    const f32 rawCx = ctx.BarOriginX + (((f32)i + 0.5f) - ctx.StartF) * ctx.StepX;
                    const BarHorizontalSpan span = ComputeBarHorizontalSpanFromCenter(rawCx, ctx.StepX, tickHalfW, ctx.SubpixelGlide);
                    if (span.Left < (f32)ctx.Plot.Left + 1.0f || span.Right > (f32)ctx.Plot.Right - 1.0f) continue;

                    const CandleBar& b = ctx.Bars[i];
                    const bool isLiveTip = (ctx.HasAnimTip && i + 1u == ctx.TotalBars);
                    const f64 tipC = isLiveTip ? ctx.AnimTipClose : b.Close;
                    const f64 tipH = isLiveTip ? MaxF(b.High, ctx.AnimTipHigh) : b.High;
                    const f64 tipL = isLiveTip ? (b.Low > 0.0 ? MinF(b.Low, ctx.AnimTipLow) : ctx.AnimTipLow) : b.Low;
                    const bool bull = (tipC >= b.Open);
                    const f32 yHigh = MapPriceToY(ctx, tipH);
                    const f32 yLow = MapPriceToY(ctx, tipL);
                    const f32 yOpen = MapPriceToY(ctx, b.Open);
                    const f32 yClose = MapPriceToY(ctx, tipC);

                    Renderer::PathBuilder& pb = bull ? bullBars : bearBars;
                    pb.MoveTo(span.Center, yHigh).LineTo(span.Center, yLow);
                    pb.MoveTo(span.Left, yOpen).LineTo(span.Center, yOpen);
                    pb.MoveTo(span.Center, yClose).LineTo(span.Right, yClose);
                }

                Renderer::DrawPath(bullBars.View(), Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.35f).Cap(Renderer::PathStrokeCap::Butt));
                Renderer::DrawPath(bearBars.View(), Renderer::PathStyle{}.Stroke(ctx.BearCol, 1.35f).Cap(Renderer::PathStrokeCap::Butt));
                return;
            }

            if (count < 2) return;
            f32* xs = SArena_PushArray<f32>(ctx.Scratch, count);
            f32* ys = SArena_PushArray<f32>(ctx.Scratch, count);
            f32* tangents = SArena_PushArray<f32>(ctx.Scratch, count);
            f32 minCurveY = priceFloorY;
            f32 maxCurveY = (f32)ctx.Plot.Top;
            for (u32 k = 0; k < count; k++)
            {
                const u32 idx = ctx.DrawStart + k;
                const f64 cPx = (ctx.HasAnimTip && idx + 1u == ctx.TotalBars) ? ctx.AnimTipClose : ctx.Bars[idx].Close;
                xs[k] = ctx.BarOriginX + (((f32)idx + 0.5f) - ctx.StartF) * ctx.StepX;
                ys[k] = MapPriceToY(ctx, cPx);
                if (ys[k] < minCurveY) minCurveY = ys[k];
                if (ys[k] > maxCurveY) maxCurveY = ys[k];
            }
            ComputeMonotoneTangents(ctx.Scratch, xs, ys, count, tangents);

            Renderer::PathBuilder pbCurve(UI::GetArena(), count * 2 + 4);
            AppendMonotoneCubicForward(pbCurve, xs, ys, tangents, count, true);

            if (mode == ChartMode::SmoothArea)
            {
                const Renderer::PathView areaPoly = BuildFlattenedMonotoneAreaPoly(UI::GetArena(), xs, ys, tangents, count, priceFloorY);

                const Color traceCol = ctx.Dark ? Obsidian::Tokens::Yellow : Obsidian::Tokens::LightPlateInk;
                const Color fillCol = ctx.Dark ? Obsidian::Tokens::Yellow : Obsidian::Tokens::YellowLow;
                DrawLayeredAreaFill(areaPoly, {ctx.Plot.Left, ctx.Plot.Top, ctx.Plot.Right, ctx.Plot.Top + ctx.PriceH}, fillCol,
                                    ctx.Dark ? 0.28f : 0.30f, 0.015f, true, 20);

                Renderer::DrawPath(pbCurve.View(), Renderer::PathStyle{}
                                                       .Stroke(traceCol.WithOpacity(0.16f), 4.0f)
                                                       .Join(Renderer::PathStrokeJoin::Round)
                                                       .Cap(Renderer::PathStrokeCap::Round));
                Renderer::DrawPath(pbCurve.View(), Renderer::PathStyle{}
                                                       .Stroke(traceCol, 1.75f)
                                                       .Join(Renderer::PathStrokeJoin::Round)
                                                       .Cap(Renderer::PathStrokeCap::Round));
                return;
            }

            if (mode == ChartMode::Baseline)
            {
                const f32 baseY = ClampF32(MapPriceToY(ctx, ctx.BaselinePx), (f32)ctx.Plot.Top + 4.0f, priceFloorY - 4.0f);
                const i32 iBaseY = (i32)roundf(baseY);

                const Renderer::PathView polyView = BuildFlattenedMonotoneAreaPoly(UI::GetArena(), xs, ys, tangents, count, baseY);

                const Color baseLineCol = ctx.Dark ? Color(255, 255, 255, 92) : Color(20, 20, 20, 92);
                DrawDashedHorizRule(ctx.Plot.Left, ctx.Plot.Right, iBaseY, baseLineCol, 3, 2);

                if (iBaseY > ctx.Plot.Top)
                {
                    const Rect32 upperClip = {ctx.Plot.Left, ctx.Plot.Top, ctx.Plot.Right, iBaseY};
                    DrawLayeredAreaFill(polyView, upperClip, ctx.BullCol, 0.26f, 0.04f, true, 12);
                    Renderer::PushClipRect(upperClip);
                    Renderer::DrawPath(pbCurve.View(),
                                       Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.8f).Join(Renderer::PathStrokeJoin::Round));
                    Renderer::PopClipRect();
                }

                if (iBaseY < ctx.Plot.Top + ctx.PriceH)
                {
                    const Rect32 lowerClip = {ctx.Plot.Left, iBaseY, ctx.Plot.Right, ctx.Plot.Top + ctx.PriceH};
                    DrawLayeredAreaFill(polyView, lowerClip, ctx.BearCol, 0.26f, 0.04f, false, 12);
                    Renderer::PushClipRect(lowerClip);
                    Renderer::DrawPath(pbCurve.View(),
                                       Renderer::PathStyle{}.Stroke(ctx.BearCol, 1.8f).Join(Renderer::PathStrokeJoin::Round));
                    Renderer::PopClipRect();
                }

                SChar bPx[24], bTag[44];
                FormatPrice(bPx, 24, ctx.BaselinePx, ctx.TickSize);
                if (ctx.UseChinese)
                    SStr_Format(bTag, S(" 基准 %s "), bPx);
                else
                    SStr_Format(bTag, S(" BASE %s "), bPx);
                const Font::Family tagFont = ctx.UseChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
                const SString sTag = FrameText(bTag);
                const Renderer::FontSpec tagFontSpec = TabularFont(tagFont, 9, Renderer::FontStyle_Bold);
                const Size16 tsz = Renderer::MeasureString(sTag, tagFontSpec);
                const i32 tagTop = ClampI32(iBaseY - 15, ctx.Plot.Top + 2, ctx.Plot.Top + ctx.PriceH - 16);
                const Rect32 tagRect = {ctx.Plot.Left + 6, tagTop, ctx.Plot.Left + 12 + (i32)tsz.Width, tagTop + 14};
                Obsidian::DrawClosedChamferTag(tagRect, 4.0f, 0, Obsidian::Tokens::ObsidianBezel, Color(0x3E4441));
                Renderer::DrawString(sTag, tagRect, Obsidian::Tokens::MicroTagText, tagFontSpec, Renderer::TextAlign::Center,
                                     Renderer::TextOverflow::Hidden);
            }
        }
    } // namespace

    void DrawPriceSeriesWithCrossfade(const ChartPlotFrame& f)
    {
        const SeriesRenderCtx sctx = {
            .Scratch = f.Scratch,
            .Plot = f.PricePlot,
            .PriceH = f.PriceH,
            .BarOriginX = f.BarOriginX,
            .StartF = f.StartF,
            .StepX = f.StepX,
            .MinPx = f.MinPx,
            .SpanPx = f.SpanPx,
            .DrawStart = f.DrawStart,
            .DrawEnd = f.DrawEnd,
            .TotalBars = f.TotalBars,
            .Bars = f.Bars,
            .HaOpen = f.Ind->HaOpen,
            .HaHigh = f.Ind->HaHigh,
            .HaLow = f.Ind->HaLow,
            .HaClose = f.Ind->HaClose,
            .AnimTipClose = f.Vs->AnimLastPx,
            .AnimTipHigh = f.Vs->AnimTipHigh,
            .AnimTipLow = f.Vs->AnimTipLow,
            .HasAnimTip = (f.TotalBars > 0 && f.Vs->AnimLastPx > 0.0),
            .BaselinePx = f.BaselinePx,
            .BullCol = f.BullCol,
            .BearCol = f.BearCol,
            .BgCol = f.BgCol,
            .Dark = f.Dark,
            .SubpixelGlide = f.SubpixelHoriz,
            .UseChinese = f.Vs->UseChinese,
            .TickSize = f.Spec->TickSize,
        };

        if (f.Vs->ModeBlendT < 1.0f && f.Vs->PrevMode != f.Vs->ActiveMode)
        {
            const f32 t = ClampF32(f.Vs->ModeBlendT, 0.0f, 1.0f);
            const f32 inv = 1.0f - t;
            const f32 eased = 1.0f - inv * inv * inv;

            Renderer::PushOpacity(1.0f - eased);
            DrawPriceSeriesForMode(f.Vs->PrevMode, sctx);
            Renderer::PopOpacity();

            Renderer::PushOpacity(eased);
            DrawPriceSeriesForMode(f.Vs->ActiveMode, sctx);
            Renderer::PopOpacity();
        }
        else
        {
            DrawPriceSeriesForMode(f.Vs->ActiveMode, sctx);
        }
    }
} // namespace Trade::Charts::Internal
