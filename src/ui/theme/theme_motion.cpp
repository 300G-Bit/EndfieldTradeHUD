#include "loopui/loopui.h"
#include "ui/theme/obsidian_theme.h"
#include "ui/theme/theme_internal.h"
#include <cmath>

namespace Obsidian
{
    namespace
    {
        constexpr u64 kMaxStepUs = 16667ull; // Match Argus LiveMotions MAX_STEP (60Hz cap prevents skips on slow frames)
        constexpr u32 kStateCap = 512u;      // Power of 2
        constexpr u32 kEntranceCap = 64u;
        constexpr u32 kFlipCap = 32u;
        constexpr u32 kPillCap = 256u;
        constexpr u64 kHoverKeySalt = 0x9E3779B97F4A7C15ull;

        struct StateSlot
        {
            u64 Key;
            f32 From;
            f32 Value;
            f32 Target;
            f32 DurationUs;
            u64 ElapsedUs;
            u64 LastTickUs;
            u32 LastFrame;
            u8 Curve;
            bool Active;
        };
        static_assert(__is_trivially_destructible(StateSlot));

        struct EntranceSlot
        {
            u64 Key;
            u64 Token;
            f32 DurationUs;
            u64 ElapsedUs;
            u64 LastTickUs;
            u32 LastFrame;
            bool Running;
        };
        static_assert(__is_trivially_destructible(EntranceSlot));

        struct FlipSlot
        {
            u64 GroupKey;
            u64 ActiveItemId;
            f32 LastItemPos;
            f32 FromOffset;
            f32 DurationUs;
            u64 ElapsedUs;
            u64 LastTickUs;
            u32 LastFrame;
            bool Running;
        };
        static_assert(__is_trivially_destructible(FlipSlot));

        struct PillVisualSlot
        {
            u64 ElementId;
            u32 Frame;
            f32 ActiveT;
            bool Active;
            bool OverlayAccent;
            bool DarkBezel;
        };
        static_assert(__is_trivially_destructible(PillVisualSlot));

        StateSlot g_states[kStateCap] = {};
        EntranceSlot g_entrances[kEntranceCap] = {};
        FlipSlot g_flips[kFlipCap] = {};
        PillVisualSlot g_pills[kPillCap] = {};
        bool g_animQueuedThisFrame = false;
        u32 g_animQueuedFrame = 0xFFFFFFFFu;

        void RequestAnimFrameOnce()
        {
            const u32 curFrame = UI::GetCurrentFrame();
            if (!g_animQueuedThisFrame || g_animQueuedFrame != curFrame)
            {
                g_animQueuedThisFrame = true;
                g_animQueuedFrame = curFrame;
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }
        }

        f32 EvalBezier(f32 x1, f32 y1, f32 x2, f32 y2, f32 t) noexcept
        {
            const f32 ct = Detail::Clamp01(t);
            if (ct <= 0.0f) return 0.0f;
            if (ct >= 1.0f) return 1.0f;

            auto sample = [](f32 a, f32 b, f32 s) -> f32
            {
                const f32 u = 1.0f - s;
                return 3.0f * u * u * s * a + 3.0f * u * s * s * b + s * s * s;
            };

            f32 lo = 0.0f;
            f32 hi = 1.0f;
            for (u32 i = 0; i < 16u; i++)
            {
                const f32 mid = 0.5f * (lo + hi);
                if (sample(x1, x2, mid) < ct)
                    lo = mid;
                else
                    hi = mid;
            }
            return sample(y1, y2, 0.5f * (lo + hi));
        }

        f32 EvalCurve(Motion::Curve curve, f32 t) noexcept
        {
            switch (curve)
            {
            case Motion::Curve::EaseEnter:
                return Motion::EaseEnter(t);
            case Motion::Curve::EaseMove:
                return Motion::EaseMove(t);
            case Motion::Curve::Linear:
                return Detail::Clamp01(t);
            case Motion::Curve::EaseOut:
            default:
                return Motion::EaseOut(t);
            }
        }

        u64 ComputeStepUs(u64 lastTickUs, u64 nowUs) noexcept
        {
            if (lastTickUs == 0 || nowUs <= lastTickUs) return 0ull;
            const u64 delta = nowUs - lastTickUs;
            return delta > kMaxStepUs ? kMaxStepUs : delta;
        }

