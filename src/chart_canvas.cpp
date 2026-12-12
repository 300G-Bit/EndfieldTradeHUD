#include "loopui/loopui.h"
#include "chart_canvas.h"
#include "endfield_theme.h"
#include <cmath>

namespace Trade::Charts
{
    namespace
    {
        inline constexpr f32 kMinVisibleBarsF = 16.0f;
        inline constexpr f32 kMaxVisibleBarsF = 640.0f;
        inline constexpr u32 kMaxInlineButtons = 24;

        struct ScratchScope
        {
            SArenaTemp Temp;
            explicit ScratchScope(const SArena* avoid) : Temp(SArena_BeginScratch(avoid)) {}
            ~ScratchScope() { SArena_EndScratch(Temp); }
            SArena* Arena() const { return Temp.Arena; }
        };

        enum class CandlePattern : u8
        {
            None = 0,
            MorningStar,
            EveningStar,
            ThreeWhiteSoldiers,
            ThreeBlackCrows,
            BullishEngulfing,
            BearishEngulfing,
            Hammer,
            ShootingStar,
            Doji
        };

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

        enum class SubPaneKind : u8
        {
            Vol = 0,
            Macd = 1,
            Rsi = 2,
            Kdj = 3,
            Atr = 4
        };

        struct SubPaneLayout
        {
            SubPaneKind Kind;
            Rect32 Bounds;
        };

        enum class LineDragKind : u8
        {
            None = 0,
            DraftEntry,
            DraftTp,
            DraftSl,
            OpenOrderLimit,
            PositionTp,
            PositionSl
        };

        struct LineDragState
        {
            LineDragKind Kind = LineDragKind::None;
            u32 InstIdx = 0xFFFFFFFFu;
            u64 TargetId = 0;
            f64 PreviewPx = 0.0;
        };

        enum class InlineBtnAction : u8
        {
            None = 0,
            DismissDraft,
            ClearDraftTp,
            ClearDraftSl,
            SpawnDraftTp,
            SpawnDraftSl,
            CancelOpenOrder
        };

        struct InlineBtnHit
        {
            InlineBtnAction Action = InlineBtnAction::None;
            u64 TargetId = 0;
            Rect32 Rect = {};
        };

        struct InlineHitTable
        {
            u32 InstIdx = 0xFFFFFFFFu;
            u32 Count = 0;
            InlineBtnHit Items[kMaxInlineButtons] = {};
        };

        struct SparklineAnimState
        {
            LedgerKind BoundKind = LedgerKind::Count;
            bool Initialized = false;
            f64 AnimLo = 0.0;
            f64 AnimHi = 1.0;
            f64 AnimLastEq = 0.0;
        };

        struct OrderBookAnimState
        {
            u32 BoundInstIdx = 0xFFFFFFFFu;
            bool Initialized = false;
            u64 AskRowId[MaxBookLevels] = {};
            u64 BidRowId[MaxBookLevels] = {};
            f32 AskDepthFrac[MaxBookLevels] = {};
            f32 BidDepthFrac[MaxBookLevels] = {};
            f32 BidShareFrac = 0.5f;
        };

        EngineState* g_renderEng = nullptr;
        ViewState* g_renderVs = nullptr;
        bool g_canvasMouseOver = false;
        bool g_horizMoving = false;
        bool g_suppressPanUntilRelease = false;

        LineDragState g_lineDrag = {};
        InlineHitTable g_inlineHits = {};

        const PaperLedger* g_sparkLedger = nullptr;
        SparklineAnimState g_sparkAnim = {};
        OrderBookAnimState g_obAnim = {};

        inline f64 MaxF(f64 a, f64 b) { return a > b ? a : b; }
        inline f64 MinF(f64 a, f64 b) { return a < b ? a : b; }
        inline f32 MaxF32(f32 a, f32 b) { return a > b ? a : b; }
        inline f32 MinF32(f32 a, f32 b) { return a < b ? a : b; }
        inline i32 MaxI32(i32 a, i32 b) { return a > b ? a : b; }
        inline i32 MinI32(i32 a, i32 b) { return a < b ? a : b; }

        inline f32 ClampF32(f32 v, f32 lo, f32 hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        inline f64 ClampF64(f64 v, f64 lo, f64 hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        inline i32 ClampI32(i32 v, i32 lo, i32 hi)
        {
            return v < lo ? lo : (v > hi ? hi : v);
        }

        inline bool PointInRect32(Point32 p, Rect32 r)
        {
            return p.X >= r.Left && p.X < r.Right && p.Y >= r.Top && p.Y < r.Bottom;
        }

        inline bool RectsIntersect(Rect32 a, Rect32 b)
        {
            return a.Left < b.Right && a.Right > b.Left && a.Top < b.Bottom && a.Bottom > b.Top;
        }

        inline f32 MaxZoomBarsForCount(u32 totalBars)
        {
            if (totalBars <= 2u) return kMinVisibleBarsF;
            const f32 cap = (f32)totalBars < kMaxVisibleBarsF ? (f32)totalBars : kMaxVisibleBarsF;
            return cap < 2.0f ? 2.0f : cap;
        }

        inline f32 MinZoomBarsForCount(u32 totalBars)
        {
            if (totalBars < 16u) return (f32)(totalBars > 2u ? totalBars : 2u);
            return kMinVisibleBarsF;
        }

        inline f32 SampleFrameDt()
        {
            const f32 rawSec = UI::GetFrameDeltaMs() * 0.001f;
            return ClampF32(rawSec, 0.001f, 0.05f);
        }

        inline bool IsMotionReduced()
        {
            return UI::GetEnvironment().ReducedMotion || UI::Settings::IsMotionReduced();
        }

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

        void RegisterInlineHit(InlineBtnAction action, u64 targetId, Rect32 rect)
        {
            if (g_inlineHits.Count >= kMaxInlineButtons) return;
            g_inlineHits.Items[g_inlineHits.Count++] = {
                .Action = action,
                .TargetId = targetId,
                .Rect = rect,
            };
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

        void AppendMonotoneCubicForward(Renderer::PathBuilder& pb, const f32* xs, const f32* ys,
            const f32* tangents, u32 count, bool moveToFirst)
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

        void AppendMonotoneCubicReverse(Renderer::PathBuilder& pb, const f32* xs, const f32* ys,
            const f32* tangents, u32 count)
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
            Renderer::DrawPath(pb.View(), Renderer::PathStyle{}
                .Stroke(color, width)
                .Join(Renderer::PathStrokeJoin::Round));
        }

        void DrawLayeredAreaFill(Renderer::PathView closedPoly, Rect32 bandBounds, Color color,
            f32 denseAlpha, f32 faintAlpha, bool denseAtTop, i32 stripCount = 10)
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

                Renderer::PushClipRect({ bandBounds.Left, y0, bandBounds.Right, y1 });
                Renderer::DrawPath(closedPoly, Renderer::PathStyle{}.Fill(color.WithOpacity(alpha)));
                Renderer::PopClipRect();
            }
        }

        void DrawDashedHorizRule(i32 x0, i32 x1, i32 y, Color col, i32 dashLen = 6, i32 gapLen = 4)
        {
            const i32 step = MaxI32(2, dashLen + gapLen);
            for (i32 x = x0; x < x1; x += step)
            {
                const i32 xe = MinI32(x + dashLen, x1);
                Renderer::FillRect({ x, y, xe, y + 1 }, col);
            }
        }

        void FormatTimestampShort(SChar* out, u32 cap, u64 tsMs)
        {
            if (tsMs == 0)
            {
                SStr_Copy(out, cap, S("--:--"));
                return;
            }
            const i64 totalSec = (i64)(tsMs / 1000ull) + 8ll * 3600ll;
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

        const SChar* PatternMicroTag(CandlePattern pat, bool zh)
        {
            switch (pat)
            {
            case CandlePattern::MorningStar:        return zh ? S("早晨之星") : S("M-STAR");
            case CandlePattern::EveningStar:        return zh ? S("黄昏之星") : S("E-STAR");
            case CandlePattern::ThreeWhiteSoldiers: return zh ? S("红三兵")   : S("3W");
            case CandlePattern::ThreeBlackCrows:    return zh ? S("三只乌鸦") : S("3B");
            case CandlePattern::BullishEngulfing:   return zh ? S("看涨吞没") : S("ENG+");
            case CandlePattern::BearishEngulfing:   return zh ? S("看跌吞没") : S("ENG-");
            case CandlePattern::Hammer:             return zh ? S("锤子线")   : S("HMR");
            case CandlePattern::ShootingStar:       return zh ? S("流星线")   : S("STAR");
            case CandlePattern::Doji:               return zh ? S("十字星")   : S("DOJI");
            case CandlePattern::None:               break;
            }
            return S("");
        }

        const SChar* PatternFullName(CandlePattern pat, bool zh)
        {
            switch (pat)
            {
            case CandlePattern::MorningStar:        return zh ? S("早晨之星") : S("MORNING STAR");
            case CandlePattern::EveningStar:        return zh ? S("黄昏之星") : S("EVENING STAR");
            case CandlePattern::ThreeWhiteSoldiers: return zh ? S("红三兵")   : S("3 WHITE SOLDIERS");
            case CandlePattern::ThreeBlackCrows:    return zh ? S("三只乌鸦") : S("3 BLACK CROWS");
            case CandlePattern::BullishEngulfing:   return zh ? S("看涨吞没") : S("BULL ENGULFING");
            case CandlePattern::BearishEngulfing:   return zh ? S("看跌吞没") : S("BEAR ENGULFING");
            case CandlePattern::Hammer:             return zh ? S("锤子线")   : S("HAMMER");
            case CandlePattern::ShootingStar:       return zh ? S("流星线")   : S("SHOOTING STAR");
            case CandlePattern::Doji:               return zh ? S("十字星")   : S("DOJI");
            case CandlePattern::None:               break;
            }
            return S("");
        }

        i32 PatternPriority(CandlePattern pat)
        {
            switch (pat)
            {
            case CandlePattern::MorningStar:
            case CandlePattern::EveningStar:        return 100;
            case CandlePattern::ThreeWhiteSoldiers:
            case CandlePattern::ThreeBlackCrows:    return 92;
            case CandlePattern::BullishEngulfing:
            case CandlePattern::BearishEngulfing:   return 85;
            case CandlePattern::Hammer:
            case CandlePattern::ShootingStar:       return 74;
            case CandlePattern::Doji:               return 56;
            case CandlePattern::None:               break;
            }
            return 0;
        }

        i32 PatternSentiment(CandlePattern pat)
        {
            switch (pat)
            {
            case CandlePattern::MorningStar:
            case CandlePattern::ThreeWhiteSoldiers:
            case CandlePattern::BullishEngulfing:
            case CandlePattern::Hammer:             return 1;
            case CandlePattern::EveningStar:
            case CandlePattern::ThreeBlackCrows:
            case CandlePattern::BearishEngulfing:
            case CandlePattern::ShootingStar:       return -1;
            case CandlePattern::Doji:
            case CandlePattern::None:               break;
            }
            return 0;
        }

        void DetectCandlestickPatterns(const CandleBar* bars, u32 totalBars, CandlePattern* outPatterns)
        {
            for (u32 i = 0; i < totalBars; i++) outPatterns[i] = CandlePattern::None;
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

                    if (b2.Close < b2.Open && body2 > refRange * 0.42
                        && body1 <= body2 * 0.45 && mid1 < mid2
                        && bull0 && body0 > refRange * 0.38 && b0.Close >= mid2)
                    {
                        outPatterns[i] = CandlePattern::MorningStar;
                        continue;
                    }

                    if (b2.Close > b2.Open && body2 > refRange * 0.42
                        && body1 <= body2 * 0.45 && mid1 > mid2
                        && bear0 && body0 > refRange * 0.38 && b0.Close <= mid2)
                    {
                        outPatterns[i] = CandlePattern::EveningStar;
                        continue;
                    }

                    if (b2.Close > b2.Open && b1.Close > b1.Open && bull0
                        && body2 >= r2 * 0.46 && body1 >= r1 * 0.46 && body0 >= r0 * 0.46
                        && body0 > refRange * 0.28
                        && b0.Close > b1.Close && b1.Close > b2.Close
                        && b0.Open > b1.Open && b1.Open > b2.Open)
                    {
                        outPatterns[i] = CandlePattern::ThreeWhiteSoldiers;
                        continue;
                    }

                    if (b2.Close < b2.Open && b1.Close < b1.Open && bear0
                        && body2 >= r2 * 0.46 && body1 >= r1 * 0.46 && body0 >= r0 * 0.46
                        && body0 > refRange * 0.28
                        && b0.Close < b1.Close && b1.Close < b2.Close
                        && b0.Open < b1.Open && b1.Open < b2.Open)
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

                    if (b1.Close < b1.Open && bull0
                        && body1 > refRange * 0.14 && body0 > body1 * 1.06
                        && b0.Close >= b1.Open && b0.Open <= b1.Close
                        && b1.Close <= bars[ctxIdx].Close)
                    {
                        outPatterns[i] = CandlePattern::BullishEngulfing;
                        continue;
                    }

                    if (b1.Close > b1.Open && bear0
                        && body1 > refRange * 0.14 && body0 > body1 * 1.06
                        && b0.Open >= b1.Close && b0.Close <= b1.Open
                        && b1.Close >= bars[ctxIdx].Close)
                    {
                        outPatterns[i] = CandlePattern::BearishEngulfing;
                        continue;
                    }
                }

                const u32 lookIdx = i >= 2 ? (i - 2) : 0;
                if (r0 > refRange * 0.42 && body0 <= r0 * 0.34
                    && dnWick0 >= MaxF(body0 * 1.85, r0 * 0.54) && upWick0 <= r0 * 0.18
                    && b0.Low <= bars[lookIdx].Low)
                {
                    outPatterns[i] = CandlePattern::Hammer;
                    continue;
                }

                if (r0 > refRange * 0.42 && body0 <= r0 * 0.34
                    && upWick0 >= MaxF(body0 * 1.85, r0 * 0.54) && dnWick0 <= r0 * 0.18
                    && b0.High >= bars[lookIdx].High)
                {
                    outPatterns[i] = CandlePattern::ShootingStar;
                    continue;
                }

                if (r0 > refRange * 0.45 && body0 <= r0 * 0.085
                    && upWick0 >= r0 * 0.22 && dnWick0 >= r0 * 0.22)
                {
                    outPatterns[i] = CandlePattern::Doji;
                }
            }
        }

        struct IndicatorBank
        {
            f64* Ema9;
            f64* Ema21;
            f64* Ema55;
            f64* Ma20;
            f64* Ma60;
            f64* Ma120;
            f64* BollMid;
            f64* BollUpper;
            f64* BollLower;
            f64* Vwap;
            f64* SarVal;
            u8*  SarBull;
            f64* HaOpen;
            f64* HaHigh;
            f64* HaLow;
            f64* HaClose;
            f64* VolMa5;
            f64* VolMa20;
            f64* MacdDif;
            f64* MacdDea;
            f64* MacdHist;
            f64* Rsi14;
            f64* KdjK;
            f64* KdjD;
            f64* KdjJ;
            f64* Atr14;
            CandlePattern* Patterns;
        };

        void ComputeIndicators(SArena* arena, const CandleBar* bars, u32 totalBars, IndicatorBank* out)
        {
            out->Ema9      = SArena_PushArray<f64>(arena, totalBars);
            out->Ema21     = SArena_PushArray<f64>(arena, totalBars);
            out->Ema55     = SArena_PushArray<f64>(arena, totalBars);
            out->Ma20      = SArena_PushArray<f64>(arena, totalBars);
            out->Ma60      = SArena_PushArray<f64>(arena, totalBars);
            out->Ma120     = SArena_PushArray<f64>(arena, totalBars);
            out->BollMid   = SArena_PushArray<f64>(arena, totalBars);
            out->BollUpper = SArena_PushArray<f64>(arena, totalBars);
            out->BollLower = SArena_PushArray<f64>(arena, totalBars);
            out->Vwap      = SArena_PushArray<f64>(arena, totalBars);
            out->SarVal    = SArena_PushArray<f64>(arena, totalBars);
            out->SarBull   = SArena_PushArray<u8>(arena, totalBars);
            out->HaOpen    = SArena_PushArray<f64>(arena, totalBars);
            out->HaHigh    = SArena_PushArray<f64>(arena, totalBars);
            out->HaLow     = SArena_PushArray<f64>(arena, totalBars);
            out->HaClose   = SArena_PushArray<f64>(arena, totalBars);
            out->VolMa5    = SArena_PushArray<f64>(arena, totalBars);
            out->VolMa20   = SArena_PushArray<f64>(arena, totalBars);
            out->MacdDif   = SArena_PushArray<f64>(arena, totalBars);
            out->MacdDea   = SArena_PushArray<f64>(arena, totalBars);
            out->MacdHist  = SArena_PushArray<f64>(arena, totalBars);
            out->Rsi14     = SArena_PushArray<f64>(arena, totalBars);
            out->KdjK      = SArena_PushArray<f64>(arena, totalBars);
            out->KdjD      = SArena_PushArray<f64>(arena, totalBars);
            out->KdjJ      = SArena_PushArray<f64>(arena, totalBars);
            out->Atr14     = SArena_PushArray<f64>(arena, totalBars);
            out->Patterns  = SArena_PushArray<CandlePattern>(arena, totalBars);

            if (totalBars == 0) return;

            f64* prefClose = SArena_PushArray<f64>(arena, totalBars + 1u);
            f64* prefCloseSq = SArena_PushArray<f64>(arena, totalBars + 1u);
            f64* prefVol = SArena_PushArray<f64>(arena, totalBars + 1u);
            f64* prefTypVol = SArena_PushArray<f64>(arena, totalBars + 1u);

            out->Ema9[0] = bars[0].Close;
            out->Ema21[0] = bars[0].Close;
            out->Ema55[0] = bars[0].Close;
            out->HaClose[0] = 0.25 * (bars[0].Open + bars[0].High + bars[0].Low + bars[0].Close);
            out->HaOpen[0] = 0.5 * (bars[0].Open + bars[0].Close);
            out->HaHigh[0] = MaxF(bars[0].High, MaxF(out->HaOpen[0], out->HaClose[0]));
            out->HaLow[0] = MinF(bars[0].Low, MinF(out->HaOpen[0], out->HaClose[0]));

            f64 ema12 = bars[0].Close;
            f64 ema26 = bars[0].Close;
            f64 avgGain = 0.0;
            f64 avgLoss = 0.0;
            out->Rsi14[0] = 50.0;
            out->Atr14[0] = MaxF(0.0, bars[0].High - bars[0].Low);

            for (u32 i = 0; i < totalBars; i++)
            {
                const f64 c = bars[i].Close;
                const f64 v = MaxF(0.0, bars[i].Volume);
                const f64 typ = (bars[i].High + bars[i].Low + c) / 3.0;
                prefClose[i + 1u] = prefClose[i] + c;
                prefCloseSq[i + 1u] = prefCloseSq[i] + c * c;
                prefVol[i + 1u] = prefVol[i] + v;
                prefTypVol[i + 1u] = prefTypVol[i] + typ * v;

                auto windowMean = [&](const f64* pref, u32 period) -> f64
                {
                    const u32 win = (i + 1u) < period ? (i + 1u) : period;
                    return (pref[i + 1u] - pref[i + 1u - win]) / (f64)win;
                };

                out->Ma20[i] = windowMean(prefClose, 20u);
                out->Ma60[i] = windowMean(prefClose, 60u);
                out->Ma120[i] = windowMean(prefClose, 120u);
                out->VolMa5[i] = windowMean(prefVol, 5u);
                out->VolMa20[i] = windowMean(prefVol, 20u);

                // BOLL(20, 2) via O(1) prefix variance
                const u32 bWin = (i + 1u) < 20u ? (i + 1u) : 20u;
                const f64 bMean = out->Ma20[i];
                const f64 sqMean = (prefCloseSq[i + 1u] - prefCloseSq[i + 1u - bWin]) / (f64)bWin;
                const f64 sigma = sqrt(MaxF(0.0, sqMean - bMean * bMean));
                out->BollMid[i] = bMean;
                out->BollUpper[i] = bMean + 2.0 * sigma;
                out->BollLower[i] = bMean - 2.0 * sigma;

                // Rolling 48-bar VWAP
                const u32 vWin = (i + 1u) < 48u ? (i + 1u) : 48u;
                const f64 sumV = prefVol[i + 1u] - prefVol[i + 1u - vWin];
                const f64 sumPV = prefTypVol[i + 1u] - prefTypVol[i + 1u - vWin];
                out->Vwap[i] = sumV > 1e-12 ? (sumPV / sumV) : typ;

                if (i > 0)
                {
                    out->Ema9[i]  = c * (2.0 / 10.0) + out->Ema9[i - 1]  * (1.0 - 2.0 / 10.0);
                    out->Ema21[i] = c * (2.0 / 22.0) + out->Ema21[i - 1] * (1.0 - 2.0 / 22.0);
                    out->Ema55[i] = c * (2.0 / 56.0) + out->Ema55[i - 1] * (1.0 - 2.0 / 56.0);

                    ema12 = c * (2.0 / 13.0) + ema12 * (1.0 - 2.0 / 13.0);
                    ema26 = c * (2.0 / 27.0) + ema26 * (1.0 - 2.0 / 27.0);
                    out->MacdDif[i] = ema12 - ema26;
                    out->MacdDea[i] = out->MacdDif[i] * (2.0 / 10.0) + out->MacdDea[i - 1] * (1.0 - 2.0 / 10.0);
                    out->MacdHist[i] = 2.0 * (out->MacdDif[i] - out->MacdDea[i]);

                    out->HaClose[i] = 0.25 * (bars[i].Open + bars[i].High + bars[i].Low + c);
                    out->HaOpen[i] = 0.5 * (out->HaOpen[i - 1] + out->HaClose[i - 1]);
                    out->HaHigh[i] = MaxF(bars[i].High, MaxF(out->HaOpen[i], out->HaClose[i]));
                    out->HaLow[i] = MinF(bars[i].Low, MinF(out->HaOpen[i], out->HaClose[i]));

                    const f64 diff = c - bars[i - 1].Close;
                    const f64 gain = diff > 0.0 ? diff : 0.0;
                    const f64 loss = diff < 0.0 ? -diff : 0.0;
                    if (i <= 14)
                    {
                        avgGain = (avgGain * (f64)(i - 1) + gain) / (f64)i;
                        avgLoss = (avgLoss * (f64)(i - 1) + loss) / (f64)i;
                    }
                    else
                    {
                        avgGain = (avgGain * 13.0 + gain) / 14.0;
                        avgLoss = (avgLoss * 13.0 + loss) / 14.0;
                    }
                    out->Rsi14[i] = avgLoss <= 1e-12
                        ? (avgGain <= 1e-12 ? 50.0 : 100.0)
                        : (100.0 - (100.0 / (1.0 + avgGain / avgLoss)));

                    const f64 prevC = bars[i - 1].Close;
                    const f64 tr = MaxF(bars[i].High - bars[i].Low,
                        MaxF(fabs(bars[i].High - prevC), fabs(bars[i].Low - prevC)));
                    if (i < 14)
                        out->Atr14[i] = (out->Atr14[i - 1] * (f64)i + tr) / (f64)(i + 1u);
                    else
                        out->Atr14[i] = (out->Atr14[i - 1] * 13.0 + tr) / 14.0;
                }

                // KDJ(9, 3, 3)
                const u32 kStart = i >= 8u ? (i - 8u) : 0u;
                f64 lo9 = bars[kStart].Low;
                f64 hi9 = bars[kStart].High;
                for (u32 k = kStart + 1u; k <= i; k++)
                {
                    if (bars[k].Low < lo9) lo9 = bars[k].Low;
                    if (bars[k].High > hi9) hi9 = bars[k].High;
                }
                const f64 rsv = (hi9 - lo9) > 1e-12 ? (((c - lo9) / (hi9 - lo9)) * 100.0) : 50.0;
                if (i == 0)
                {
                    out->KdjK[0] = (2.0 / 3.0) * 50.0 + (1.0 / 3.0) * rsv;
                    out->KdjD[0] = (2.0 / 3.0) * 50.0 + (1.0 / 3.0) * out->KdjK[0];
                }
                else
                {
                    out->KdjK[i] = (2.0 / 3.0) * out->KdjK[i - 1] + (1.0 / 3.0) * rsv;
                    out->KdjD[i] = (2.0 / 3.0) * out->KdjD[i - 1] + (1.0 / 3.0) * out->KdjK[i];
                }
                out->KdjJ[i] = 3.0 * out->KdjK[i] - 2.0 * out->KdjD[i];
            }

            // Parabolic SAR(0.02, 0.02, 0.20)
            bool sarBull = totalBars >= 2 ? (bars[1].Close >= bars[0].Close) : true;
            f64 sarAf = 0.02;
            f64 sarEp = sarBull ? bars[0].High : bars[0].Low;
            f64 sarCur = sarBull ? bars[0].Low : bars[0].High;
            out->SarVal[0] = sarCur;
            out->SarBull[0] = sarBull ? 1u : 0u;
            for (u32 i = 1; i < totalBars; i++)
            {
                f64 nextSar = sarCur + sarAf * (sarEp - sarCur);
                if (sarBull)
                {
                    if (nextSar > bars[i - 1].Low) nextSar = bars[i - 1].Low;
                    if (i >= 2 && nextSar > bars[i - 2].Low) nextSar = bars[i - 2].Low;
                    if (bars[i].Low < nextSar)
                    {
                        sarBull = false;
                        nextSar = sarEp;
                        sarEp = bars[i].Low;
                        sarAf = 0.02;
                    }
                    else if (bars[i].High > sarEp)
                    {
                        sarEp = bars[i].High;
                        sarAf = MinF(0.20, sarAf + 0.02);
                    }
                }
                else
                {
                    if (nextSar < bars[i - 1].High) nextSar = bars[i - 1].High;
                    if (i >= 2 && nextSar < bars[i - 2].High) nextSar = bars[i - 2].High;
                    if (bars[i].High > nextSar)
                    {
                        sarBull = true;
                        nextSar = sarEp;
                        sarEp = bars[i].High;
                        sarAf = 0.02;
                    }
                    else if (bars[i].Low < sarEp)
                    {
                        sarEp = bars[i].Low;
                        sarAf = MinF(0.20, sarAf + 0.02);
                    }
                }
                sarCur = nextSar;
                out->SarVal[i] = sarCur;
                out->SarBull[i] = sarBull ? 1u : 0u;
            }

            DetectCandlestickPatterns(bars, totalBars, out->Patterns);
        }

