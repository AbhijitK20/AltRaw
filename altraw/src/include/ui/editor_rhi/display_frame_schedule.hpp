//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

#include "app/editor_display_frame_clock.hpp"

namespace altraw::editor_rhi {

/**
 * @brief Start times of the window frames and of the renders of one display, in nanoseconds.
 *
 * DWM takes the newest finished frame of a window at the vertical blank of its composition. A
 * window frame therefore starts its own duration and the present margin before it. A render
 * starts its own duration and @ref kRenderMarginNs before the window frame that shows it. The
 * calculation has no clock of its own: each function takes the time.
 */
class DisplayFrameSchedule {
 public:
  /// From the present of a window frame to the vertical blank: the GPU work of the frame and the
  /// start of the composition. With 3 ms DWM missed 14 to 18 of 160 frames on an RTX 3080 Laptop
  /// GPU, with 5 ms as few as without a clock (plan section 9.10).
  static constexpr std::int64_t kPresentMarginNs             = 5'000'000;
  /// The same for a screen on another adapter than the one that renders the window: DWM copies the
  /// frame to the adapter of the screen first. With 5 ms it missed 19 of 160 frames of the RTX
  /// 3080 Laptop GPU on the screen of the Iris Xe, with 7 ms 2.
  static constexpr std::int64_t kOtherAdapterPresentMarginNs = 7'000'000;
  /// From the finished render to the window frame: the way to the GUI thread.
  static constexpr std::int64_t kRenderMarginNs              = 1'000'000;

  /// @param vblank_ns A vertical blank of the composition, past or future; null when the display
  /// reports none. The starts then keep only the distance of one period.
  void SetDisplay(std::int64_t period_ns, std::optional<std::int64_t> vblank_ns) {
    period_ns_ = std::max<std::int64_t>(period_ns, 1);
    vblank_ns_ = vblank_ns;
  }

  void SetScreenOnRenderAdapter(bool on_render_adapter) {
    present_margin_ns_ = on_render_adapter ? kPresentMarginNs : kOtherAdapterPresentMarginNs;
  }

  /// The time from the start of a window frame to the end of its present.
  void NoteWindowFrameDuration(std::int64_t duration_ns) {
    window_frame_durations_.Note(duration_ns);
  }

  [[nodiscard]] auto NextWindowFrame(std::int64_t now) const -> std::int64_t {
    if (!vblank_ns_) {
      return last_window_frame_ ? std::max(now, *last_window_frame_ + period_ns_) : now;
    }
    return WindowFrameFrom(AfterLast(last_window_frame_, now));
  }

  /// The start of a render of @p render_ns; see IEditorDisplayFrameClock::RequestRenderStart.
  [[nodiscard]] auto NextRender(std::int64_t now, std::int64_t render_ns) const -> std::int64_t {
    if (render_ns <= 0 || render_ns >= period_ns_) {
      return now;
    }
    if (!vblank_ns_) {
      return last_render_ ? std::max(now, *last_render_ + period_ns_) : now;
    }
    const std::int64_t lead = render_ns + kRenderMarginNs;
    return WindowFrameFrom(AfterLast(last_render_target_, now + lead)) - lead;
  }

  void NoteWindowFrame(std::int64_t start) { last_window_frame_ = start; }
  void NoteRender(std::int64_t start, std::int64_t render_ns) {
    last_render_        = start;
    last_render_target_ = start + render_ns + kRenderMarginNs;
  }

 private:
  /// @p time, or a later time that does not name the window frame of @p last again: a frame starts
  /// a little before or after its time, so half a period separates two of them.
  [[nodiscard]] auto AfterLast(std::optional<std::int64_t> last, std::int64_t time) const
      -> std::int64_t {
    return last ? std::max(time, *last + period_ns_ / 2) : time;
  }

  /// The first start of a window frame at or after @p time.
  [[nodiscard]] auto WindowFrameFrom(std::int64_t time) const -> std::int64_t {
    const std::int64_t start = *vblank_ns_ - window_frame_durations_.Get() - present_margin_ns_;
    std::int64_t       count = (time - start) / period_ns_;
    if (start + count * period_ns_ < time) {
      ++count;
    }
    return start + count * period_ns_;
  }

  std::int64_t                period_ns_         = 16'666'667;
  std::int64_t                present_margin_ns_ = kPresentMarginNs;
  std::optional<std::int64_t> vblank_ns_;
  RecentMaximumDuration       window_frame_durations_;
  std::optional<std::int64_t> last_window_frame_;
  std::optional<std::int64_t> last_render_;
  std::optional<std::int64_t> last_render_target_;
};

}  // namespace altraw::editor_rhi
