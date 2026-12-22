//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/editor_rhi/editor_backend.hpp"

namespace altraw::editor_rhi {

auto EditorQtGraphicsApiName() -> const char* {
  // The API of EditorQtGraphicsApi(), which displays the frames of the Vulkan pipeline.
#if defined(_WIN32)
  return "Direct3D 11";
#elif defined(__APPLE__)
  return "Metal";
#else
  return "Vulkan";
#endif
}

auto IsVulkanEditorAvailableInThisBuild() -> bool {
#if defined(HAVE_VULKAN) && (defined(_WIN32) || defined(__linux__) || defined(__APPLE__))
  return true;
#else
  return false;
#endif
}

}  // namespace altraw::editor_rhi