        struct SeriesRenderCtx
        {
            SArena* Scratch;
            Rect32 Plot;
            i32 PriceH;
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
            const f32 rawX = (f32)ctx.Plot.Left + (((f32)barIdx + 0.5f) - ctx.StartF) * ctx.StepX;
            return ctx.SubpixelGlide ? rawX : (floorf(rawX) + 0.5f);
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
                    const f64 o = useHa ? ctx.HaOpen[i]  : ctx.Bars[i].Open;
                    const f64 h = useHa ? ctx.HaHigh[i]  : ctx.Bars[i].High;
                    const f64 l = useHa ? ctx.HaLow[i]   : ctx.Bars[i].Low;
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
                        if (yLow > bBot)  bullWicks.MoveTo(cx, bBot).LineTo(cx, yLow);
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
                Renderer::DrawPath(bullHollow.View(), Renderer::PathStyle{}
                    .Fill(ctx.BgCol)
                    .Stroke(ctx.BullCol, 1.3f));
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
                xs[k] = (f32)ctx.Plot.Left + (((f32)idx + 0.5f) - ctx.StartF) * ctx.StepX;
                ys[k] = MapPriceToY(ctx, ctx.Bars[idx].Close);
                if (ys[k] < minCurveY) minCurveY = ys[k];
                if (ys[k] > maxCurveY) maxCurveY = ys[k];
            }
            ComputeMonotoneTangents(ctx.Scratch, xs, ys, count, tangents);

            Renderer::PathBuilder pbCurve(UI::GetArena(), count * 2 + 4);
            AppendMonotoneCubicForward(pbCurve, xs, ys, tangents, count, true);

            if (mode == ChartMode::SmoothArea)
            {
                Renderer::PathBuilder pbArea(UI::GetArena(), count * 2 + 8);
                AppendMonotoneCubicForward(pbArea, xs, ys, tangents, count, true);
                pbArea.LineTo(xs[count - 1], priceFloorY)
                      .LineTo(xs[0], priceFloorY)
                      .Close();

                const Color traceCol = ctx.Dark ? Endfield::Tokens::Yellow : Color(0x9E8600);
                const Color fillCol  = ctx.Dark ? Endfield::Tokens::Yellow : Endfield::Tokens::YellowLow;
                const i32 topBandY = ClampI32((i32)floorf(minCurveY) - 2, ctx.Plot.Top, ctx.Plot.Top + ctx.PriceH);
                DrawLayeredAreaFill(pbArea.View(),
                    { ctx.Plot.Left, topBandY, ctx.Plot.Right, ctx.Plot.Top + ctx.PriceH },
                    fillCol, ctx.Dark ? 0.28f : 0.30f, 0.015f, true, 20);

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

                Renderer::PathBuilder pbPoly(UI::GetArena(), count * 2 + 8);
                AppendMonotoneCubicForward(pbPoly, xs, ys, tangents, count, true);
                pbPoly.LineTo(xs[count - 1], baseY)
                      .LineTo(xs[0], baseY)
                      .Close();

                const Color baseLineCol = ctx.Dark ? Color(255, 255, 255, 92) : Color(20, 20, 20, 92);
                DrawDashedHorizRule(ctx.Plot.Left, ctx.Plot.Right, iBaseY, baseLineCol, 5, 4);

                if (iBaseY > ctx.Plot.Top)
                {
                    const i32 topY = ClampI32((i32)floorf(minCurveY) - 2, ctx.Plot.Top, iBaseY);
                    const Rect32 upperClip = { ctx.Plot.Left, ctx.Plot.Top, ctx.Plot.Right, iBaseY };
                    if (iBaseY > topY)
                        DrawLayeredAreaFill(pbPoly.View(), { ctx.Plot.Left, topY, ctx.Plot.Right, iBaseY },
                            ctx.BullCol, 0.28f, 0.05f, true, 12);
                    Renderer::PushClipRect(upperClip);
                    Renderer::DrawPath(pbCurve.View(), Renderer::PathStyle{}
                        .Stroke(ctx.BullCol, 1.8f)
                        .Join(Renderer::PathStrokeJoin::Round));
                    Renderer::PopClipRect();
                }

                if (iBaseY < ctx.Plot.Top + ctx.PriceH)
                {
                    const i32 botY = ClampI32((i32)ceilf(maxCurveY) + 2, iBaseY, ctx.Plot.Top + ctx.PriceH);
                    const Rect32 lowerClip = { ctx.Plot.Left, iBaseY, ctx.Plot.Right, ctx.Plot.Top + ctx.PriceH };
                    if (botY > iBaseY)
                        DrawLayeredAreaFill(pbPoly.View(), { ctx.Plot.Left, iBaseY, ctx.Plot.Right, botY },
                            ctx.BearCol, 0.28f, 0.05f, false, 12);
                    Renderer::PushClipRect(lowerClip);
                    Renderer::DrawPath(pbCurve.View(), Renderer::PathStyle{}
                        .Stroke(ctx.BearCol, 1.8f)
                        .Join(Renderer::PathStrokeJoin::Round));
                    Renderer::PopClipRect();
                }

                SChar bPx[24], bTag[44];
                FormatPrice(bPx, 24, ctx.BaselinePx, ctx.TickSize);
                if (ctx.UseChinese)
                    SStr_Format(bTag, S(" 基准 %s "), bPx);
                else
                    SStr_Format(bTag, S(" BASE %s "), bPx);
                const SChar* tagFont = ctx.UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                const SString sTag = FrameText(bTag);
                const Renderer::FontSpec tagFontSpec = { tagFont, 9, Renderer::FontStyle_Bold };
                const Size16 tsz = Renderer::MeasureString(sTag, tagFontSpec);
                const i32 tagTop = ClampI32(iBaseY - 14, ctx.Plot.Top + 2, ctx.Plot.Top + ctx.PriceH - 15);
                const Rect32 tagRect = { ctx.Plot.Left + 6, tagTop, ctx.Plot.Left + 10 + (i32)tsz.Width, tagTop + 13 };
                Renderer::FillRect(tagRect, Endfield::Tokens::CounterBg);
                Renderer::DrawRect(tagRect, Endfield::RingColor(), 1);
                Renderer::DrawString(sTag, tagRect, Endfield::Tokens::MicroTagText, tagFontSpec,
                    Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
            }
        }

