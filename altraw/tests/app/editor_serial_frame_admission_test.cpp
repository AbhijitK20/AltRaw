//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "app/editor_serial_frame_admission.hpp"

#include <gtest/gtest.h>

#include <memory>

#include "app/editor_monotonic_clock.hpp"
#include "support/manual_display_frame_clock.hpp"
#include "support/manual_monotonic_clock.hpp"

namespace altraw {
namespace {

class ManualEditorClock final : public IEditorMonotonicClock {
 public:
  test::ManualMonotonicClock clock;

  [[nodiscard]] auto NowNs() const -> std::int64_t override { return clock.now_ns(); }
};

class EditorSerialFrameAdmissionDisplayTest : public ::testing::Test {
 protected:
  void SetUp() override {
    clock_->clock.set_ns(0);
    admission_.SetClock(clock_);
    admission_.SetDisplayFrameClock(display_clock_);
    admission_.SetRenderStartHandler([this] { admission_.NoteRenderStart(); });
  }

  /// One published Interactive cycle of @p render_ns.
  void RunCycle(std::int64_t render_ns) {
    (void)admission_.TryBeginCycle(true);
    display_clock_->StartRender();
    ASSERT_TRUE(admission_.TryBeginCycle(true));
    admission_.NoteScheduledRequest(1);
    clock_->clock.set_ns(clock_->NowNs() + render_ns);
    ASSERT_TRUE(admission_.CompleteIfMatches(1));
  }

  std::shared_ptr<ManualEditorClock>             clock_ = std::make_shared<ManualEditorClock>();
  std::shared_ptr<test::ManualDisplayFrameClock> display_clock_ =
      std::make_shared<test::ManualDisplayFrameClock>();
  EditorSerialFrameAdmission admission_;
};

TEST_F(EditorSerialFrameAdmissionDisplayTest, InteractiveCycleBeginsAtTheStartOfTheDisplayClock) {
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  EXPECT_FALSE(admission_.HoldsOwnership());
  EXPECT_EQ(display_clock_->request_count(), 1) << "one request waits at a time";

  display_clock_->StartRender();
  EXPECT_TRUE(admission_.TryBeginCycle(true));
}

TEST_F(EditorSerialFrameAdmissionDisplayTest, EachStartBeginsOneInteractiveCycle) {
  RunCycle(5'000'000);
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  EXPECT_EQ(display_clock_->request_count(), 2);
}

TEST_F(EditorSerialFrameAdmissionDisplayTest, RequestCarriesTheDurationOfThePublishedCycles) {
  RunCycle(9'000'000);
  RunCycle(5'000'000);
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  EXPECT_EQ(display_clock_->render_ns(), 9'000'000);
}

TEST_F(EditorSerialFrameAdmissionDisplayTest, AbandonedAndAbortedCyclesLeaveTheirStart) {
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  display_clock_->StartRender();
  ASSERT_TRUE(admission_.TryBeginCycle(true));
  admission_.NoteScheduledRequest(3);
  ASSERT_TRUE(admission_.CompleteIfMatches(3, false));
  ASSERT_TRUE(admission_.TryBeginCycle(true));
  admission_.AbortCycle();
  EXPECT_TRUE(admission_.TryBeginCycle(true));
  EXPECT_EQ(display_clock_->request_count(), 1);
}

TEST_F(EditorSerialFrameAdmissionDisplayTest, NonInteractiveCycleBeginsWithoutADisplayFrame) {
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  EXPECT_TRUE(admission_.TryBeginCycle(false));
}

TEST_F(EditorSerialFrameAdmissionDisplayTest, StartOfThePreviousClockBeginsTheNextCycle) {
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  const auto next_clock = std::make_shared<test::ManualDisplayFrameClock>();
  admission_.SetDisplayFrameClock(next_clock);
  EXPECT_FALSE(admission_.TryBeginCycle(true));
  EXPECT_EQ(next_clock->request_count(), 0);

  display_clock_->StartRender();
  EXPECT_TRUE(admission_.TryBeginCycle(true));
}

TEST(EditorSerialFrameAdmissionTest, InteractiveCyclesBeginAtOnceWithoutADisplayClock) {
  EditorSerialFrameAdmission admission;
  for (std::uint64_t request = 1; request <= 2; ++request) {
    ASSERT_TRUE(admission.TryBeginCycle(true));
    admission.NoteScheduledRequest(request);
    ASSERT_TRUE(admission.CompleteIfMatches(request));
  }
}

TEST(EditorSerialFrameAdmissionTest, CompleteIgnoresZeroInflightAndMismatchedIds) {
  EditorSerialFrameAdmission admission;
  ASSERT_TRUE(admission.TryBeginCycle(false));
  EXPECT_FALSE(admission.CompleteIfMatches(1));
  EXPECT_TRUE(admission.HoldsOwnership());
  admission.NoteScheduledRequest(9);
  EXPECT_FALSE(admission.CompleteIfMatches(8));
  EXPECT_TRUE(admission.HoldsOwnership());
  EXPECT_TRUE(admission.CompleteIfMatches(9));
  EXPECT_FALSE(admission.HoldsOwnership());
}

}  // namespace
}  // namespace altraw
