//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/editor_serial_frame_admission.hpp"

#include <utility>

namespace altraw {

EditorSerialFrameAdmission::EditorSerialFrameAdmission()
    : clock_(std::make_shared<SteadyEditorMonotonicClock>()) {}

void EditorSerialFrameAdmission::SetClock(std::shared_ptr<IEditorMonotonicClock> clock) {
  clock_ = clock ? std::move(clock) : std::make_shared<SteadyEditorMonotonicClock>();
}

void EditorSerialFrameAdmission::SetDisplayFrameClock(
    std::shared_ptr<IEditorDisplayFrameClock> display_clock) {
  display_clock_ = std::move(display_clock);
}

void EditorSerialFrameAdmission::SetRenderStartHandler(std::function<void()> handler) {
  render_start_handler_ = std::move(handler);
}

auto EditorSerialFrameAdmission::NowNs() const -> std::int64_t {
  return clock_ ? clock_->NowNs() : 0;
}

auto EditorSerialFrameAdmission::TryBeginCycle(bool interactive) -> bool {
  if (holding_ownership_) {
    return false;
  }
  if (interactive) {
    if (display_clock_ && !render_start_ready_) {
      if (!render_start_requested_) {
        render_start_requested_ = true;
        display_clock_->RequestRenderStart(render_durations_.Get(), render_start_handler_);
      }
      return false;
    }
    render_start_ready_ = false;
    interactive_start_times_ns_.push_back(NowNs());
  }
  holding_ownership_    = true;
  cycle_is_interactive_ = interactive;
  inflight_request_id_  = 0;
  return true;
}

void EditorSerialFrameAdmission::NoteRenderStart() {
  render_start_requested_ = false;
  render_start_ready_     = true;
  last_render_start_ns_   = NowNs();
}

void EditorSerialFrameAdmission::NoteScheduledRequest(std::uint64_t request_id) {
  inflight_request_id_ = request_id;
}

void EditorSerialFrameAdmission::AbortCycle() {
  if (!holding_ownership_) {
    return;
  }
  render_start_ready_ = render_start_ready_ || cycle_is_interactive_;
  ReleaseCycle();
}

auto EditorSerialFrameAdmission::CompleteIfMatches(std::uint64_t request_id, bool published_frame)
    -> bool {
  if (!holding_ownership_) {
    return false;
  }
  if (inflight_request_id_ == 0 || request_id != inflight_request_id_) {
    return false;
  }
  if (cycle_is_interactive_) {
    if (published_frame) {
      render_durations_.Note(NowNs() - interactive_start_times_ns_.back());
    } else {
      render_start_ready_ = true;
    }
  }
  ReleaseCycle();
  return true;
}

void EditorSerialFrameAdmission::ReleaseCycle() {
  holding_ownership_    = false;
  cycle_is_interactive_ = false;
  inflight_request_id_  = 0;
}

}  // namespace altraw
