#pragma once
#include "loopui/loopui.h"

namespace Endfield
{
    namespace Detail
    {
        inline f32 Clamp01(f32 v)
        {
            return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        }

        void DrawChamferPlateInternal(Rect32 rect, Color topColor, Color bottomColor, Color borderColor, f32 cutPx, Color specularColor);
    } // namespace Detail
} // namespace Endfield
