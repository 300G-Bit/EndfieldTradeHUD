#include "core/i18n.h"
#include "ui/chart/chart_internal.h"

namespace Trade::Charts
{
    namespace
    {
        struct SparklineFrameSnapshot
        {
            bool Valid = false;
            bool FallbackZh = true;
            f64 InitialEquityUsdt = 0.0;
            f64 TotalEquityUsdt = 0.0;
            u32 Count = 0;
            const f64* Equity = nullptr;
            const f64* Baseline = nullptr;
        };

        struct SparklineAnimState
        {
            f64 BoundInitialEq = 0.0;
            bool Initialized = false;
            f64 AnimLo = 0.0;
            f64 AnimHi = 1.0;
            f64 AnimLastEq = 0.0;
        };

        SparklineFrameSnapshot g_sparkSnap = {};
        SparklineAnimState g_sparkAnim = {};

        void RenderEquitySparklineBg(UI::Element* el)
        {
            if (!g_sparkSnap.Valid) return;
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w < 40 || h < 24) return;

            Internal::ScratchScope scratch(UI::GetArena());

            const bool dark = Endfield::IsDark();
            const Color topBg = dark ? Endfield::Tokens::DarkStatTop : Color(0xF9F9F6);
            const Color botBg = dark ? Endfield::Tokens::DarkStatBot : Color(0xEEEEE8);
            Endfield::DrawChamferPlate(r, topBg, botBg, Endfield::RingColor(), 10.0f, true);
            Endfield::DrawLCorner(r, dark ? Color(0x6C6F75) : Color(0x767772), 8, false);

            const Color gridCol = dark ? Endfield::Tokens::DarkGrid : Endfield::Tokens::LightGrid;
            for (i32 i = 1; i <= 4; i++)
            {
                const i32 gx = r.Left + (w * i) / 5;
                Renderer::FillRect({gx, r.Top + 14, gx + 1, r.Bottom - 1}, gridCol);
            }
            Renderer::FillRect({r.Left + 1, r.Top + h / 2 + 4, r.Right - 1, r.Top + h / 2 + 5}, gridCol);

            // Crisp chamfered StatPlate-matched header label ("05 // 权益曲线" / "05 // EQUITY")
            const Internal::ChartRuntimeState& rt = Internal::RuntimeState();
            const bool isZh =
                rt.RenderEng ? Trade::IsZh(rt.RenderEng->Language) : (rt.RenderVs ? rt.RenderVs->UseChinese : g_sparkSnap.FallbackZh);
            const SChar* hdrLbl = isZh ? S("05 // 权益曲线") : S("05 // EQUITY");
            Renderer::DrawString(FrameText(hdrLbl), {r.Left + 10, r.Top + 2, r.Right - 16, r.Top + 16}, Endfield::SteelText(),
                                 Internal::TabularFont(Endfield::FontForText(hdrLbl, true), 9), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Hidden);

            const u32 n = g_sparkSnap.Count;
            if (n < 2 || !g_sparkSnap.Equity || !g_sparkSnap.Baseline) return;

            f64 targetLo = g_sparkSnap.Equity[0];
            f64 targetHi = g_sparkSnap.Equity[0];
            for (u32 i = 0; i < n; i++)
            {
                targetLo = Internal::MinF(targetLo, Internal::MinF(g_sparkSnap.Equity[i], g_sparkSnap.Baseline[i]));
                targetHi = Internal::MaxF(targetHi, Internal::MaxF(g_sparkSnap.Equity[i], g_sparkSnap.Baseline[i]));
            }
            const f64 pad = Internal::MaxF(10.0, (targetHi - targetLo) * 0.22);
            targetLo -= pad;
            targetHi += pad;

            const f32 dt = Internal::SampleFrameDt();
            const bool reduced = Internal::IsMotionReduced();
            bool sparkMoving = false;
            if (!g_sparkAnim.Initialized || fabs(g_sparkAnim.BoundInitialEq - g_sparkSnap.InitialEquityUsdt) > 0.01 || reduced)
            {
                g_sparkAnim.BoundInitialEq = g_sparkSnap.InitialEquityUsdt;
                g_sparkAnim.AnimLo = targetLo;
                g_sparkAnim.AnimHi = targetHi;
                g_sparkAnim.AnimLastEq = g_sparkSnap.Equity[n - 1];
                g_sparkAnim.Initialized = true;
            }
            else
            {
                const f64 tSpan = Internal::MaxF(1.0, targetHi - targetLo);
                const f64 eps = Internal::MaxF(1e-4, tSpan * 0.002);
                Internal::DampF64(g_sparkAnim.AnimLo, targetLo, 16.0, dt, eps, reduced, sparkMoving);
                Internal::DampF64(g_sparkAnim.AnimHi, targetHi, 16.0, dt, eps, reduced, sparkMoving);
                Internal::DampF64(g_sparkAnim.AnimLastEq, g_sparkSnap.Equity[n - 1], 18.0, dt, eps, reduced, sparkMoving);
            }

