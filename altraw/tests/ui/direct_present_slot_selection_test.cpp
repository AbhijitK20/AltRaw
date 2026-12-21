//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

/// @file direct_present_slot_selection_test.cpp
/// @brief The write slot of the next editor frame (#1267). A Vulkan display image stays in use
/// until the display frames that sampled it complete, so the producer prefers an image that no
/// display frame reads, then the image of a Ready frame that the new frame supersedes, and adds
/// an image when every compatible one is still read: in an empty slot, or in place of an image
/// of an old size of the same frame role (#1269).

#include <gtest/gtest.h>

#include <array>
#include <cstdint>

#include "ui/editor_rhi/direct_present_queue.hpp"

namespace altraw::editor_rhi {
namespace {

constexpr int kWidth  = 2560;
constexpr int kHeight = 1703;

auto Compatible(bool write_pending, std::uint64_t release_order) -> DirectPresentSlotInfo {
  DirectPresentSlotInfo info;
  info.width         = kWidth;
  info.height        = kHeight;
  info.has_resource  = true;
  info.write_pending = write_pending;
  info.release_order = release_order;
  return info;
}

auto Displayed() -> DirectPresentSlotInfo {
  auto info        = Compatible(false, 0);
  info.unavailable = true;
  return info;
}

auto Select(const std::array<DirectPresentSlotInfo, 3>& infos, int preferred)
    -> DirectPresentWriteSelection {
  return SelectDirectPresentWriteSlotGeneric(infos.data(), infos.size(), preferred, kWidth,
                                             kHeight);
}

TEST(DirectPresentSlotSelectionTest, IdleImageWinsOverPendingPreferredSlot) {
  const std::array infos{Compatible(true, 2), Displayed(), Compatible(false, 1)};
  const auto       selection = Select(infos, 0);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_FALSE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, -1);
}

TEST(DirectPresentSlotSelectionTest, PreferredSlotWinsWhenEveryImageIsIdle) {
  const std::array infos{Compatible(false, 1), Displayed(), Compatible(false, 2)};
  const auto       selection = Select(infos, 2);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_FALSE(selection.need_create);
}

TEST(DirectPresentSlotSelectionTest, PendingImageIsWrittenWhileAnEmptySlotGetsAnImage) {
  const std::array infos{Compatible(true, 3), Displayed(), DirectPresentSlotInfo{}};
  const auto       selection = Select(infos, 1);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_TRUE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, 0);
}

TEST(DirectPresentSlotSelectionTest, ImageReleasedFirstIsWrittenWhenEveryImageIsPending) {
  const std::array infos{Compatible(true, 5), Displayed(), Compatible(true, 4)};
  const auto       selection = Select(infos, 0);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_FALSE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, -1);
}

TEST(DirectPresentSlotSelectionTest, PendingImageKeepsAnImageOfAnotherSize) {
  // A detail patch of another size keeps its image; only an empty slot gets a new one.
  auto patch   = Compatible(false, 1);
  patch.width  = 1600;
  patch.height = 900;
  const std::array infos{Compatible(true, 2), Displayed(), patch};
  const auto       selection = Select(infos, 0);
  EXPECT_EQ(selection.slot_index, 0);
  EXPECT_FALSE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, -1);
}

/// An idle image of the preview size of the photo before, which last held a frame of this role.
auto Stale() -> DirectPresentSlotInfo {
  auto info        = Compatible(false, 1);
  info.height      = kHeight + 3;
  info.stale_image = true;
  return info;
}

TEST(DirectPresentSlotSelectionTest, PendingImageIsWrittenWhileAStaleImageGetsTheNewSize) {
  // After a photo of another aspect ratio, the images of the old preview size would otherwise
  // stay, and every second frame would wait for the display (#1269).
  const std::array infos{Compatible(true, 2), Displayed(), Stale()};
  const auto       selection = Select(infos, 0);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_TRUE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, 0);
}

TEST(DirectPresentSlotSelectionTest, EmptySlotGetsTheImageBeforeAStaleImage) {
  const std::array infos{Compatible(true, 2), Stale(), DirectPresentSlotInfo{}};
  const auto       selection = Select(infos, 0);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_TRUE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, 0);
}

TEST(DirectPresentSlotSelectionTest, IdleImageWinsOverReplacingAStaleImage) {
  const std::array infos{Compatible(true, 2), Stale(), Compatible(false, 3)};
  const auto       selection = Select(infos, 0);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_FALSE(selection.need_create);
}

auto ReadyOfSameRole() -> DirectPresentSlotInfo {
  auto info         = Displayed();
  info.supersedable = true;
  return info;
}

