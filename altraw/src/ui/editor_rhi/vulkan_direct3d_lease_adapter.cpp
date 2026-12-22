//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The Windows form of the Vulkan pairing of the editor viewport (#1653): the Vulkan pipeline writes
// Direct3D 11 textures that Qt Quick samples. The volk headers come first: QRhi includes the Vulkan
// headers with VK_NO_PROTOTYPES as volk needs.
#if defined(HAVE_VULKAN) && defined(_WIN32)
// clang-format off
#include "vulkan/vulkan_context.hpp"
#include "vulkan/vulkan_present_target.hpp"
#include "vulkan/vulkan_shared_frame_image.hpp"
// clang-format on

#include <QtGui/rhi/qrhi.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "ui/editor_rhi/lease_target_adapters.hpp"
#include "ui/editor_rhi/native_resource_counters.hpp"
#include "utils/diagnostics/app_logging.hpp"
#include "utils/diagnostics/preview_performance.hpp"

namespace altraw::editor_rhi {
namespace {

using Microsoft::WRL::ComPtr;

/// The longest host wait of a producer for the QRhi frames that sample a target.
constexpr DWORD kReuseWaitMilliseconds = 5000;

void            ThrowIfFailed(HRESULT result, const char* call) {
  if (FAILED(result)) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08lX", static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(call) + " failed: " + text);
  }
}

/// Closes a handle at the end of the scope.
struct ScopedHandle {
  HANDLE value                                         = nullptr;
  ScopedHandle()                                       = default;
  ScopedHandle(const ScopedHandle&)                    = delete;
  auto operator=(const ScopedHandle&) -> ScopedHandle& = delete;
  ~ScopedHandle() {
    if (value != nullptr) {
      CloseHandle(value);
    }
  }
};

/**
 * @brief One target of the adapter. The base is the pipeline side that the producer writes
 * (`FrameWriteMapping::image_array`); the rest belongs to the render thread, except
 * @ref display_frames and @ref reuse_after_frame, which `VulkanProducerWaitReusable` reads.
 */
struct VulkanTarget : vulkan::VulkanPresentTarget {
  ComPtr<ID3D11Texture2D>             texture;
  vulkan::VulkanSharedFrameImage      frame{};
  /// The frame fence of the adapter.
  ComPtr<ID3D11Fence>                 display_frames;
  /// The producer writes the image only after the fence has this value: the last QRhi frame that
  /// was submitted when the renderer released the target. 0: no wait.
  std::atomic<std::uint64_t>          reuse_after_frame{0};
  std::shared_ptr<LeaseLifetimeToken> lifetime_token;
};

auto DisplayHandle(const VulkanTarget& target) -> std::uintptr_t {
  return reinterpret_cast<std::uintptr_t>(target.texture.Get());
}

}  // namespace

struct VulkanLeaseAdapter::State {
  vulkan::VulkanContext*                     context = nullptr;
  ComPtr<ID3D11Device5>                      device;
  ComPtr<ID3D11DeviceContext4>               device_context;
  /// Counts the QRhi frames that the Direct3D device completed.
  ComPtr<ID3D11Fence>                        frames;
  /// The value of the last frame signal on the Direct3D context.
  std::uint64_t                              frame_value = 0;
  std::vector<std::unique_ptr<VulkanTarget>> targets;

  ~State() {
    for (auto& target : targets) {
      DestroyTarget(*target);
    }
  }

