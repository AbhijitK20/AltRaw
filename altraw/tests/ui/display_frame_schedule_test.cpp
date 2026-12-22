//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/editor_rhi/display_frame_schedule.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>

namespace altraw::editor_rhi {
namespace {

constexpr std::int64_t kMs          = 1'000'000;
constexpr std::int64_t kPeriod      = 16 * kMs;
constexpr std::int64_t kWindowFrame = 2 * kMs;
/// The vertical blanks of the tests are at 100, 116, 132 ms, so the window frames start at 93,
/// 109, 125 ms.
constexpr std::int64_t kVblank      = 100 * kMs;
constexpr std::int64_t kFirstStart =
    kVblank - kWindowFrame - DisplayFrameSchedule::kPresentMarginNs;

auto ScheduleWithVblank(std::int64_t vblank_ns = kVblank) -> DisplayFrameSchedule {
  DisplayFrameSchedule schedule;
  schedule.SetDisplay(kPeriod, vblank_ns);
  schedule.NoteWindowFrameDuration(kWindowFrame);
  return schedule;
}

TEST(DisplayFrameScheduleTest, WindowFrameEndsBeforeTheVerticalBlank) {
  const auto schedule = ScheduleWithVblank();
  EXPECT_EQ(schedule.NextWindowFrame(kFirstStart - 3 * kMs), kFirstStart);
  EXPECT_EQ(schedule.NextWindowFrame(kFirstStart), kFirstStart);
  EXPECT_EQ(schedule.NextWindowFrame(kFirstStart + 1), kFirstStart + kPeriod);
}

TEST(DisplayFrameScheduleTest, WindowFrameForAScreenOfAnotherAdapterStartsEarlier) {
  auto schedule = ScheduleWithVblank();
  schedule.SetScreenOnRenderAdapter(false);
  constexpr std::int64_t kEarlier =
      DisplayFrameSchedule::kOtherAdapterPresentMarginNs - DisplayFrameSchedule::kPresentMarginNs;
  EXPECT_EQ(schedule.NextWindowFrame(kFirstStart - 3 * kMs), kFirstStart - kEarlier);
  schedule.SetScreenOnRenderAdapter(true);
  EXPECT_EQ(schedule.NextWindowFrame(kFirstStart - 3 * kMs), kFirstStart);
}

TEST(DisplayFrameScheduleTest, AnyVerticalBlankOfTheDisplayGivesTheSameStarts) {
  for (const std::int64_t periods : {-3, 2}) {
    EXPECT_EQ(ScheduleWithVblank(kVblank + periods * kPeriod).NextWindowFrame(kFirstStart - kMs),
              kFirstStart);
  }
}

TEST(DisplayFrameScheduleTest, OneWindowFrameForEachVerticalBlank) {
  auto schedule = ScheduleWithVblank();
  // A frame that starts a little before or after its time is still the frame of that blank.
  for (const std::int64_t difference : {-kMs, kMs}) {
    schedule.NoteWindowFrame(kFirstStart + difference);
    EXPECT_EQ(schedule.NextWindowFrame(kFirstStart + difference), kFirstStart + kPeriod);
  }
}

TEST(DisplayFrameScheduleTest, RenderEndsBeforeTheWindowFrameThatShowsIt) {
  const auto             schedule = ScheduleWithVblank();
  constexpr std::int64_t kRender  = 6 * kMs;
  constexpr std::int64_t kStart   = kFirstStart - kRender - DisplayFrameSchedule::kRenderMarginNs;
  EXPECT_EQ(schedule.NextRender(kStart - 4 * kMs, kRender), kStart);
  EXPECT_EQ(schedule.NextRender(kStart + kMs, kRender), kStart + kPeriod);
}

TEST(DisplayFrameScheduleTest, OneRenderForEachWindowFrame) {
  auto                   schedule = ScheduleWithVblank();
  constexpr std::int64_t kRender  = 6 * kMs;
  const auto             start    = schedule.NextRender(kFirstStart - 10 * kMs, kRender);
  schedule.NoteRender(start, kRender);
  // A shorter expected time could still reach the same window frame.
  EXPECT_EQ(schedule.NextRender(start + kMs, 2 * kMs),
            kFirstStart + kPeriod - 2 * kMs - DisplayFrameSchedule::kRenderMarginNs);
}

TEST(DisplayFrameScheduleTest, LongAndUnknownRendersStartAtOnce) {
  auto schedule = ScheduleWithVblank();
  schedule.NoteRender(50 * kMs, kPeriod);
  EXPECT_EQ(schedule.NextRender(51 * kMs, kPeriod), 51 * kMs);
  EXPECT_EQ(schedule.NextRender(51 * kMs, 0), 51 * kMs);
}

TEST(DisplayFrameScheduleTest, DisplayWithoutVerticalBlankKeepsOnePeriodBetweenStarts) {
  DisplayFrameSchedule schedule;
  schedule.SetDisplay(kPeriod, std::nullopt);
  EXPECT_EQ(schedule.NextRender(5 * kMs, kMs), 5 * kMs);
  schedule.NoteRender(5 * kMs, kMs);
  EXPECT_EQ(schedule.NextRender(8 * kMs, kMs), 5 * kMs + kPeriod);
  EXPECT_EQ(schedule.NextRender(40 * kMs, kMs), 40 * kMs);
  schedule.NoteWindowFrame(5 * kMs);
  EXPECT_EQ(schedule.NextWindowFrame(8 * kMs), 5 * kMs + kPeriod);
}

TEST(RecentMaximumDurationTest, ForgetsADurationAfterEightNewerOnes) {
  RecentMaximumDuration durations;
  EXPECT_EQ(durations.Get(), 0);
  durations.Note(9);
  for (int i = 0; i < 7; ++i) {
    durations.Note(3);
  }
  EXPECT_EQ(durations.Get(), 9);
  durations.Note(3);
  EXPECT_EQ(durations.Get(), 3);
}

}  // namespace
}  // namespace altraw::editor_rhi
