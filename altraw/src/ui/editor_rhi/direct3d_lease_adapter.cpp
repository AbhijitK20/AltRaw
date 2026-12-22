//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The volk headers come first: QRhi includes the Vulkan headers with VK_NO_PROTOTYPES.
#if defined(_WIN32) && defined(HAVE_VULKAN)
// clang-format off
#include "vulkan/vulkan_context.hpp"
#include "vulkan/vulkan_direct3d_import.hpp"
#include "vulkan/vulkan_result.hpp"
#include "ui/editor_rhi/direct3d_lease_adapter.hpp"
// clang-format on

#include <QtGui/rhi/qrhi.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <stdexcept>
#include <vector>

#include "ui/editor_rhi/native_resource_counters.hpp"
#include "utils/diagnostics/app_logging.hpp"

namespace altraw::editor_rhi {
namespace {

using Microsoft::WRL::ComPtr;

/// The longest host wait for the last write of a target that is destroyed.
constexpr std::uint64_t kDestroyWaitNanoseconds = 5'000'000'000ULL;

void                    ThrowIfFailed(HRESULT result, const char* call) {
  if (FAILED(result)) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08lX", static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(call) + " failed: " + text);
  }
}

/// Closes a shared NT handle at the end of the scope.
struct SharedHandle {
  HANDLE value                                         = nullptr;
  SharedHandle()                                       = default;
  SharedHandle(const SharedHandle&)                    = delete;
  auto operator=(const SharedHandle&) -> SharedHandle& = delete;
  ~SharedHandle() {
    if (value != nullptr) {
      CloseHandle(value);
    }
  }
};

struct Target : Direct3DFrameTarget {
  ComPtr<ID3D11Texture2D>             texture;
  ComPtr<ID3D11Fence>                 written_fence;
  vulkan::VulkanSharedFrameImage      frame{};
  std::shared_ptr<LeaseLifetimeToken> lifetime_token;
};

auto NativeHandle(const Target& target) -> std::uintptr_t {
  return reinterpret_cast<std::uintptr_t>(target.texture.Get());
}

}  // namespace

struct Direct3DLeaseAdapter::State {
  vulkan::VulkanContext*               context = nullptr;
  ComPtr<ID3D11Device5>                device;
  ComPtr<ID3D11DeviceContext4>         device_context;
  ComPtr<ID3D11Fence>                  frames_fence;
  VkSemaphore                          frames      = VK_NULL_HANDLE;
  /// The value of the last frame signal of the Direct3D context.
  std::uint64_t                        frame_value = 0;
  std::vector<std::unique_ptr<Target>> targets;

  ~State() {
    for (auto& target : targets) {
      Destroy(*target);
    }
    if (frames != VK_NULL_HANDLE) {
      context->PipelineDeviceFunctions().vkDestroySemaphore(context->PipelineQueue().device, frames,
                                                            nullptr);
    }
  }

  void Initialize(const QRhiD3D11NativeHandles& native) {
    context = &vulkan::VulkanContext::Instance();
    ThrowIfFailed(static_cast<ID3D11Device*>(native.dev)->QueryInterface(IID_PPV_ARGS(&device)),
                  "ID3D11Device5");
    ThrowIfFailed(static_cast<ID3D11DeviceContext*>(native.context)
                      ->QueryInterface(IID_PPV_ARGS(&device_context)),
                  "ID3D11DeviceContext4");
    CreateFence(frames_fence, frames);
  }

  /// Creates a shared fence and its timeline semaphore on the pipeline device.
  void CreateFence(ComPtr<ID3D11Fence>& fence, VkSemaphore& semaphore) const {
    ThrowIfFailed(device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)),
                  "ID3D11Device5::CreateFence");
    SharedHandle handle;
    ThrowIfFailed(fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle.value),
                  "ID3D11Fence::CreateSharedHandle");
    semaphore = vulkan::ImportDirect3DFence(*context, handle.value);
  }

  void Create(Target& target, const QSize& size) const {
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
    SharedHandle handle;
    ThrowIfFailed(resource->CreateSharedHandle(
                      nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr,
                      &handle.value),
                  "IDXGIResource1::CreateSharedHandle");
    target.frame =
        vulkan::ImportDirect3DFrameImage(*context, handle.value, desc.Width, desc.Height);
    target.image  = target.frame.pipeline_image;
    target.width  = desc.Width;
    target.height = desc.Height;
    CreateFence(target.written_fence, target.written);
    target.display_frames = frames;
    target.lifetime_token = std::make_shared<LeaseLifetimeToken>();
  }

  /// Destroys the Vulkan side after the last write. Direct3D 11 keeps the texture alive for the
  /// frames that sample it.
  void Destroy(Target& target) const noexcept {
    const auto&         functions = context->PipelineDeviceFunctions();
    const VkDevice      vk_device = context->PipelineQueue().device;
    const std::uint64_t value     = target.written_value.load(std::memory_order_acquire);
    if (target.written != VK_NULL_HANDLE && value != 0) {
      VkSemaphoreWaitInfo wait{};
      wait.sType            = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
      wait.semaphoreCount   = 1;
      wait.pSemaphores      = &target.written;
      wait.pValues          = &value;
      const VkResult result = functions.vkWaitSemaphores(vk_device, &wait, kDestroyWaitNanoseconds);
      if (result != VK_SUCCESS) {
        qCWarning(altraw::diag::editorPresentLog,
                  "[EditorPresent] the last write of a Direct3D frame image is not complete: %s",
                  vulkan::VulkanResultName(result).data());
        // The GPU can still write the image. A leak is safe; a free here resets the GPU.
        return;
      }
    }
    vulkan::DestroyVulkanSharedFrameImage(*context, target.frame);
    if (target.written != VK_NULL_HANDLE) {
      functions.vkDestroySemaphore(vk_device, target.written, nullptr);
      target.written = VK_NULL_HANDLE;
    }
  }

  auto Find(std::uintptr_t native_handle) -> std::vector<std::unique_ptr<Target>>::iterator {
    return std::find_if(targets.begin(), targets.end(),
                        [&](const auto& target) { return NativeHandle(*target) == native_handle; });
  }
};