        StateSlot* FindOrAllocStateSlot(u64 key, u32 curFrame, bool* outCreated)
        {
            const u32 mask = kStateCap - 1u;
            const u32 base = (u32)((key ^ (key >> 32)) * 2654435761u) & mask;
            u32 fallbackIdx = base;
            u32 oldestAge = 0u;

            for (u32 p = 0; p < 16u; p++)
            {
                const u32 idx = (base + p) & mask;
                StateSlot& slot = g_states[idx];
                if (slot.Key == key && slot.LastFrame != 0u)
                {
                    if (outCreated) *outCreated = false;
                    return &slot;
                }
                const u32 age = (slot.LastFrame == 0u) ? 0xFFFFFFFFu : (curFrame - slot.LastFrame);
                if (age > oldestAge)
                {
                    oldestAge = age;
                    fallbackIdx = idx;
                    if (slot.LastFrame == 0u) break;
                }
            }
            if (outCreated) *outCreated = true;
            StateSlot& chosen = g_states[fallbackIdx];
            chosen = {};
            chosen.Key = key;
            return &chosen;
        }
    } // namespace

    namespace Motion
    {
        bool IsInstant() noexcept
        {
            return UI::IsAutomated() || UI::GetEnvironment().ReducedMotion || UI::Settings::IsMotionReduced();
        }

        f32 EaseOut(f32 t) noexcept
        {
            return EvalBezier(0.1f, 0.9f, 0.2f, 1.0f, t);
        }

        f32 EaseEnter(f32 t) noexcept
        {
            return EvalBezier(0.33f, 1.0f, 0.68f, 1.0f, t);
        }

        f32 EaseMove(f32 t) noexcept
        {
            return EvalBezier(0.33f, 0.0f, 0.1f, 1.0f, t);
        }

        f32 SampleState(u64 key, f32 target, f32 durationMs, Curve curve)
        {
            if (key == 0u) return target;
            const u32 curFrame = UI::GetCurrentFrame();
            const u64 nowUs = UI::GetFrameTimeUs();
            bool created = false;
            StateSlot* slot = FindOrAllocStateSlot(key, curFrame, &created);

            if (IsInstant() || durationMs <= 1.0f)
            {
                slot->From = target;
                slot->Value = target;
                slot->Target = target;
                slot->DurationUs = 0.0f;
                slot->ElapsedUs = 0ull;
                slot->LastTickUs = nowUs;
                slot->LastFrame = curFrame ? curFrame : 1u;
                slot->Curve = (u8)curve;
                slot->Active = false;
                return target;
            }

            if (created)
            {
                slot->From = target;
                slot->Value = target;
                slot->Target = target;
                slot->DurationUs = durationMs * 1000.0f;
                slot->ElapsedUs = 0ull;
                slot->LastTickUs = nowUs;
                slot->LastFrame = curFrame ? curFrame : 1u;
                slot->Curve = (u8)curve;
                slot->Active = false;
                return target;
            }

            const u32 safeFrame = curFrame ? curFrame : 1u;
            if (fabsf(slot->Target - target) > 1e-4f)
            {
                slot->From = slot->Value;
                slot->Target = target;
                slot->DurationUs = durationMs * 1000.0f;
                slot->ElapsedUs = 0ull;
                slot->LastTickUs = nowUs;
                slot->Curve = (u8)curve;
                slot->Active = fabsf(slot->Target - slot->From) > 1e-4f;
            }
            else if (slot->Active && slot->LastFrame != safeFrame)
            {
                slot->ElapsedUs += ComputeStepUs(slot->LastTickUs, nowUs);
                slot->LastTickUs = nowUs;
            }

            slot->LastFrame = safeFrame;
            if (!slot->Active)
            {
                slot->Value = slot->Target;
                return slot->Value;
            }

            const f32 rawT = (slot->DurationUs > 1.0f) ? ((f32)slot->ElapsedUs / slot->DurationUs) : 1.0f;
            if (rawT >= 1.0f)
            {
                slot->Value = slot->Target;
                slot->Active = false;
                return slot->Value;
            }

            const f32 eased = EvalCurve((Curve)slot->Curve, rawT);
            slot->Value = slot->From + (slot->Target - slot->From) * eased;
            if (fabsf(slot->Target - slot->Value) <= 0.0015f)
            {
                slot->Value = slot->Target;
                slot->Active = false;
                return slot->Value;
            }

            RequestAnimFrameOnce();
            return slot->Value;
        }

