//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <functional>
#include <utility>

#include "app/editor_display_frame_clock.hpp"

namespace altraw::test {

/// A display clock that starts the render when the test says so.
class ManualDisplayFrameClock final : public IEditorDisplayFrameClock {
 public:
  void RequestRenderStart(std::int64_t render_ns, std::function<void()> start) override {
    ++request_count_;
    render_ns_ = render_ns;
    start_     = std::move(start);
  }

  void StartRender() {
    if (const auto start = std::exchange(start_, nullptr)) {
      start();
    }
  }

  [[nodiscard]] auto request_count() const -> int { return request_count_; }
  /// The expected render time of the last request.
  [[nodiscard]] auto render_ns() const -> std::int64_t { return render_ns_; }

 private:
  int                   request_count_ = 0;
  std::int64_t          render_ns_     = 0;
  std::function<void()> start_;
};

}  // namespace altraw::test
