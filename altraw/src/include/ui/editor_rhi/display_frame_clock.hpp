//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

#include "app/editor_display_frame_clock.hpp"

class QQuickWindow;

namespace altraw::editor_rhi {

/**
 * @brief The one clock of the window frames and of the interactive renders (#1653, phase P3).
 *
 * On Windows the clock follows the composition of DWM. It holds the update requests of the window
 * and starts the window frame shortly before the vertical blank at which DWM takes it, so that the
 * frame has the newest view and the newest render. On Linux and macOS Qt starts the window
 * frames, and the clock starts at most one render for each display period.
 */
class DisplayFrameClock : public IEditorDisplayFrameClock {
 public:
  /// Start the next window frame of the clock with the state of this moment. GUI thread.
  virtual void RequestWindowFrame() = 0;
};

/// Give @p window a clock. The clock stops when the window is destroyed. Call it once, on the GUI
/// thread, before the window is shown. @p render_adapter_luid names the Windows adapter that
/// renders the window: a frame for a screen on another adapter starts earlier.
void               InstallDisplayFrameClock(QQuickWindow*                              window,
                                            std::optional<std::array<std::uint8_t, 8>> render_adapter_luid);

/// The clock of @p window, or null for a window without one. GUI thread.
[[nodiscard]] auto DisplayFrameClockOf(const QQuickWindow* window)
    -> std::shared_ptr<DisplayFrameClock>;

}  // namespace altraw::editor_rhi