        f32 SampleHover(const UI::Element* el, f32 durationMs)
        {
            if (!el) return 0.0f;
            const bool isHot = el->State.IsHot != 0u;
            return SampleState(el->ID.Value ^ kHoverKeySalt, isHot ? 1.0f : 0.0f, durationMs, Curve::EaseOut);
        }

        f32 SampleEntrance(u64 key, u64 token, f32 durationMs, bool startAtOneIfUnseen)
        {
            if (key == 0u || IsInstant() || durationMs <= 1.0f) return 1.0f;
            const u32 curFrame = UI::GetCurrentFrame();
            const u32 safeFrame = curFrame ? curFrame : 1u;
            const u64 nowUs = UI::GetFrameTimeUs();

            u32 slotIdx = kEntranceCap;
            u32 oldestIdx = 0u;
            u32 oldestAge = 0u;
            for (u32 i = 0; i < kEntranceCap; i++)
            {
                if (g_entrances[i].Key == key && g_entrances[i].LastFrame != 0u)
                {
                    slotIdx = i;
                    break;
                }
                const u32 age = (g_entrances[i].LastFrame == 0u) ? 0xFFFFFFFFu : (safeFrame - g_entrances[i].LastFrame);
                if (age > oldestAge)
                {
                    oldestAge = age;
                    oldestIdx = i;
                }
            }

            if (slotIdx == kEntranceCap)
            {
                EntranceSlot& slot = g_entrances[oldestIdx];
                slot = {};
                slot.Key = key;
                slot.Token = token;
                slot.DurationUs = durationMs * 1000.0f;
                slot.ElapsedUs = 0ull;
                slot.LastTickUs = nowUs;
                slot.LastFrame = safeFrame;
                slot.Running = (!startAtOneIfUnseen || token != 0u);
                if (!slot.Running) return 1.0f;
                RequestAnimFrameOnce();
                return 0.0f;
            }

            EntranceSlot& slot = g_entrances[slotIdx];
            if (slot.Token != token)
            {
                slot.Token = token;
                slot.DurationUs = durationMs * 1000.0f;
                slot.ElapsedUs = 0ull;
                slot.LastTickUs = nowUs;
                slot.Running = true;
            }
            else if (slot.Running && slot.LastFrame != safeFrame)
            {
                slot.ElapsedUs += ComputeStepUs(slot.LastTickUs, nowUs);
                slot.LastTickUs = nowUs;
            }
            slot.LastFrame = safeFrame;

            if (!slot.Running) return 1.0f;
            const f32 rawT = (slot.DurationUs > 1.0f) ? ((f32)slot.ElapsedUs / slot.DurationUs) : 1.0f;
            if (rawT >= 1.0f)
            {
                slot.Running = false;
                return 1.0f;
            }
            RequestAnimFrameOnce();
            return EaseEnter(rawT);
        }

        void ApplySlideEntrance(UI::Element& el, f32 progress, f32 offsetYPx, f32 offsetXPx, f32 minOpacity)
        {
            const f32 p = Detail::Clamp01(progress);
            const f32 remain = 1.0f - p;
            if (remain <= 0.002f) return;
            const f32 minOp = Detail::Clamp01(minOpacity);
            el.Style.Opacity *= (minOp + (1.0f - minOp) * p);
            // Translation-only so LoopUI keeps ClearType subpixel AA active throughout the slide
            el.VisualTransform.TranslateX += remain * offsetXPx;
            el.VisualTransform.TranslateY += remain * offsetYPx;
        }

