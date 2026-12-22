//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

class QQuickWindow;

namespace altraw::editor_rhi {

/// Starts the frames of a Qt Quick window on Vulkan at the vertical blank of its monitor (#1263).
///
/// Qt Quick on Direct3D starts a frame when its DXGI thread reports a vertical blank; no thread
/// waits inside the frame. On Vulkan Qt Quick has no such thread: the swapchain limits the frame
/// rate, and the wait happens in beginFrame while the GUI thread is locked for the scene graph
/// synchronization. The GUI thread then loses most of each display period: pointer steps and
/// preview requests wait with it, and frame periods alternate between short and long.
///
/// This gate gives a Vulkan window the Direct3D behaviour. Its update request timer has no idle
/// time, and each update request is held until the next vertical blank of the monitor that shows
/// the window. The window presents with synchronization (swap interval 1), which cannot tear. When
/// a frame had to wait for a swapchain image, the next update request is held for one more
/// vertical blank, so that the display empties the queue and the later frames do not wait.
///
/// Call before the window is shown. The gate is a child object of the window.
void InstallVblankUpdateGate(QQuickWindow* window);

/// Process settings of the gate; call before the first window requests an update.
void PrepareVblankUpdateGate();

}  // namespace altraw::editor_rhi