        // Renders an interactive pill on a horizontal order/position/draft line + optional inline action chips
        Rect32 DrawInteractiveLineTag(Rect32 plot, i32 lineY, Color accent, const SChar* label,
            const SChar* fontFamily, bool isDraggingThis, InlineBtnAction closeAction, u64 closeTargetId,
            bool addTpChip = false, bool addSlChip = false)
        {
            const SString sLbl = FrameText(label);
            const Renderer::FontSpec lblFontSpec = { fontFamily, 9, Renderer::FontStyle_Bold };
            const Size16 lsz = Renderer::MeasureString(sLbl, lblFontSpec);
            const i32 pillH = 16;
            const i32 textW = (i32)lsz.Width + 12;
            const i32 chipTpW = addTpChip ? 28 : 0;
            const i32 chipSlW = addSlChip ? 28 : 0;
            const i32 closeW = (closeAction != InlineBtnAction::None) ? 18 : 0;
            const i32 totalW = textW + chipTpW + chipSlW + closeW;

            const i32 top = ClampI32(lineY - pillH - 2, plot.Top + 3, plot.Bottom - pillH - 2);
            const i32 left = plot.Left + 8;
            const Rect32 boxR = { left, top, MinI32(plot.Right - 6, left + totalW), top + pillH };

            Renderer::FillRect(boxR, isDraggingThis ? Color(0x202328) : Endfield::Tokens::CounterBg);
            Renderer::DrawRect(boxR, accent, 1);
            Renderer::FillRect({ boxR.Left, boxR.Top, boxR.Left + 3, boxR.Bottom }, accent);

            i32 curX = boxR.Left + 3;
            const i32 mainRight = MinI32(boxR.Right, boxR.Left + textW);
            Renderer::DrawString(sLbl, { curX + 2, boxR.Top, mainRight - 2, boxR.Bottom }, accent,
                lblFontSpec, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Hidden);
            curX = mainRight;

            if (addTpChip && curX + 26 <= boxR.Right)
            {
                const Rect32 tpR = { curX, boxR.Top + 1, curX + 27, boxR.Bottom - 1 };
                Renderer::FillRect({ tpR.Left, boxR.Top + 2, tpR.Left + 1, boxR.Bottom - 2 }, Endfield::RingColor());
                Renderer::DrawString(FrameText(S("+TP")), tpR, Color(0x2EEA8B), { Endfield::MonoFontFamily(), 8, Renderer::FontStyle_Bold },
                    Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                RegisterInlineHit(InlineBtnAction::SpawnDraftTp, 0, tpR);
                curX += 28;
            }

            if (addSlChip && curX + 26 <= boxR.Right)
            {
                const Rect32 slR = { curX, boxR.Top + 1, curX + 27, boxR.Bottom - 1 };
                Renderer::FillRect({ slR.Left, boxR.Top + 2, slR.Left + 1, boxR.Bottom - 2 }, Endfield::RingColor());
                Renderer::DrawString(FrameText(S("+SL")), slR, Color(0xFF4D4F), { Endfield::MonoFontFamily(), 8, Renderer::FontStyle_Bold },
                    Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                RegisterInlineHit(InlineBtnAction::SpawnDraftSl, 0, slR);
                curX += 28;
            }

            if (closeAction != InlineBtnAction::None && curX + 14 <= boxR.Right)
            {
                const Rect32 xR = { curX, boxR.Top + 1, boxR.Right - 1, boxR.Bottom - 1 };
                Renderer::FillRect({ xR.Left, boxR.Top + 2, xR.Left + 1, boxR.Bottom - 2 }, Endfield::RingColor());
                Renderer::DrawString(FrameText(S("×")), xR, Endfield::Tokens::MicroTagText, { Endfield::UiFontFamily(), 10, Renderer::FontStyle_Bold },
                    Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                RegisterInlineHit(closeAction, closeTargetId, xR);
            }

            return boxR;
        }

        void RenderSubChartPane(SArena* scratch, const SubPaneLayout& pane, const CandleBar* bars,
            const IndicatorBank& ind, const InstrumentSpec& spec, u32 visStart, u32 visEnd,
            u32 drawStart, u32 drawEnd, u32 inspectIdx, f32 startF, f32 stepX,
            bool subpixelHoriz, bool dark, bool zh, Color bullCol, Color bearCol, Color gridCol,
            i32 boxRight, bool hoverInPane, f32 hoverCrossY, f32 hoverAlpha)
        {
            const Rect32 pr = pane.Bounds;
            const i32 ph = pr.Bottom - pr.Top;
            if (ph < 28 || pr.Right <= pr.Left || drawEnd <= drawStart) return;

            // Top 1px pane separator
            Renderer::FillRect({ pr.Left, pr.Top, pr.Right, pr.Top + 1 }, Endfield::RingColor());

            const i32 headerH = 14;
            const i32 bodyTop = pr.Top + headerH;
            const i32 bodyBot = pr.Bottom - 2;
            const i32 bodyH = MaxI32(12, bodyBot - bodyTop);
            const u32 dCount = drawEnd - drawStart;
            const SChar* hdrFont = zh ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();

            f32* xs = SArena_PushArray<f32>(scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                xs[k] = (f32)pr.Left + (((f32)idx + 0.5f) - startF) * stepX;
            }

            f64 paneMin = 0.0;
            f64 paneMax = 1.0;

            Renderer::PushClipRect({ pr.Left, pr.Top + 1, pr.Right, pr.Bottom });

            if (pane.Kind == SubPaneKind::Vol)
            {
                f64 maxVol = 1.0;
                for (u32 i = visStart; i < visEnd; i++)
                {
                    if (bars[i].Volume > maxVol) maxVol = bars[i].Volume;
                    if (ind.VolMa5[i] > maxVol) maxVol = ind.VolMa5[i];
                    if (ind.VolMa20[i] > maxVol) maxVol = ind.VolMa20[i];
                }
                paneMin = 0.0;
                paneMax = maxVol * 1.08;

                const f32 vHalfW = ClampF32(stepX * 0.32f, 0.8f, 7.5f);
                const f32 vBotF = (f32)bodyBot;
                Renderer::PathBuilder bullVol(UI::GetArena(), dCount * 5 + 4);
                Renderer::PathBuilder bearVol(UI::GetArena(), dCount * 5 + 4);
                f32* yMa5 = SArena_PushArray<f32>(scratch, dCount);
                f32* yMa20 = SArena_PushArray<f32>(scratch, dCount);

                for (u32 k = 0; k < dCount; k++)
                {
                    const u32 idx = drawStart + k;
                    const f32 cx = subpixelHoriz ? xs[k] : (floorf(xs[k]) + 0.5f);
                    const bool bull = bars[idx].Close >= bars[idx].Open;
                    const f32 vh = MaxF32(1.5f, (f32)((bars[idx].Volume / paneMax) * (f64)bodyH));
                    Renderer::PathBuilder& pb = bull ? bullVol : bearVol;
                    pb.MoveTo(cx - vHalfW, vBotF - vh)
                      .LineTo(cx + vHalfW, vBotF - vh)
                      .LineTo(cx + vHalfW, vBotF)
                      .LineTo(cx - vHalfW, vBotF)
                      .Close();

                    yMa5[k]  = vBotF - (f32)((ind.VolMa5[idx]  / paneMax) * (f64)bodyH);
                    yMa20[k] = vBotF - (f32)((ind.VolMa20[idx] / paneMax) * (f64)bodyH);
                }
                Renderer::DrawPath(bullVol.View(), Renderer::PathStyle{}.Fill(bullCol.WithOpacity(0.32f)));
                Renderer::DrawPath(bearVol.View(), Renderer::PathStyle{}.Fill(bearCol.WithOpacity(0.32f)));
                DrawSmoothSeriesLine(scratch, xs, yMa20, dCount, Endfield::CyanInk().WithOpacity(0.85f), 1.1f);
                DrawSmoothSeriesLine(scratch, xs, yMa5, dCount, (dark ? Endfield::Tokens::Yellow : Color(0x9E8600)).WithOpacity(0.90f), 1.15f);

                SChar v0[24], v5[24], v20[24], hdr[120];
                FormatCompactVolume(v0, 24, bars[inspectIdx].Volume);
                FormatCompactVolume(v5, 24, ind.VolMa5[inspectIdx]);
                FormatCompactVolume(v20, 24, ind.VolMa20[inspectIdx]);
                if (zh)
                    SStr_Format(hdr, S("成交量 VOL %s   MA5 %s   MA20 %s"), v0, v5, v20);
                else
                    SStr_Format(hdr, S("VOL %s   MA5 %s   MA20 %s"), v0, v5, v20);
                Renderer::DrawString(FrameText(hdr), { pr.Left + 6, pr.Top + 1, pr.Right - 6, pr.Top + headerH + 1 },
                    Endfield::SteelText(), { hdrFont, 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            }
            else if (pane.Kind == SubPaneKind::Macd)
            {
                f64 maxAbs = 1e-8;
                for (u32 i = visStart; i < visEnd; i++)
                {
                    maxAbs = MaxF(maxAbs, fabs(ind.MacdDif[i]));
                    maxAbs = MaxF(maxAbs, fabs(ind.MacdDea[i]));
                    maxAbs = MaxF(maxAbs, fabs(ind.MacdHist[i]));
                }
                paneMax = maxAbs * 1.15;
                paneMin = -paneMax;
                const f64 span = MaxF(1e-9, paneMax - paneMin);
                auto mapM = [&](f64 val) -> f32
                {
                    return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span));
                };

                const i32 zeroY = (i32)roundf(mapM(0.0));
                Renderer::FillRect({ pr.Left, zeroY, pr.Right, zeroY + 1 }, gridCol);

                const f32 hHalfW = ClampF32(stepX * 0.28f, 0.8f, 6.5f);
                const f32 yZeroF = mapM(0.0);
                Renderer::PathBuilder posStrong(UI::GetArena(), dCount * 5 + 4);
                Renderer::PathBuilder posWeak(UI::GetArena(), dCount * 5 + 4);
                Renderer::PathBuilder negStrong(UI::GetArena(), dCount * 5 + 4);
                Renderer::PathBuilder negWeak(UI::GetArena(), dCount * 5 + 4);
                f32* yDif = SArena_PushArray<f32>(scratch, dCount);
                f32* yDea = SArena_PushArray<f32>(scratch, dCount);

                for (u32 k = 0; k < dCount; k++)
                {
                    const u32 idx = drawStart + k;
                    const f32 cx = subpixelHoriz ? xs[k] : (floorf(xs[k]) + 0.5f);
                    const f64 hv = ind.MacdHist[idx];
                    const f64 prevHv = idx > 0 ? ind.MacdHist[idx - 1] : 0.0;
                    const f32 yh = mapM(hv);
                    const f32 y0 = MinF32(yZeroF, yh);
                    const f32 y1 = MaxF32(yZeroF, yh);
                    const f32 yBotClamp = (y1 - y0 < 1.2f) ? (y0 + 1.2f) : y1;

                    Renderer::PathBuilder* targetPb = nullptr;
                    if (hv >= 0.0)
                        targetPb = (hv >= prevHv) ? &posStrong : &posWeak;
                    else
                        targetPb = (hv <= prevHv) ? &negStrong : &negWeak;

                    targetPb->MoveTo(cx - hHalfW, y0)
                            .LineTo(cx + hHalfW, y0)
                            .LineTo(cx + hHalfW, yBotClamp)
                            .LineTo(cx - hHalfW, yBotClamp)
                            .Close();

                    yDif[k] = mapM(ind.MacdDif[idx]);
                    yDea[k] = mapM(ind.MacdDea[idx]);
                }

                Renderer::DrawPath(posStrong.View(), Renderer::PathStyle{}.Fill(bullCol.WithOpacity(0.68f)));
                Renderer::DrawPath(posWeak.View(), Renderer::PathStyle{}.Fill(bullCol.WithOpacity(0.36f)));
                Renderer::DrawPath(negStrong.View(), Renderer::PathStyle{}.Fill(bearCol.WithOpacity(0.68f)));
                Renderer::DrawPath(negWeak.View(), Renderer::PathStyle{}.Fill(bearCol.WithOpacity(0.36f)));
                DrawSmoothSeriesLine(scratch, xs, yDea, dCount, Endfield::CyanInk(), 1.15f);
                DrawSmoothSeriesLine(scratch, xs, yDif, dCount, dark ? Endfield::Tokens::Yellow : Color(0x9E8600), 1.25f);

                SChar dS[24], eS[24], mS[24], hdr[128];
                FormatPrice(dS, 24, ind.MacdDif[inspectIdx], spec.TickSize);
                FormatPrice(eS, 24, ind.MacdDea[inspectIdx], spec.TickSize);
                FormatPrice(mS, 24, ind.MacdHist[inspectIdx], spec.TickSize);
                SStr_Format(hdr, S("MACD(12,26,9)   DIF %s   DEA %s   MACD %s"), dS, eS, mS);
                Renderer::DrawString(FrameText(hdr), { pr.Left + 6, pr.Top + 1, pr.Right - 6, pr.Top + headerH + 1 },
                    Endfield::SteelText(), { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            }
            else if (pane.Kind == SubPaneKind::Rsi)
            {
                paneMin = 0.0;
                paneMax = 100.0;
                auto mapR = [&](f64 val) -> f32
                {
                    return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)(val * 0.01));
                };
                const i32 y70 = (i32)roundf(mapR(70.0));
                const i32 y30 = (i32)roundf(mapR(30.0));
                Renderer::FillRect({ pr.Left, y70, pr.Right, y30 }, Endfield::CyanInk().WithOpacity(0.05f));
                DrawDashedHorizRule(pr.Left, pr.Right, y70, gridCol, 5, 4);
                DrawDashedHorizRule(pr.Left, pr.Right, y30, gridCol, 5, 4);

                f32* yRsi = SArena_PushArray<f32>(scratch, dCount);
                for (u32 k = 0; k < dCount; k++)
                    yRsi[k] = mapR(ind.Rsi14[drawStart + k]);

                const Color rsiCol = dark ? Color(0xD58BFF) : Color(0x7B35B8);
                DrawSmoothSeriesLine(scratch, xs, yRsi, dCount, rsiCol, 1.35f);

                SChar hdr[72];
                SStr_Format(hdr, S("RSI(14)   %.2f   [70 / 30]"), ind.Rsi14[inspectIdx]);
                Renderer::DrawString(FrameText(hdr), { pr.Left + 6, pr.Top + 1, pr.Right - 6, pr.Top + headerH + 1 },
                    rsiCol, { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            }
            else if (pane.Kind == SubPaneKind::Kdj)
            {
                f64 lo = 0.0;
                f64 hi = 100.0;
                for (u32 i = visStart; i < visEnd; i++)
                {
                    lo = MinF(lo, ind.KdjJ[i]);
                    hi = MaxF(hi, ind.KdjJ[i]);
                }
                paneMin = lo - 4.0;
                paneMax = hi + 4.0;
                const f64 span = MaxF(1.0, paneMax - paneMin);
                auto mapK = [&](f64 val) -> f32
                {
                    return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span));
                };

                const i32 y80 = (i32)roundf(mapK(80.0));
                const i32 y20 = (i32)roundf(mapK(20.0));
                DrawDashedHorizRule(pr.Left, pr.Right, y80, gridCol, 5, 4);
                DrawDashedHorizRule(pr.Left, pr.Right, y20, gridCol, 5, 4);

                f32* yK = SArena_PushArray<f32>(scratch, dCount);
                f32* yD = SArena_PushArray<f32>(scratch, dCount);
                f32* yJ = SArena_PushArray<f32>(scratch, dCount);
                for (u32 k = 0; k < dCount; k++)
                {
                    const u32 idx = drawStart + k;
                    yK[k] = mapK(ind.KdjK[idx]);
                    yD[k] = mapK(ind.KdjD[idx]);
                    yJ[k] = mapK(ind.KdjJ[idx]);
                }

                const Color jCol = dark ? Color(0xFF6AD5) : Color(0xB52889);
                DrawSmoothSeriesLine(scratch, xs, yK, dCount, dark ? Endfield::Tokens::Yellow : Color(0x9E8600), 1.2f);
                DrawSmoothSeriesLine(scratch, xs, yD, dCount, Endfield::CyanInk(), 1.2f);
                DrawSmoothSeriesLine(scratch, xs, yJ, dCount, jCol, 1.15f);

                SChar hdr[96];
                SStr_Format(hdr, S("KDJ(9,3,3)   K %.1f   D %.1f   J %.1f"),
                    ind.KdjK[inspectIdx], ind.KdjD[inspectIdx], ind.KdjJ[inspectIdx]);
                Renderer::DrawString(FrameText(hdr), { pr.Left + 6, pr.Top + 1, pr.Right - 6, pr.Top + headerH + 1 },
                    Endfield::SteelText(), { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            }
            else if (pane.Kind == SubPaneKind::Atr)
            {
                f64 lo = ind.Atr14[visStart];
                f64 hi = ind.Atr14[visStart];
                for (u32 i = visStart; i < visEnd; i++)
                {
                    if (ind.Atr14[i] < lo) lo = ind.Atr14[i];
                    if (ind.Atr14[i] > hi) hi = ind.Atr14[i];
                }
                const f64 pad = MaxF(spec.TickSize, (hi - lo) * 0.15);
                paneMin = MaxF(0.0, lo - pad);
                paneMax = hi + pad;
                const f64 span = MaxF(1e-9, paneMax - paneMin);
                auto mapA = [&](f64 val) -> f32
                {
                    return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span));
                };

                f32* yAtr = SArena_PushArray<f32>(scratch, dCount);
                f32* tangents = SArena_PushArray<f32>(scratch, dCount);
                f32 minY = (f32)bodyBot;
                for (u32 k = 0; k < dCount; k++)
                {
                    yAtr[k] = mapA(ind.Atr14[drawStart + k]);
                    if (yAtr[k] < minY) minY = yAtr[k];
                }
                ComputeMonotoneTangents(scratch, xs, yAtr, dCount, tangents);

                const Color atrCol = Endfield::WarningInk();
                if (dCount >= 2)
                {
                    Renderer::PathBuilder pbArea(UI::GetArena(), dCount * 2 + 8);
                    AppendMonotoneCubicForward(pbArea, xs, yAtr, tangents, dCount, true);
                    pbArea.LineTo(xs[dCount - 1], (f32)bodyBot).LineTo(xs[0], (f32)bodyBot).Close();
                    const i32 topY = ClampI32((i32)floorf(minY) - 1, bodyTop, bodyBot);
                    DrawLayeredAreaFill(pbArea.View(), { pr.Left, topY, pr.Right, bodyBot }, atrCol, 0.22f, 0.02f, true, 8);

                    Renderer::PathBuilder pbLine(UI::GetArena(), dCount * 2 + 4);
                    AppendMonotoneCubicForward(pbLine, xs, yAtr, tangents, dCount, true);
                    Renderer::DrawPath(pbLine.View(), Renderer::PathStyle{}.Stroke(atrCol, 1.35f).Join(Renderer::PathStrokeJoin::Round));
                }

                SChar aStr[24], hdr[72];
                FormatPrice(aStr, 24, ind.Atr14[inspectIdx], spec.TickSize);
                SStr_Format(hdr, S("ATR(14)   %s"), aStr);
                Renderer::DrawString(FrameText(hdr), { pr.Left + 6, pr.Top + 1, pr.Right - 6, pr.Top + headerH + 1 },
                    atrCol, { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            }

            Renderer::PopClipRect();

            // Right-axis peak / reference label + hovered sub-pane value badge
            SChar hiLbl[24];
            if (pane.Kind == SubPaneKind::Vol)
                FormatCompactVolume(hiLbl, 24, paneMax);
            else if (pane.Kind == SubPaneKind::Rsi)
                SStr_Copy(hiLbl, 24, S("70 / 30"));
            else if (pane.Kind == SubPaneKind::Kdj)
                SStr_Copy(hiLbl, 24, S("80 / 20"));
            else
                FormatPrice(hiLbl, 24, paneMax, spec.TickSize);

            const i32 topLblY = pr.Top + 10;
            const i32 hy = (i32)roundf(hoverCrossY);
            if (!hoverInPane || abs(hy - topLblY) >= 14)
            {
                Renderer::DrawString(FrameText(hiLbl), { pr.Right + 6, topLblY - 7, boxRight - 4, topLblY + 7 },
                    Endfield::SteelText(), { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Hidden);
            }

            if (hoverInPane && hoverAlpha > 0.02f)
            {
                const f64 norm = ClampF64((f64)(hoverCrossY - (f32)bodyTop) / (f64)MaxI32(1, bodyH), 0.0, 1.0);
                const f64 hVal = paneMax - norm * (paneMax - paneMin);
                SChar hStr[24];
                if (pane.Kind == SubPaneKind::Vol)
                    FormatCompactVolume(hStr, 24, MaxF(0.0, hVal));
                else if (pane.Kind == SubPaneKind::Rsi || pane.Kind == SubPaneKind::Kdj)
                    SStr_Format(hStr, 24, S("%.1f"), hVal);
                else
                    FormatPrice(hStr, 24, hVal, spec.TickSize);

                const i32 badgeY = ClampI32(hy, pr.Top + 9, pr.Bottom - 9);
                const Rect32 bRect = { pr.Right + 2, badgeY - 8, boxRight - 3, badgeY + 8 };
                Renderer::PushOpacity(hoverAlpha);
                Renderer::FillRect(bRect, Endfield::Tokens::CounterBg);
                Renderer::DrawRect(bRect, Endfield::CyanInk(), 1);
                Renderer::DrawString(FrameText(hStr), bRect, Endfield::CyanInk(),
                    { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                Renderer::PopOpacity();
            }
        }

        void RenderCandlestickCanvasBg(UI::Element* el)
        {
            if (!g_renderEng || !g_renderVs) return;
            ViewState* vs = g_renderVs;
            const Rect32 box = el->Geometry.BorderRect;
            const i32 w = box.Right - box.Left;
            const i32 h = box.Bottom - box.Top;
            if (w < 80 || h < 80) return;

            ScratchScope scratch(UI::GetArena());

            const f32 dt = SampleFrameDt();
            const bool reduced = IsMotionReduced();
            bool needAnim = false;

            const bool dark = Endfield::IsDark();
            const Color bg = dark ? Color(0x131416) : Color(0xEDEDEA);
            const Color gridCol = dark ? Color(0x222429) : Color(0xD8D8D2);
            const Color axisTextCol = Endfield::SteelText();

            Renderer::FillRect(box, bg);
            Renderer::DrawRect(box, Endfield::RingColor(), 1);
            Endfield::DrawLCorner(box, Endfield::AccentInk(), 9, true);

            const u32 instIdx = g_renderEng->SelectedInstrument < g_renderEng->InstrumentCount ? g_renderEng->SelectedInstrument : 0;
            g_inlineHits.InstIdx = instIdx;
            g_inlineHits.Count = 0;

            const InstrumentSpec& spec = g_renderEng->Instruments[instIdx];
            const u32 totalBars = g_renderEng->CandleCounts[instIdx];
            if (totalBars < 2) return;

            const CandleBar* bars = g_renderEng->Candles[instIdx];
            const i32 axisRightW = 72;
            const i32 topInfoH = 24;
            const Rect32 fullPlot = { box.Left + 8, box.Top + topInfoH, box.Right - axisRightW, box.Bottom - 8 };
            const i32 plotW = fullPlot.Right - fullPlot.Left;
            const i32 fullPlotH = fullPlot.Bottom - fullPlot.Top;
            if (plotW < 40 || fullPlotH < 60) return;

            // Partition fullPlot vertically into Main Price Plot + Active Sub-Chart Panes
            SubPaneKind reqPanes[5] = {};
            u32 reqCount = 0;
            if (!vs->ChartMaximized)
            {
                if (vs->SubVol)  reqPanes[reqCount++] = SubPaneKind::Vol;
                if (vs->SubMacd) reqPanes[reqCount++] = SubPaneKind::Macd;
                if (vs->SubRsi)  reqPanes[reqCount++] = SubPaneKind::Rsi;
                if (vs->SubKdj)  reqPanes[reqCount++] = SubPaneKind::Kdj;
                if (vs->SubAtr)  reqPanes[reqCount++] = SubPaneKind::Atr;
            }

            i32 priceH = fullPlotH;
            SubPaneLayout subPanes[5] = {};
            u32 subCount = 0;
            if (reqCount > 0)
            {
                const i32 minMainH = fullPlotH >= 232 ? 180 : MaxI32(84, (fullPlotH * 58) / 100);
                const i32 maxSubTotal = MaxI32(0, fullPlotH - minMainH);
                const i32 fitCount = maxSubTotal >= 38 ? MinI32((i32)reqCount, maxSubTotal / 38) : 0;
                if (fitCount > 0)
                {
                    subCount = (u32)fitCount;
                    i32 desiredSubPct = 24;
                    if (subCount == 2) desiredSubPct = 34;
                    else if (subCount == 3) desiredSubPct = 40;
                    else if (subCount >= 4) desiredSubPct = 46;

                    const i32 totalSubH = ClampI32((fullPlotH * desiredSubPct) / 100, (i32)subCount * 38, maxSubTotal);
                    priceH = fullPlotH - totalSubH;

                    for (u32 s = 0; s < subCount; s++)
                    {
                        const i32 y0 = fullPlot.Top + priceH + (totalSubH * (i32)s) / (i32)subCount;
                        const i32 y1 = fullPlot.Top + priceH + (totalSubH * (i32)(s + 1u)) / (i32)subCount;
                        subPanes[s] = { reqPanes[s], { fullPlot.Left, y0, fullPlot.Right, y1 } };
                    }
                }
            }

            const Rect32 pricePlot = { fullPlot.Left, fullPlot.Top, fullPlot.Right, fullPlot.Top + priceH };
            vs->LastKnownPlotLeft = fullPlot.Left;
            vs->LastKnownPlotTop = fullPlot.Top;
            vs->LastKnownPlotWidth = plotW;
            vs->LastKnownPriceH = priceH;

            IndicatorBank ind = {};
            ComputeIndicators(scratch.Arena(), bars, totalBars, &ind);

            // Continuous fractional visible window [startF, endF]
            const f32 minVisF = MinZoomBarsForCount(totalBars);
            const f32 maxVisF = MaxZoomBarsForCount(totalBars);
            const f32 visF = ClampF32(vs->VisibleBarsF, minVisF, maxVisF);
            const f32 maxPanF = MaxF32(0.0f, (f32)totalBars - visF);
            const f32 panF = ClampF32(vs->PanBarsF, 0.0f, maxPanF);
            const f32 endF = (f32)totalBars - panF;
            const f32 startF = MaxF32(0.0f, endF - visF);
            const f32 stepX = (f32)plotW / MaxF32(1.0f, visF);

            const u32 visStart = (u32)ClampI32((i32)floorf(startF), 0, (i32)totalBars - 1);
            const u32 visEnd   = (u32)ClampI32((i32)ceilf(endF), (i32)visStart + 1, (i32)totalBars);
            const u32 drawStart = visStart > 0 ? (visStart - 1u) : 0u;
            const u32 drawEnd   = visEnd < totalBars ? (visEnd + 1u) : totalBars;

            // Compute target vertical scale & visible VWAP baseline
            f64 targetMinPx = bars[visStart].Low;
            f64 targetMaxPx = bars[visStart].High;
            f64 vwapPV = 0.0;
            f64 vwapV = 0.0;

            for (u32 i = visStart; i < visEnd; i++)
            {
                f64 lo = bars[i].Low;
                f64 hi = bars[i].High;
                if (vs->ActiveMode == ChartMode::HeikinAshi)
                {
                    lo = MinF(lo, ind.HaLow[i]);
                    hi = MaxF(hi, ind.HaHigh[i]);
                }
                if (vs->ShowBollinger)
                {
                    lo = MinF(lo, ind.BollLower[i]);
                    hi = MaxF(hi, ind.BollUpper[i]);
                }
                if (vs->ShowSar)
                {
                    lo = MinF(lo, ind.SarVal[i]);
                    hi = MaxF(hi, ind.SarVal[i]);
                }
                if (lo < targetMinPx) targetMinPx = lo;
                if (hi > targetMaxPx) targetMaxPx = hi;

                const f64 typ = (bars[i].High + bars[i].Low + bars[i].Close) / 3.0;
                vwapPV += typ * bars[i].Volume;
                vwapV += bars[i].Volume;
            }

            // Frame nearby active Draft lines smoothly without collapsing scale during partial keystrokes
            if (vs->Draft.Active)
            {
                const f64 rawSpan = MaxF(spec.TickSize * 10.0, targetMaxPx - targetMinPx);
                const f64 guardLo = targetMinPx - rawSpan * 0.65;
                const f64 guardHi = targetMaxPx + rawSpan * 0.65;
                auto includeNearby = [&](f64 px)
                {
                    if (px > 0.0 && px >= guardLo && px <= guardHi)
                    {
                        if (px < targetMinPx) targetMinPx = px;
                        if (px > targetMaxPx) targetMaxPx = px;
                    }
                };
                includeNearby(vs->Draft.Price);
                includeNearby(vs->Draft.TpPrice);
                includeNearby(vs->Draft.SlPrice);
            }

            const f64 baselinePx = vwapV > 1e-9 ? (vwapPV / vwapV) : bars[visStart].Open;
            const f64 padPx = MaxF(spec.TickSize * 4.0, (targetMaxPx - targetMinPx) * 0.09);
            targetMinPx -= padPx;
            targetMaxPx += padPx;
            const f64 targetSpan = MaxF(1e-12, targetMaxPx - targetMinPx);

            if (!vs->ScaleInitialized || reduced)
            {
                vs->AnimMinPx = targetMinPx;
                vs->AnimMaxPx = targetMaxPx;
                vs->AnimLastPx = spec.LastPrice;
                vs->ScaleInitialized = true;
            }
            else
            {
                const f64 scaleEps = MaxF(1e-13, targetSpan * 0.0012);
                DampF64(vs->AnimMinPx, targetMinPx, 18.0, dt, scaleEps, reduced, needAnim);
                DampF64(vs->AnimMaxPx, targetMaxPx, 18.0, dt, scaleEps, reduced, needAnim);
                DampF64(vs->AnimLastPx, spec.LastPrice, 20.0, dt, scaleEps, reduced, needAnim);
            }

            const f64 minPx = vs->AnimMinPx;
            const f64 maxPx = MaxF(minPx + 1e-12, vs->AnimMaxPx);
            const f64 spanPx = MaxF(1e-12, maxPx - minPx);

            auto priceToY = [&](f64 px) -> f32
            {
                const f64 norm = (px - minPx) / spanPx;
                return (f32)pricePlot.Top + (f32)priceH * (1.0f - (f32)norm);
            };

            // Pre-update subpixel crosshair, hover dot & floating card bounds
            const Point32 mouse = UI::GetMousePosition();
            const bool insidePlot = vs->ShowCrosshair
                && g_canvasMouseOver
                && PointInRect32(mouse, fullPlot);

            u32 inspectIdx = visEnd > 0 ? (visEnd - 1u) : (totalBars - 1u);
            if (insidePlot)
            {
                const f32 relFrac = ClampF32((f32)(mouse.X - fullPlot.Left) / (f32)plotW, 0.0f, 0.9999f);
                const i32 rawBar = (i32)floorf(startF + relFrac * visF);
                inspectIdx = (u32)ClampI32(rawBar, (i32)visStart, (i32)visEnd - 1);

                const f32 targetBarX = (f32)fullPlot.Left + (((f32)inspectIdx + 0.5f) - startF) * stepX;
                const f32 targetCrossY = (f32)mouse.Y;
                const f64 dotPrice = vs->ActiveMode == ChartMode::HeikinAshi ? ind.HaClose[inspectIdx] : bars[inspectIdx].Close;
                const f32 targetDotY = ClampF32(priceToY(dotPrice), (f32)pricePlot.Top + 2.0f, (f32)pricePlot.Bottom - 2.0f);

                if (!vs->HoverInitialized || vs->CrosshairAlpha <= 0.01f || reduced)
                {
                    vs->AnimCrossX = targetBarX;
                    vs->AnimCrossY = targetCrossY;
                    vs->AnimDotX = targetBarX;
                    vs->AnimDotY = targetDotY;
                    vs->HoverInitialized = true;
                }
                else
                {
                    DampF32(vs->AnimCrossX, targetBarX, 30.0f, dt, 0.12f, reduced, needAnim);
                    DampF32(vs->AnimCrossY, targetCrossY, 42.0f, dt, 0.12f, reduced, needAnim);
                    DampF32(vs->AnimDotX, targetBarX, 30.0f, dt, 0.12f, reduced, needAnim);
                    DampF32(vs->AnimDotY, targetDotY, 28.0f, dt, 0.12f, reduced, needAnim);
                }
            }

            const f32 targetAlpha = insidePlot ? 1.0f : 0.0f;
            if (reduced)
            {
                vs->CrosshairAlpha = targetAlpha;
            }
            else if (fabsf(targetAlpha - vs->CrosshairAlpha) > 0.004f)
            {
                const f32 step = dt * 8.0f;
                if (targetAlpha > vs->CrosshairAlpha)
                    vs->CrosshairAlpha = MinF32(1.0f, vs->CrosshairAlpha + step);
                else
                    vs->CrosshairAlpha = MaxF32(0.0f, vs->CrosshairAlpha - step);
                if (fabsf(targetAlpha - vs->CrosshairAlpha) <= 0.004f)
                    vs->CrosshairAlpha = targetAlpha;
                else
                    needAnim = true;
            }
            else
            {
                vs->CrosshairAlpha = targetAlpha;
            }

            const bool hoverVisible = (vs->CrosshairAlpha > 0.01f && vs->HoverInitialized);
            if (hoverVisible && !insidePlot)
            {
                const f32 relFrac = ClampF32((vs->AnimCrossX - (f32)fullPlot.Left) / (f32)plotW, 0.0f, 0.9999f);
                const i32 rawBar = (i32)floorf(startF + relFrac * visF);
                inspectIdx = (u32)ClampI32(rawBar, (i32)visStart, (i32)visEnd - 1);
            }

            const bool hasHoverPriceBadge = hoverVisible
                && vs->AnimCrossY >= (f32)pricePlot.Top && vs->AnimCrossY <= (f32)pricePlot.Bottom;
            const i32 hoverBadgeY = hasHoverPriceBadge ? (i32)roundf(vs->AnimCrossY) : -10000;

            const bool hasOverlayStrip = (vs->ShowEma || vs->ShowMa || vs->ShowBollinger || vs->ShowVwap || vs->ShowSar);
            const bool historyLoading = g_renderEng->CandleHistoryLoading[instIdx];
            const i32 topLeftReservedH = (hasOverlayStrip ? 16 : 0) + (historyLoading ? 18 : 0);

            const bool hasHoverCard = hoverVisible && (plotW >= 250 && priceH >= 128);
            Rect32 hoverCardRect = {};
            if (hasHoverCard)
            {
                const bool hasPatOnInspect = (ind.Patterns[inspectIdx] != CandlePattern::None);
                const i32 cardW = MinI32(238, plotW - 16);
                const i32 cardH = MinI32(hasPatOnInspect ? 108 : 90, priceH - 12);
                const bool placeLeft = (vs->AnimCrossX > (f32)pricePlot.Left + (f32)plotW * 0.52f);
                const i32 cardX = placeLeft ? (pricePlot.Left + 8) : (pricePlot.Right - cardW - 8);
                const i32 minTop = placeLeft ? (pricePlot.Top + 6 + topLeftReservedH) : (pricePlot.Top + 8);
                const i32 cardY = ClampI32(minTop, pricePlot.Top + 4, MaxI32(pricePlot.Top + 4, pricePlot.Bottom - cardH - 4));
                hoverCardRect = { cardX, cardY, cardX + cardW, cardY + cardH };
            }

            const f64 livePxForAxis = vs->AnimLastPx;
            const bool hasLiveAxisBadge = (livePxForAxis >= minPx && livePxForAxis <= maxPx);
            const i32 liveAxisBadgeY = hasLiveAxisBadge
                ? ClampI32((i32)roundf(priceToY(livePxForAxis)), pricePlot.Top + 9, pricePlot.Bottom - 9)
                : -10000;

            const bool hasDraftAxisBadge = vs->Draft.Active && (vs->Draft.Price >= minPx && vs->Draft.Price <= maxPx);
            const i32 draftAxisBadgeY = hasDraftAxisBadge
                ? ClampI32((i32)roundf(priceToY(vs->Draft.Price)), pricePlot.Top + 9, pricePlot.Bottom - 9)
                : -10000;

            // Orthogonal Endfield grid + right axis tabular price scale
            for (i32 g = 0; g <= 4; g++)
            {
                const i32 gy = pricePlot.Top + (priceH * g) / 4;
                Renderer::FillRect({ pricePlot.Left, gy, pricePlot.Right, gy + 1 }, gridCol);
                if (hasLiveAxisBadge && abs(gy - liveAxisBadgeY) < 16) continue;
                if (hasDraftAxisBadge && abs(gy - draftAxisBadgeY) < 16) continue;
                if (hasHoverPriceBadge && vs->CrosshairAlpha > 0.35f && abs(gy - hoverBadgeY) < 16) continue;

                const f64 lvlPx = maxPx - (spanPx * (f64)g) / 4.0;
                SChar pxLbl[32];
                FormatPrice(pxLbl, 32, lvlPx, spec.TickSize);
                Renderer::DrawString(FrameText(pxLbl),
                    { pricePlot.Right + 6, gy - 8, box.Right - 4, gy + 8 },
                    axisTextCol, { Endfield::MonoFontFamily(), 10 }, Renderer::TextAlign::MiddleLeft);
            }
            for (i32 gv = 1; gv <= 4; gv++)
            {
                const i32 gx = fullPlot.Left + (plotW * gv) / 5;
                Renderer::FillRect({ gx, fullPlot.Top, gx + 1, fullPlot.Bottom }, gridCol);
            }

            const Color bullCol = dark ? Endfield::Tokens::Green : Endfield::Tokens::GreenInkLight;
            const Color bearCol = dark ? Endfield::Tokens::Red   : Endfield::Tokens::RedInkLight;
            const bool subpixelHoriz = g_horizMoving;

            // =================================================================
            // MAIN PRICE PLOT
            // =================================================================
            Renderer::PushClipRect(pricePlot);

            const u32 dCount = drawEnd > drawStart ? (drawEnd - drawStart) : 0u;
            f32* dxs = dCount > 0 ? SArena_PushArray<f32>(scratch.Arena(), dCount) : nullptr;
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                dxs[k] = (f32)pricePlot.Left + (((f32)idx + 0.5f) - startF) * stepX;
            }

            // 1. Bollinger Bands (BOLL 20, 2) smooth cubic channel + 0.07f translucent fill
            if (vs->ShowBollinger && dCount >= 2)
            {
                f32* byUp  = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* byMid = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* byLo  = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* tUp   = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* tMid  = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* tLo   = SArena_PushArray<f32>(scratch.Arena(), dCount);

                for (u32 k = 0; k < dCount; k++)
                {
                    const u32 idx = drawStart + k;
                    byUp[k] = priceToY(ind.BollUpper[idx]);
                    byMid[k] = priceToY(ind.BollMid[idx]);
                    byLo[k] = priceToY(ind.BollLower[idx]);
                }
                ComputeMonotoneTangents(scratch.Arena(), dxs, byUp, dCount, tUp);
                ComputeMonotoneTangents(scratch.Arena(), dxs, byMid, dCount, tMid);
                ComputeMonotoneTangents(scratch.Arena(), dxs, byLo, dCount, tLo);

                Renderer::PathBuilder pbBand(UI::GetArena(), dCount * 4 + 8);
                AppendMonotoneCubicForward(pbBand, dxs, byUp, tUp, dCount, true);
                AppendMonotoneCubicReverse(pbBand, dxs, byLo, tLo, dCount);
                pbBand.Close();

                Renderer::PathBuilder pbUp(UI::GetArena(), dCount * 2 + 4);
                Renderer::PathBuilder pbMid(UI::GetArena(), dCount * 2 + 4);
                Renderer::PathBuilder pbLo(UI::GetArena(), dCount * 2 + 4);
                AppendMonotoneCubicForward(pbUp, dxs, byUp, tUp, dCount, true);
                AppendMonotoneCubicForward(pbMid, dxs, byMid, tMid, dCount, true);
                AppendMonotoneCubicForward(pbLo, dxs, byLo, tLo, dCount, true);

                const Color bollEdge = Endfield::CyanInk();
                Renderer::DrawPath(pbBand.View(), Renderer::PathStyle{}.Fill(bollEdge.WithOpacity(0.07f)));
                Renderer::DrawPath(pbUp.View(), Renderer::PathStyle{}.Stroke(bollEdge.WithOpacity(0.62f), 1.15f).Join(Renderer::PathStrokeJoin::Round));
                Renderer::DrawPath(pbLo.View(), Renderer::PathStyle{}.Stroke(bollEdge.WithOpacity(0.62f), 1.15f).Join(Renderer::PathStrokeJoin::Round));
                Renderer::DrawPath(pbMid.View(), Renderer::PathStyle{}.Stroke(Endfield::WarningInk().WithOpacity(0.55f), 1.05f).Join(Renderer::PathStrokeJoin::Round));
            }

            // 2. Main Price Series with smooth Mode Crossfade (6 ChartModes)
            const SeriesRenderCtx sctx = {
                .Scratch = scratch.Arena(),
                .Plot = pricePlot,
                .PriceH = priceH,
                .StartF = startF,
                .StepX = stepX,
                .MinPx = minPx,
                .SpanPx = spanPx,
                .DrawStart = drawStart,
                .DrawEnd = drawEnd,
                .Bars = bars,
                .HaOpen = ind.HaOpen,
                .HaHigh = ind.HaHigh,
                .HaLow = ind.HaLow,
                .HaClose = ind.HaClose,
                .BaselinePx = baselinePx,
                .BullCol = bullCol,
                .BearCol = bearCol,
                .BgCol = bg,
                .Dark = dark,
                .SubpixelGlide = subpixelHoriz,
                .UseChinese = vs->UseChinese,
                .TickSize = spec.TickSize,
            };

            if (vs->ModeBlendT < 1.0f && vs->PrevMode != vs->ActiveMode)
            {
                const f32 t = ClampF32(vs->ModeBlendT, 0.0f, 1.0f);
                const f32 inv = 1.0f - t;
                const f32 eased = 1.0f - inv * inv * inv;

                Renderer::PushOpacity(1.0f - eased);
                DrawPriceSeriesForMode(vs->PrevMode, sctx);
                Renderer::PopOpacity();

                Renderer::PushOpacity(eased);
                DrawPriceSeriesForMode(vs->ActiveMode, sctx);
                Renderer::PopOpacity();
            }
            else
            {
                DrawPriceSeriesForMode(vs->ActiveMode, sctx);
            }

            // 3. Classic Main Overlays: EMA(9/21/55), MA(20/60/120), Rolling VWAP, Parabolic SAR
            if (vs->ShowEma && dCount >= 2)
            {
                f32* ey9  = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* ey21 = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* ey55 = SArena_PushArray<f32>(scratch.Arena(), dCount);
                for (u32 k = 0; k < dCount; k++)
                {
                    const u32 idx = drawStart + k;
                    ey9[k]  = priceToY(ind.Ema9[idx]);
                    ey21[k] = priceToY(ind.Ema21[idx]);
                    ey55[k] = priceToY(ind.Ema55[idx]);
                }
                DrawSmoothSeriesLine(scratch.Arena(), dxs, ey55, dCount, Endfield::WarningInk().WithOpacity(0.86f), 1.25f);
                DrawSmoothSeriesLine(scratch.Arena(), dxs, ey21, dCount, Endfield::CyanInk(), 1.35f);
                DrawSmoothSeriesLine(scratch.Arena(), dxs, ey9,  dCount, dark ? Endfield::Tokens::Yellow : Color(0x9E8600), 1.45f);
            }

            if (vs->ShowMa && dCount >= 2)
            {
                f32* my20  = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* my60  = SArena_PushArray<f32>(scratch.Arena(), dCount);
                f32* my120 = SArena_PushArray<f32>(scratch.Arena(), dCount);
                for (u32 k = 0; k < dCount; k++)
                {
                    const u32 idx = drawStart + k;
                    my20[k]  = priceToY(ind.Ma20[idx]);
                    my60[k]  = priceToY(ind.Ma60[idx]);
                    my120[k] = priceToY(ind.Ma120[idx]);
                }
                DrawSmoothSeriesLine(scratch.Arena(), dxs, my120, dCount, dark ? Color(0xC57BFF) : Color(0x7B35B8), 1.30f);
                DrawSmoothSeriesLine(scratch.Arena(), dxs, my60,  dCount, dark ? Color(0x2EE6A8) : Color(0x0F8A60), 1.30f);
                DrawSmoothSeriesLine(scratch.Arena(), dxs, my20,  dCount, dark ? Color(0xF6C844) : Color(0x9A7400), 1.30f);
            }

            if (vs->ShowVwap && dCount >= 2)
            {
                f32* vy = SArena_PushArray<f32>(scratch.Arena(), dCount);
                for (u32 k = 0; k < dCount; k++)
                    vy[k] = priceToY(ind.Vwap[drawStart + k]);
                const Color vwapCol = dark ? Endfield::Tokens::TriMint : Color(0x008A5E);
                DrawSmoothSeriesLine(scratch.Arena(), dxs, vy, dCount, vwapCol.WithOpacity(0.90f), 1.45f);
            }

            if (vs->ShowSar && dCount >= 1)
            {
                const f32 dotR = ClampF32(stepX * 0.16f, 1.3f, 2.7f);
                for (u32 k = 0; k < dCount; k++)
                {
                    const u32 idx = drawStart + k;
                    const f32 sy = priceToY(ind.SarVal[idx]);
                    const Color sCol = ind.SarBull[idx] != 0 ? bullCol : bearCol;
                    Renderer::FillEllipse(dxs[k], sy, dotR, dotR, sCol.WithOpacity(0.88f));
                }
            }

            // 4. Non-overlapping Endfield Candlestick Pattern Micro-Markers (up to 6 visible)
            if (vs->ShowPatterns && visEnd > visStart)
            {
                const SChar* patFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                const u32 maxCands = visEnd - visStart;
                PatternMarker* candidates = SArena_PushArray<PatternMarker>(scratch.Arena(), maxCands);
                u32 candCount = 0;

                for (u32 i = visStart; i < visEnd; i++)
                {
                    const CandlePattern pat = ind.Patterns[i];
                    if (pat == CandlePattern::None) continue;

                    const f32 cx = (f32)pricePlot.Left + (((f32)i + 0.5f) - startF) * stepX;
                    const i32 icx = (i32)roundf(cx);
                    if (icx < pricePlot.Left + 14 || icx > pricePlot.Right - 14) continue;

                    const SString sTag = FrameText(PatternMicroTag(pat, vs->UseChinese));
                    const Size16 sz = Renderer::MeasureString(sTag, { patFont, 9, Renderer::FontStyle_Bold });
                    const i32 pillW = (i32)sz.Width + 12;
                    const i32 pillH = 15;

                    const f64 hiPx = vs->ActiveMode == ChartMode::HeikinAshi ? ind.HaHigh[i] : bars[i].High;
                    const f64 loPx = vs->ActiveMode == ChartMode::HeikinAshi ? ind.HaLow[i]  : bars[i].Low;
                    const i32 yHi = (i32)roundf(priceToY(hiPx));
                    const i32 yLo = (i32)roundf(priceToY(loPx));

                    const i32 sent = PatternSentiment(pat);
                    bool above = sent < 0 ? true : (sent > 0 ? false : ((yHi - pricePlot.Top) > (pricePlot.Bottom - yLo)));
                    const i32 minTopAllowed = pricePlot.Top + 2 + (icx < pricePlot.Left + 340 ? topLeftReservedH : 0);
                    if (above && yHi - (pillH + 7) < minTopAllowed) above = false;
                    else if (!above && yLo + (pillH + 7) > pricePlot.Bottom - 2) above = true;

                    const i32 pillLeft = ClampI32(icx - pillW / 2, pricePlot.Left + 3, MaxI32(pricePlot.Left + 3, pricePlot.Right - 3 - pillW));
                    const i32 pillTop = above
                        ? ClampI32(yHi - 6 - pillH, minTopAllowed, MaxI32(minTopAllowed, pricePlot.Bottom - pillH - 2))
                        : ClampI32(yLo + 6, minTopAllowed, MaxI32(minTopAllowed, pricePlot.Bottom - pillH - 2));
                    const i32 stem0 = above ? (pillTop + pillH) : MaxI32(pricePlot.Top + 2, yLo + 1);
                    const i32 stem1 = above ? MinI32(pricePlot.Bottom - 2, yHi - 1) : pillTop;

                    const i32 rangeScore = (i32)ClampF32((f32)(((hiPx - loPx) / spanPx) * 80.0), 0.0f, 35.0f);
                    candidates[candCount++] = {
                        .BarIndex = i,
                        .Kind = pat,
                        .CenterX = icx,
                        .PillRect = { pillLeft, pillTop, pillLeft + pillW, pillTop + pillH },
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
                    if (hasHoverCard)
                    {
                        const Rect32 padCard = { hoverCardRect.Left - 4, hoverCardRect.Top - 4, hoverCardRect.Right + 4, hoverCardRect.Bottom + 4 };
                        const bool pillHits = RectsIntersect(m.PillRect, padCard);
                        const bool stemHits = (m.StemY1 > m.StemY0)
                            && RectsIntersect({ m.CenterX - 1, m.StemY0, m.CenterX + 2, m.StemY1 }, padCard);
                        if (pillHits || stemHits)
                        {
                            markerAlpha = 1.0f - vs->CrosshairAlpha;
                            if (markerAlpha <= 0.03f) continue;
                        }
                    }

                    const i32 sent = PatternSentiment(m.Kind);
                    const Color spineCol = sent > 0 ? Endfield::Tokens::Green : (sent < 0 ? Endfield::Tokens::Red : Endfield::Tokens::Yellow);
                    const Color textCol  = sent > 0 ? Endfield::Tokens::Green : (sent < 0 ? Endfield::Tokens::RedTextDark : Endfield::Tokens::Yellow);

                    if (markerAlpha < 0.999f) Renderer::PushOpacity(markerAlpha);
                    if (m.StemY1 > m.StemY0)
                        Renderer::FillRect({ m.CenterX, m.StemY0, m.CenterX + 1, m.StemY1 }, spineCol.WithOpacity(0.85f));

                    Renderer::FillRect(m.PillRect, Endfield::Tokens::CounterBg);
                    Renderer::DrawRect(m.PillRect, spineCol.WithOpacity(0.70f), 1);
                    Renderer::FillRect({ m.PillRect.Left, m.PillRect.Top, m.PillRect.Left + 2, m.PillRect.Bottom }, spineCol);

                    const Rect32 txtRect = { m.PillRect.Left + 3, m.PillRect.Top, m.PillRect.Right - 1, m.PillRect.Bottom };
                    Renderer::DrawString(FrameText(PatternMicroTag(m.Kind, vs->UseChinese)), txtRect, textCol,
                        { patFont, 9, Renderer::FontStyle_Bold }, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                    if (markerAlpha < 0.999f) Renderer::PopOpacity();
                }
            }

            // 5. Active Simulated Positions (Entry + Draggable TP / SL) & Resting Open Limit Orders (Draggable + [x] Cancel)
            const PaperLedger& ledger = ActiveLedger(g_renderEng);
            const SChar* refFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
            if (vs->ShowPositionLines)
            {
                for (u32 i = 0; i < ledger.PositionCount; i++)
                {
                    const PaperPosition& p = ledger.Positions[i];
                    if (SStr_Compare(p.InstId, spec.InstId) != 0) continue;

                    // Position Entry
                    if (p.AvgEntry >= minPx && p.AvgEntry <= maxPx)
                    {
                        const i32 ly = (i32)roundf(priceToY(p.AvgEntry));
                        Renderer::FillRect({ pricePlot.Left, ly, pricePlot.Right, ly + 1 }, Endfield::Tokens::Yellow.WithOpacity(0.82f));
                        SChar pStr[24], qStr[24], badge[72];
                        FormatPrice(pStr, 24, p.AvgEntry, spec.TickSize);
                        FormatQty(qStr, 24, p.Quantity);
                        const SChar* dirTag = vs->UseChinese
                            ? (p.Type == InstType::Spot ? S("现货持仓") : (p.Side == PosSide::Long ? S("模拟多单") : S("模拟空单")))
                            : (p.Type == InstType::Spot ? S("SIM SPOT") : (p.Side == PosSide::Long ? S("SIM LONG") : S("SIM SHORT")));
                        SStr_Format(badge, S(" %s %s @ %s "), dirTag, qStr, pStr);
                        DrawInteractiveLineTag(pricePlot, ly, Endfield::Tokens::Yellow, badge, refFont, false, InlineBtnAction::None, 0);
                    }

                    // Draggable Position TP
                    if (p.TpPrice > 0.0)
                    {
                        const bool draggingTp = (g_lineDrag.Kind == LineDragKind::PositionTp && g_lineDrag.TargetId == p.Id);
                        const f64 effTp = draggingTp ? g_lineDrag.PreviewPx : p.TpPrice;
                        if (effTp >= minPx && effTp <= maxPx)
                        {
                            const i32 ly = (i32)roundf(priceToY(effTp));
                            const Color tpCol = Color(0x2EEA8B);
                            DrawDashedHorizRule(pricePlot.Left, pricePlot.Right, ly, tpCol.WithOpacity(0.88f), 7, 3);
                            const bool isLong = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                            const f64 estPnl = (isLong ? (effTp - p.AvgEntry) : (p.AvgEntry - effTp)) * p.Quantity;
                            SChar pStr[24], pnlStr[24], badge[84];
                            FormatPrice(pStr, 24, effTp, spec.TickSize);
                            FormatSignedUsdt(pnlStr, 24, estPnl);
                            if (vs->UseChinese)
                                SStr_Format(badge, S(" ⇅ 止盈 TP %s (%sU) "), pStr, pnlStr);
                            else
                                SStr_Format(badge, S(" ⇅ TP %s (%sU) "), pStr, pnlStr);
                            DrawInteractiveLineTag(pricePlot, ly, tpCol, badge, refFont, draggingTp, InlineBtnAction::None, 0);
                        }
                    }

                    // Draggable Position SL
                    if (p.SlPrice > 0.0)
                    {
                        const bool draggingSl = (g_lineDrag.Kind == LineDragKind::PositionSl && g_lineDrag.TargetId == p.Id);
                        const f64 effSl = draggingSl ? g_lineDrag.PreviewPx : p.SlPrice;
                        if (effSl >= minPx && effSl <= maxPx)
                        {
                            const i32 ly = (i32)roundf(priceToY(effSl));
                            const Color slCol = Color(0xFF4D4F);
                            DrawDashedHorizRule(pricePlot.Left, pricePlot.Right, ly, slCol.WithOpacity(0.88f), 7, 3);
                            const bool isLong = (p.Type == InstType::Spot || p.Side == PosSide::Long);
                            const f64 estPnl = (isLong ? (effSl - p.AvgEntry) : (p.AvgEntry - effSl)) * p.Quantity;
                            SChar pStr[24], pnlStr[24], badge[84];
                            FormatPrice(pStr, 24, effSl, spec.TickSize);
                            FormatSignedUsdt(pnlStr, 24, estPnl);
                            if (vs->UseChinese)
                                SStr_Format(badge, S(" ⇅ 止损 SL %s (%sU) "), pStr, pnlStr);
                            else
                                SStr_Format(badge, S(" ⇅ SL %s (%sU) "), pStr, pnlStr);
                            DrawInteractiveLineTag(pricePlot, ly, slCol, badge, refFont, draggingSl, InlineBtnAction::None, 0);
                        }
                    }
                }

                // Resting Open Limit Orders (Draggable price amendment + inline [x] cancel)
                for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                {
                    const PaperOrder& o = ledger.OpenOrders[i];
                    if (o.Status != OrderStatus::Open || o.OrdType != OrderType::Limit) continue;
                    if (SStr_Compare(o.InstId, spec.InstId) != 0) continue;

                    const bool draggingOrd = (g_lineDrag.Kind == LineDragKind::OpenOrderLimit && g_lineDrag.TargetId == o.OrderId);
                    const f64 effPx = draggingOrd ? g_lineDrag.PreviewPx : o.Price;
                    if (effPx < minPx || effPx > maxPx) continue;

                    const i32 ly = (i32)roundf(priceToY(effPx));
                    const Color ordCol = (o.Side == OrderSide::Buy) ? Color(0x2EEA8B) : Color(0xFF6B6E);
                    DrawDashedHorizRule(pricePlot.Left, pricePlot.Right, ly, ordCol.WithOpacity(0.90f), 8, 4);

                    SChar qStr[24], pStr[24], badge[88];
                    FormatQty(qStr, 24, o.Quantity);
                    FormatPrice(pStr, 24, effPx, spec.TickSize);
                    if (vs->UseChinese)
                    {
                        SStr_Format(badge, S(" ⇅ 限价%s %s @ %s "),
                            o.Side == OrderSide::Buy ? S("买入") : S("卖出"), qStr, pStr);
                    }
                    else
                    {
                        SStr_Format(badge, S(" ⇅ LMT %s %s @ %s "),
                            o.Side == OrderSide::Buy ? S("BUY") : S("SELL"), qStr, pStr);
                    }
                    DrawInteractiveLineTag(pricePlot, ly, ordCol, badge, refFont, draggingOrd,
                        InlineBtnAction::CancelOpenOrder, o.OrderId);
                }
            }

            // 6. Chart-Direct Draft Order Entry + TP / SL Draggable Lines
            if (vs->Draft.Active)
            {
                const f64 entryPx = (vs->Draft.Type == OrderType::Market) ? spec.LastPrice : vs->Draft.Price;
                const bool isBuy = (vs->Draft.Side == OrderSide::Buy);

                // Draft TP Line (#2EEA8B)
                if (vs->Draft.TpPrice > 0.0 && vs->Draft.TpPrice >= minPx && vs->Draft.TpPrice <= maxPx)
                {
                    const i32 tpY = (i32)roundf(priceToY(vs->Draft.TpPrice));
                    const Color tpCol = Color(0x2EEA8B);
                    DrawDashedHorizRule(pricePlot.Left, pricePlot.Right, tpY, tpCol, 6, 3);

                    const f64 tpPnl = (isBuy ? (vs->Draft.TpPrice - entryPx) : (entryPx - vs->Draft.TpPrice)) * vs->Draft.Quantity;
                    SChar tpPxS[24], pnlS[24], tpLbl[104];
                    FormatPrice(tpPxS, 24, vs->Draft.TpPrice, spec.TickSize);
                    FormatSignedUsdt(pnlS, 24, tpPnl);

                    const f64 riskDist = vs->Draft.SlPrice > 0.0 ? fabs(entryPx - vs->Draft.SlPrice) : 0.0;
                    const f64 rewDist = fabs(vs->Draft.TpPrice - entryPx);
                    if (riskDist > 1e-9)
                    {
                        const f64 rr = rewDist / riskDist;
                        if (vs->UseChinese)
                            SStr_Format(tpLbl, S(" ⇅ 止盈 TP %s | %s USDT | R:R %.2f "), tpPxS, pnlS, rr);
                        else
                            SStr_Format(tpLbl, S(" ⇅ TP %s | %s USDT | R:R %.2f "), tpPxS, pnlS, rr);
                    }
                    else
                    {
                        if (vs->UseChinese)
                            SStr_Format(tpLbl, S(" ⇅ 止盈 TP %s | %s USDT "), tpPxS, pnlS);
                        else
                            SStr_Format(tpLbl, S(" ⇅ TP %s | %s USDT "), tpPxS, pnlS);
                    }
                    DrawInteractiveLineTag(pricePlot, tpY, tpCol, tpLbl, refFont,
                        g_lineDrag.Kind == LineDragKind::DraftTp, InlineBtnAction::ClearDraftTp, 0);
                }

                // Draft SL Line (#FF4D4F)
                if (vs->Draft.SlPrice > 0.0 && vs->Draft.SlPrice >= minPx && vs->Draft.SlPrice <= maxPx)
                {
                    const i32 slY = (i32)roundf(priceToY(vs->Draft.SlPrice));
                    const Color slCol = Color(0xFF4D4F);
                    DrawDashedHorizRule(pricePlot.Left, pricePlot.Right, slY, slCol, 6, 3);

                    const f64 slPnl = (isBuy ? (vs->Draft.SlPrice - entryPx) : (entryPx - vs->Draft.SlPrice)) * vs->Draft.Quantity;
                    SChar slPxS[24], pnlS[24], slLbl[96];
                    FormatPrice(slPxS, 24, vs->Draft.SlPrice, spec.TickSize);
                    FormatSignedUsdt(pnlS, 24, slPnl);
                    if (vs->UseChinese)
                        SStr_Format(slLbl, S(" ⇅ 止损 SL %s | %s USDT "), slPxS, pnlS);
                    else
                        SStr_Format(slLbl, S(" ⇅ SL %s | %s USDT "), slPxS, pnlS);
                    DrawInteractiveLineTag(pricePlot, slY, slCol, slLbl, refFont,
                        g_lineDrag.Kind == LineDragKind::DraftSl, InlineBtnAction::ClearDraftSl, 0);
                }

                // Draft Entry Line (#FFFA00 / side-tinted)
                if (entryPx >= minPx && entryPx <= maxPx)
                {
                    const i32 dY = (i32)roundf(priceToY(entryPx));
                    const Color draftCol = Endfield::Tokens::Yellow;
                    DrawDashedHorizRule(pricePlot.Left, pricePlot.Right, dY, draftCol, 8, 3);

                    SChar dPxS[24], dQtyS[24], dLbl[104];
                    FormatPrice(dPxS, 24, entryPx, spec.TickSize);
                    FormatQty(dQtyS, 24, vs->Draft.Quantity);
                    const bool isSwap = (spec.Type == InstType::Swap);
                    const bool isLimit = (vs->Draft.Type == OrderType::Limit);
                    if (vs->UseChinese)
                    {
                        const SChar* ordVerb = isSwap
                            ? (isBuy ? (isLimit ? S("限价做多") : S("市价做多")) : (isLimit ? S("限价做空") : S("市价做空")))
                            : (isBuy ? (isLimit ? S("限价买入") : S("市价买入")) : (isLimit ? S("限价卖出") : S("市价卖出")));
                        SStr_Format(dLbl, S(" ⇅ %s %s @ %s "), ordVerb, dQtyS, dPxS);
                    }
                    else
                    {
                        const SChar* ordVerb = isSwap
                            ? (isBuy ? (isLimit ? S("LMT LONG") : S("MKT LONG")) : (isLimit ? S("LMT SHORT") : S("MKT SHORT")))
                            : (isBuy ? (isLimit ? S("LMT BUY") : S("MKT BUY")) : (isLimit ? S("LMT SELL") : S("MKT SELL")));
                        SStr_Format(dLbl, S(" ⇅ %s %s @ %s "), ordVerb, dQtyS, dPxS);
                    }
                    DrawInteractiveLineTag(pricePlot, dY, draftCol, dLbl, refFont,
                        g_lineDrag.Kind == LineDragKind::DraftEntry, InlineBtnAction::DismissDraft, 0,
                        vs->Draft.TpPrice <= 0.0, vs->Draft.SlPrice <= 0.0);
                }
            }

            // 7. Smoothly Gliding Live Last Price Line
            if (livePxForAxis >= minPx && livePxForAxis <= maxPx)
            {
                const i32 lastY = (i32)roundf(priceToY(livePxForAxis));
                const Color liveLineCol = dark ? Endfield::Tokens::Yellow.WithOpacity(0.55f) : Color(0x87, 0x78, 0x0A, 150);
                DrawDashedHorizRule(pricePlot.Left, pricePlot.Right, lastY, liveLineCol, 5, 3);
            }

            // 8. Top-Left Active-Overlay Value Readout Strip + History Loading Pill (never overlaps floating hover card)
            i32 topLeftCursorY = pricePlot.Top + 4;
            if (historyLoading)
            {
                const SChar* loadTxt = vs->UseChinese ? S(" ◄ 加载历史K线... ") : S(" ◄ LOADING HISTORY... ");
                const SChar* lFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                const SString sLoad = FrameText(loadTxt);
                const Renderer::FontSpec loadFontSpec = { lFont, 9, Renderer::FontStyle_Bold };
                const Size16 lsz = Renderer::MeasureString(sLoad, loadFontSpec);
                const Rect32 lRect = { pricePlot.Left + 6, topLeftCursorY, pricePlot.Left + 12 + (i32)lsz.Width, topLeftCursorY + 15 };
                Renderer::FillRect(lRect, Endfield::Tokens::CounterBg);
                Renderer::DrawRect(lRect, Endfield::CyanInk(), 1);
                Renderer::FillRect({ lRect.Left, lRect.Top, lRect.Left + 2, lRect.Bottom }, Endfield::CyanInk());
                Renderer::DrawString(sLoad, lRect, Endfield::CyanInk(), loadFontSpec,
                    Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                topLeftCursorY += 18;
            }

            if (hasOverlayStrip)
            {
                SChar ovLine[280] = {};
                auto appendPart = [&](const SChar* seg)
                {
                    if (ovLine[0] != 0) SStr_Append(ovLine, S("   "));
                    SStr_Append(ovLine, seg);
                };

                if (vs->ShowEma)
                {
                    SChar a[20], b[20], c[20], seg[88];
                    FormatPrice(a, 20, ind.Ema9[inspectIdx], spec.TickSize);
                    FormatPrice(b, 20, ind.Ema21[inspectIdx], spec.TickSize);
                    FormatPrice(c, 20, ind.Ema55[inspectIdx], spec.TickSize);
                    SStr_Format(seg, S("EMA(9/21/55) %s / %s / %s"), a, b, c);
                    appendPart(seg);
                }
                if (vs->ShowMa)
                {
                    SChar a[20], b[20], c[20], seg[88];
                    FormatPrice(a, 20, ind.Ma20[inspectIdx], spec.TickSize);
                    FormatPrice(b, 20, ind.Ma60[inspectIdx], spec.TickSize);
                    FormatPrice(c, 20, ind.Ma120[inspectIdx], spec.TickSize);
                    SStr_Format(seg, S("MA(20/60/120) %s / %s / %s"), a, b, c);
                    appendPart(seg);
                }
                if (vs->ShowBollinger)
                {
                    SChar m[20], u[20], l[20], seg[88];
                    FormatPrice(m, 20, ind.BollMid[inspectIdx], spec.TickSize);
                    FormatPrice(u, 20, ind.BollUpper[inspectIdx], spec.TickSize);
                    FormatPrice(l, 20, ind.BollLower[inspectIdx], spec.TickSize);
                    SStr_Format(seg, S("BOLL %s [%s..%s]"), m, l, u);
                    appendPart(seg);
                }
                if (vs->ShowVwap)
                {
                    SChar v[20], seg[44];
                    FormatPrice(v, 20, ind.Vwap[inspectIdx], spec.TickSize);
                    SStr_Format(seg, S("VWAP %s"), v);
                    appendPart(seg);
                }
                if (vs->ShowSar)
                {
                    SChar s[20], seg[44];
                    FormatPrice(s, 20, ind.SarVal[inspectIdx], spec.TickSize);
                    SStr_Format(seg, S("SAR %s"), s);
                    appendPart(seg);
                }

                const i32 maxRight = (hasHoverCard && hoverCardRect.Left > pricePlot.Left + 100)
                    ? (hoverCardRect.Left - 8)
                    : (pricePlot.Right - 8);
                if (maxRight > pricePlot.Left + 40)
                {
                    Renderer::DrawString(FrameText(ovLine),
                        { pricePlot.Left + 6, topLeftCursorY, maxRight, topLeftCursorY + 14 },
                        Endfield::SecondaryText(), { Endfield::MonoFontFamily(), 9 },
                        Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                }
            }

            Renderer::PopClipRect();

            // =================================================================
            // SYNCHRONIZED MULTI-PANE SUB-CHARTS (VOL / MACD / RSI / KDJ / ATR)
            // =================================================================
            for (u32 s = 0; s < subCount; s++)
            {
                const bool hoverInSub = hoverVisible
                    && vs->AnimCrossY >= (f32)subPanes[s].Bounds.Top
                    && vs->AnimCrossY < (f32)subPanes[s].Bounds.Bottom;
                RenderSubChartPane(scratch.Arena(), subPanes[s], bars, ind, spec,
                    visStart, visEnd, drawStart, drawEnd, inspectIdx, startF, stepX,
                    subpixelHoriz, dark, vs->UseChinese, bullCol, bearCol, gridCol,
                    box.Right, hoverInSub, vs->AnimCrossY, vs->CrosshairAlpha);
            }

            // =================================================================
            // RIGHT-AXIS PRICE PILLS (Live Price + Draft Entry/TP/SL)
            // =================================================================
            if (hasLiveAxisBadge)
            {
                f32 liveBadgeAlpha = 1.0f;
                if (hasHoverPriceBadge && abs(hoverBadgeY - liveAxisBadgeY) < 20)
                    liveBadgeAlpha = 1.0f - vs->CrosshairAlpha;
                if (hasDraftAxisBadge && abs(draftAxisBadgeY - liveAxisBadgeY) < 18)
                    liveBadgeAlpha = MinF32(liveBadgeAlpha, 0.25f);

                if (liveBadgeAlpha > 0.03f)
                {
                    if (liveBadgeAlpha < 0.999f) Renderer::PushOpacity(liveBadgeAlpha);
                    const Rect32 tagR = { pricePlot.Right + 2, liveAxisBadgeY - 9, box.Right - 3, liveAxisBadgeY + 9 };
                    Renderer::FillRect(tagR, Endfield::Tokens::Yellow);
                    SChar lastTxt[32];
                    FormatPrice(lastTxt, 32, spec.LastPrice, spec.TickSize);
                    Renderer::DrawString(FrameText(lastTxt), tagR, Endfield::Tokens::NearBlack,
                        { Endfield::MonoFontFamily(), 10, Renderer::FontStyle_Bold }, Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                    if (liveBadgeAlpha < 0.999f) Renderer::PopOpacity();
                }
            }

            if (vs->Draft.Active)
            {
                auto drawDraftAxisPill = [&](f64 px, Color bgCol, Color fgCol)
                {
                    if (px <= 0.0 || px < minPx || px > maxPx) return;
                    const i32 py = ClampI32((i32)roundf(priceToY(px)), pricePlot.Top + 9, pricePlot.Bottom - 9);
                    if (hasHoverPriceBadge && vs->CrosshairAlpha > 0.6f && abs(hoverBadgeY - py) < 18) return;
                    const Rect32 pR = { pricePlot.Right + 2, py - 8, box.Right - 3, py + 8 };
                    Renderer::FillRect(pR, bgCol);
                    SChar pTxt[32];
                    FormatPrice(pTxt, 32, px, spec.TickSize);
                    Renderer::DrawString(FrameText(pTxt), pR, fgCol, { Endfield::MonoFontFamily(), 9, Renderer::FontStyle_Bold },
                        Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                };

                drawDraftAxisPill(vs->Draft.TpPrice, Color(0x2EEA8B), Endfield::Tokens::NearBlack);
                drawDraftAxisPill(vs->Draft.SlPrice, Color(0xFF4D4F), Color(0xFFFFFF));
                drawDraftAxisPill(vs->Draft.Type == OrderType::Market ? spec.LastPrice : vs->Draft.Price,
                    Endfield::Tokens::CounterBg, Endfield::Tokens::Yellow);
                if (hasDraftAxisBadge && !(hasHoverPriceBadge && vs->CrosshairAlpha > 0.6f && abs(hoverBadgeY - draftAxisBadgeY) < 18))
                {
                    Renderer::DrawRect({ pricePlot.Right + 2, draftAxisBadgeY - 8, box.Right - 3, draftAxisBadgeY + 8 },
                        Endfield::Tokens::Yellow, 1);
                }
            }

            // =================================================================
            // SYNCHRONIZED SUBPIXEL CROSSHAIR + HOVER DOT + FLOATING READOUT
            // =================================================================
            if (hoverVisible)
            {
                const f32 alpha = vs->CrosshairAlpha;
                const Color chCol = dark ? Color(255, 255, 255, (u8)(84.0f * alpha)) : Color(15, 15, 15, (u8)(84.0f * alpha));

                Renderer::PushClipRect(fullPlot);
                {
                    Renderer::PathBuilder chPath(UI::GetArena(), 4);
                    chPath.MoveTo(vs->AnimCrossX, (f32)fullPlot.Top).LineTo(vs->AnimCrossX, (f32)fullPlot.Bottom);
                    if (vs->AnimCrossY >= (f32)fullPlot.Top && vs->AnimCrossY <= (f32)fullPlot.Bottom)
                        chPath.MoveTo((f32)fullPlot.Left, vs->AnimCrossY).LineTo((f32)fullPlot.Right, vs->AnimCrossY);
                    Renderer::DrawPath(chPath.View(), Renderer::PathStyle{}.Stroke(chCol, 1.0f));
                }
                Renderer::PopClipRect();

                Renderer::PushClipRect(pricePlot);
                {
                    bool dotBull = bars[inspectIdx].Close >= bars[inspectIdx].Open;
                    if (vs->ActiveMode == ChartMode::Baseline)
                        dotBull = bars[inspectIdx].Close >= baselinePx;
                    else if (vs->ActiveMode == ChartMode::HeikinAshi)
                        dotBull = ind.HaClose[inspectIdx] >= ind.HaOpen[inspectIdx];

                    const Color dotCol = (vs->ActiveMode == ChartMode::SmoothArea)
                        ? (dark ? Endfield::Tokens::Yellow : Color(0x9E8600))
                        : (dotBull ? bullCol : bearCol);

                    Renderer::FillEllipse(vs->AnimDotX, vs->AnimDotY, 6.5f, 6.5f, dotCol.WithOpacity(0.22f * alpha));
                    Renderer::FillEllipse(vs->AnimDotX, vs->AnimDotY, 3.6f, 3.6f, (dark ? Endfield::Tokens::NearBlack : Color(0xFFFFFF)).WithOpacity(alpha));
                    Renderer::DrawEllipse(vs->AnimDotX, vs->AnimDotY, 3.8f, 3.8f, dotCol.WithOpacity(alpha), 1.6f);
                    Renderer::FillEllipse(vs->AnimDotX, vs->AnimDotY, 1.5f, 1.5f, dotCol.WithOpacity(alpha));
                }
                Renderer::PopClipRect();

                if (hasHoverPriceBadge)
                {
                    const i32 hy = hoverBadgeY;
                    const f64 hoverPx = maxPx - (((f64)(vs->AnimCrossY - (f32)pricePlot.Top)) / (f64)priceH) * spanPx;
                    SChar hTxt[32];
                    FormatPrice(hTxt, 32, hoverPx, spec.TickSize);
                    const Rect32 hRect = { pricePlot.Right + 2, hy - 9, box.Right - 3, hy + 9 };
                    Renderer::PushOpacity(alpha);
                    Renderer::FillRect(hRect, Endfield::Tokens::CounterBg);
                    Renderer::DrawRect(hRect, Endfield::Tokens::Yellow, 1);
                    Renderer::DrawString(FrameText(hTxt), hRect, Endfield::Tokens::Yellow,
                        { Endfield::MonoFontFamily(), 10 }, Renderer::TextAlign::Center);
                    Renderer::PopOpacity();
                }

                if (hasHoverCard)
                {
                    const CandleBar& hb = bars[inspectIdx];
                    const CandlePattern hPat = ind.Patterns[inspectIdx];
                    const bool hasPat = (hPat != CandlePattern::None);
                    const Rect32 cardR = hoverCardRect;

                    Renderer::PushOpacity(alpha * 0.95f);
                    const Color cTop = dark ? Color(0x1E2023) : Color(0xF6F6F2);
                    const Color cBot = dark ? Color(0x16171A) : Color(0xEAEAE4);
                    const Color cBorder = dark ? Color(0x3B3E44) : Color(0xC2C3BD);
                    Endfield::DrawChamferPlate(cardR, cTop, cBot, cBorder, 8.0f, true);

                    const bool hBull = hb.Close >= hb.Open;
                    const Color dirCol = hBull ? bullCol : bearCol;
                    Renderer::FillRect({ cardR.Left, cardR.Top + 1, cardR.Left + 3, cardR.Bottom - 1 }, dirCol);

                    const SChar* hudFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
                    const f64 chgPct = hb.Open > 1e-12 ? ((hb.Close - hb.Open) / hb.Open) * 100.0 : 0.0;

                    SChar tsStr[24], chgStr[24], oS[24], hS[24], lS[24], cS[24], vS[24];
                    SChar e9S[24], e21S[24], bUpS[24], bLoS[24];
                    FormatTimestampShort(tsStr, 24, hb.TimestampMs);
                    SStr_Format(chgStr, S("%s%.2f%%"), chgPct >= 0.0 ? S("+") : S(""), chgPct);
                    FormatPrice(oS, 24, hb.Open, spec.TickSize);
                    FormatPrice(hS, 24, hb.High, spec.TickSize);
                    FormatPrice(lS, 24, hb.Low, spec.TickSize);
                    FormatPrice(cS, 24, hb.Close, spec.TickSize);
                    FormatCompactVolume(vS, 24, hb.Volume);
                    FormatPrice(e9S, 24, ind.Ema9[inspectIdx], spec.TickSize);
                    FormatPrice(e21S, 24, ind.Ema21[inspectIdx], spec.TickSize);
                    FormatPrice(bUpS, 24, ind.BollUpper[inspectIdx], spec.TickSize);
                    FormatPrice(bLoS, 24, ind.BollLower[inspectIdx], spec.TickSize);

                    Renderer::DrawString(FrameText(tsStr),
                        { cardR.Left + 8, cardR.Top + 4, cardR.Right - 64, cardR.Top + 18 },
                        Endfield::SteelText(), { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::MiddleLeft);
                    Renderer::DrawString(FrameText(chgStr),
                        { cardR.Right - 72, cardR.Top + 4, cardR.Right - 8, cardR.Top + 18 },
                        dirCol, { Endfield::MonoFontFamily(), 10, Renderer::FontStyle_Bold }, Renderer::TextAlign::MiddleRight,
                        Renderer::TextOverflow::Hidden);

                    SChar rowOh[80], rowLc[80], rowVr[80], rowEm[88], rowBl[88];
                    if (vs->UseChinese)
                    {
                        SStr_Format(rowOh, S("开 %s   高 %s"), oS, hS);
                        SStr_Format(rowLc, S("低 %s   收 %s"), lS, cS);
                        SStr_Format(rowVr, S("成交量 %s   RSI14 %.1f"), vS, ind.Rsi14[inspectIdx]);
                        SStr_Format(rowBl, S("布林 %s .. %s"), bLoS, bUpS);
                    }
                    else
                    {
                        SStr_Format(rowOh, S("O %s   H %s"), oS, hS);
                        SStr_Format(rowLc, S("L %s   C %s"), lS, cS);
                        SStr_Format(rowVr, S("VOL %s   RSI14 %.1f"), vS, ind.Rsi14[inspectIdx]);
                        SStr_Format(rowBl, S("BOLL %s .. %s"), bLoS, bUpS);
                    }
                    SStr_Format(rowEm, S("EMA9 %s  /  21 %s"), e9S, e21S);

                    Renderer::DrawString(FrameText(rowOh), { cardR.Left + 8, cardR.Top + 19, cardR.Right - 6, cardR.Top + 33 },
                        Endfield::BodyText(), { hudFont, 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                    Renderer::DrawString(FrameText(rowLc), { cardR.Left + 8, cardR.Top + 33, cardR.Right - 6, cardR.Top + 47 },
                        dirCol, { hudFont, 9, Renderer::FontStyle_Bold }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                    Renderer::DrawString(FrameText(rowVr), { cardR.Left + 8, cardR.Top + 47, cardR.Right - 6, cardR.Top + 61 },
                        Endfield::SteelText(), { hudFont, 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                    Renderer::DrawString(FrameText(rowEm), { cardR.Left + 8, cardR.Top + 61, cardR.Right - 6, cardR.Top + 74 },
                        Endfield::AccentInk(), { Endfield::MonoFontFamily(), 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
                    Renderer::DrawString(FrameText(rowBl), { cardR.Left + 8, cardR.Top + 74, cardR.Right - 6, cardR.Top + 88 },
                        Endfield::CyanInk(), { hudFont, 9 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);

                    if (hasPat && (cardR.Bottom - cardR.Top) >= 104)
                    {
                        const i32 pSent = PatternSentiment(hPat);
                        const Color pCol = pSent > 0 ? Endfield::Tokens::Green : (pSent < 0 ? Endfield::Tokens::RedTextDark : Endfield::Tokens::Yellow);
                        const Rect32 patBox = { cardR.Left + 7, cardR.Top + 89, cardR.Right - 7, cardR.Bottom - 4 };
                        Renderer::FillRect(patBox, Endfield::Tokens::CounterBg);
                        Renderer::DrawRect(patBox, pCol.WithOpacity(0.65f), 1);
                        SChar patLine[64];
                        if (vs->UseChinese)
                            SStr_Format(patLine, S("形态 // %s"), PatternFullName(hPat, vs->UseChinese));
                        else
                            SStr_Format(patLine, S("PATTERN // %s"), PatternFullName(hPat, vs->UseChinese));
                        Renderer::DrawString(FrameText(patLine), patBox, pCol, { hudFont, 9, Renderer::FontStyle_Bold },
                            Renderer::TextAlign::Center, Renderer::TextOverflow::Ellipsis);
                    }
                    Renderer::PopOpacity();
                }
            }

            // =================================================================
            // TOP HUD TECHNICAL TELEMETRY STRIP + WINDOW COUNTER
            // =================================================================
            const CandleBar& ib = bars[inspectIdx];
            const bool dispHa = (vs->ActiveMode == ChartMode::HeikinAshi);
            const f64 dispO = dispHa ? ind.HaOpen[inspectIdx]  : ib.Open;
            const f64 dispH = dispHa ? ind.HaHigh[inspectIdx]  : ib.High;
            const f64 dispL = dispHa ? ind.HaLow[inspectIdx]   : ib.Low;
            const f64 dispC = dispHa ? ind.HaClose[inspectIdx] : ib.Close;
            const f64 iChgPct = dispO > 1e-12 ? ((dispC - dispO) / dispO) * 100.0 : 0.0;
            SChar oStr[24], hStr[24], lStr[24], cStr[24], vBarStr[24];
            FormatPrice(oStr, 24, dispO, spec.TickSize);
            FormatPrice(hStr, 24, dispH, spec.TickSize);
            FormatPrice(lStr, 24, dispL, spec.TickSize);
            FormatPrice(cStr, 24, dispC, spec.TickSize);
            FormatCompactVolume(vBarStr, 24, ib.Volume);

            const SChar* modeLbl = ChartModeFullName(vs->ActiveMode, vs->UseChinese);
            const CandlePattern topPat = ind.Patterns[inspectIdx];
            SChar strip[300];
            if (vs->UseChinese)
            {
                SStr_Format(strip, S("[%s]  开 %s  高 %s  低 %s  收 %s (%s%.2f%%)  量 %s  //  RSI %.1f"),
                    modeLbl, oStr, hStr, lStr, cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct,
                    vBarStr, ind.Rsi14[inspectIdx]);
            }
            else
            {
                SStr_Format(strip, S("[%s]  O %s  H %s  L %s  C %s (%s%.2f%%)  V %s  //  RSI %.1f"),
                    modeLbl, oStr, hStr, lStr, cStr, iChgPct >= 0.0 ? S("+") : S(""), iChgPct,
                    vBarStr, ind.Rsi14[inspectIdx]);
            }

            if (topPat != CandlePattern::None)
            {
                SChar patSeg[48];
                SStr_Format(patSeg, S("  [%s]"), PatternFullName(topPat, vs->UseChinese));
                SStr_Append(strip, patSeg);
            }

            SChar winBadge[56];
            if (vs->PanBars > 0)
            {
                if (vs->UseChinese)
                    SStr_Format(winBadge, S("%u/%u 根 // -%d"), vs->VisibleBars, totalBars, vs->PanBars);
                else
                    SStr_Format(winBadge, S("%u/%uB // -%d"), vs->VisibleBars, totalBars, vs->PanBars);
            }
            else
            {
                if (vs->UseChinese)
                    SStr_Format(winBadge, S("%u/%u 根 // 实时"), vs->VisibleBars, totalBars);
                else
                    SStr_Format(winBadge, S("%u/%uB // LIVE"), vs->VisibleBars, totalBars);
            }

            const SChar* stripFont = vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
            Renderer::DrawString(FrameText(strip),
                { box.Left + 10, box.Top + 3, box.Right - 118, box.Top + topInfoH - 1 },
                dispC >= dispO ? Endfield::PositiveInk() : Endfield::NegativeInk(),
                { stripFont, 10 }, Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);

            Renderer::DrawString(FrameText(winBadge),
                { box.Right - 116, box.Top + 3, box.Right - 8, box.Top + topInfoH - 1 },
                Endfield::SteelText(), { stripFont, 9 }, Renderer::TextAlign::MiddleRight, Renderer::TextOverflow::Hidden);

            if (needAnim)
                UI::RequestNextFrame(UI::FrameReason::Animation);
        }

        void RenderEquitySparklineBg(UI::Element* el)
        {
            if (!g_sparkLedger) return;
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w < 40 || h < 24) return;

            ScratchScope scratch(UI::GetArena());

            const bool dark = Endfield::IsDark();
            Renderer::FillRect(r, dark ? Color(0x141517) : Color(0xEAEAE4));
            Renderer::DrawRect(r, Endfield::RingColor(), 1);

            const Color gridCol = dark ? Endfield::Tokens::DarkGrid : Endfield::Tokens::LightGrid;
            for (i32 i = 1; i <= 4; i++)
            {
                const i32 gx = r.Left + (w * i) / 5;
                Renderer::FillRect({ gx, r.Top + 1, gx + 1, r.Bottom - 1 }, gridCol);
            }
            Renderer::FillRect({ r.Left + 1, r.Top + h / 2, r.Right - 1, r.Top + h / 2 + 1 }, gridCol);

            const u32 n = MinI32((i32)g_sparkLedger->CurveCount, (i32)MaxEquitySamples) > 0
                ? (u32)MinI32((i32)g_sparkLedger->CurveCount, (i32)MaxEquitySamples)
                : 0u;
            if (n < 2) return;

            f64 targetLo = g_sparkLedger->EquityCurve[0];
            f64 targetHi = g_sparkLedger->EquityCurve[0];
            for (u32 i = 0; i < n; i++)
            {
                targetLo = MinF(targetLo, MinF(g_sparkLedger->EquityCurve[i], g_sparkLedger->BaselineCurve[i]));
                targetHi = MaxF(targetHi, MaxF(g_sparkLedger->EquityCurve[i], g_sparkLedger->BaselineCurve[i]));
            }
            const f64 pad = MaxF(10.0, (targetHi - targetLo) * 0.22);
            targetLo -= pad;
            targetHi += pad;

            const f32 dt = SampleFrameDt();
            const bool reduced = IsMotionReduced();
            bool sparkMoving = false;
            if (!g_sparkAnim.Initialized || g_sparkAnim.BoundKind != g_sparkLedger->Kind || reduced)
            {
                g_sparkAnim.BoundKind = g_sparkLedger->Kind;
                g_sparkAnim.AnimLo = targetLo;
                g_sparkAnim.AnimHi = targetHi;
                g_sparkAnim.AnimLastEq = g_sparkLedger->EquityCurve[n - 1];
                g_sparkAnim.Initialized = true;
            }
            else
            {
                const f64 tSpan = MaxF(1.0, targetHi - targetLo);
                const f64 eps = MaxF(1e-4, tSpan * 0.002);
                DampF64(g_sparkAnim.AnimLo, targetLo, 16.0, dt, eps, reduced, sparkMoving);
                DampF64(g_sparkAnim.AnimHi, targetHi, 16.0, dt, eps, reduced, sparkMoving);
                DampF64(g_sparkAnim.AnimLastEq, g_sparkLedger->EquityCurve[n - 1], 18.0, dt, eps, reduced, sparkMoving);
            }

            const f64 lo = g_sparkAnim.AnimLo;
            const f64 span = MaxF(1.0, g_sparkAnim.AnimHi - lo);
            auto mapY = [&](f64 val) -> f32
            {
                const f64 t = (val - lo) / span;
                return (f32)(r.Bottom - 3) - (f32)(h - 6) * (f32)t;
            };

            const Rect32 innerClip = { r.Left + 1, r.Top + 1, r.Right - 1, r.Bottom - 1 };
            Renderer::PushClipRect(innerClip);

            f32* xs = SArena_PushArray<f32>(scratch.Arena(), n);
            f32* yBase = SArena_PushArray<f32>(scratch.Arena(), n);
            f32* yEq = SArena_PushArray<f32>(scratch.Arena(), n);
            f32* tBase = SArena_PushArray<f32>(scratch.Arena(), n);
            f32* tEq = SArena_PushArray<f32>(scratch.Arena(), n);

            const f32 xStart = (f32)(r.Left + 2);
            const f32 usableW = (f32)(w - 5);
            f32 minEqY = (f32)(r.Bottom - 1);
            for (u32 i = 0; i < n; i++)
            {
                xs[i] = xStart + usableW * ((f32)i / (f32)(n - 1));
                yBase[i] = mapY(g_sparkLedger->BaselineCurve[i]);
                yEq[i] = mapY(i + 1 == n ? g_sparkAnim.AnimLastEq : g_sparkLedger->EquityCurve[i]);
                if (yEq[i] < minEqY) minEqY = yEq[i];
            }
            ComputeMonotoneTangents(scratch.Arena(), xs, yBase, n, tBase);
            ComputeMonotoneTangents(scratch.Arena(), xs, yEq, n, tEq);

            Renderer::PathBuilder baseLine(UI::GetArena(), n * 2 + 4);
            Renderer::PathBuilder eqLine(UI::GetArena(), n * 2 + 4);
            Renderer::PathBuilder eqArea(UI::GetArena(), n * 2 + 8);
            AppendMonotoneCubicForward(baseLine, xs, yBase, tBase, n, true);
            AppendMonotoneCubicForward(eqLine, xs, yEq, tEq, n, true);
            AppendMonotoneCubicForward(eqArea, xs, yEq, tEq, n, true);
            eqArea.LineTo(xs[n - 1], (f32)(r.Bottom - 1))
                  .LineTo(xs[0], (f32)(r.Bottom - 1))
                  .Close();

            const bool profitable = g_sparkLedger->TotalEquityUsdt >= g_sparkLedger->InitialEquityUsdt - 0.01;
            const Color traceCol = profitable ? (dark ? Endfield::Tokens::Yellow : Color(0x9E8600)) : Endfield::NegativeInk();
            const Color fillCol  = profitable ? (dark ? Endfield::Tokens::Yellow : Endfield::Tokens::YellowLow) : Endfield::Tokens::Red;

            Renderer::DrawPath(baseLine.View(), Renderer::PathStyle{}
                .Stroke(Endfield::CyanInk().WithOpacity(0.62f), 1.1f)
                .Join(Renderer::PathStrokeJoin::Round));

            const i32 topBand = ClampI32((i32)floorf(minEqY) - 1, innerClip.Top, innerClip.Bottom);
            DrawLayeredAreaFill(eqArea.View(), { innerClip.Left, topBand, innerClip.Right, innerClip.Bottom },
                fillCol, 0.30f, 0.02f, true, 5);

            Renderer::DrawPath(eqLine.View(), Renderer::PathStyle{}
                .Stroke(traceCol, 1.65f)
                .Join(Renderer::PathStrokeJoin::Round));

            Renderer::FillEllipse(xs[n - 1], yEq[n - 1], 2.4f, 2.4f, traceCol);
            Renderer::PopClipRect();

            if (sparkMoving)
                UI::RequestNextFrame(UI::FrameReason::Animation);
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
                const Color hoverBg = Endfield::IsDark()
                    ? Color(255, 255, 255, (u8)(20.0f * hotT))
                    : Color(15, 15, 15, (u8)(16.0f * hotT));
                Renderer::FillRect(box, hoverBg);
            }

            const f32 clamped = ClampF32(frac, 0.03f, 1.0f);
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
            RenderOrderBookRowDepth(el, frac, Endfield::Tokens::Red);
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
            RenderOrderBookRowDepth(el, frac, Endfield::Tokens::Green);
        }

        void RenderObiTrackBg(UI::Element* el)
        {
            const Rect32 box = el->Geometry.BorderRect;
            const f32 w = (f32)(box.Right - box.Left);
            const f32 h = (f32)(box.Bottom - box.Top);
            if (w <= 4.0f || h <= 1.0f) return;

            const f32 gap = 2.0f;
            const f32 bidW = ClampF32((w - gap) * g_obAnim.BidShareFrac, 2.0f, MaxF32(2.0f, w - gap - 2.0f));
            const f32 x0 = (f32)box.Left;
            const f32 xSplit = x0 + bidW;
            const f32 xAsk0 = MinF32((f32)box.Right, xSplit + gap);
            const f32 y0 = (f32)box.Top;
            const f32 y1 = (f32)box.Bottom;

            Renderer::PathBuilder pbBid(UI::GetArena(), 5);
            pbBid.MoveTo(x0, y0).LineTo(xSplit, y0).LineTo(xSplit, y1).LineTo(x0, y1).Close();
            Renderer::DrawPath(pbBid.View(), Renderer::PathStyle{}.Fill(Endfield::Tokens::Green));

            if ((f32)box.Right > xAsk0)
            {
                Renderer::PathBuilder pbAsk(UI::GetArena(), 5);
                pbAsk.MoveTo(xAsk0, y0).LineTo((f32)box.Right, y0).LineTo((f32)box.Right, y1).LineTo(xAsk0, y1).Close();
                Renderer::DrawPath(pbAsk.View(), Renderer::PathStyle{}.Fill(Endfield::Tokens::Red));
            }
        }

        bool FindNearestDraggablePriceLine(const EngineState* eng, const ViewState* vs, u32 instIdx,
            i32 plotTop, i32 priceH, i32 mouseY, LineDragKind* outKind, u64* outId, f64* outPx)
        {
            if (!vs->ScaleInitialized || priceH <= 10) return false;
            const f64 minPx = vs->AnimMinPx;
            const f64 maxPx = MaxF(minPx + 1e-12, vs->AnimMaxPx);
            const f64 spanPx = maxPx - minPx;

            auto pxToY = [&](f64 px) -> i32
            {
                const f64 norm = (px - minPx) / spanPx;
                return (i32)roundf((f32)plotTop + (f32)priceH * (1.0f - (f32)norm));
            };

            i32 bestDist = 8; // Must be within +-7px
            LineDragKind bestKind = LineDragKind::None;
            u64 bestId = 0;
            f64 bestPx = 0.0;

            auto consider = [&](LineDragKind kind, u64 id, f64 px)
            {
                if (px <= 0.0 || px < minPx || px > maxPx) return;
                const i32 ly = pxToY(px);
                const i32 dist = abs(mouseY - ly);
                if (dist < bestDist)
                {
                    bestDist = dist;
                    bestKind = kind;
                    bestId = id;
                    bestPx = px;
                }
            };

            if (vs->Draft.Active)
            {
                consider(LineDragKind::DraftTp, 0, vs->Draft.TpPrice);
                consider(LineDragKind::DraftSl, 0, vs->Draft.SlPrice);
                if (vs->Draft.Type == OrderType::Limit)
                    consider(LineDragKind::DraftEntry, 0, vs->Draft.Price);
            }

            if (vs->ShowPositionLines)
            {
                const InstrumentSpec& spec = eng->Instruments[instIdx];
                const PaperLedger& ledger = ActiveLedger(eng);
                for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                {
                    const PaperOrder& o = ledger.OpenOrders[i];
                    if (o.Status == OrderStatus::Open && o.OrdType == OrderType::Limit
                        && SStr_Compare(o.InstId, spec.InstId) == 0)
                    {
                        consider(LineDragKind::OpenOrderLimit, o.OrderId, o.Price);
                    }
                }
                for (u32 i = 0; i < ledger.PositionCount; i++)
                {
                    const PaperPosition& p = ledger.Positions[i];
                    if (SStr_Compare(p.InstId, spec.InstId) != 0) continue;
                    if (p.TpPrice > 0.0) consider(LineDragKind::PositionTp, p.Id, p.TpPrice);
                    if (p.SlPrice > 0.0) consider(LineDragKind::PositionSl, p.Id, p.SlPrice);
                }
            }

            if (bestKind == LineDragKind::None) return false;
            if (outKind) *outKind = bestKind;
            if (outId) *outId = bestId;
            if (outPx) *outPx = bestPx;
            return true;
        }
    }

    const SChar* ChartModeShortName(ChartMode mode, bool zh)
    {
        switch (mode)
        {
        case ChartMode::Candlestick:  return zh ? S("蜡烛")   : S("CNDL");
        case ChartMode::HollowCandle: return zh ? S("空心")   : S("HLLW");
        case ChartMode::HeikinAshi:   return zh ? S("平均K")  : S("HA");
        case ChartMode::OhlcBar:      return zh ? S("美国线") : S("OHLC");
        case ChartMode::SmoothArea:   return zh ? S("面积")   : S("AREA");
        case ChartMode::Baseline:     return zh ? S("基准")   : S("BASE");
        case ChartMode::Count:        break;
        }
        return zh ? S("蜡烛") : S("CNDL");
    }

    const SChar* ChartModeFullName(ChartMode mode, bool zh)
    {
        switch (mode)
        {
        case ChartMode::Candlestick:  return zh ? S("实心蜡烛") : S("CANDLE");
        case ChartMode::HollowCandle: return zh ? S("空心蜡烛") : S("HOLLOW");
        case ChartMode::HeikinAshi:   return zh ? S("平均K线")  : S("HEIKIN-ASHI");
        case ChartMode::OhlcBar:      return zh ? S("美国线")   : S("OHLC BAR");
        case ChartMode::SmoothArea:   return zh ? S("平滑面积") : S("SMOOTH AREA");
        case ChartMode::Baseline:     return zh ? S("基准分界") : S("BASELINE");
        case ChartMode::Count:        break;
        }
        return zh ? S("实心蜡烛") : S("CANDLE");
    }

    void InitViewState(ViewState* vs)
    {
        if (!vs) return;
        *vs = {};
        vs->VisibleBars = 64;
        vs->PanBars = 0;
        vs->ShowEma = true;
        vs->ShowCrosshair = true;
        vs->ShowPositionLines = true;

        vs->Mode = ChartMode::Candlestick;
        vs->ShowMa = false;
        vs->ShowBollinger = false;
        vs->ShowVwap = false;
        vs->ShowSar = false;
        vs->ShowPatterns = true;
        vs->UseChinese = true;

        vs->SubVol = true;
        vs->SubMacd = true;
        vs->SubRsi = false;
        vs->SubKdj = false;
        vs->SubAtr = false;
        vs->ChartMaximized = false;

        vs->Draft = {};
        vs->LastHoveredPrice = 0.0;
        vs->IsMouseInPricePlot = false;

        vs->VisibleBarsF = 64.0f;
        vs->TargetVisibleBarsF = 64.0f;
        vs->PanBarsF = 0.0f;
        vs->TargetPanBarsF = 0.0f;
        vs->PanVelocityF = 0.0f;

        vs->AnimMinPx = 0.0;
        vs->AnimMaxPx = 0.0;
        vs->AnimLastPx = 0.0;
        vs->ScaleInitialized = false;
        vs->BoundInstIdx = 0xFFFFFFFFu;
        vs->BoundBarIdx = 0xFFFFFFFFu;

        vs->PrevMode = ChartMode::Candlestick;
        vs->ActiveMode = ChartMode::Candlestick;
        vs->ModeBlendT = 1.0f;

        vs->SyncedVisibleBars = 64;
        vs->SyncedPanBars = 0;
    }

    void ZoomChart(ViewState* vs, f32 factor, u32 totalBars)
    {
        if (!vs || factor <= 0.0f) return;
        const u32 safeTotal = totalBars > 2u ? totalBars : 64u;
        const f32 minVis = MinZoomBarsForCount(safeTotal);
        const f32 maxVis = MaxZoomBarsForCount(safeTotal);
        const f32 baseVis = vs->TargetVisibleBarsF >= 2.0f ? vs->TargetVisibleBarsF : 64.0f;
        const f32 newVis = ClampF32(baseVis * factor, minVis, maxVis);
        const f32 maxPan = MaxF32(0.0f, (f32)safeTotal - newVis);

        vs->TargetVisibleBarsF = newVis;
        vs->TargetPanBarsF = ClampF32(vs->TargetPanBarsF, 0.0f, maxPan);
        vs->PanVelocityF = 0.0f;

        if (IsMotionReduced())
        {
            vs->VisibleBarsF = vs->TargetVisibleBarsF;
            vs->PanBarsF = vs->TargetPanBarsF;
        }
        else
        {
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }
        vs->VisibleBars = (u32)ClampI32((i32)roundf(vs->TargetVisibleBarsF), (i32)roundf(minVis), (i32)roundf(maxVis));
        vs->PanBars = ClampI32((i32)roundf(vs->TargetPanBarsF), 0, MaxI32(0, (i32)safeTotal - (i32)vs->VisibleBars));
        vs->SyncedVisibleBars = vs->VisibleBars;
        vs->SyncedPanBars = vs->PanBars;
    }

    void ResetChartViewport(ViewState* vs)
    {
        if (!vs) return;
        vs->TargetVisibleBarsF = 64.0f;
        vs->TargetPanBarsF = 0.0f;
        vs->PanVelocityF = 0.0f;
        if (IsMotionReduced())
        {
            vs->VisibleBarsF = 64.0f;
            vs->PanBarsF = 0.0f;
        }
        else
        {
            UI::RequestNextFrame(UI::FrameReason::Animation);
        }
        vs->VisibleBars = 64u;
        vs->PanBars = 0;
        vs->SyncedVisibleBars = 64u;
        vs->SyncedPanBars = 0;
    }

    bool NeedsMoreHistory(const EngineState* eng, const ViewState* vs)
    {
        if (!eng || !vs || eng->InstrumentCount == 0) return false;
        const u32 inst = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const u32 totalBars = eng->CandleCounts[inst];
        if (totalBars == 0 || totalBars >= MaxCandles) return false;
        if (eng->CandleHistoryExhausted[inst] || eng->CandleHistoryLoading[inst]) return false;

        const f32 vis = MaxF32(vs->VisibleBarsF, vs->TargetVisibleBarsF);
        const f32 pan = MaxF32(vs->PanBarsF, vs->TargetPanBarsF);
        const f32 leftBarIdx = (f32)totalBars - pan - vis;
        return leftBarIdx < 48.0f;
    }

    void OpenChartOrderAtPrice(EngineState* eng, ViewState* vs, f64 rawPrice)
    {
        if (!eng || !vs || eng->InstrumentCount == 0) return;
        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const f64 fallbackPx = spec.LastPrice > 0.0 ? spec.LastPrice : 100.0;
        const f64 seedPx = rawPrice > 0.0 ? rawPrice : fallbackPx;
        const f64 snappedPx = MaxF(spec.TickSize > 0.0 ? spec.TickSize : 1e-10, SnapPriceToTick(seedPx, spec.TickSize));

        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.001;
        const f64 rawQty = 1000.0 / MaxF(1e-9, snappedPx);
        f64 snappedQty = SnapQtyToLot(rawQty, lot);
        if (snappedQty < lot) snappedQty = lot;

        vs->Draft.Active = true;
        vs->Draft.Type = OrderType::Limit;
        vs->Draft.Side = (snappedPx <= spec.LastPrice) ? OrderSide::Buy : OrderSide::Sell;
        vs->Draft.Price = snappedPx;
        vs->Draft.Quantity = snappedQty;
        vs->Draft.Leverage = (spec.Type == InstType::Swap) ? 5.0 : 1.0;
        vs->Draft.TpPrice = 0.0;
        vs->Draft.SlPrice = 0.0;
        vs->Draft.Revision++;
    }

    void OpenChartOrderFromSpaceKey(EngineState* eng, ViewState* vs)
    {
        if (!eng || !vs || eng->InstrumentCount == 0) return;
        const InstrumentSpec& spec = ActiveInstrument(eng);
        const f64 targetPx = (vs->IsMouseInPricePlot && vs->LastHoveredPrice > 0.0)
            ? vs->LastHoveredPrice
            : spec.LastPrice;
        OpenChartOrderAtPrice(eng, vs, targetPx);
    }

    void DismissChartOrder(ViewState* vs)
    {
        if (!vs) return;
        vs->Draft.Active = false;
        vs->Draft.TpPrice = 0.0;
        vs->Draft.SlPrice = 0.0;
        vs->Draft.Revision++;
    }

    void BuildCandlestickCanvas(const SChar* id, EngineState* eng, ViewState* vs)
    {
        if (!eng || !vs) return;
        if (vs->VisibleBarsF < 4.0f || vs->TargetVisibleBarsF < 4.0f)
        {
            const f32 initVis = vs->VisibleBars >= 16u ? (f32)vs->VisibleBars : 64.0f;
            vs->VisibleBars = (u32)initVis;
            vs->VisibleBarsF = initVis;
            vs->TargetVisibleBarsF = initVis;
            vs->SyncedVisibleBars = vs->VisibleBars;
            vs->ModeBlendT = 1.0f;
        }

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const u32 totalBars = eng->CandleCounts[instIdx];
        const f32 minVisF = MinZoomBarsForCount(totalBars);
        const f32 maxVisF = MaxZoomBarsForCount(totalBars);

        // Bidirectional sync & instant snap on instrument switch
        if (vs->BoundInstIdx != instIdx)
        {
            vs->BoundInstIdx = instIdx;
            vs->BoundBarIdx = eng->SelectedBarIndex;
            vs->ScaleInitialized = false;
            vs->HoverInitialized = false;
            vs->CrosshairAlpha = 0.0f;
            vs->PanVelocityF = 0.0f;
            DismissChartOrder(vs);
            g_lineDrag = {};
            g_inlineHits = {};

            vs->TargetVisibleBarsF = ClampF32((f32)vs->VisibleBars, minVisF, maxVisF);
            vs->VisibleBarsF = vs->TargetVisibleBarsF;
            const f32 maxPan = MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
            vs->TargetPanBarsF = ClampF32((f32)vs->PanBars, 0.0f, maxPan);
            vs->PanBarsF = vs->TargetPanBarsF;
            vs->SyncedVisibleBars = (u32)roundf(vs->VisibleBarsF);
            vs->SyncedPanBars = (i32)roundf(vs->PanBarsF);
        }
        else
        {
            vs->BoundBarIdx = eng->SelectedBarIndex;
            if (vs->VisibleBars != vs->SyncedVisibleBars)
            {
                vs->TargetVisibleBarsF = ClampF32((f32)vs->VisibleBars, minVisF, maxVisF);
                vs->SyncedVisibleBars = vs->VisibleBars;
            }
            if (vs->PanBars != vs->SyncedPanBars)
            {
                const f32 maxPan = MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
                vs->TargetPanBarsF = ClampF32((f32)vs->PanBars, 0.0f, maxPan);
                vs->PanVelocityF = 0.0f;
                vs->SyncedPanBars = vs->PanBars;
            }
        }

        // Pre-resolve plot hit-box & desired mouse cursor before creating element
        const Point32 mouse = UI::GetMousePosition();
        const i32 knownPlotLeft = vs->LastKnownPlotLeft;
        const i32 knownPlotTop = vs->LastKnownPlotTop;
        const i32 knownPlotW = vs->LastKnownPlotWidth;
        const i32 knownPriceH = vs->LastKnownPriceH;

        bool hoverInlineBtn = false;
        if (g_canvasMouseOver && g_inlineHits.InstIdx == instIdx)
        {
            for (u32 i = 0; i < g_inlineHits.Count; i++)
            {
                if (PointInRect32(mouse, g_inlineHits.Items[i].Rect))
                {
                    hoverInlineBtn = true;
                    break;
                }
            }
        }

        const bool pointerInKnownPrice = g_canvasMouseOver && knownPlotW > 40 && knownPriceH > 40
            && mouse.X >= knownPlotLeft && mouse.X < knownPlotLeft + knownPlotW
            && mouse.Y >= knownPlotTop && mouse.Y <= knownPlotTop + knownPriceH;

        const bool hoverDraggableLine = !hoverInlineBtn && pointerInKnownPrice
            && FindNearestDraggablePriceLine(eng, vs, instIdx, knownPlotTop, knownPriceH, mouse.Y, nullptr, nullptr, nullptr);

        UI::Cursor desiredCursor = UI::Cursor::Arrow;
        if (g_lineDrag.Kind != LineDragKind::None || hoverDraggableLine)
            desiredCursor = UI::Cursor::SizeNS;
        else if (hoverInlineBtn)
            desiredCursor = UI::Cursor::Hand;
        else if (vs->WasDragging)
            desiredCursor = UI::Cursor::SizeWE;

        g_renderEng = eng;
        g_renderVs = vs;

        UI::Element& canvas = UI::MakeElement(id, UI::ElementOptions{}
            .Width(UI::SizeFill())
            .FlexGrow(1)
            .MinHeight(UI::SizePixels(220))
            .Overflow(UI::Overflow::Scroll)
            .HideScrollbar(true)
            .Hoverable()
            .Clickable()
            .Draggable()
            .SuppressInteractionOverlays()
            .TouchAction(UI::TouchAction::None)
            .PixelSnapping(false)
            .SetCursor(desiredCursor)
            .RenderBackground(RenderCandlestickCanvasBg));
        UI::ReportScrollEnds(&canvas, false, false, false, false);

        const UI::ElementResult canvasRes = UI::ResultFromElement(&canvas);
        g_canvasMouseOver = canvasRes.MouseOver();

        const i32 fallbackLeft = canvas.Geometry.BorderRect.Left + 8;
        const i32 fallbackTop = canvas.Geometry.BorderRect.Top + 24;
        const i32 fallbackW = MaxI32(120, (canvas.Geometry.BorderRect.Right - canvas.Geometry.BorderRect.Left) - 80);
        const i32 fallbackPriceH = MaxI32(100, (canvas.Geometry.BorderRect.Bottom - canvas.Geometry.BorderRect.Top) - 32);

        const i32 plotLeft = vs->LastKnownPlotWidth > 40 ? vs->LastKnownPlotLeft : fallbackLeft;
        const i32 plotTop  = vs->LastKnownPriceH > 40 ? vs->LastKnownPlotTop : fallbackTop;
        const i32 plotW    = vs->LastKnownPlotWidth > 40 ? vs->LastKnownPlotWidth : fallbackW;
        const i32 priceH   = vs->LastKnownPriceH > 40 ? vs->LastKnownPriceH : fallbackPriceH;

        // Live pointer price tracking inside Main Price Plot (for Right-Click & Space key)
        const bool inPricePlot = g_canvasMouseOver
            && mouse.X >= plotLeft && mouse.X < plotLeft + plotW
            && mouse.Y >= plotTop && mouse.Y <= plotTop + priceH
            && vs->ScaleInitialized;
        vs->IsMouseInPricePlot = inPricePlot;

        auto mouseYToSnappedPrice = [&](i32 my) -> f64
        {
            const f64 span = MaxF(1e-12, vs->AnimMaxPx - vs->AnimMinPx);
            const f64 norm = ClampF64((f64)(my - plotTop) / (f64)MaxI32(1, priceH), 0.0, 1.0);
            const f64 raw = vs->AnimMaxPx - norm * span;
            return MaxF(spec.TickSize > 0.0 ? spec.TickSize : 1e-10, SnapPriceToTick(raw, spec.TickSize));
        };

        if (inPricePlot)
            vs->LastHoveredPrice = mouseYToSnappedPrice(mouse.Y);

        // Default-on Right-Click Chart Order Entry (exact Y price inside main price plot, LastPrice fallback elsewhere on canvas)
        if (canvasRes.MousePressed(::Input::PointerButton::Right))
        {
            const Point32 rp = canvasRes.PressPosition;
            const bool pressInPrice = vs->ScaleInitialized
                && rp.X >= plotLeft && rp.X < plotLeft + plotW
                && rp.Y >= plotTop && rp.Y <= plotTop + priceH;
            const f64 targetPx = pressInPrice
                ? mouseYToSnappedPrice(rp.Y)
                : (inPricePlot ? vs->LastHoveredPrice : spec.LastPrice);
            OpenChartOrderAtPrice(eng, vs, targetPx);
        }

        // Left-Press Hit Testing: Inline [x]/[+TP]/[+SL] Chips -> Draggable Horizontal Price Lines
        if (canvasRes.MousePressed(::Input::PointerButton::Left))
        {
            bool handledInline = false;
            if (g_inlineHits.InstIdx == instIdx)
            {
                for (u32 i = 0; i < g_inlineHits.Count; i++)
                {
                    const InlineBtnHit& hit = g_inlineHits.Items[i];
                    if (!PointInRect32(mouse, hit.Rect)) continue;

                    if (hit.Action == InlineBtnAction::DismissDraft)
                        DismissChartOrder(vs);
                    else if (hit.Action == InlineBtnAction::ClearDraftTp)
                    {
                        vs->Draft.TpPrice = 0.0;
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::ClearDraftSl)
                    {
                        vs->Draft.SlPrice = 0.0;
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::SpawnDraftTp && vs->Draft.Active)
                    {
                        const f64 base = vs->Draft.Type == OrderType::Market ? spec.LastPrice : vs->Draft.Price;
                        const f64 mult = vs->Draft.Side == OrderSide::Buy ? 1.015 : 0.985;
                        vs->Draft.TpPrice = MaxF(spec.TickSize, SnapPriceToTick(base * mult, spec.TickSize));
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::SpawnDraftSl && vs->Draft.Active)
                    {
                        const f64 base = vs->Draft.Type == OrderType::Market ? spec.LastPrice : vs->Draft.Price;
                        const f64 mult = vs->Draft.Side == OrderSide::Buy ? 0.990 : 1.010;
                        vs->Draft.SlPrice = MaxF(spec.TickSize, SnapPriceToTick(base * mult, spec.TickSize));
                        vs->Draft.Revision++;
                    }
                    else if (hit.Action == InlineBtnAction::CancelOpenOrder)
                    {
                        CancelSimOrder(eng, hit.TargetId);
                    }

                    handledInline = true;
                    g_suppressPanUntilRelease = true;
                    UI::CancelDrag(canvas.ID);
                    break;
                }
            }

            if (!handledInline && inPricePlot)
            {
                LineDragKind pickKind = LineDragKind::None;
                u64 pickId = 0;
                f64 pickPx = 0.0;
                if (FindNearestDraggablePriceLine(eng, vs, instIdx, plotTop, priceH, mouse.Y, &pickKind, &pickId, &pickPx))
                {
                    g_lineDrag.Kind = pickKind;
                    g_lineDrag.InstIdx = instIdx;
                    g_lineDrag.TargetId = pickId;
                    g_lineDrag.PreviewPx = pickPx;
                    g_suppressPanUntilRelease = true;
                    vs->PanVelocityF = 0.0f;
                    UI::CancelDrag(canvas.ID);
                }
            }
        }

        // Update active price-line drag or commit amendment on mouse release
        if (UI::IsMouseButtonDown(::Input::PointerButton::Left))
        {
            if (g_lineDrag.Kind != LineDragKind::None && g_lineDrag.InstIdx == instIdx && vs->ScaleInitialized)
            {
                UI::CancelDrag(canvas.ID);
                const i32 clampedY = ClampI32(mouse.Y, plotTop + 2, plotTop + priceH - 2);
                const f64 newPx = mouseYToSnappedPrice(clampedY);
                const f64 tickEps = MaxF(1e-12, spec.TickSize * 0.25);

                if (g_lineDrag.Kind == LineDragKind::DraftEntry && vs->Draft.Active)
                {
                    if (fabs(newPx - vs->Draft.Price) > tickEps)
                    {
                        vs->Draft.Price = newPx;
                        vs->Draft.Revision++;
                    }
                }
                else if (g_lineDrag.Kind == LineDragKind::DraftTp && vs->Draft.Active)
                {
                    if (fabs(newPx - vs->Draft.TpPrice) > tickEps)
                    {
                        vs->Draft.TpPrice = newPx;
                        vs->Draft.Revision++;
                    }
                }
                else if (g_lineDrag.Kind == LineDragKind::DraftSl && vs->Draft.Active)
                {
                    if (fabs(newPx - vs->Draft.SlPrice) > tickEps)
                    {
                        vs->Draft.SlPrice = newPx;
                        vs->Draft.Revision++;
                    }
                }
                else
                {
                    g_lineDrag.PreviewPx = newPx;
                }
            }
        }
        else
        {
            g_suppressPanUntilRelease = false;
            if (g_lineDrag.Kind != LineDragKind::None)
            {
                if (g_lineDrag.InstIdx == instIdx)
                {
                    const PaperLedger& ledger = ActiveLedger(eng);
                    const f64 halfTick = MaxF(1e-12, spec.TickSize * 0.45);
                    const u64 nowSec = UI::GetFrameTimeUs() / 1000000ull;

                    if (g_lineDrag.Kind == LineDragKind::OpenOrderLimit)
                    {
                        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                        {
                            const PaperOrder& o = ledger.OpenOrders[i];
                            if (o.OrderId == g_lineDrag.TargetId && o.Status == OrderStatus::Open)
                            {
                                if (fabs(g_lineDrag.PreviewPx - o.Price) > halfTick)
                                    AmendSimOrder(eng, o.OrderId, g_lineDrag.PreviewPx, o.TpPrice, o.SlPrice, nowSec);
                                break;
                            }
                        }
                    }
                    else if (g_lineDrag.Kind == LineDragKind::PositionTp)
                    {
                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            const PaperPosition& p = ledger.Positions[i];
                            if (p.Id == g_lineDrag.TargetId)
                            {
                                if (fabs(g_lineDrag.PreviewPx - p.TpPrice) > halfTick)
                                    UpdatePositionTpSl(eng, p.Id, g_lineDrag.PreviewPx, p.SlPrice);
                                break;
                            }
                        }
                    }
                    else if (g_lineDrag.Kind == LineDragKind::PositionSl)
                    {
                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            const PaperPosition& p = ledger.Positions[i];
                            if (p.Id == g_lineDrag.TargetId)
                            {
                                if (fabs(g_lineDrag.PreviewPx - p.SlPrice) > halfTick)
                                    UpdatePositionTpSl(eng, p.Id, p.TpPrice, g_lineDrag.PreviewPx);
                                break;
                            }
                        }
                    }
                }
                g_lineDrag = {};
            }
        }

        if (!g_suppressPanUntilRelease && g_lineDrag.Kind == LineDragKind::None
            && canvasRes.MouseDoubleClicked(::Input::PointerButton::Left))
        {
            vs->TargetPanBarsF = 0.0f;
            vs->PanVelocityF = 0.0f;
        }

        auto applyAnchoredZoom = [&](f32 zoomFactor, i32 anchorMouseX)
        {
            const f32 u = (anchorMouseX >= plotLeft && anchorMouseX <= plotLeft + plotW)
                ? ClampF32((f32)(anchorMouseX - plotLeft) / (f32)MaxI32(1, plotW), 0.0f, 1.0f)
                : 0.75f;
            const f32 oldVis = ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
            const f32 newVis = ClampF32(oldVis * zoomFactor, minVisF, maxVisF);
            const f32 maxPanNew = MaxF32(0.0f, (f32)totalBars - newVis);
            const f32 newPan = ClampF32(vs->TargetPanBarsF + (1.0f - u) * (oldVis - newVis), 0.0f, maxPanNew);
            vs->TargetVisibleBarsF = newVis;
            vs->TargetPanBarsF = newPan;
            vs->PanVelocityF = 0.0f;
        };

        // Wheel zoom & precision horizontal trackpad scroll
        UI::ConsumeScrollEvents(canvas.ID, UI::ScrollAxes::Both, [&](const UI::Event& evt, UI::WheelDelta delta)
        {
            if (evt.ScrollUnit == ::Input::ScrollUnit::Pixel && fabsf(delta.X) > fabsf(delta.Y) * 1.15f)
            {
                const f32 stepX = (f32)MaxI32(1, plotW) / MaxF32(1.0f, vs->VisibleBarsF);
                const f32 maxPan = MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
                vs->TargetPanBarsF = ClampF32(vs->TargetPanBarsF + delta.X / MaxF32(1.0f, stepX), 0.0f, maxPan);
                vs->PanVelocityF = 0.0f;
                return;
            }

            f32 steps = 0.0f;
            if (evt.ScrollUnit == ::Input::ScrollUnit::Line && fabsf(evt.ScrollDeltaY) > 1e-4f)
                steps = ClampF32(evt.ScrollDeltaY, -8.0f, 8.0f);
            else
                steps = ClampF32(delta.Y / 45.0f, -8.0f, 8.0f);

            if (fabsf(steps) > 1e-4f)
                applyAnchoredZoom(expf(-steps * 0.095f), evt.Position.X);
        });

        // Trackpad pinch zoom (EventKind::Magnify) anchored at cursor
        for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
        {
            if (evt->Kind != UI::EventKind::Magnify || evt->TargetID != canvas.ID) continue;
            const f32 mag = ClampF32(evt->MagnifyDelta, -1.2f, 1.2f);
            if (fabsf(mag) > 1e-4f)
                applyAnchoredZoom(expf(-mag * 1.35f), evt->Position.X);
            UI::ConsumeEvent(evt);
        }

        const f32 dt = SampleFrameDt();
        const bool reduced = IsMotionReduced();
        const f32 stepXForDrag = (f32)MaxI32(1, plotW) / MaxF32(1.0f, vs->VisibleBarsF);

        // 1:1 Drag panning across historical bars (suppressed while dragging a horizontal price line)
        const UI::DragState drag = UI::GetDragState(canvas.ID);
        const bool allowHorizDrag = (g_lineDrag.Kind == LineDragKind::None && !g_suppressPanUntilRelease);
        const bool activeDrag = allowHorizDrag && (drag.DragID == canvas.ID && !drag.Released && !drag.Cancelled);
        if (allowHorizDrag && drag.Started && drag.DragID == canvas.ID)
        {
            UI::SetDragStartValue(canvas.ID, vs->PanBarsF);
            vs->PanVelocityF = 0.0f;
            vs->LastDragMouseX = drag.Position.X;
            vs->WasDragging = true;
        }
        if (activeDrag)
        {
            const i32 totalDx = drag.Position.X - drag.PressPosition.X;
            const i32 frameDx = drag.Position.X - vs->LastDragMouseX;
            vs->LastDragMouseX = drag.Position.X;

            const f32 maxPan = MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
            const f32 nextPan = ClampF32(drag.DragStartValue + (f32)totalDx / MaxF32(1.0f, stepXForDrag), 0.0f, maxPan);
            vs->TargetPanBarsF = nextPan;
            vs->PanBarsF = nextPan;

            const f32 instVel = ((f32)frameDx / MaxF32(1.0f, stepXForDrag)) / MaxF32(0.004f, dt);
            vs->PanVelocityF = ClampF32(vs->PanVelocityF * 0.55f + instVel * 0.45f, -260.0f, 260.0f);
            vs->WasDragging = true;
        }
        else if (vs->WasDragging)
        {
            vs->WasDragging = false;
            if (!allowHorizDrag || reduced || fabsf(vs->PanVelocityF) < 7.0f)
                vs->PanVelocityF = 0.0f;
        }

        bool needAnim = false;

        vs->TargetVisibleBarsF = ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
        const f32 maxPanTarget = MaxF32(0.0f, (f32)totalBars - vs->TargetVisibleBarsF);
        vs->TargetPanBarsF = ClampF32(vs->TargetPanBarsF, 0.0f, maxPanTarget);

        if (!activeDrag && fabsf(vs->PanVelocityF) > 0.0f)
        {
            if (reduced)
            {
                vs->PanVelocityF = 0.0f;
            }
            else
            {
                vs->TargetPanBarsF += vs->PanVelocityF * dt;
                if (vs->TargetPanBarsF <= 0.0f)
                {
                    vs->TargetPanBarsF = 0.0f;
                    vs->PanVelocityF = 0.0f;
                }
                else if (vs->TargetPanBarsF >= maxPanTarget)
                {
                    vs->TargetPanBarsF = maxPanTarget;
                    vs->PanVelocityF = 0.0f;
                }
                else
                {
                    vs->PanVelocityF *= expf(-8.5f * dt);
                    if (fabsf(vs->PanVelocityF) < 0.4f)
                        vs->PanVelocityF = 0.0f;
                    else
                        needAnim = true;
                }
            }
        }

        bool zoomPanGliding = false;
        DampF32(vs->VisibleBarsF, vs->TargetVisibleBarsF, 20.0f, dt, 0.004f, reduced, zoomPanGliding);
        DampF32(vs->PanBarsF, vs->TargetPanBarsF, 20.0f, dt, 0.004f, reduced, zoomPanGliding);
        if (zoomPanGliding) needAnim = true;
        g_horizMoving = activeDrag || zoomPanGliding || (fabsf(vs->PanVelocityF) > 0.0f);

        vs->VisibleBars = (u32)ClampI32((i32)roundf(vs->VisibleBarsF), (i32)roundf(minVisF), (i32)roundf(maxVisF));
        vs->PanBars = ClampI32((i32)roundf(vs->PanBarsF), 0, MaxI32(0, (i32)totalBars - (i32)vs->VisibleBars));
        vs->SyncedVisibleBars = vs->VisibleBars;
        vs->SyncedPanBars = vs->PanBars;

        if (vs->Mode != vs->ActiveMode)
        {
            vs->PrevMode = vs->ActiveMode;
            vs->ActiveMode = vs->Mode;
            vs->ModeBlendT = reduced ? 1.0f : 0.0f;
        }
        if (vs->ModeBlendT < 1.0f)
        {
            if (reduced)
            {
                vs->ModeBlendT = 1.0f;
            }
            else
            {
                vs->ModeBlendT += dt * 4.8f;
                if (vs->ModeBlendT >= 0.999f)
                    vs->ModeBlendT = 1.0f;
                else
                    needAnim = true;
            }
        }

        if (needAnim)
            UI::RequestNextFrame(UI::FrameReason::Animation);
    }

    void BuildEquitySparkline(const SChar* id, const PaperLedger& ledger)
    {
        g_sparkLedger = &ledger;
        UI::MakeElement(id, UI::ElementOptions{}
            .Width(UI::SizePixels(186))
            .Height(UI::SizePixels(66))
            .PixelSnapping(false)
            .RenderBackground(RenderEquitySparklineBg));
    }

    f64 BuildOrderBookPanel(const SChar* id, const EngineState* eng, bool useChinese)
    {
        f64 clickedPrice = 0.0;
        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];

        const u32 levels = 7;
        const u32 askShow = book.AskCount < levels ? book.AskCount : levels;
        const u32 bidShow = book.BidCount < levels ? book.BidCount : levels;
        const f64 maxCum = MaxF(
            askShow > 0 ? book.Asks[askShow - 1].CumSize : 1.0,
            bidShow > 0 ? book.Bids[bidShow - 1].CumSize : 1.0);
        const f64 safeMaxCum = MaxF(1e-9, maxCum);

        const f32 dt = SampleFrameDt();
        const bool reduced = IsMotionReduced();
        const bool snapNow = (!g_obAnim.Initialized || g_obAnim.BoundInstIdx != instIdx || reduced);
        bool obMoving = false;

        g_obAnim.BoundInstIdx = instIdx;
        g_obAnim.Initialized = true;

        for (u32 i = 0; i < askShow && i < MaxBookLevels; i++)
        {
            const f32 target = ClampF32((f32)(book.Asks[i].CumSize / safeMaxCum), 0.04f, 1.0f);
            if (snapNow) g_obAnim.AskDepthFrac[i] = target;
            else DampF32(g_obAnim.AskDepthFrac[i], target, 18.0f, dt, 0.006f, reduced, obMoving);
        }
        for (u32 i = 0; i < bidShow && i < MaxBookLevels; i++)
        {
            const f32 target = ClampF32((f32)(book.Bids[i].CumSize / safeMaxCum), 0.04f, 1.0f);
            if (snapNow) g_obAnim.BidDepthFrac[i] = target;
            else DampF32(g_obAnim.BidDepthFrac[i], target, 18.0f, dt, 0.006f, reduced, obMoving);
        }

        const f64 bidSharePct = MinF(95.0, MaxF(5.0, 50.0 + book.ImbalancePct * 0.5));
        const f32 targetBidShare = (f32)(bidSharePct * 0.01);
        if (snapNow) g_obAnim.BidShareFrac = targetBidShare;
        else DampF32(g_obAnim.BidShareFrac, targetBidShare, 16.0f, dt, 0.006f, reduced, obMoving);

        if (obMoving)
            UI::RequestNextFrame(UI::FrameReason::Animation);

        const SChar* labelFont = useChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();

        UI::BeginContainer(id, UI::ElementOptions{}
            .Width(UI::SizePixels(216))
            .Height(UI::SizeFill())
            .Column()
            .Gap(2)
            .Padding(UI::Padding(6))
            .BackgroundColor(Endfield::WellBg())
            .Border(UI::Border(1))
            .BorderColor(Endfield::RingColor()));
        {
            UI::BeginContainer(S("ob_hdr"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().JustifyContent(UI::JustifyContent::SpaceBetween));
            {
                UI::Text(S("h_px"), FrameText(useChinese ? S("价格 (USDT)") : S("PRICE (USDT)")),
                    UI::TextOptions{}.FontSize(9).FontFamily(labelFont).FontColor(Endfield::SteelText()));
                UI::Text(S("h_sz"), FrameText(useChinese ? S("数量 / 深度") : S("SIZE / DEPTH")),
                    UI::TextOptions{}.FontSize(9).FontFamily(labelFont).FontColor(Endfield::SteelText()));
            }
            UI::EndContainer();

            for (i32 i = (i32)askShow - 1; i >= 0; i--)
            {
                const BookLevel& lvl = book.Asks[i];
                SChar rowId[24], pxTxt[28], szTxt[28];
                SStr_Format(rowId, S("ask_%d"), i);
                FormatPrice(pxTxt, 28, lvl.Price, spec.TickSize);
                FormatQty(szTxt, 28, lvl.Size);

                UI::Element& rowEl = UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(18))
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
                    UI::Text(S("px"), FrameText(pxTxt), UI::TextOptions{}.FontSize(11).FontFamily(Endfield::MonoFontFamily()).FontColor(Endfield::NegativeInk()));
                    UI::Text(S("sz"), FrameText(szTxt), UI::TextOptions{}.FontSize(10).FontFamily(Endfield::MonoFontFamily()).FontColor(Endfield::BodyText()));
                }
                UI::EndContainer();
                if ((u32)i < MaxBookLevels) g_obAnim.AskRowId[(u32)i] = rowEl.ID.Value;
                if (UI::ResultFromElement(&rowEl).Activated()) clickedPrice = lvl.Price;
            }

            UI::BeginContainer(S("ob_mid"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Padding(UI::Padding(4, 6))
                .Row()
                .AlignItems(UI::AlignItems::Center)
                .JustifyContent(UI::JustifyContent::SpaceBetween)
                .BackgroundColor(Endfield::Tokens::CounterBg)
                .Border(UI::Border(1))
                .BorderColor(Endfield::Tokens::DarkRing));
            {
                SChar midPx[32], sprTxt[40];
                FormatPrice(midPx, 32, spec.LastPrice, spec.TickSize);
                if (useChinese)
                    SStr_Format(sprTxt, S("点差 %.1f bps"), book.SpreadBps);
                else
                    SStr_Format(sprTxt, S("SPR %.1f bps"), book.SpreadBps);
                UI::Text(S("last"), FrameText(midPx), UI::TextOptions{}.FontSize(13).Bold().FontFamily(Endfield::MonoFontFamily()).FontColor(Endfield::Tokens::Yellow));
                UI::Text(S("spr"), FrameText(sprTxt), UI::TextOptions{}.FontSize(9).FontFamily(labelFont).FontColor(Endfield::Tokens::DarkSteel));
            }
            UI::EndContainer();

            for (u32 i = 0; i < bidShow; i++)
            {
                const BookLevel& lvl = book.Bids[i];
                SChar rowId[24], pxTxt[28], szTxt[28];
                SStr_Format(rowId, S("bid_%u"), i);
                FormatPrice(pxTxt, 28, lvl.Price, spec.TickSize);
                FormatQty(szTxt, 28, lvl.Size);

                UI::Element& rowEl = UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(18))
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
                    UI::Text(S("px"), FrameText(pxTxt), UI::TextOptions{}.FontSize(11).FontFamily(Endfield::MonoFontFamily()).FontColor(Endfield::PositiveInk()));
                    UI::Text(S("sz"), FrameText(szTxt), UI::TextOptions{}.FontSize(10).FontFamily(Endfield::MonoFontFamily()).FontColor(Endfield::BodyText()));
                }
                UI::EndContainer();
                if (i < MaxBookLevels) g_obAnim.BidRowId[i] = rowEl.ID.Value;
                if (UI::ResultFromElement(&rowEl).Activated()) clickedPrice = lvl.Price;
            }

            UI::BeginContainer(S("obi_box"), UI::ElementOptions{}.Width(UI::SizeFill()).Margin(UI::Margin(4, 0, 0, 0)).Column().Gap(2));
            {
                SChar obiLbl[64];
                if (useChinese)
                    SStr_Format(obiLbl, S("盘口失衡  买 %.0f%% / 卖 %.0f%%"), bidSharePct, 100.0 - bidSharePct);
                else
                    SStr_Format(obiLbl, S("OBI  B %.0f%%  /  A %.0f%%"), bidSharePct, 100.0 - bidSharePct);

                UI::Text(S("lbl"), FrameText(obiLbl), UI::TextOptions{}.FontSize(9).FontFamily(labelFont).FontColor(Endfield::SteelText()));
                UI::MakeElement(S("track"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(6))
                    .PixelSnapping(false)
                    .RenderBackground(RenderObiTrackBg));
            }
            UI::EndContainer();
        }
        UI::EndContainer();
        return clickedPrice;
    }
}