        bool TrackFlip1D(u64 groupKey, u64 activeItemId, f32 itemPos, f32* outGlideOffset, f32 durationMs)
        {
            if (outGlideOffset) *outGlideOffset = 0.0f;
            if (groupKey == 0u || IsInstant() || durationMs <= 1.0f) return false;

            const u32 curFrame = UI::GetCurrentFrame();
            const u32 safeFrame = curFrame ? curFrame : 1u;
            const u64 nowUs = UI::GetFrameTimeUs();

            u32 slotIdx = kFlipCap;
            u32 oldestIdx = 0u;
            u32 oldestAge = 0u;
            for (u32 i = 0; i < kFlipCap; i++)
            {
                if (g_flips[i].GroupKey == groupKey && g_flips[i].LastFrame != 0u)
                {
                    slotIdx = i;
                    break;
                }
                const u32 age = (g_flips[i].LastFrame == 0u) ? 0xFFFFFFFFu : (safeFrame - g_flips[i].LastFrame);
                if (age > oldestAge)
                {
                    oldestAge = age;
                    oldestIdx = i;
                }
            }

            if (slotIdx == kFlipCap)
            {
                FlipSlot& slot = g_flips[oldestIdx];
                slot = {};
                slot.GroupKey = groupKey;
                slot.ActiveItemId = activeItemId;
                slot.LastItemPos = itemPos;
                slot.LastTickUs = nowUs;
                slot.LastFrame = safeFrame;
                return false;
            }

            FlipSlot& slot = g_flips[slotIdx];
            if (slot.ActiveItemId != activeItemId)
            {
                f32 curOffset = 0.0f;
                if (slot.Running && slot.DurationUs > 1.0f)
                {
                    const f32 prevT = Detail::Clamp01((f32)slot.ElapsedUs / slot.DurationUs);
                    curOffset = slot.FromOffset * (1.0f - EaseOut(prevT));
                }
                slot.FromOffset = (slot.LastItemPos + curOffset) - itemPos;
                slot.ActiveItemId = activeItemId;
                slot.LastItemPos = itemPos;
                slot.DurationUs = durationMs * 1000.0f;
                slot.ElapsedUs = 0ull;
                slot.LastTickUs = nowUs;
                slot.Running = fabsf(slot.FromOffset) > 0.5f;
            }
            else if (slot.Running && slot.LastFrame != safeFrame)
            {
                slot.ElapsedUs += ComputeStepUs(slot.LastTickUs, nowUs);
                slot.LastTickUs = nowUs;
                slot.LastItemPos = itemPos;
            }
            else
            {
                slot.LastItemPos = itemPos;
            }
            slot.LastFrame = safeFrame;

            if (!slot.Running) return false;
            const f32 rawT = (slot.DurationUs > 1.0f) ? ((f32)slot.ElapsedUs / slot.DurationUs) : 1.0f;
            if (rawT >= 1.0f)
            {
                slot.Running = false;
                return false;
            }
            const f32 offset = slot.FromOffset * (1.0f - EaseOut(rawT));
            if (fabsf(offset) <= 0.25f)
            {
                slot.Running = false;
                return false;
            }
            if (outGlideOffset) *outGlideOffset = offset;
            RequestAnimFrameOnce();
            return true;
        }
    } // namespace Motion

    namespace Detail
    {
        void RecordPillVisual(u64 elementId, f32 activeT, bool active, bool overlayAccent, bool darkBezel)
        {
            if (elementId == 0u) return;
            const u32 curFrame = UI::GetCurrentFrame();
            const u32 mask = kPillCap - 1u;
            const u32 base = (u32)((elementId ^ (elementId >> 32)) * 2654435761u) & mask;
            u32 fallbackIdx = base;
            u32 oldestAge = 0u;
            for (u32 p = 0; p < 8u; p++)
            {
                const u32 idx = (base + p) & mask;
                PillVisualSlot& slot = g_pills[idx];
                if (slot.ElementId == elementId)
                {
                    slot = {elementId, curFrame, Clamp01(activeT), active, overlayAccent, darkBezel};
                    return;
                }
                const u32 age = (slot.Frame == 0u) ? 0xFFFFFFFFu : (curFrame - slot.Frame);
                if (age > oldestAge)
                {
                    oldestAge = age;
                    fallbackIdx = idx;
                    if (slot.Frame == 0u) break;
                }
            }
            g_pills[fallbackIdx] = {elementId, curFrame, Clamp01(activeT), active, overlayAccent, darkBezel};
        }

        bool QueryPillVisual(u64 elementId, f32* outActiveT, bool* outActive, bool* outOverlayAccent, bool* outDarkBezel)
        {
            if (elementId == 0u) return false;
            const u32 mask = kPillCap - 1u;
            const u32 base = (u32)((elementId ^ (elementId >> 32)) * 2654435761u) & mask;
            for (u32 p = 0; p < 8u; p++)
            {
                const u32 idx = (base + p) & mask;
                const PillVisualSlot& slot = g_pills[idx];
                if (slot.ElementId == elementId)
                {
                    if (outActiveT) *outActiveT = slot.ActiveT;
                    if (outActive) *outActive = slot.Active;
                    if (outOverlayAccent) *outOverlayAccent = slot.OverlayAccent;
                    if (outDarkBezel) *outDarkBezel = slot.DarkBezel;
                    return true;
                }
            }
            return false;
        }
    } // namespace Detail
} // namespace Obsidian