            const f64 lo = g_sparkAnim.AnimLo;
            const f64 span = Internal::MaxF(1.0, g_sparkAnim.AnimHi - lo);
            auto mapY = [&](f64 val) -> f32
            {
                const f64 t = (val - lo) / span;
                return (f32)(r.Bottom - 3) - (f32)(h - 19) * (f32)t;
            };

            const Rect32 innerClip = {r.Left + 1, r.Top + 14, r.Right - 1, r.Bottom - 1};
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
                yBase[i] = mapY(g_sparkSnap.Baseline[i]);
                yEq[i] = mapY(i + 1 == n ? g_sparkAnim.AnimLastEq : g_sparkSnap.Equity[i]);
                if (yEq[i] < minEqY) minEqY = yEq[i];
            }
            Internal::ComputeMonotoneTangents(scratch.Arena(), xs, yBase, n, tBase);
            Internal::ComputeMonotoneTangents(scratch.Arena(), xs, yEq, n, tEq);

            Renderer::PathBuilder baseLine(UI::GetArena(), n * 2 + 4);
            Renderer::PathBuilder eqLine(UI::GetArena(), n * 2 + 4);
            Internal::AppendMonotoneCubicForward(baseLine, xs, yBase, tBase, n, true);
            Internal::AppendMonotoneCubicForward(eqLine, xs, yEq, tEq, n, true);
            const Renderer::PathView eqAreaView =
                Internal::BuildFlattenedMonotoneAreaPoly(UI::GetArena(), xs, yEq, tEq, n, (f32)(r.Bottom - 1));

            const bool profitable = g_sparkSnap.TotalEquityUsdt >= g_sparkSnap.InitialEquityUsdt - 0.01;
            const Color traceCol = profitable ? (dark ? Endfield::Tokens::Yellow : Color(0x9E8600)) : Endfield::NegativeInk();
            const Color fillCol = profitable ? (dark ? Endfield::Tokens::Yellow : Endfield::Tokens::YellowLow) : Endfield::Tokens::Red;

            Renderer::DrawPath(
                baseLine.View(),
                Renderer::PathStyle{}.Stroke(Endfield::CyanInk().WithOpacity(0.62f), 1.1f).Join(Renderer::PathStrokeJoin::Round));

            const i32 topBand = Internal::ClampI32((i32)floorf(minEqY) - 1, innerClip.Top, innerClip.Bottom);
            Internal::DrawLayeredAreaFill(eqAreaView, {innerClip.Left, topBand, innerClip.Right, innerClip.Bottom}, fillCol, 0.30f, 0.02f,
                                          true, 5);

            Renderer::DrawPath(eqLine.View(), Renderer::PathStyle{}.Stroke(traceCol, 1.65f).Join(Renderer::PathStrokeJoin::Round));

            Renderer::FillEllipse(xs[n - 1], yEq[n - 1], 2.4f, 2.4f, traceCol);
            Renderer::PopClipRect();

            if (sparkMoving) UI::RequestNextFrame(UI::FrameReason::Animation);
        }
    } // namespace

    void BuildEquitySparkline(const SChar* id, const PaperLedger& ledger)
    {
        const i32 rawCount = Internal::MinI32((i32)ledger.CurveCount, (i32)MaxEquitySamples);
        const u32 n = rawCount > 0 ? (u32)rawCount : 0u;
        SArena* frameArena = UI::GetArena();

        g_sparkSnap.Valid = true;
        g_sparkSnap.FallbackZh = Endfield::HasCjk(ledger.Name);
        g_sparkSnap.InitialEquityUsdt = ledger.InitialEquityUsdt;
        g_sparkSnap.TotalEquityUsdt = ledger.TotalEquityUsdt;
        g_sparkSnap.Count = n;
        g_sparkSnap.Equity = n > 0 ? SArena_PushCopy<f64>(frameArena, ledger.EquityCurve, n) : nullptr;
        g_sparkSnap.Baseline = n > 0 ? SArena_PushCopy<f64>(frameArena, ledger.BaselineCurve, n) : nullptr;

        UI::MakeElement(id, UI::ElementOptions{}
                                .Width(UI::SizePixels(172))
                                .Height(UI::SizePixels(56))
                                .PixelSnapping(false)
                                .RenderBackground(RenderEquitySparklineBg));
    }
} // namespace Trade::Charts