Direct3DLeaseAdapter::Direct3DLeaseAdapter() = default;

Direct3DLeaseAdapter::~Direct3DLeaseAdapter() {
  if (state_) {
    for (std::size_t i = 0; i < state_->targets.size(); ++i) {
      NativeResourceCounters::Instance().OnDestroySharedTexture();
    }
  }
}

auto Direct3DLeaseAdapter::CreateTarget(QRhi* rhi, const QSize& size, TargetGeneration generation,
                                        LeaseFrameLayer layer)
    -> std::optional<WritableTargetLease> {
  if (rhi == nullptr || rhi->backend() != QRhi::D3D11 || size.width() <= 0 || size.height() <= 0) {
    last_error_ = "Direct3D lease target requires a Direct3D 11 QRhi and a positive size";
    return std::nullopt;
  }
  try {
    if (!state_) {
      auto state = std::make_unique<State>();
      state->Initialize(*static_cast<const QRhiD3D11NativeHandles*>(rhi->nativeHandles()));
      state_ = std::move(state);
    }
    auto target = std::make_unique<Target>();
    try {
      state_->Create(*target, size);
    } catch (...) {
      state_->Destroy(*target);
      throw;
    }
    NativeResourceCounters::Instance().OnCreateSharedTexture();
    state_->targets.push_back(std::move(target));
    const auto&         created = *state_->targets.back();

    WritableTargetLease lease;
    lease.handle_kind   = LeaseNativeHandleKind::Direct3D11Texture;
    lease.writable_kind = LeaseWritableResourceKind::VulkanImageDirect3D;
    lease.pixel_format  = LeasePixelFormat::Rgba16f;
    lease.dimensions    = {size.width(), size.height()};
    lease.generation    = generation;
    lease.layer         = layer;
    lease.native_handle = NativeHandle(created);
    lease.writable_resource =
        reinterpret_cast<std::uintptr_t>(static_cast<const vulkan::VulkanPresentTarget*>(&created));
    lease.lifetime_token = created.lifetime_token;
    last_error_.clear();
    return lease;
  } catch (const std::exception& error) {
    last_error_ = std::string("Direct3D lease target creation failed: ") + error.what();
    return std::nullopt;
  }
}

void Direct3DLeaseAdapter::DestroyTarget(const WritableTargetLease& lease) {
  if (!state_) {
    return;
  }
  const auto it = state_->Find(lease.native_handle);
  if (it == state_->targets.end()) {
    return;
  }
  state_->Destroy(**it);
  state_->targets.erase(it);
  NativeResourceCounters::Instance().OnDestroySharedTexture();
}

auto Direct3DLeaseAdapter::NoteRendererImport(std::uintptr_t native_handle) -> bool {
  if (!state_) {
    return false;
  }
  const auto it = state_->Find(native_handle);
  if (it == state_->targets.end()) {
    last_error_ = "Direct3D import of an unknown target";
    return false;
  }
  // QRhi records its draws on the immediate context at the end of the frame, after this wait.
  const HRESULT result = state_->device_context->Wait(
      (*it)->written_fence.Get(), (*it)->written_value.load(std::memory_order_acquire));
  if (FAILED(result)) {
    last_error_ = "ID3D11DeviceContext4::Wait failed";
    return false;
  }
  return true;
}

void Direct3DLeaseAdapter::NoteRendererRelease(std::uintptr_t native_handle) {
  if (!state_) {
    return;
  }
  // Releases happen before the sampling of the current frame (EditorViewportRenderer), so the
  // frames that sampled the target are the submitted ones.
  if (const auto it = state_->Find(native_handle); it != state_->targets.end()) {
    (*it)->reuse_after_frame.store(state_->frame_value, std::memory_order_release);
  }
}

void Direct3DLeaseAdapter::NoteRendererFrameSubmitted() {
  if (!state_ || state_->targets.empty()) {
    return;
  }
  const HRESULT result =
      state_->device_context->Signal(state_->frames_fence.Get(), state_->frame_value + 1);
  if (FAILED(result)) {
    qCWarning(altraw::diag::editorPresentLog,
              "[EditorPresent] Direct3D frame signal failed: 0x%08lX",
              static_cast<unsigned long>(result));
    return;
  }
  ++state_->frame_value;
  // The present of the frame is before the signal, so the signal needs a flush of its own.
  state_->device_context->Flush();
}

auto Direct3DProducerWritableIdle(std::uintptr_t writable_resource) -> bool {
  const auto* target = static_cast<const Direct3DFrameTarget*>(
      reinterpret_cast<const vulkan::VulkanPresentTarget*>(writable_resource));
  if (target == nullptr) {
    return true;
  }
  const std::uint64_t value = target->reuse_after_frame.load(std::memory_order_acquire);
  if (value == 0) {
    return true;
  }
  const auto&   context   = vulkan::VulkanContext::Instance();
  std::uint64_t completed = 0;
  return context.PipelineDeviceFunctions().vkGetSemaphoreCounterValue(
             context.PipelineQueue().device, target->display_frames, &completed) == VK_SUCCESS &&
         completed >= value;
}

}  // namespace altraw::editor_rhi

#endif
