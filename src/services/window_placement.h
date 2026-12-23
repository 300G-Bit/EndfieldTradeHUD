#pragma once
#include "core/trade_types.h"

namespace Trade::WindowPlacement
{
    void ApplySaved(const WindowPlacementState& saved, i32 minWidth = 640, i32 minHeight = 480);
    void TrackLive(WindowPlacementState* ioState, i32 minWidth = 640, i32 minHeight = 480);
    void CaptureOnShutdown(WindowPlacementState* ioState, i32 minWidth = 640, i32 minHeight = 480);

    // Cross-process & multi-window helpers for detached native OS indicator windows
    bool CaptureForeignWindow(void* nativeHwnd, u32 expectedPid, WindowPlacementState* ioState, i32 minWidth = 360, i32 minHeight = 160);
    WindowPlacementState BuildClampedPopupPlacement(bool placeAtCursor, i32 staggerOffsetX, i32 staggerOffsetY, i32 width, i32 height,
                                                    i32 minWidth = 360, i32 minHeight = 160);
} // namespace Trade::WindowPlacement
