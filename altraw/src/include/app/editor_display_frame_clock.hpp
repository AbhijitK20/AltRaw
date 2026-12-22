//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace altraw {

/// The longest of the last durations: the time that the next work of the same kind needs, also when
/// single durations differ. 0 without a duration.
class RecentMaximumDuration {
 public:
  void Note(std::int64_t duration_ns) {
    durations_ns_[next_] = std::max<std::int64_t>(duration_ns, 0);
    next_                = (next_ + 1) % durations_ns_.size();
  }
  [[nodiscard]] auto Get() const -> std::int64_t {
    return *std::max_element(durations_ns_.begin(), durations_ns_.end());
  }

 private:
  std::array<std::int64_t, 8> durations_ns_{};
  std::size_t                 next_ = 0;
};

/**
 * @brief The display frames of the window that shows the editor viewport.
 *
 * The session asks for the start of each interactive render, so one display frame takes the newest
 * input, renders, and is shown at the next vertical blank (#1653, phase P3).
 */
class IEditorDisplayFrameClock {
 public:
  virtual ~IEditorDisplayFrameClock()                                                  = default;

  /**
   * @brief Call @p start once, at the latest time at which a render of @p render_ns still reaches
   * the next display frame that has no render yet.
   *
   * A render that takes a whole display period or longer, or one of unknown duration (0), starts at
   * once. A clock that stops calls the @p start that waits.
   *
   * @param render_ns Expected time from the start to the finished frame.
   * @param start Called on a thread of the clock, or on the calling thread. It must not block.
   *
   * @pre No earlier request waits for its @p start.
   * @thread_safety Any thread.
   */
  virtual void RequestRenderStart(std::int64_t render_ns, std::function<void()> start) = 0;
};

}  // namespace altraw