TEST(DirectPresentSlotSelectionTest, ReadyFrameGivesUpItsImageInsteadOfAWaitForTheDisplay) {
  // A producer that outruns the display: displayed image, its own Ready frame, and the image
  // that the newest display frame released.
  const std::array infos{Displayed(), ReadyOfSameRole(), Compatible(true, 7)};
  const auto       selection = Select(infos, 1);
  EXPECT_EQ(selection.slot_index, 1);
  EXPECT_TRUE(selection.supersede);
  EXPECT_FALSE(selection.need_create);
}

TEST(DirectPresentSlotSelectionTest, EmptySlotGetsAnImageWhileAReadyFrameGivesUpItsImage) {
  // A producer in step with the display: each Ready frame would be replaced before the display
  // takes it (#1263). The new image is idle for the next frame, so that frame keeps the Ready
  // one.
  const std::array infos{Displayed(), ReadyOfSameRole(), DirectPresentSlotInfo{}};
  const auto       selection = Select(infos, 1);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_TRUE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, 1);
  EXPECT_TRUE(selection.supersede);
}

TEST(DirectPresentSlotSelectionTest, IdleImageWinsOverReplacingAReadyFrame) {
  const std::array infos{Displayed(), ReadyOfSameRole(), Compatible(false, 7)};
  const auto       selection = Select(infos, 1);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_FALSE(selection.supersede);
}

TEST(DirectPresentSlotSelectionTest, ReadyFrameOfAnotherRoleKeepsItsImage) {
  // Not supersedable: a quality frame waits for the display even while a detail frame writes.
  const std::array infos{Displayed(), Displayed(), Compatible(true, 7)};
  const auto       selection = Select(infos, 1);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_FALSE(selection.supersede);
  EXPECT_FALSE(selection.need_create);
}

TEST(DirectPresentSlotSelectionTest, FirstImageIsCreatedInThePreferredSlot) {
  const std::array<DirectPresentSlotInfo, 3> infos{};
  const auto                                 selection = Select(infos, 1);
  EXPECT_EQ(selection.slot_index, 1);
  EXPECT_TRUE(selection.need_create);
  EXPECT_EQ(selection.reuse_slot, -1);
}

TEST(DirectPresentSlotSelectionTest, NewSizeTakesAnEmptySlotAndKeepsTheImageOfAnotherSize) {
  // The first drag frame after a settled frame (#1650): the settled image is the preferred slot.
  auto settled  = Compatible(false, 1);
  settled.width = 2 * kWidth;
  const std::array infos{Displayed(), settled, DirectPresentSlotInfo{}};
  const auto       selection = Select(infos, 1);
  EXPECT_EQ(selection.slot_index, 2);
  EXPECT_TRUE(selection.need_create);
}

auto Native(std::uintptr_t handle) -> DirectPresentQueue::SlotNative {
  DirectPresentQueue::SlotNative native;
  native.handle_kind       = LeaseNativeHandleKind::VulkanImage;
  native.writable_kind     = LeaseWritableResourceKind::VulkanImage;
  native.native_handle     = handle;
  native.writable_resource = handle + 1;
  return native;
}

auto Metadata(std::uint64_t request_id) -> FramePreviewMetadata {
  FramePreviewMetadata metadata;
  metadata.frame_role              = FrameRole::InteractivePrimary;
  metadata.presentation_request_id = request_id;
  return metadata;
}

void WriteReady(DirectPresentQueue& queue, int slot, std::uint64_t request_id) {
  ASSERT_TRUE(queue.BeginWrite(slot).has_value());
  queue.EndWrite(slot);
  queue.NotifyReady(slot, FramePresentationMode::FullFrame, Metadata(request_id));
}

