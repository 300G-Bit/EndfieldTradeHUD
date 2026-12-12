#pragma once
#include "services/ai/ai_copilot.h"

namespace Trade::Ai::Detail
{
    inline f64 MaxD(f64 a, f64 b)
    {
        return a > b ? a : b;
    }
    inline f64 MinD(f64 a, f64 b)
    {
        return a < b ? a : b;
    }

    f64 RoundToTick(f64 px, f64 tick);
    const SChar* LocalizeCustomSourceTag(const SChar* customNote, bool zh);
} // namespace Trade::Ai::Detail
