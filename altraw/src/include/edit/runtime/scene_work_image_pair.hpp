//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>

#include "edit/runtime/content_key.hpp"
#include "edit/runtime/scene_work_member.hpp"
#include "edit/runtime/texture_format.hpp"

namespace altraw {

/**
 * @brief Two RGBA32F scene working images owned by one render workspace.
 *
 * Owns native allocations only: extent, format, and byte/allocation counters.
 * Does not store GraphValueId, NodeId, revision, document, parameters, or
 * whether the pixels are valid.
 *
 * @ref Ensure names the extent of the next render and creates nothing. The first
 * access to a member creates it, so a render that writes one member holds the
 * memory of one. A member whose memory holds the new extent stays: the frames of
 * a drag, the settled frame after it, and the frames of two display targets have
 * different extents and take turns, and new device memory for each turn delays
 * the start of its GPU work. A member that is too small is replaced.
 *
 * @tparam Backend Factory with CreateSceneWorkImage(width, height) returning
 *         Backend::SceneWorkImage, a row-major RGBA32F image whose
 *         TrySetExtent(width, height) reports whether its memory holds the
 *         extent and then takes it.
 */
template <class Backend>
class SceneWorkImagePair {
 public:
  using Image = typename Backend::SceneWorkImage;

  SceneWorkImagePair() = default;

  SceneWorkImagePair(const SceneWorkImagePair&)                    = delete;
  auto operator=(const SceneWorkImagePair&) -> SceneWorkImagePair& = delete;

  SceneWorkImagePair(SceneWorkImagePair&&)                    = default;
  auto operator=(SceneWorkImagePair&&) -> SceneWorkImagePair& = default;

  /**
   * @brief Give both members the extent @p extent (RGBA32F). Creates no member.
   *
   * @pre The previous GPU submission has completed so old members have no readers.
   *      @p backend outlives this object or its next @ref Release.
   * @throws std::runtime_error when @p extent is empty.
   */
  void Ensure(Backend& backend, ImageExtent extent) {
    if (extent.width == 0 || extent.height == 0) {
      throw std::runtime_error("SceneWorkImagePair::Ensure: extent must be positive");
    }
    for (std::size_t index = 0; index < members_.size(); ++index) {
      if (present_[index] && !members_[index].TrySetExtent(extent.width, extent.height)) {
        Destroy(index);
      }
    }
    backend_    = &backend;
    extent_     = extent;
    allocated_  = true;
    given_back_ = {false, false};
  }

  /**
   * @brief Destroy the native image of @p member (#1615).
   *
   * For a stage that has no reader and no writer of @p member for a time and needs the device
   * memory for its own images. @ref Member of the member throws until the next @ref Ensure; the
   * member then comes again with undefined pixels.
   *
   * @pre The GPU work that reads or writes @p member has completed.
   */
  void ReleaseMember(SceneWorkMember member) {
    RequireAllocated();
    const auto index = Index(member);
    if (present_[index]) {
      Destroy(index);
    }
    given_back_[index] = true;
  }

  /** @brief Destroy both native members. Bytes drop to zero; allocation count is kept. */
  void Release() {
    for (std::size_t index = 0; index < members_.size(); ++index) {
      if (present_[index]) {
        Destroy(index);
      }
    }
    given_back_ = {false, false};
    allocated_  = false;
    extent_     = {};
    backend_    = nullptr;
  }

  /**
   * @brief @p member with the extent of the last @ref Ensure; the first access creates it.
   * @throws std::runtime_error without an extent, after @ref ReleaseMember, or when the backend
   *         cannot create the image.
   */
  [[nodiscard]] auto Member(SceneWorkMember member) -> Image& {
    RequireAllocated();
    const auto index = Index(member);
    if (given_back_[index]) {
      throw std::runtime_error("SceneWorkImagePair: the member was given back");
    }
    if (!present_[index]) {
      members_[index] = backend_->CreateSceneWorkImage(extent_.width, extent_.height);
      present_[index] = true;
      ++allocation_count_;
      current_bytes_ += members_[index].Bytes();
      peak_bytes_ = std::max(peak_bytes_, current_bytes_);
    }
    return members_[index];
  }

  [[nodiscard]] auto Peer(SceneWorkMember member) -> Image& { return Member(PeerOf(member)); }

  [[nodiscard]] auto Allocated() const -> bool { return allocated_; }
  [[nodiscard]] auto MemberCount() const -> std::size_t {
    return (present_[0] ? 1U : 0U) + (present_[1] ? 1U : 0U);
  }
  [[nodiscard]] auto Extent() const -> ImageExtent { return extent_; }
  [[nodiscard]] auto        Format() const -> TextureFormat { return TextureFormat::Rgba32f; }
  /// Bytes of the present members. A member that kept the memory of a larger extent counts whole.
  [[nodiscard]] auto CurrentBytes() const -> std::size_t { return current_bytes_; }
  [[nodiscard]] auto PeakBytes() const -> std::size_t { return peak_bytes_; }
  [[nodiscard]] auto AllocationCount() const -> std::uint64_t { return allocation_count_; }

  /** @brief RGBA32F byte size of both members for @p extent. */
  [[nodiscard]] static auto PairBytes(ImageExtent extent) -> std::size_t {
    return static_cast<std::size_t>(extent.width) * static_cast<std::size_t>(extent.height) *
           TextureFormatBytesPerPixel(TextureFormat::Rgba32f) * 2;
  }

 private:
  [[nodiscard]] static auto Index(SceneWorkMember member) -> std::size_t {
    return member == SceneWorkMember::Member0 ? 0 : 1;
  }

  void Destroy(std::size_t index) {
    current_bytes_ -= members_[index].Bytes();
    members_[index] = Image{};
    present_[index] = false;
  }

  void RequireAllocated() const {
    if (!allocated_) {
      throw std::runtime_error("SceneWorkImagePair: members are not allocated");
    }
  }

  std::array<Image, 2> members_{};
  std::array<bool, 2>  present_{};
  /// True for a member that ReleaseMember gave back since the last Ensure.
  std::array<bool, 2>  given_back_{};
  Backend*             backend_ = nullptr;
  ImageExtent          extent_{};
  std::size_t          current_bytes_    = 0;
  std::size_t          peak_bytes_       = 0;
  std::uint64_t        allocation_count_ = 0;
  bool                 allocated_        = false;
};

}  // namespace altraw
