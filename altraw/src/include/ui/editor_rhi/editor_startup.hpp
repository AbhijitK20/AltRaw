//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#pragma once

#include <optional>
#include <string>

#include "ui/editor_rhi/editor_backend.hpp"

#include <QQuickWindow>

class QVulkanInstance;

namespace altraw::editor_rhi {

struct EditorStartupDiagnostics {
  std::string backend_name;
  std::string qt_graphics_api;
  // The name of the Vulkan device.
  std::string adapter_description;
  // The driver version of the Vulkan device (vulkan::FormatVulkanDriverVersion).
  std::string driver_version;
  std::string notes;
};

struct EditorStartupResult {
  bool                     ok = false;
  std::string              error;
  EditorStartupDiagnostics diagnostics{};
};

// Applies graphics API and platform interop setup before any QQuickWindow exists.
//
// Must be called after QGuiApplication (or QApplication) construction so Qt platform
// plugins are loaded, and before the first QQuickWindow / QQmlApplicationEngine load
// that creates a window.
//
// Creates the Vulkan context with the editor display (see PrepareVulkanEditorContext) and the
// Qt Quick objects of the display.
[[nodiscard]] auto ApplyEditorBackendBeforeWindow() -> EditorStartupResult;

// Creates the VulkanContext of the process with the editor display
// (vulkan::VulkanInitializationOptions::editor_display), when it does not exist.
// Needs no QGuiApplication, so a start can call it before the application exists.
// ApplyEditorBackendBeforeWindow calls it too. Returns the error, or an empty string.
[[nodiscard]] auto PrepareVulkanEditorContext() -> std::string;

// The part of the start that needs no QGuiApplication (#1301), so a start reports a failure of the
// Vulkan context before the application exists: PrepareVulkanEditorContext in a build with the
// Vulkan editor. Returns the error, or an empty string. ApplyEditorBackendBeforeWindow repeats the
// checks and gives the error of a build without the Vulkan editor.
[[nodiscard]] auto ProbeEditorBackendBeforeApplication() -> std::string;

// Gives every Vulkan context of this process the pipeline cache folder of the application:
// QStandardPaths::CacheLocation / vulkan_pipelines (#1289). The first render of a later start then
// reads the compiled pipelines of this device and driver from the file, also when the shader cache
// of the driver is cold. Call after main() has set the organization and application names and
// before a Vulkan context exists. Needs no QCoreApplication. No effect without HAVE_VULKAN.
void               ConfigureVulkanPipelineCacheFolder();

// Writes the pipeline cache file of the Vulkan context of the process, when the context exists and
// created a pipeline that the file does not have (#1289). Call at exit, after the renders have
// ended. A failure is a log warning. No effect without HAVE_VULKAN.
void               StoreVulkanPipelineCache();

// Gives @p window the graphics device of the editor display. Windows also sets swap interval 0 in
// its format (#1653). Call before the window is shown. No effect without a window or after a
// failed start.
void BindEditorGraphicsToWindow(QQuickWindow* window, const EditorStartupResult& startup);

// The Qt Quick graphics API of the editor windows (EditorQtGraphicsApiName gives its name):
// Direct3D 11 on Windows (#1653), Metal on macOS (phase VK24), Vulkan on Linux.
[[nodiscard]] auto EditorQtGraphicsApi() -> QSGRendererInterface::GraphicsApi;

#if defined(__linux__) && defined(HAVE_VULKAN)
// The QVulkanInstance of the Alcedo VkInstance that the Vulkan editor windows use. It lives for the
// process. Valid after a successful ApplyEditorBackendBeforeWindow; tests
// create their QRhi on it and on the display device of the Vulkan context.
[[nodiscard]] auto EditorVulkanInstance() -> QVulkanInstance*;
#endif

#if defined(__APPLE__) && defined(HAVE_VULKAN)
// The Metal device and command queue of Qt Quick in a Vulkan editor (macOS, phase VK24): the
// MTLDevice that the Vulkan context exports and a command queue of Qt Quick on it. Both live for
// the process. Null before a successful ApplyEditorBackendBeforeWindow;
// tests create their Metal QRhi on them.
struct EditorVulkanMetalDisplay {
  void* device = nullptr;  ///< id<MTLDevice>
  void* queue  = nullptr;  ///< id<MTLCommandQueue>
};
[[nodiscard]] auto EditorVulkanMetalDisplayObjects() -> EditorVulkanMetalDisplay;
#endif

}  // namespace altraw::editor_rhi