  void Initialize(const QRhiD3D11NativeHandles& native) {
    context = &vulkan::VulkanContext::Instance();
    ThrowIfFailed(static_cast<ID3D11Device*>(native.dev)->QueryInterface(IID_PPV_ARGS(&device)),
                  "ID3D11Device5");
    ThrowIfFailed(static_cast<ID3D11DeviceContext*>(native.context)
                      ->QueryInterface(IID_PPV_ARGS(&device_context)),
                  "ID3D11DeviceContext4");
    ThrowIfFailed(device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&frames)),
                  "ID3D11Device5::CreateFence");
  }

  void CreateFrame(VulkanTarget& target, const QSize& size) const {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width            = static_cast<UINT>(size.width());
    desc.Height           = static_cast<UINT>(size.height());
    desc.MipLevels        = 1;
    desc.ArraySize        = 1;
    desc.Format           = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Usage            = D3D11_USAGE_DEFAULT;
    desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags        = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    ThrowIfFailed(device->CreateTexture2D(&desc, nullptr, &target.texture),
                  "ID3D11Device::CreateTexture2D");
    ComPtr<IDXGIResource1> resource;
    ThrowIfFailed(target.texture.As(&resource), "IDXGIResource1");
    ScopedHandle handle;
    ThrowIfFailed(resource->CreateSharedHandle(
                      nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr,
                      &handle.value),
                  "IDXGIResource1::CreateSharedHandle");
    target.frame =
        vulkan::ImportDirect3DFrameImage(*context, handle.value, desc.Width, desc.Height);
  }

  /// The producer waited for its last write, and Direct3D 11 keeps the texture alive for the frames
  /// that sample it, so the Vulkan side can go at once.
  void DestroyTarget(VulkanTarget& target) const noexcept {
    vulkan::DestroyVulkanSharedFrameImage(*context, target.frame);
    NativeResourceCounters::Instance().OnDestroySharedTexture();
  }

  auto Find(std::uintptr_t native_handle) -> std::vector<std::unique_ptr<VulkanTarget>>::iterator {
    return std::find_if(targets.begin(), targets.end(), [&](const auto& target) {
      return DisplayHandle(*target) == native_handle;
    });
  }
};

VulkanLeaseAdapter::VulkanLeaseAdapter()  = default;

VulkanLeaseAdapter::~VulkanLeaseAdapter() = default;

auto VulkanLeaseAdapter::CreateTarget(QRhi* rhi, const QSize& size, TargetGeneration generation,
                                      LeaseFrameLayer layer) -> std::optional<WritableTargetLease> {
  if (rhi == nullptr || rhi->backend() != QRhi::D3D11 || size.width() <= 0 || size.height() <= 0) {
    last_error_ = "Vulkan lease target on Windows requires a Direct3D 11 QRhi and a positive size";
    return std::nullopt;
  }
  try {
    if (!state_) {
      auto state = std::make_unique<State>();
      state->Initialize(*static_cast<const QRhiD3D11NativeHandles*>(rhi->nativeHandles()));
      state_ = std::move(state);
    }
    auto target = std::make_unique<VulkanTarget>();
    state_->CreateFrame(*target, size);
    NativeResourceCounters::Instance().OnCreateSharedTexture();
    target->image          = target->frame.pipeline_image;
    target->width          = target->frame.width;
    target->height         = target->frame.height;
    target->display_frames = state_->frames;
    target->lifetime_token = std::make_shared<LeaseLifetimeToken>();
    state_->targets.push_back(std::move(target));
    const auto&         created = *state_->targets.back();

    WritableTargetLease lease;
    lease.handle_kind   = LeaseNativeHandleKind::Direct3D11Texture;
    lease.writable_kind = LeaseWritableResourceKind::VulkanImage;
    lease.pixel_format  = LeasePixelFormat::Rgba16f;
    lease.dimensions    = {size.width(), size.height()};
    lease.generation    = generation;
    lease.layer         = layer;
    lease.native_handle = DisplayHandle(created);
    lease.writable_resource =
        reinterpret_cast<std::uintptr_t>(static_cast<const vulkan::VulkanPresentTarget*>(&created));
    lease.lifetime_token = created.lifetime_token;
    last_error_.clear();
    return lease;
  } catch (const std::exception& error) {
    last_error_ = std::string("Vulkan lease target creation failed: ") + error.what();
    return std::nullopt;
  }
}

void VulkanLeaseAdapter::DestroyTarget(const WritableTargetLease& lease) {
  if (!state_) {
    return;
  }
  if (const auto it = state_->Find(lease.native_handle); it != state_->targets.end()) {
    state_->DestroyTarget(**it);
    state_->targets.erase(it);
  }
}

