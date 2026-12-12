#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        struct PatternMarker
        {
            u32 BarIndex;
            CandlePattern Kind;
            i32 CenterX;
            Rect32 PillRect;
            i32 StemY0;
            i32 StemY1;
            bool Above;
            i32 Score;
        };
        const SChar* PatternMicroTag(CandlePattern pat, bool zh)
        {
            switch (pat)
            {
            case CandlePattern::MorningStar:
                return zh ? S("早晨之星") : S("M-STAR");
            case CandlePattern::EveningStar:
                return zh ? S("黄昏之星") : S("E-STAR");
            case CandlePattern::ThreeWhiteSoldiers:
                return zh ? S("红三兵") : S("3W");
            case CandlePattern::ThreeBlackCrows:
                return zh ? S("三只乌鸦") : S("3B");
            case CandlePattern::BullishEngulfing:
                return zh ? S("看涨吞没") : S("ENG+");
            case CandlePattern::BearishEngulfing:
                return zh ? S("看跌吞没") : S("ENG-");
            case CandlePattern::Hammer:
                return zh ? S("锤子线") : S("HMR");
            case CandlePattern::ShootingStar:
                return zh ? S("流星线") : S("STAR");
            case CandlePattern::Doji:
                return zh ? S("十字星") : S("DOJI");
            case CandlePattern::None:
                break;
            }
            return S("");
        }

        i32 PatternPriority(CandlePattern pat)
        {
            switch (pat)
            {
            case CandlePattern::MorningStar:
            case CandlePattern::EveningStar:
                return 100;
            case CandlePattern::ThreeWhiteSoldiers:
            case CandlePattern::ThreeBlackCrows:
                return 92;
            case CandlePattern::BullishEngulfing:
            case CandlePattern::BearishEngulfing:
                return 85;
            case CandlePattern::Hammer:
            case CandlePattern::ShootingStar:
                return 74;
            case CandlePattern::Doji:
                return 56;
            case CandlePattern::None:
                break;
            }
            return 0;
        }
    } // namespace

    const SChar* PatternFullName(CandlePattern pat, bool zh)
    {
        switch (pat)
        {
        case CandlePattern::MorningStar:
            return zh ? S("早晨之星") : S("MORNING STAR");
        case CandlePattern::EveningStar:
            return zh ? S("黄昏之星") : S("EVENING STAR");
        case CandlePattern::ThreeWhiteSoldiers:
            return zh ? S("红三兵") : S("3 WHITE SOLDIERS");
        case CandlePattern::ThreeBlackCrows:
            return zh ? S("三只乌鸦") : S("3 BLACK CROWS");
        case CandlePattern::BullishEngulfing:
            return zh ? S("看涨吞没") : S("BULL ENGULFING");
        case CandlePattern::BearishEngulfing:
            return zh ? S("看跌吞没") : S("BEAR ENGULFING");
        case CandlePattern::Hammer:
            return zh ? S("锤子线") : S("HAMMER");
        case CandlePattern::ShootingStar:
            return zh ? S("流星线") : S("SHOOTING STAR");
        case CandlePattern::Doji:
            return zh ? S("十字星") : S("DOJI");
        case CandlePattern::None:
            break;
        }
        return S("");
    }

    i32 PatternSentiment(CandlePattern pat)
    {
        switch (pat)
        {
        case CandlePattern::MorningStar:
        case CandlePattern::ThreeWhiteSoldiers:
        case CandlePattern::BullishEngulfing:
        case CandlePattern::Hammer:
            return 1;
        case CandlePattern::EveningStar:
        case CandlePattern::ThreeBlackCrows:
        case CandlePattern::BearishEngulfing:
        case CandlePattern::ShootingStar:
            return -1;
        case CandlePattern::Doji:
        case CandlePattern::None:
            break;
        }
        return 0;
    }

    void DetectCandlestickPatterns(const CandleBar* bars, u32 totalBars, CandlePattern* outPatterns)
    {
        for (u32 i = 0; i < totalBars; i++)
            outPatterns[i] = CandlePattern::None;
        if (totalBars < 2) return;

        f64 avgRange = MaxF(1e-9, bars[0].High - bars[0].Low);
        for (u32 i = 0; i < totalBars; i++)
        {
            const CandleBar& b0 = bars[i];
            const f64 r0 = MaxF(1e-9, b0.High - b0.Low);
            avgRange = i == 0 ? r0 : (avgRange * 0.86 + r0 * 0.14);
            const f64 refRange = MaxF(1e-9, avgRange);

            const f64 body0 = fabs(b0.Close - b0.Open);
            const f64 top0 = MaxF(b0.Open, b0.Close);
            const f64 bot0 = MinF(b0.Open, b0.Close);
            const f64 upWick0 = MaxF(0.0, b0.High - top0);
            const f64 dnWick0 = MaxF(0.0, bot0 - b0.Low);
            const bool bull0 = b0.Close > b0.Open;
            const bool bear0 = b0.Close < b0.Open;

            if (i >= 2)
            {
                const CandleBar& b1 = bars[i - 1];
                const CandleBar& b2 = bars[i - 2];
                const f64 body1 = fabs(b1.Close - b1.Open);
                const f64 body2 = fabs(b2.Close - b2.Open);
                const f64 r1 = MaxF(1e-9, b1.High - b1.Low);
                const f64 r2 = MaxF(1e-9, b2.High - b2.Low);
                const f64 mid1 = 0.5 * (b1.Open + b1.Close);
                const f64 mid2 = 0.5 * (b2.Open + b2.Close);

                if (b2.Close < b2.Open && body2 > refRange * 0.42 && body1 <= body2 * 0.45 && mid1 < mid2 && bull0 &&
                    body0 > refRange * 0.38 && b0.Close >= mid2)
                {
                    outPatterns[i] = CandlePattern::MorningStar;
                    continue;
                }

                if (b2.Close > b2.Open && body2 > refRange * 0.42 && body1 <= body2 * 0.45 && mid1 > mid2 && bear0 &&
                    body0 > refRange * 0.38 && b0.Close <= mid2)
                {
                    outPatterns[i] = CandlePattern::EveningStar;
                    continue;
                }

                if (b2.Close > b2.Open && b1.Close > b1.Open && bull0 && body2 >= r2 * 0.46 && body1 >= r1 * 0.46 && body0 >= r0 * 0.46 &&
                    body0 > refRange * 0.28 && b0.Close > b1.Close && b1.Close > b2.Close && b0.Open > b1.Open && b1.Open > b2.Open)
                {
                    outPatterns[i] = CandlePattern::ThreeWhiteSoldiers;
                    continue;
                }

                if (b2.Close < b2.Open && b1.Close < b1.Open && bear0 && body2 >= r2 * 0.46 && body1 >= r1 * 0.46 && body0 >= r0 * 0.46 &&
                    body0 > refRange * 0.28 && b0.Close < b1.Close && b1.Close < b2.Close && b0.Open < b1.Open && b1.Open < b2.Open)
                {
                    outPatterns[i] = CandlePattern::ThreeBlackCrows;
                    continue;
                }
            }

            if (i >= 1)
            {
                const CandleBar& b1 = bars[i - 1];
                const f64 body1 = fabs(b1.Close - b1.Open);
                const u32 ctxIdx = i >= 3 ? (i - 3) : 0;

                if (b1.Close < b1.Open && bull0 && body1 > refRange * 0.14 && body0 > body1 * 1.06 && b0.Close >= b1.Open &&
                    b0.Open <= b1.Close && b1.Close <= bars[ctxIdx].Close)
                {
                    outPatterns[i] = CandlePattern::BullishEngulfing;
                    continue;
                }

                if (b1.Close > b1.Open && bear0 && body1 > refRange * 0.14 && body0 > body1 * 1.06 && b0.Open >= b1.Close &&
                    b0.Close <= b1.Open && b1.Close >= bars[ctxIdx].Close)
                {
                    outPatterns[i] = CandlePattern::BearishEngulfing;
                    continue;
                }
            }

            const u32 lookIdx = i >= 2 ? (i - 2) : 0;
            if (r0 > refRange * 0.42 && body0 <= r0 * 0.34 && dnWick0 >= MaxF(body0 * 1.85, r0 * 0.54) && upWick0 <= r0 * 0.18 &&
                b0.Low <= bars[lookIdx].Low)
            {
                outPatterns[i] = CandlePattern::Hammer;
                continue;
            }

            if (r0 > refRange * 0.42 && body0 <= r0 * 0.34 && upWick0 >= MaxF(body0 * 1.85, r0 * 0.54) && dnWick0 <= r0 * 0.18 &&
                b0.High >= bars[lookIdx].High)
            {
                outPatterns[i] = CandlePattern::ShootingStar;
                continue;
            }

            if (r0 > refRange * 0.45 && body0 <= r0 * 0.085 && upWick0 >= r0 * 0.22 && dnWick0 >= r0 * 0.22)
            {
                outPatterns[i] = CandlePattern::Doji;
            }
        }
    }

    void DrawPatternMarkers(const ChartPlotFrame& f)
    {
        // Non-overlapping Endfield Candlestick Pattern Micro-Markers (up to 6 visible)
        if (!f.Vs->ShowPatterns || f.VisEnd <= f.VisStart) return;

        const SChar* patFont = f.Vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
        const u32 maxCands = f.VisEnd - f.VisStart;
        PatternMarker* candidates = SArena_PushArray<PatternMarker>(f.Scratch, maxCands);
        u32 candCount = 0;

        for (u32 i = f.VisStart; i < f.VisEnd; i++)
        {
            const CandlePattern pat = f.Ind->Patterns[i];
            if (pat == CandlePattern::None) continue;

            const f32 cx = (f32)f.PricePlot.Left + (((f32)i + 0.5f) - f.StartF) * f.StepX;
            const i32 icx = (i32)roundf(cx);
            if (icx < f.PricePlot.Left + 14 || icx > f.PricePlot.Right - 14) continue;

            const SString sTag = FrameText(PatternMicroTag(pat, f.Vs->UseChinese));
            const Size16 sz = Renderer::MeasureString(sTag, {patFont, 9, Renderer::FontStyle_Bold});
            const i32 pillW = (i32)sz.Width + 12;
            const i32 pillH = 15;

            const f64 hiPx = f.Vs->ActiveMode == ChartMode::HeikinAshi ? f.Ind->HaHigh[i] : f.Bars[i].High;
            const f64 loPx = f.Vs->ActiveMode == ChartMode::HeikinAshi ? f.Ind->HaLow[i] : f.Bars[i].Low;
            const i32 yHi = (i32)roundf(PriceToY(f, hiPx));
            const i32 yLo = (i32)roundf(PriceToY(f, loPx));

            const i32 sent = PatternSentiment(pat);
            bool above = sent < 0 ? true : (sent > 0 ? false : ((yHi - f.PricePlot.Top) > (f.PricePlot.Bottom - yLo)));
            const i32 minTopAllowed = f.PricePlot.Top + 2 + (icx < f.PricePlot.Left + 340 ? f.TopLeftReservedH : 0);
            if (above && yHi - (pillH + 7) < minTopAllowed)
                above = false;
            else if (!above && yLo + (pillH + 7) > f.PricePlot.Bottom - 2)
                above = true;

            const i32 pillLeft =
                ClampI32(icx - pillW / 2, f.PricePlot.Left + 3, MaxI32(f.PricePlot.Left + 3, f.PricePlot.Right - 3 - pillW));
            const i32 pillTop = above ? ClampI32(yHi - 6 - pillH, minTopAllowed, MaxI32(minTopAllowed, f.PricePlot.Bottom - pillH - 2))
                                      : ClampI32(yLo + 6, minTopAllowed, MaxI32(minTopAllowed, f.PricePlot.Bottom - pillH - 2));
            const i32 stem0 = above ? (pillTop + pillH) : MaxI32(f.PricePlot.Top + 2, yLo + 1);
            const i32 stem1 = above ? MinI32(f.PricePlot.Bottom - 2, yHi - 1) : pillTop;

            const i32 rangeScore = (i32)ClampF32((f32)(((hiPx - loPx) / f.SpanPx) * 80.0), 0.0f, 35.0f);
            candidates[candCount++] = {
                .BarIndex = i,
                .Kind = pat,
                .CenterX = icx,
                .PillRect = {pillLeft, pillTop, pillLeft + pillW, pillTop + pillH},
                .StemY0 = stem0,
                .StemY1 = stem1,
                .Above = above,
                .Score = PatternPriority(pat) * 100 + rangeScore,
            };
        }

        for (u32 a = 0; a < candCount; a++)
        {
            for (u32 b = a + 1; b < candCount; b++)
            {
                if (candidates[b].Score > candidates[a].Score)
                {
                    const PatternMarker tmp = candidates[a];
                    candidates[a] = candidates[b];
                    candidates[b] = tmp;
                }
            }
        }

        PatternMarker accepted[6] = {};
        u32 acceptedCount = 0;
        for (u32 c = 0; c < candCount && acceptedCount < 6; c++)
        {
            const PatternMarker& m = candidates[c];
            bool collides = false;
            for (u32 k = 0; k < acceptedCount; k++)
            {
                const PatternMarker& other = accepted[k];
                if (m.Above == other.Above)
                {
                    if (m.PillRect.Left - 6 < other.PillRect.Right && m.PillRect.Right + 6 > other.PillRect.Left)
                    {
                        collides = true;
                        break;
                    }
                }
                else if (abs(m.CenterX - other.CenterX) < 12)
                {
                    collides = true;
                    break;
                }
            }
            if (!collides) accepted[acceptedCount++] = m;
        }

        for (u32 k = 0; k < acceptedCount; k++)
        {
            const PatternMarker& m = accepted[k];
            f32 markerAlpha = 1.0f;
            if (f.HasHoverCard)
            {
                const Rect32 padCard = {f.HoverCardRect.Left - 4, f.HoverCardRect.Top - 4, f.HoverCardRect.Right + 4,
                                        f.HoverCardRect.Bottom + 4};
                const bool pillHits = RectsIntersect(m.PillRect, padCard);
                const bool stemHits = (m.StemY1 > m.StemY0) && RectsIntersect({m.CenterX - 1, m.StemY0, m.CenterX + 2, m.StemY1}, padCard);
                if (pillHits || stemHits)
                {
                    markerAlpha = 1.0f - f.Vs->CrosshairAlpha;
                    if (markerAlpha <= 0.03f) continue;
                }
            }

            const i32 sent = PatternSentiment(m.Kind);
            const Color spineCol = sent > 0 ? Endfield::Tokens::Green : (sent < 0 ? Endfield::Tokens::Red : Endfield::Tokens::Yellow);
            const Color textCol =
                sent > 0 ? Endfield::Tokens::Green : (sent < 0 ? Endfield::Tokens::RedTextDark : Endfield::Tokens::Yellow);

            if (markerAlpha < 0.999f) Renderer::PushOpacity(markerAlpha);
            if (m.StemY1 > m.StemY0) Renderer::FillRect({m.CenterX, m.StemY0, m.CenterX + 1, m.StemY1}, spineCol.WithOpacity(0.85f));

            Renderer::FillRect(m.PillRect, Endfield::Tokens::CounterBg);
            Renderer::DrawRect(m.PillRect, spineCol.WithOpacity(0.70f), 1);
            Renderer::FillRect({m.PillRect.Left, m.PillRect.Top, m.PillRect.Left + 2, m.PillRect.Bottom}, spineCol);

            const Rect32 txtRect = {m.PillRect.Left + 3, m.PillRect.Top, m.PillRect.Right - 1, m.PillRect.Bottom};
            Renderer::DrawString(FrameText(PatternMicroTag(m.Kind, f.Vs->UseChinese)), txtRect, textCol,
                                 {patFont, 9, Renderer::FontStyle_Bold}, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            if (markerAlpha < 0.999f) Renderer::PopOpacity();
        }
    }
} // namespace Trade::Charts::Internal
