//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#if defined(_WIN32) && defined(HAVE_VULKAN)

// clang-format off
#include "vulkan/vulkan_present_target.hpp"
// clang-format on

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "ui/editor_rhi/lease_target_adapters.hpp"

namespace altraw::editor_rhi {

/**
 * @brief The producer side of a Direct3D 11 frame target (#1653).
 *
 * `LeaseWritableResourceKind::VulkanImageDirect3D` names it; `writable_resource` points to it. The
 * two devices have no host wait between them:
 * - The producer submits its write with a wait for @ref display_frames at @ref reuse_after_frame
 *   (0: no wait) and a signal of @ref written at `written_value + 1`. After the submission it
 *   stores that value in @ref written_value, before it hands the frame to the viewport.
 * - The producer leaves the image in `VK_IMAGE_LAYOUT_GENERAL`, released to
 *   `VK_QUEUE_FAMILY_EXTERNAL`.
 */
struct Direct3DFrameTarget : vulkan::VulkanPresentTarget {
  /// Timeline of the writes to this image (a Direct3D fence, imported on the pipeline device).
  VkSemaphore                written = VK_NULL_HANDLE;
  std::atomic<std::uint64_t> written_value{0};
  /// Timeline of the QRhi frames (a Direct3D fence, imported on the pipeline device).
  VkSemaphore                display_frames = VK_NULL_HANDLE;
  /// The last QRhi frame that sampled the image; 0 before the first one.
  std::atomic<std::uint64_t> reuse_after_frame{0};
};

/**
 * @brief The pairing of the Vulkan pipeline with Qt Quick on Direct3D 11 (#1653, phase P1).
 *
 * A target is a shared RGBA16F texture of the Direct3D 11 device of Qt Quick, imported as an image
 * of the Vulkan pipeline device (zero copy). `native_handle` is the `ID3D11Texture2D`;
 * `writable_resource` is a @ref Direct3DFrameTarget. Two kinds of shared fences order the devices
 * on the GPU: one for the writes of each target, and one for the QRhi frames.
 *
 * `EditorRhiHarness --display=direct3d11` uses it. The application starts Qt Quick on Vulkan and
 * does not reach it.
 *
 * Threads: every member function runs on the thread of the QRhi (the scene-graph render thread).
 */
class Direct3DLeaseAdapter final : public ILeaseTargetAdapter {
 public:
  Direct3DLeaseAdapter();
  ~Direct3DLeaseAdapter() override;

  [[nodiscard]] auto CreateTarget(QRhi* rhi, const QSize& size, TargetGeneration generation,
                                  LeaseFrameLayer layer)
      -> std::optional<WritableTargetLease> override;
  void               DestroyTarget(const WritableTargetLease& lease) override;
  /// Makes the Direct3D context wait on the GPU for the write of the target.
  [[nodiscard]] auto NoteRendererImport(std::uintptr_t native_handle) -> bool override;
  void               NoteRendererRelease(std::uintptr_t native_handle) override;
  void               NoteRendererFrameSubmitted() override;
  [[nodiscard]] auto lastError() const -> const std::string& override { return last_error_; }

 private:
  struct State;
  std::unique_ptr<State> state_;
  std::string            last_error_;
};

/// True when the QRhi frames that sampled the @ref Direct3DFrameTarget @p writable_resource are
/// complete. Does not block.
[[nodiscard]] auto Direct3DProducerWritableIdle(std::uintptr_t writable_resource) -> bool;

}  // namespace altraw::editor_rhi

#endif