// Direct3D 11 textures have no layout.
auto VulkanLeaseAdapter::ImportedNativeLayout() const -> int { return 0; }

auto VulkanLeaseAdapter::NoteRendererImport(std::uintptr_t native_handle) -> bool {
  // No wait on the Direct3D context: the producer waited on the host for its copy before it
  // published the frame.
  if (!state_ || state_->Find(native_handle) == state_->targets.end()) {
    last_error_ = "Vulkan import of an unknown target";
    return false;
  }
  return true;
}

void VulkanLeaseAdapter::NoteRendererRelease(std::uintptr_t native_handle) {
  if (!state_) {
    return;
  }
  // Releases happen before the sampling of the current frame (EditorViewportRenderer), so the
  // frames that sampled the target are the submitted ones.
  if (const auto it = state_->Find(native_handle); it != state_->targets.end()) {
    (*it)->reuse_after_frame.store(state_->frame_value, std::memory_order_release);
  }
}

void VulkanLeaseAdapter::NoteRendererFrameSubmitted() {
  if (!state_ || state_->targets.empty()) {
    return;
  }
  const HRESULT result =
      state_->device_context->Signal(state_->frames.Get(), state_->frame_value + 1);
  if (FAILED(result)) {
    // The value does not advance: a producer that waits for it reports the failure after
    // kReuseWaitMilliseconds instead of writing an image that a frame still samples.
    qCWarning(altraw::diag::editorPresentLog,
              "[EditorPresent] Direct3D frame signal failed: 0x%08lX",
              static_cast<unsigned long>(result));
    return;
  }
  ++state_->frame_value;
  // The present of the frame is before the signal, so the signal needs a flush of its own.
  state_->device_context->Flush();
}

auto VulkanProducerWaitReusable(std::uintptr_t writable_resource) -> bool {
  if (writable_resource == 0) {
    return false;
  }
  const auto* target = static_cast<const VulkanTarget*>(
      reinterpret_cast<const vulkan::VulkanPresentTarget*>(writable_resource));
  const std::uint64_t value = target->reuse_after_frame.load(std::memory_order_acquire);
  if (value == 0) {
    return true;
  }
  using diag::PreviewPerformance;
  const auto request =
      diag::PreviewPerformanceEnabled() ? PreviewPerformance::CurrentRequestId() : 0;
  const auto   start = request != 0 ? PreviewPerformance::NowNs() : 0;
  ScopedHandle complete;
  bool         reused = target->display_frames->GetCompletedValue() >= value;
  if (!reused) {
    complete.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    reused         = complete.value != nullptr &&
             SUCCEEDED(target->display_frames->SetEventOnCompletion(value, complete.value)) &&
             WaitForSingleObject(complete.value, kReuseWaitMilliseconds) == WAIT_OBJECT_0;
  }
  if (request != 0) {
    qCDebug(diag::editorPresentLog,
            "vulkan.preview_reuse request=%llu display_frame=%llu wait_ms=%.4f",
            static_cast<unsigned long long>(request), static_cast<unsigned long long>(value),
            (PreviewPerformance::NowNs() - start) * 1.0e-6);
  }
  if (!reused) {
    qCWarning(altraw::diag::editorPresentLog,
              "[EditorPresent] Vulkan frame image is still sampled by display frame %llu "
              "(completed %llu)",
              static_cast<unsigned long long>(value),
              static_cast<unsigned long long>(target->display_frames->GetCompletedValue()));
  }
  return reused;
}

auto VulkanProducerWritableIdle(std::uintptr_t writable_resource) -> bool {
  if (writable_resource == 0) {
    return true;
  }
  const auto* target = static_cast<const VulkanTarget*>(
      reinterpret_cast<const vulkan::VulkanPresentTarget*>(writable_resource));
  return target->display_frames->GetCompletedValue() >=
         target->reuse_after_frame.load(std::memory_order_acquire);
}

}  // namespace altraw::editor_rhi

#endif
