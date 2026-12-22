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

    // Argus-style Fritsch-Carlson / Brodlie shape-preserving monotone cubic Hermite tangents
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
        const i32 step = MaxI32(2, dashLen + gapLen);
        for (i32 x = x0; x < x1; x += step)
        {
            const i32 xe = MinI32(x + dashLen, x1);
            Renderer::FillRect({x, y, xe, y + 1}, col);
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
        if (vol >= 1e9)
            SStr_Format(out, cap, S("%.2fB"), vol / 1e9);
        else if (vol >= 1e6)
            SStr_Format(out, cap, S("%.2fM"), vol / 1e6);
        else if (vol >= 1e3)
            SStr_Format(out, cap, S("%.1fK"), vol / 1e3);
        else
            SStr_Format(out, cap, S("%.2f"), vol);
    }

    void DrawChartGridAndAxis(const ChartPlotFrame& f)
    {
        const bool simDraftActive = (f.Eng->Mode == TradingMode::Sim && f.Vs->Draft.Active);
        const bool allowDraftTpSl = simDraftActive && !(f.Spec->Type == InstType::Spot && f.Vs->Draft.Side == OrderSide::Sell);
        const i32 draftTpY = (allowDraftTpSl && f.Vs->Draft.TpPrice >= f.MinPx && f.Vs->Draft.TpPrice <= f.MaxPx)
                                 ? ClampI32((i32)roundf(PriceToY(f, f.Vs->Draft.TpPrice)), f.PricePlot.Top + 8, f.PricePlot.Bottom - 8)
                                 : -10000;
        const i32 draftSlY = (allowDraftTpSl && f.Vs->Draft.SlPrice >= f.MinPx && f.Vs->Draft.SlPrice <= f.MaxPx)
                                 ? ClampI32((i32)roundf(PriceToY(f, f.Vs->Draft.SlPrice)), f.PricePlot.Top + 8, f.PricePlot.Bottom - 8)
                                 : -10000;

        // Orthogonal Endfield grid + right axis tabular price scale
        for (i32 g = 0; g <= 4; g++)
        {
            const i32 gy = f.PricePlot.Top + (f.PriceH * g) / 4;
            Renderer::FillRect({f.PricePlot.Left, gy, f.PricePlot.Right, gy + 1}, f.GridCol);
            if (f.HasLiveAxisBadge && abs(gy - f.LiveAxisBadgeY) < 16) continue;
            if (f.HasDraftAxisBadge && abs(gy - f.DraftAxisBadgeY) < 16) continue;
            if (abs(gy - draftTpY) < 16 || abs(gy - draftSlY) < 16) continue;
            if (f.HasHoverPriceBadge && f.Vs->CrosshairAlpha > 0.35f && abs(gy - f.HoverBadgeY) < 16) continue;

            const f64 lvlPx = f.MaxPx - (f.SpanPx * (f64)g) / 4.0;
            SChar pxLbl[32];
            FormatPrice(pxLbl, 32, lvlPx, f.Spec->TickSize);
            const i32 lblY = ClampI32(gy, f.PricePlot.Top + 10, f.PricePlot.Bottom - 9);
            Renderer::DrawString(FrameText(pxLbl), {f.PricePlot.Right + 6, lblY - 8, f.Box.Right - 4, lblY + 8}, f.AxisTextCol,
                                 TabularFont(Endfield::MonoFontFamily(), 10), Renderer::TextAlign::MiddleLeft);
        }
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
            const CandleBar* Bars;
            const f64* HaOpen;
            const f64* HaHigh;
            const f64* HaLow;
            const f64* HaClose;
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

        inline f32 MapBarCenterX(const SeriesRenderCtx& ctx, u32 barIdx)
        {
            return BarIndexToCenterX(ctx.BarOriginX, ctx.StartF, ctx.StepX, barIdx, ctx.SubpixelGlide);
        }

        void DrawPriceSeriesForMode(ChartMode mode, const SeriesRenderCtx& ctx)
        {
            if (ctx.DrawEnd <= ctx.DrawStart) return;
            const u32 count = ctx.DrawEnd - ctx.DrawStart;
            const f32 bodyHalfW = ClampF32(ctx.StepX * 0.33f, 0.8f, 7.5f);
            const f32 priceFloorY = (f32)(ctx.Plot.Top + ctx.PriceH);

            if (mode == ChartMode::Candlestick || mode == ChartMode::HeikinAshi)
            {
                const bool useHa = (mode == ChartMode::HeikinAshi);
                Renderer::PathBuilder bullWicks(UI::GetArena(), count * 2 + 4);
                Renderer::PathBuilder bearWicks(UI::GetArena(), count * 2 + 4);
                Renderer::PathBuilder bullBodies(UI::GetArena(), count * 5 + 4);
                Renderer::PathBuilder bearBodies(UI::GetArena(), count * 5 + 4);

                for (u32 i = ctx.DrawStart; i < ctx.DrawEnd; i++)
                {
                    const f32 cx = MapBarCenterX(ctx, i);
                    if (!IsBarGlyphIntact(cx, bodyHalfW, ctx.Plot.Left, ctx.Plot.Right)) continue;
                    const f64 o = useHa ? ctx.HaOpen[i] : ctx.Bars[i].Open;
                    const f64 h = useHa ? ctx.HaHigh[i] : ctx.Bars[i].High;
                    const f64 l = useHa ? ctx.HaLow[i] : ctx.Bars[i].Low;
                    const f64 c = useHa ? ctx.HaClose[i] : ctx.Bars[i].Close;
                    const bool bull = (c >= o);

                    const f32 yHigh = MapPriceToY(ctx, h);
                    const f32 yLow = MapPriceToY(ctx, l);
                    const f32 yOpen = MapPriceToY(ctx, o);
                    const f32 yClose = MapPriceToY(ctx, c);

                    f32 bTop = MinF32(yOpen, yClose);
                    f32 bBot = MaxF32(yOpen, yClose);
                    if (bBot - bTop < 1.6f) bBot = bTop + 1.6f;

                    Renderer::PathBuilder& wicks = bull ? bullWicks : bearWicks;
                    Renderer::PathBuilder& bodies = bull ? bullBodies : bearBodies;

                    wicks.MoveTo(cx, yHigh).LineTo(cx, yLow);
                    bodies.MoveTo(cx - bodyHalfW, bTop)
                        .LineTo(cx + bodyHalfW, bTop)
                        .LineTo(cx + bodyHalfW, bBot)
                        .LineTo(cx - bodyHalfW, bBot)
                        .Close();
                }

                Renderer::DrawPath(bullWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.1f));
                Renderer::DrawPath(bearWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BearCol, 1.1f));
                Renderer::DrawPath(bullBodies.View(), Renderer::PathStyle{}.Fill(ctx.BullCol));
                Renderer::DrawPath(bearBodies.View(), Renderer::PathStyle{}.Fill(ctx.BearCol));
                return;
            }

            if (mode == ChartMode::HollowCandle)
            {
                Renderer::PathBuilder bullWicks(UI::GetArena(), count * 4 + 4);
                Renderer::PathBuilder bearWicks(UI::GetArena(), count * 2 + 4);
                Renderer::PathBuilder bullHollow(UI::GetArena(), count * 5 + 4);
                Renderer::PathBuilder bearFilled(UI::GetArena(), count * 5 + 4);

                for (u32 i = ctx.DrawStart; i < ctx.DrawEnd; i++)
                {
                    const f32 cx = MapBarCenterX(ctx, i);
                    if (!IsBarGlyphIntact(cx, bodyHalfW + 0.65f, ctx.Plot.Left, ctx.Plot.Right)) continue;
                    const CandleBar& b = ctx.Bars[i];
                    const bool bull = (b.Close >= b.Open);

                    const f32 yHigh = MapPriceToY(ctx, b.High);
                    const f32 yLow = MapPriceToY(ctx, b.Low);
                    const f32 yOpen = MapPriceToY(ctx, b.Open);
                    const f32 yClose = MapPriceToY(ctx, b.Close);

                    f32 bTop = MinF32(yOpen, yClose);
                    f32 bBot = MaxF32(yOpen, yClose);
                    if (bBot - bTop < 1.8f) bBot = bTop + 1.8f;

                    if (bull)
                    {
                        if (yHigh < bTop) bullWicks.MoveTo(cx, yHigh).LineTo(cx, bTop);
                        if (yLow > bBot) bullWicks.MoveTo(cx, bBot).LineTo(cx, yLow);
                        bullHollow.MoveTo(cx - bodyHalfW, bTop)
                            .LineTo(cx + bodyHalfW, bTop)
                            .LineTo(cx + bodyHalfW, bBot)
                            .LineTo(cx - bodyHalfW, bBot)
                            .Close();
                    }
                    else
                    {
                        bearWicks.MoveTo(cx, yHigh).LineTo(cx, yLow);
                        bearFilled.MoveTo(cx - bodyHalfW, bTop)
                            .LineTo(cx + bodyHalfW, bTop)
                            .LineTo(cx + bodyHalfW, bBot)
                            .LineTo(cx - bodyHalfW, bBot)
                            .Close();
                    }
                }

                Renderer::DrawPath(bullWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.1f));
                Renderer::DrawPath(bearWicks.View(), Renderer::PathStyle{}.Stroke(ctx.BearCol, 1.1f));
                Renderer::DrawPath(bullHollow.View(), Renderer::PathStyle{}.Fill(ctx.BgCol).Stroke(ctx.BullCol, 1.3f));
                Renderer::DrawPath(bearFilled.View(), Renderer::PathStyle{}.Fill(ctx.BearCol));
                return;
            }

            if (mode == ChartMode::OhlcBar)
            {
                const f32 tickW = ClampF32(ctx.StepX * 0.36f, 1.8f, 8.0f);
                Renderer::PathBuilder bullBars(UI::GetArena(), count * 6 + 4);
                Renderer::PathBuilder bearBars(UI::GetArena(), count * 6 + 4);

                for (u32 i = ctx.DrawStart; i < ctx.DrawEnd; i++)
                {
                    const f32 cx = MapBarCenterX(ctx, i);
                    if (!IsBarGlyphIntact(cx, tickW + 0.75f, ctx.Plot.Left, ctx.Plot.Right)) continue;
                    const CandleBar& b = ctx.Bars[i];
                    const bool bull = (b.Close >= b.Open);
                    const f32 yHigh = MapPriceToY(ctx, b.High);
                    const f32 yLow = MapPriceToY(ctx, b.Low);
                    const f32 yOpen = MapPriceToY(ctx, b.Open);
                    const f32 yClose = MapPriceToY(ctx, b.Close);

                    Renderer::PathBuilder& pb = bull ? bullBars : bearBars;
                    pb.MoveTo(cx, yHigh).LineTo(cx, yLow);
                    pb.MoveTo(cx - tickW, yOpen).LineTo(cx, yOpen);
                    pb.MoveTo(cx, yClose).LineTo(cx + tickW, yClose);
                }

                Renderer::DrawPath(bullBars.View(), Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.45f).Cap(Renderer::PathStrokeCap::Square));
                Renderer::DrawPath(bearBars.View(), Renderer::PathStyle{}.Stroke(ctx.BearCol, 1.45f).Cap(Renderer::PathStrokeCap::Square));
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
                xs[k] = ctx.BarOriginX + (((f32)idx + 0.5f) - ctx.StartF) * ctx.StepX;
                ys[k] = MapPriceToY(ctx, ctx.Bars[idx].Close);
                if (ys[k] < minCurveY) minCurveY = ys[k];
                if (ys[k] > maxCurveY) maxCurveY = ys[k];
            }
            ComputeMonotoneTangents(ctx.Scratch, xs, ys, count, tangents);

            Renderer::PathBuilder pbCurve(UI::GetArena(), count * 2 + 4);
            AppendMonotoneCubicForward(pbCurve, xs, ys, tangents, count, true);

            if (mode == ChartMode::SmoothArea)
            {
                const Renderer::PathView areaPoly = BuildFlattenedMonotoneAreaPoly(UI::GetArena(), xs, ys, tangents, count, priceFloorY);

                const Color traceCol = ctx.Dark ? Endfield::Tokens::Yellow : Color(0x9E8600);
                const Color fillCol = ctx.Dark ? Endfield::Tokens::Yellow : Endfield::Tokens::YellowLow;
                const i32 topBandY = ClampI32((i32)floorf(minCurveY) - 2, ctx.Plot.Top, ctx.Plot.Top + ctx.PriceH);
                DrawLayeredAreaFill(areaPoly, {ctx.Plot.Left, topBandY, ctx.Plot.Right, ctx.Plot.Top + ctx.PriceH}, fillCol,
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
                DrawDashedHorizRule(ctx.Plot.Left, ctx.Plot.Right, iBaseY, baseLineCol, 5, 4);

                if (iBaseY > ctx.Plot.Top)
                {
                    const i32 topY = ClampI32((i32)floorf(minCurveY) - 2, ctx.Plot.Top, iBaseY);
                    const Rect32 upperClip = {ctx.Plot.Left, ctx.Plot.Top, ctx.Plot.Right, iBaseY};
                    if (iBaseY > topY)
                        DrawLayeredAreaFill(polyView, {ctx.Plot.Left, topY, ctx.Plot.Right, iBaseY}, ctx.BullCol, 0.28f, 0.05f, true, 12);
                    Renderer::PushClipRect(upperClip);
                    Renderer::DrawPath(pbCurve.View(),
                                       Renderer::PathStyle{}.Stroke(ctx.BullCol, 1.8f).Join(Renderer::PathStrokeJoin::Round));
                    Renderer::PopClipRect();
                }

                if (iBaseY < ctx.Plot.Top + ctx.PriceH)
                {
                    const i32 botY = ClampI32((i32)ceilf(maxCurveY) + 2, iBaseY, ctx.Plot.Top + ctx.PriceH);
                    const Rect32 lowerClip = {ctx.Plot.Left, iBaseY, ctx.Plot.Right, ctx.Plot.Top + ctx.PriceH};
                    if (botY > iBaseY)
                        DrawLayeredAreaFill(polyView, {ctx.Plot.Left, iBaseY, ctx.Plot.Right, botY}, ctx.BearCol, 0.28f, 0.05f, false, 12);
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
                const Font::Family tagFont = ctx.UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                const SString sTag = FrameText(bTag);
                const Renderer::FontSpec tagFontSpec = TabularFont(tagFont, 9, Renderer::FontStyle_Bold);
                const Size16 tsz = Renderer::MeasureString(sTag, tagFontSpec);
                const i32 tagTop = ClampI32(iBaseY - 14, ctx.Plot.Top + 2, ctx.Plot.Top + ctx.PriceH - 15);
                const Rect32 tagRect = {ctx.Plot.Left + 6, tagTop, ctx.Plot.Left + 10 + (i32)tsz.Width, tagTop + 13};
                Renderer::FillRect(tagRect, Endfield::Tokens::CounterBg);
                Renderer::DrawRect(tagRect, Endfield::RingColor(), 1);
                Renderer::DrawString(sTag, tagRect, Endfield::Tokens::MicroTagText, tagFontSpec, Renderer::TextAlign::Center,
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
            .Bars = f.Bars,
            .HaOpen = f.Ind->HaOpen,
            .HaHigh = f.Ind->HaHigh,
            .HaLow = f.Ind->HaLow,
            .HaClose = f.Ind->HaClose,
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
