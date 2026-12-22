//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "app/editor_display_frame_clock.hpp"
#include "app/editor_monotonic_clock.hpp"

namespace altraw {

/**
 * @brief One-writer admission for consume/apply/render cycles.
 *
 * Owns whether a pending-input consume cycle is in flight and the start of each Interactive cycle
 * on the display frames. Does not own the pending-input queue, history, or coordinator.
 *
 * @thread_safety Session owner thread only.
 */
class EditorSerialFrameAdmission {
 public:
  EditorSerialFrameAdmission();

  void               SetClock(std::shared_ptr<IEditorMonotonicClock> clock);

  /// The display frames that start the Interactive cycles. Without a clock (no window shows the
  /// frames) an Interactive cycle starts at once. A start that the previous clock still owes
  /// arrives and starts the next Interactive cycle.
  void               SetDisplayFrameClock(std::shared_ptr<IEditorDisplayFrameClock> display_clock);

  /// @p handler runs on a thread of the display clock, possibly after this object is destroyed. It
  /// posts @ref NoteRenderStart and the next consume to the session owner.
  void               SetRenderStartHandler(std::function<void()> handler);

  [[nodiscard]] auto clock() const -> const std::shared_ptr<IEditorMonotonicClock>& {
    return clock_;
  }
  [[nodiscard]] auto NowNs() const -> std::int64_t;

  /// True between TryBeginCycle success and matching CompleteIfMatches / AbortCycle.
  [[nodiscard]] auto HoldsOwnership() const -> bool { return holding_ownership_; }

  [[nodiscard]] auto inflight_request_id() const -> std::uint64_t { return inflight_request_id_; }

  [[nodiscard]] auto cycle_is_interactive() const -> bool { return cycle_is_interactive_; }

  /**
   * @brief Try to start one consume/render cycle.
   *
   * An Interactive cycle needs the start of a display frame: without one this function requests it
   * from the display clock, and the render start handler brings the next consume. Non-Interactive
   * cycles start at once.
   *
   * @return false when ownership is already held or an Interactive cycle waits for its start.
   */
  auto TryBeginCycle(bool interactive) -> bool;

  /// The display clock called the requested start: the next Interactive cycle can begin.
  void               NoteRenderStart();

  /// Remember the coordinator request id that releases this cycle.
  void NoteScheduledRequest(std::uint64_t request_id);

  /// Failed apply/route: drop ownership. The next Interactive cycle uses the same start.
  void AbortCycle();

  /**
   * @brief Release ownership when @p request_id matches the inflight consume.
   *
   * The duration of a published Interactive cycle tells the display clock how early the next one
   * starts. An abandoned (failed/cancelled) Interactive cycle leaves its start to the next one, so
   * the next batch begins as soon as the owner is free.
   *
   * @return true when this completion ended the current cycle.
   */
  auto CompleteIfMatches(std::uint64_t request_id, bool published_frame = true) -> bool;

  [[nodiscard]] auto interactive_start_times_ns() const -> const std::vector<std::int64_t>& {
    return interactive_start_times_ns_;
  }
  /// Zero before the first start from a display clock. Same clock as @ref NowNs.
  [[nodiscard]] auto last_render_start_ns() const -> std::int64_t { return last_render_start_ns_; }

 private:
  void                                      ReleaseCycle();

  std::shared_ptr<IEditorMonotonicClock>    clock_;
  std::shared_ptr<IEditorDisplayFrameClock> display_clock_;
  std::function<void()>                     render_start_handler_;
  RecentMaximumDuration                     render_durations_;
  /// The display clock has a request that it has not answered yet.
  bool                                      render_start_requested_ = false;
  /// The display clock gave a start that no Interactive cycle has used yet.
  bool                                      render_start_ready_     = false;
  std::int64_t                              last_render_start_ns_   = 0;
  bool                                      holding_ownership_      = false;
  bool                                      cycle_is_interactive_   = false;
  std::uint64_t                             inflight_request_id_    = 0;
  std::vector<std::int64_t>                 interactive_start_times_ns_;
};

}  // namespace altraw
