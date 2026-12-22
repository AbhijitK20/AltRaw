//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The volk headers come first: QRhi includes the Vulkan headers with VK_NO_PROTOTYPES.
// clang-format off
#include "ui/editor_rhi/direct3d_lease_adapter.hpp"
#include "ui/editor_rhi/lease_target_adapters.hpp"
// clang-format on

#include <QtGui/rhi/qrhi.h>
#include <QtGui/rhi/qrhi_platform.h>

#include <QDebug>
#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "ui/editor_rhi/native_resource_counters.hpp"

namespace altraw::editor_rhi {

auto MakeLeaseTargetAdapter(const QRhi* rhi) -> std::unique_ptr<ILeaseTargetAdapter> {
#if defined(_WIN32) && defined(HAVE_VULKAN)
  if (rhi != nullptr && rhi->backend() == QRhi::D3D11) {
    return std::make_unique<Direct3DLeaseAdapter>();
  }
#else
  (void)rhi;
#endif
  return std::make_unique<VulkanLeaseAdapter>();
}

auto ProducerAcquireWritable(const WritableTargetLease& lease) -> bool {
  if (lease.writable_kind == LeaseWritableResourceKind::VulkanImage) {
    return VulkanProducerWaitReusable(lease.writable_resource);
  }
  return lease.writable_resource != 0;
}

auto ProducerReleaseWritable(const WritableTargetLease& lease) -> bool {
  (void)lease;
  return true;
}

auto ProducerWritableIdle(LeaseWritableResourceKind kind, std::uintptr_t writable_resource)
    -> bool {
  if (kind == LeaseWritableResourceKind::VulkanImage) {
    return VulkanProducerWritableIdle(writable_resource);
  }
#if defined(_WIN32) && defined(HAVE_VULKAN)
  if (kind == LeaseWritableResourceKind::VulkanImageDirect3D) {
    return Direct3DProducerWritableIdle(writable_resource);
  }
#endif
  return true;
}

auto ProducerWaitWritableComplete(const WritableTargetLease& lease) -> bool {
  (void)lease;
  return true;
}

}  // namespace altraw::editor_rhi
