//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/editor_rhi/editor_startup.hpp"

#include "ui/editor_rhi/display_frame_clock.hpp"
#include "ui/editor_rhi/vulkan_start_check.hpp"

// The volk headers come before QRhi: QRhi includes the Vulkan headers with VK_NO_PROTOTYPES.
#if defined(HAVE_VULKAN)
// clang-format off
#include "vulkan/vulkan_context.hpp"
#include "vulkan/vulkan_shader_module_registry.hpp"
#include "vulkan/vulkan_test_fault.hpp"
#if defined(__linux__)
#include <QVulkanInstance>
#endif
// clang-format on
#endif

#include <QtGui/rhi/qrhi.h>
#if defined(__APPLE__) && defined(HAVE_VULKAN)
// The Metal device and command queue of Qt Quick in the Vulkan editor (phase VK24).
#include <alcedo/metal/Metal.hpp>
#endif

#include <QQuickGraphicsDevice>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QStandardPaths>
#include <QSurfaceFormat>
#include <QVersionNumber>
#include <cstring>
#include <exception>

namespace altraw::editor_rhi {

#if defined(__linux__) && defined(HAVE_VULKAN)
// Every editor window keeps a pointer to the instance, and the VkInstance is not destroyed before
// exit either, so the instance is never deleted.
auto EditorVulkanInstance() -> QVulkanInstance* {
  static auto* instance = new QVulkanInstance();
  return instance;
}
#endif

#if defined(__APPLE__) && defined(HAVE_VULKAN)
namespace {
// Written once on the GUI thread by ApplyEditorBackendBeforeWindow(Vulkan), before any window.
auto VulkanMetalDisplaySlot() -> EditorVulkanMetalDisplay& {
  static EditorVulkanMetalDisplay display;
  return display;
}
}  // namespace

auto EditorVulkanMetalDisplayObjects() -> EditorVulkanMetalDisplay {
  return VulkanMetalDisplaySlot();
}
#endif

auto EditorQtGraphicsApi() -> QSGRendererInterface::GraphicsApi {
#if defined(_WIN32)
  // The flip presentation of Direct3D 11: DWM shows the newest frame (#1653). Qt Quick samples the
  // frame images as Direct3D 11 textures.
  return QSGRendererInterface::Direct3D11;
#elif defined(__APPLE__)
  // The Qt of macOS has no Vulkan (QT_FEATURE_vulkan off); Qt Quick displays with Metal and
  // samples the frame images as Metal textures (phase VK24).
  return QSGRendererInterface::Metal;
#else
  return QSGRendererInterface::Vulkan;
#endif
}

#if defined(HAVE_VULKAN)
namespace {
/// Reads the kernel inventory of @p context, so that a start without readable kernels reports the
/// error (#1284, #1409). The kernel modules themselves load at their first use. Throws on an
/// inventory that cannot be read.
[[maybe_unused]] auto CheckVulkanKernelInventory(altraw::vulkan::VulkanContext& context)
    -> std::string {
  auto& modules = context.ShaderModules();
  if (modules.KernelNames().empty()) {
    return "no Vulkan kernel inventory in the kernel folder \"" + modules.Folder().folder.string() +
           "\"";
  }
  return {};
}
}  // namespace
#endif

auto PrepareVulkanEditorContext() -> std::string {
#if defined(HAVE_VULKAN)
  auto options           = altraw::vulkan::VulkanInitializationOptions::FromEnvironment();
  options.editor_display = true;
#if defined(__linux__)
  for (const QByteArray& name : QRhiVulkanInitParams::preferredExtensionsForImportedDevice()) {
    options.display_device_extensions.push_back(name.toStdString());
  }
#endif
  try {
    auto& context = altraw::vulkan::VulkanContext::InstanceOrCreate(options);
    if (!context.HasEditorDisplay()) {
      return "the Vulkan context on " + context.Capabilities().name + " has no editor display";
    }
#if defined(_WIN32)
    if (!context.Capabilities().luid.has_value()) {
      return "device " + context.Capabilities().name +
             " has no adapter LUID; Qt Quick needs it for the Direct3D 11 device";
    }
#endif
    return CheckVulkanKernelInventory(context);
  } catch (const std::exception& error) {
    return error.what();
  }
#else
  return "Vulkan backend requires Windows, Linux, or macOS + HAVE_VULKAN";
#endif
}

auto ProbeEditorBackendBeforeApplication() -> std::string {
  if (!IsVulkanEditorAvailableInThisBuild()) {
    // ApplyEditorBackendBeforeWindow gives the error text.
    return {};
  }
  return PrepareVulkanEditorContext();
}

void ConfigureVulkanPipelineCacheFolder() {
#if defined(HAVE_VULKAN)
  // The Vulkan start check passes the same folder to its child (#1302).
  const std::filesystem::path cache_folder = VulkanPipelineCacheFolder();
  if (cache_folder.empty()) {
    return;
  }
  altraw::vulkan::VulkanInitializationOptions::SetProcessPipelineCacheFolder(cache_folder);
#endif
}

void StoreVulkanPipelineCache() {
#if defined(HAVE_VULKAN)
  if (altraw::vulkan::VulkanContext::IsCreated()) {
    altraw::vulkan::VulkanContext::Instance().StorePipelineCache();
  }
#endif
}

auto ApplyEditorBackendBeforeWindow() -> EditorStartupResult {
  EditorStartupResult result;
  result.diagnostics.backend_name    = "vulkan";
  result.diagnostics.qt_graphics_api = EditorQtGraphicsApiName();

#if defined(HAVE_VULKAN)
  QQuickWindow::setGraphicsApi(EditorQtGraphicsApi());
  if (const std::string error = PrepareVulkanEditorContext(); !error.empty()) {
    result.error = "Vulkan editor startup failed: " + error;
    return result;
  }
  if (altraw::vulkan::ConsumeVulkanTestFault(ErrorCategory::DeviceCreateFailed)) {
    // The test switch of #1301: a device start that fails after the context check.
    result.error =
        "the editor display failed to start (test fault "
        "ALCEDO_VULKAN_TEST_FAULT=device_create_failed)";
    return result;
  }
  try {
    auto& context = altraw::vulkan::VulkanContext::Instance();
#if defined(__linux__)
    QVulkanInstance* instance = EditorVulkanInstance();
    if (!instance->isValid()) {
      QByteArrayList extensions;
      for (const auto& name : context.InstanceExtensions()) {
        extensions.push_back(QByteArray::fromStdString(name));
      }
      instance->setVkInstance(context.VulkanInstance());
      instance->setExtensions(extensions);
      instance->setApiVersion(QVersionNumber(1, 3));
      if (!instance->create()) {
        result.error = "QVulkanInstance::create failed for the Vulkan instance of AltRaw";
        return result;
      }
    }
    result.diagnostics.notes =
        "Vulkan pipeline device and display device on one physical device; Qt Quick uses the "
        "display device through fromDeviceObjects";
#elif defined(__APPLE__)
    auto& display = VulkanMetalDisplaySlot();
    if (display.queue == nullptr) {
      // Qt Quick gets a command queue of its own: the pipeline queue of MoltenVK would order
      // every display frame after the running render.
      auto*              device = static_cast<MTL::Device*>(context.MetalDevice());
      MTL::CommandQueue* queue  = device->newCommandQueue();
      if (queue == nullptr) {
        result.error = "Vulkan editor startup failed: no Metal command queue on " +
                       context.Capabilities().name;
        return result;
      }
      display.device = device;
      display.queue  = queue;
    }
    result.diagnostics.notes =
        "Vulkan pipeline device (MoltenVK); Qt Quick renders with Metal on its MTLDevice and "
        "samples the frame images as Metal textures";
#else
    result.diagnostics.notes =
        "Vulkan pipeline device; Qt Quick renders with Direct3D 11 on its adapter and samples the "
        "frame images as Direct3D 11 textures";
#endif
    result.diagnostics.adapter_description = context.Capabilities().name;
    result.diagnostics.driver_version      = altraw::vulkan::FormatVulkanDriverVersion(
        context.Capabilities().vendor_id, context.Capabilities().driver_version);
  } catch (const std::exception& error) {
    result.error = std::string("Vulkan editor startup failed: ") + error.what();
    return result;
  }
  result.ok = true;
  return result;
#else
  result.error =
      "Vulkan backend requires Windows, Linux, or macOS + HAVE_VULKAN";
  return result;
#endif
}

void BindEditorGraphicsToWindow(QQuickWindow* window, const EditorStartupResult& startup) {
  if (!window || !startup.ok) {
    return;
  }
#if defined(_WIN32) && defined(HAVE_VULKAN)
  // Qt Quick renders on the adapter of the Vulkan device (decision B5): the frame images are
  // shared between the two devices, which works on one adapter only.
  const auto& luid      = altraw::vulkan::VulkanContext::Instance().Capabilities().luid;
  quint32     luid_low  = 0;
  qint32      luid_high = 0;
  static_assert(sizeof(luid_low) + sizeof(luid_high) == VK_LUID_SIZE);
  std::memcpy(&luid_low, luid->data(), sizeof(luid_low));
  std::memcpy(&luid_high, luid->data() + sizeof(luid_low), sizeof(luid_high));
  window->setGraphicsDevice(QQuickGraphicsDevice::fromAdapter(luid_low, luid_high));
  InstallDisplayFrameClock(window, luid);
  // Interval 0: DWM takes the newest frame at each vertical blank, and no frame waits in the queue
  // of the swapchain. The display frame clock starts the frames (plan section 9.10).
  QSurfaceFormat format = window->requestedFormat();
  format.setSwapInterval(0);
  window->setFormat(format);
#else
  InstallDisplayFrameClock(window, std::nullopt);
#endif
#if defined(__linux__) && defined(HAVE_VULKAN)
  // Qt Quick renders on the display device of the Vulkan context (decision B5).
  const auto& context = altraw::vulkan::VulkanContext::Instance();
  window->setVulkanInstance(EditorVulkanInstance());
  window->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceObjects(
      context.PhysicalDevice(), context.DisplayQueue().device,
      static_cast<int>(context.DisplayQueue().family_index),
      static_cast<int>(context.DisplayQueue().queue_index)));
#endif
#if defined(__APPLE__) && defined(HAVE_VULKAN)
  // Qt Quick renders with Metal on the MTLDevice of the Vulkan context (phase VK24).
  const auto display = EditorVulkanMetalDisplayObjects();
  if (display.device != nullptr && display.queue != nullptr) {
    window->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndCommandQueue(
        reinterpret_cast<MTLDevice*>(display.device),
        reinterpret_cast<MTLCommandQueue*>(display.queue)));
  }
#endif
}

}  // namespace altraw::editor_rhi
