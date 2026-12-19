#pragma once
#include "core/trade_types.h"

namespace Trade::WindowPlacement
{
    void ApplySaved(const WindowPlacementState& saved);
    void TrackLive(WindowPlacementState* ioState);
    void CaptureOnShutdown(WindowPlacementState* ioState);
} // namespace Trade::WindowPlacement