TEST(DirectPresentSlotSelectionTest, QueueReplacesTheReadyFrameOfTheSameRoleOnly) {
  constexpr std::uint64_t kEpoch = 1;
  constexpr std::uint64_t kImage = 42;
  // The slot targets have no device image: each one is idle.
  DirectPresentQueue      queue{[](const DirectPresentQueue::SlotNative&) { return true; }};
  queue.SetConsumerAvailable(true);
  ASSERT_TRUE(queue.PublishCreatedSlot(0, kWidth, kHeight, Native(0x1000), kEpoch, kImage));
  ASSERT_TRUE(queue.PublishCreatedSlot(1, kWidth, kHeight, Native(0x2000), kEpoch, kImage));
  WriteReady(queue, 0, 1);
  ASSERT_TRUE(queue.ConsumeNewestReady(FrameRole::InteractivePrimary, kEpoch, kImage));
  WriteReady(queue, 1, 2);

  // Without a role (the render thread passes none for a Ready frame): the Ready frame keeps its
  // image, and a new one is made.
  const auto renderer = queue.PrepareWrite(kWidth, kHeight, kEpoch, kImage);
  EXPECT_TRUE(renderer.need_create);
  EXPECT_FALSE(renderer.superseded);
  EXPECT_EQ(queue.DiagnosticsSnapshot().ready_count, 1U);

  const auto producer =
      queue.PrepareWrite(kWidth, kHeight, kEpoch, kImage, FrameRole::InteractivePrimary);
  EXPECT_TRUE(producer.ok);
  EXPECT_TRUE(producer.superseded);
  // The queue has slots without an image: one gets an image for the next frames.
  EXPECT_TRUE(producer.need_create);
  EXPECT_EQ(producer.slot_index, 2);
  EXPECT_EQ(producer.reuse_slot, 1);
  EXPECT_EQ(queue.DiagnosticsSnapshot().ready_count, 0U);
  EXPECT_EQ(queue.DiagnosticsSnapshot().dropped_stale_frame_count, 1U);
  WriteReady(queue, producer.reuse_slot, 3);
  const auto shown = queue.ConsumeNewestReady(FrameRole::InteractivePrimary, kEpoch, kImage);
  ASSERT_TRUE(shown.has_value());
  EXPECT_EQ(shown->slot.preview_metadata.presentation_request_id, 3U);
}

TEST(DirectPresentSlotSelectionTest, DragFramesTakeTheSpareSettledImageAndKeepTheLastOne) {
  constexpr std::uint64_t kEpoch = 1;
  constexpr std::uint64_t kImage = 42;
  bool                    idle   = true;
  DirectPresentQueue      queue{[&](const DirectPresentQueue::SlotNative&) { return idle; }};
  queue.SetConsumerAvailable(true);
  const auto write = [&](int width, FrameRole role, std::uint64_t request_id) {
    const auto prepare = queue.PrepareWrite(width, kHeight, kEpoch, kImage, role);
    if (prepare.need_create) {
      EXPECT_TRUE(queue.PublishCreatedSlot(prepare.slot_index, width, kHeight,
                                           Native(0x1000 * request_id), kEpoch, kImage));
    }
    auto metadata       = Metadata(request_id);
    metadata.frame_role = role;
    EXPECT_TRUE(queue.BeginWrite(prepare.slot_index).has_value());
    queue.EndWrite(prepare.slot_index);
    queue.NotifyReady(prepare.slot_index, FramePresentationMode::FullFrame, metadata);
    const auto shown = queue.ConsumeNewestReady(role, kEpoch, kImage);
    EXPECT_TRUE(shown.has_value());
    return shown.has_value() ? shown->slot.index : -1;
  };
  // Two settled frames in turn, then two drag frames; each frame releases the one before.
  const int first = write(2 * kWidth, FrameRole::QualityBase, 1);
  const int last  = write(2 * kWidth, FrameRole::QualityBase, 2);
  queue.CompleteRendererRead(first);
  const int drag_a = write(kWidth, FrameRole::InteractivePrimary, 3);
  queue.CompleteRendererRead(last);
  const int drag_b = write(kWidth, FrameRole::InteractivePrimary, 4);
  queue.CompleteRendererRead(drag_a);
  ASSERT_NE(drag_a, drag_b);
  EXPECT_EQ(queue.DiagnosticsSnapshot().live_target_count, 4U);

  // The display still reads the released drag image: one of the two settled images is replaced.
  idle = false;
  const auto third =
      queue.PrepareWrite(kWidth, kHeight, kEpoch, kImage, FrameRole::InteractivePrimary);
  EXPECT_TRUE(third.need_create);
  EXPECT_EQ(third.reuse_slot, drag_a);
  ASSERT_TRUE(third.slot_index == first || third.slot_index == last);
  ASSERT_TRUE(
      queue.PublishCreatedSlot(third.slot_index, kWidth, kHeight, Native(0x9000), kEpoch, kImage));

  // The other one stays for the next settled frame.
  idle = true;
  const auto settled =
      queue.PrepareWrite(2 * kWidth, kHeight, kEpoch, kImage, FrameRole::QualityBase);
  EXPECT_FALSE(settled.need_create);
  EXPECT_EQ(settled.slot_index, third.slot_index == first ? last : first);
}

}  // namespace
}  // namespace altraw::editor_rhi
