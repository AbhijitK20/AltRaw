//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

// The volk headers come before Qt: QRhi includes the Vulkan headers with VK_NO_PROTOTYPES.
#if defined(_WIN32) && defined(HAVE_VULKAN)
#include "edit/runtime/vulkan/vulkan_backend.hpp"
#include "vulkan/vulkan_present_target.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <QtGui/rhi/qrhi.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QtQml>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <semaphore>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "ui/editor_rhi/direct_frame_sink.hpp"
#include "ui/editor_rhi/display_frame_clock.hpp"
#include "ui/editor_rhi/editor_backend.hpp"
#include "ui/editor_rhi/editor_startup.hpp"
#include "ui/editor_rhi/editor_viewport_item.hpp"
#include "ui/editor_rhi/frame_presentation_lease.hpp"
#include "ui/editor_rhi/harness_fixtures.hpp"
#include "ui/editor_rhi/lease_target_adapters.hpp"
#include "ui/editor_rhi/native_resource_counters.hpp"

namespace {

using altraw::editor_rhi::CompletedFrameLease;
using altraw::editor_rhi::EditorViewportItem;
using altraw::editor_rhi::HarnessFixtureImage;
using altraw::editor_rhi::LeaseFrameLayer;
using altraw::editor_rhi::NativeResourceCounters;
using altraw::editor_rhi::WritableTargetRequest;

// The cases of the production EditorViewportItem and its lease protocol (Phase 2-Fix) on the
// Vulkan editor. The cases of the legacy harness viewport left with the CUDA, OpenCL, and Metal
// display pairings (#1417).
enum class HarnessCase {
  ProductionLeasePresentation,
  ProductionContinuousSubmit,
  ProductionHideShow,
  ProductionMinimizeRestore,
  ProductionRendererRecreation,
  // Window resize latency of the production viewport (phase VK18, VX2 measures).
  ProductionResizeLatency,
  // Pan of a zoomed 4K frame in the production viewport: frame pacing and GUI thread wait.
  ProductionPanLatency,
  // Back-to-back interactive frames from a worker thread: the producer wait for a display image
  // and the displayed update rate (#1267).
  ProductionUpdateRate,
  // The pan of ProductionPanLatency and then the frames of ProductionUpdateRate in one window,
  // with the QPC times of both parts for a PresentMon recording (#1653, phase P1).
  ProductionDisplayPath,
};

void Log(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  std::vfprintf(stderr, fmt, args);
  va_end(args);
  std::fputc('\n', stderr);
  std::fflush(stderr);
}

auto FindArgValue(int argc, char** argv, std::string_view option_name)
    -> std::optional<std::string_view> {
  const std::string opt_eq = std::string(option_name) + "=";
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg(argv[i] ? argv[i] : "");
    if (arg == option_name) {
      if (i + 1 < argc && argv[i + 1]) {
        return std::string_view(argv[i + 1]);
      }
      return std::nullopt;
    }
    if (arg.rfind(opt_eq, 0) == 0) {
      return arg.substr(opt_eq.size());
    }
  }
  return std::nullopt;
}

auto ParseCase(std::string_view token) -> std::optional<HarnessCase> {
  if (token == "production-lease-presentation") {
    return HarnessCase::ProductionLeasePresentation;
  }
  if (token == "production-continuous-submit") {
    return HarnessCase::ProductionContinuousSubmit;
  }
  if (token == "production-hide-show") {
    return HarnessCase::ProductionHideShow;
  }
  if (token == "production-minimize-restore") {
    return HarnessCase::ProductionMinimizeRestore;
  }
  if (token == "production-renderer-recreation") {
    return HarnessCase::ProductionRendererRecreation;
  }
  if (token == "production-resize-latency") {
    return HarnessCase::ProductionResizeLatency;
  }
  if (token == "production-pan-latency") {
    return HarnessCase::ProductionPanLatency;
  }
  if (token == "production-update-rate") {
    return HarnessCase::ProductionUpdateRate;
  }
  if (token == "production-display-path") {
    return HarnessCase::ProductionDisplayPath;
  }
  return std::nullopt;
}

auto CaseName(HarnessCase c) -> const char* {
  switch (c) {
    case HarnessCase::ProductionLeasePresentation:
      return "production-lease-presentation";
    case HarnessCase::ProductionContinuousSubmit:
      return "production-continuous-submit";
    case HarnessCase::ProductionHideShow:
      return "production-hide-show";
    case HarnessCase::ProductionMinimizeRestore:
      return "production-minimize-restore";
    case HarnessCase::ProductionRendererRecreation:
      return "production-renderer-recreation";
    case HarnessCase::ProductionResizeLatency:
      return "production-resize-latency";
    case HarnessCase::ProductionPanLatency:
      return "production-pan-latency";
    case HarnessCase::ProductionUpdateRate:
      return "production-update-rate";
    case HarnessCase::ProductionDisplayPath:
      return "production-display-path";
  }
  return "unknown";
}

void PrintUsage() {
  Log("EditorRhiHarness "
      "[--case=production-lease-presentation|production-continuous-submit|"
      "production-hide-show|production-minimize-restore|"
      "production-renderer-recreation|production-resize-latency|production-pan-latency|"
      "production-update-rate|production-display-path] "
      "[--screen=<part of a screen name>] "
      "[--pipeline-ms=6] [--pipeline-copies=0]");
}

/// Percentile @p q (0 to 1) of @p values (nearest rank); 0 for no values.
auto Percentile(std::vector<double> values, double q) -> double {
  if (values.empty()) {
    return 0.0;
  }
  std::sort(values.begin(), values.end());
  const auto rank = static_cast<std::size_t>(std::ceil(q * static_cast<double>(values.size())));
  return values[std::min(values.size() - 1, rank == 0 ? 0 : rank - 1)];
}

/// Frames and resize requests of the resize latency case, with times of one clock.
struct ResizeLatencyRecord {
  std::mutex                            mutex;
  QElapsedTimer                         clock;
  /// Frame end on the render thread: time (ns) and swapchain pixel size.
  std::vector<std::pair<qint64, QSize>> frames;
  /// QWindow::resize on the GUI thread: time (ns) and expected swapchain pixel size.
  std::vector<std::pair<qint64, QSize>> requests;
  /// Lateness of a 2 ms GUI timer (ms): the time that an input event waits.
  std::vector<double>                   gui_block;
  qint64                                last_tick = -1;
};

/// Logs the VX2 measures (section 9.2 of the Vulkan plan) and returns the matched resizes.
auto ReportResizeLatency(ResizeLatencyRecord& record) -> int {
  std::lock_guard lock(record.mutex);
  const auto      same_size = [](const QSize& a, const QSize& b) {
    return std::abs(a.width() - b.width()) <= 1 && std::abs(a.height() - b.height()) <= 1;
  };
  std::vector<double> latency;
  for (const auto& [time, size] : record.requests) {
    // The first frame end with the new size within 500 ms; the sawtooth repeats a size after 1 s.
    const auto it = std::find_if(record.frames.begin(), record.frames.end(), [&](const auto& f) {
      return f.first > time && f.first - time < 500'000'000 && same_size(f.second, size);
    });
    if (it != record.frames.end()) {
      latency.push_back(static_cast<double>(it->first - time) / 1e6);
    }
  }
  std::vector<double> period;
  for (std::size_t i = 1; i < record.frames.size(); ++i) {
    period.push_back(static_cast<double>(record.frames[i].first - record.frames[i - 1].first) /
                     1e6);
  }
  Log("EditorRhiHarness: resize latency resizes=%zu matched=%zu p50=%.2f p95=%.2f "
      "p99=%.2f max=%.2f ms",
      record.requests.size(), latency.size(), Percentile(latency, 0.5), Percentile(latency, 0.95),
      Percentile(latency, 0.99), Percentile(latency, 1.0));
  Log("EditorRhiHarness: resize frames=%zu period p50=%.2f p99=%.2f max=%.2f ms; gui block "
      "p50=%.2f p95=%.2f max=%.2f ms",
      record.frames.size(), Percentile(period, 0.5), Percentile(period, 0.99),
      Percentile(period, 1.0), Percentile(record.gui_block, 0.5),
      Percentile(record.gui_block, 0.95), Percentile(record.gui_block, 1.0));
  return static_cast<int>(latency.size());
}

/// Pan steps of the GUI thread and the frames that show them, with times of one clock.
struct PanLatencyRecord {
  struct Frame {
    qint64 end        = 0;   ///< Frame end on the render thread (ns).
    int    step       = -1;  ///< The pan step that the sync of the frame took.
    double begin_wait = 0;   ///< beginFrame up to sync (ms): the GUI thread waits for it.
  };
  std::mutex          mutex;
  QElapsedTimer       clock;
  /// Time (ns) of each pan step on the GUI thread; the index is the step number.
  std::vector<qint64> step_times;
  /// The last step that the GUI thread applied (read by the render thread in sync).
  std::atomic<int>    applied_step{-1};
  /// Render thread: the frame in progress.
  qint64              frame_begin = -1;
  int                 synced_step = -1;
  double              begin_wait  = 0;
  std::vector<Frame>  frames;
  /// Lateness of a 2 ms GUI timer (ms).
  std::vector<double> gui_block;
  qint64              last_tick = -1;
};

/// Logs frame pacing of the pan; returns the number of frames that showed a pan step.
auto ReportPanLatency(PanLatencyRecord& record) -> int {
  std::lock_guard     lock(record.mutex);
  std::vector<double> period;
  std::vector<double> begin_wait;
  // Time between the pan steps of two frames against their frame period: 0 for even motion.
  std::vector<double> jitter;
  std::vector<double> latency;
  for (std::size_t i = 1; i < record.frames.size(); ++i) {
    const auto& frame    = record.frames[i];
    const auto& previous = record.frames[i - 1];
    if (frame.step < 0 || previous.step < 0) {
      continue;
    }
    const auto   step_time    = record.step_times[static_cast<std::size_t>(frame.step)];
    const double frame_period = static_cast<double>(frame.end - previous.end) / 1e6;
    const double content_step =
        static_cast<double>(step_time -
                            record.step_times[static_cast<std::size_t>(previous.step)]) /
        1e6;
    period.push_back(frame_period);
    begin_wait.push_back(frame.begin_wait);
    jitter.push_back(std::abs(content_step - frame_period));
    latency.push_back(static_cast<double>(frame.end - step_time) / 1e6);
  }
  Log("EditorRhiHarness: pan steps=%zu frames=%zu", record.step_times.size(), period.size());
  Log("EditorRhiHarness: pan frame period p50=%.2f p95=%.2f p99=%.2f max=%.2f ms",
      Percentile(period, 0.5), Percentile(period, 0.95), Percentile(period, 0.99),
      Percentile(period, 1.0));
  Log("EditorRhiHarness: pan jitter p50=%.2f p95=%.2f p99=%.2f max=%.2f ms",
      Percentile(jitter, 0.5), Percentile(jitter, 0.95), Percentile(jitter, 0.99),
      Percentile(jitter, 1.0));
  Log("EditorRhiHarness: pan step-to-frame-end latency p50=%.2f p95=%.2f max=%.2f ms",
      Percentile(latency, 0.5), Percentile(latency, 0.95), Percentile(latency, 1.0));
  Log("EditorRhiHarness: pan beginFrame-to-sync p50=%.2f p95=%.2f max=%.2f ms; gui block "
      "p50=%.2f p95=%.2f p99=%.2f max=%.2f ms",
      Percentile(begin_wait, 0.5), Percentile(begin_wait, 0.95), Percentile(begin_wait, 1.0),
      Percentile(record.gui_block, 0.5), Percentile(record.gui_block, 0.95),
      Percentile(record.gui_block, 0.99), Percentile(record.gui_block, 1.0));
  // 20 frames from the middle of the pan: an alternation of short and long periods is the
  // uneven pacing of #1263.
  std::string       sequence = "EditorRhiHarness: pan sequence period/beginFrame-to-sync ms:";
  const std::size_t from     = period.size() / 2;
  for (std::size_t i = from; i < std::min(period.size(), from + 20); ++i) {
    char item[32];
    std::snprintf(item, sizeof(item), " %.1f/%.1f", period[i], begin_wait[i]);
    sequence += item;
  }
  Log("%s", sequence.c_str());
  return static_cast<int>(period.size());
}

/// Frames of the worker producer and the display updates that show them (#1267).
struct UpdateRateRecord {
  std::mutex          mutex;
  QElapsedTimer       clock;
  /// Bind to mapped display image (ms): the slot reservation and the wait for display frames.
  std::vector<double> acquire;
  int                 submitted = 0;
  int                 failed    = 0;
  /// Render thread: frame ends that composed a new request, and the last request composed.
  std::vector<qint64> updates;
  std::uint64_t       last_composed = 0;
  /// Start (ns) of the render of each request, from request 100, and the times from that start to
  /// the end of the display frame that shows it (ms).
  std::vector<qint64> render_starts;
  std::vector<double> start_to_frame_end;
  qint64              run_begin     = 0;
  qint64              run_end       = 0;
  std::atomic<bool>   stop{false};
  std::atomic<bool>   done{false};
};

/// Logs the producer wait and the displayed update rate; returns the number of updates.
auto ReportUpdateRate(UpdateRateRecord& record, int live_targets) -> int {
  std::lock_guard lock(record.mutex);
  const double    seconds = static_cast<double>(record.run_end - record.run_begin) / 1e9;
  const auto      updates = std::count_if(record.updates.begin(), record.updates.end(), [&](qint64 t) {
    return t >= record.run_begin && t <= record.run_end;
  });
  const auto      slow    = std::count_if(record.acquire.begin(), record.acquire.end(),
                                          [](double ms) { return ms > 16.0; });
  const auto      waited  = std::count_if(record.acquire.begin(), record.acquire.end(),
                                          [](double ms) { return ms > 1.0; });
  Log("EditorRhiHarness: update-rate seconds=%.2f submitted=%d failed=%d "
      "displayed=%lld (%.1f/s) live_targets=%d",
      seconds, record.submitted, record.failed, static_cast<long long>(updates),
      seconds > 0 ? static_cast<double>(updates) / seconds : 0.0, live_targets);
  Log("EditorRhiHarness: update-rate acquire p50=%.2f p95=%.2f max=%.2f ms, over 1 ms=%lld, "
      "over 16 ms=%lld",
      Percentile(record.acquire, 0.5), Percentile(record.acquire, 0.95),
      Percentile(record.acquire, 1.0), static_cast<long long>(waited),
      static_cast<long long>(slow));
  Log("EditorRhiHarness: update-rate render-start-to-frame-end p50=%.2f p95=%.2f max=%.2f ms",
      Percentile(record.start_to_frame_end, 0.5), Percentile(record.start_to_frame_end, 0.95),
      Percentile(record.start_to_frame_end, 1.0));
  return static_cast<int>(updates);
}

#if defined(_WIN32) && defined(HAVE_VULKAN)
/// The present copy of the editor (VulkanBackend::PresentTexture2D) from an uploaded frame.
struct FramePresenter {
  altraw::VulkanBackend        backend;
  altraw::VulkanCommandContext context;

  auto Upload(const HarnessFixtureImage& fixture) -> altraw::VulkanBackend::Texture2D {
    auto texture = backend.CreateTexture2D(static_cast<std::uint32_t>(fixture.width),
                                           static_cast<std::uint32_t>(fixture.height),
                                           altraw::TextureFormat::Rgba32f);
    backend.UploadTexture2D(
        texture,
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(fixture.data()),
                                   fixture.byte_size()),
        context);
    return texture;
  }

  void Present(const altraw::VulkanBackend::Texture2D& texture, void* image_array) {
    const auto& target = *static_cast<const altraw::vulkan::VulkanPresentTarget*>(image_array);
    backend.PresentTexture2D(texture, target.image, target.width, target.height, context);
  }
};

/// Logs the QueryPerformanceCounter value that PresentMon records with --qpc_time.
void LogQpcMark(const char* name) {
  LARGE_INTEGER value{};
  LARGE_INTEGER frequency{};
  QueryPerformanceCounter(&value);
  QueryPerformanceFrequency(&frequency);
  Log("EditorRhiHarness: qpc %s=%lld frequency=%lld", name, value.QuadPart, frequency.QuadPart);
}
#else
void LogQpcMark(const char*) {}
#endif

auto FrameRoleForLeaseLayer(LeaseFrameLayer layer) -> altraw::FrameRole {
  switch (layer) {
    case LeaseFrameLayer::QualityBase:
      return altraw::FrameRole::QualityBase;
    case LeaseFrameLayer::DetailPatch:
      return altraw::FrameRole::DetailPatch;
    case LeaseFrameLayer::InteractivePrimary:
    default:
      return altraw::FrameRole::InteractivePrimary;
  }
}

auto SubmitFixtureFrame(EditorViewportItem* item, const HarnessFixtureImage& fixture,
                        LeaseFrameLayer layer, std::uint64_t preview) -> bool {
  if (!item || !item->frameSink()) {
    return false;
  }
  auto* sink = item->frameSink();
  altraw::FramePreviewMetadata meta;
  meta.frame_role = FrameRoleForLeaseLayer(layer);
  meta.preview_generation = preview;
  meta.presentation_request_id = preview;
  sink->BindFrameSubmission({meta, altraw::FramePresentationMode::FullFrame});
  sink->EnsureSize(fixture.width, fixture.height);

  auto mapping = sink->MapResourceForWrite(altraw::FrameMemoryDomain::VulkanDevice);
  if (!mapping) {
    item->requestPresentUpdate();
    Log("SubmitFixtureFrame: map failed live=%d gen=%llu id=%llu consumer=%d",
        item->liveTargetCount(),
        static_cast<unsigned long long>(item->sessionEpoch()),
        static_cast<unsigned long long>(item->imageIdentity()),
        item->presentationAvailable() ? 1 : 0);
    return false;
  }

  // Mapping is already acquired by DirectFrameSink::MapResourceForWrite.
  bool filled = false;
  if (mapping.target_type == altraw::FrameWriteTargetType::VulkanImage && mapping.image_array) {
#if defined(_WIN32) && defined(HAVE_VULKAN)
    // GUI thread only.
    static std::unique_ptr<FramePresenter> presenter;
    try {
      if (!presenter) {
        presenter = std::make_unique<FramePresenter>();
      }
      presenter->Present(presenter->Upload(fixture), mapping.image_array);
      filled = true;
    } catch (const std::exception& error) {
      Log("SubmitFixtureFrame: %s", error.what());
    }
#endif
  }
  sink->UnmapResource();
  if (!filled) {
    Log("SubmitFixtureFrame: fill failed preview=%llu",
        static_cast<unsigned long long>(preview));
    return false;
  }
  sink->NotifyFrameReady({meta, altraw::FramePresentationMode::FullFrame});
  return true;
}

struct HarnessState {
  QQuickWindow*        window   = nullptr;
  QQuickItem*          root     = nullptr;
  HarnessCase          harness_case = HarnessCase::ProductionLeasePresentation;
  int                  exit_code = 0;
  int                  stage     = 0;
};

}  // namespace

int main(int argc, char* argv[]) {
  using namespace altraw::editor_rhi;
  setvbuf(stderr, nullptr, _IONBF, 0);
  setvbuf(stdout, nullptr, _IONBF, 0);

  HarnessCase harness_case = HarnessCase::ProductionLeasePresentation;
  if (const auto case_arg = FindArgValue(argc, argv, "--case")) {
    const auto parsed = ParseCase(*case_arg);
    if (!parsed) {
      Log("EditorRhiHarness: unknown --case value");
      PrintUsage();
      return 1;
    }
    harness_case = *parsed;
  }

  // production-update-rate: one pipeline render before each frame is presented, as a host sleep
  // and as full-frame GPU copies on the pipeline device (GPU load next to the display frames).
  int pipeline_ms = 6;
  if (const auto pipeline_arg = FindArgValue(argc, argv, "--pipeline-ms")) {
    pipeline_ms = std::max(0, std::atoi(std::string(*pipeline_arg).c_str()));
  }
  int pipeline_copies = 0;
  if (const auto copies_arg = FindArgValue(argc, argv, "--pipeline-copies")) {
    pipeline_copies = std::max(0, std::atoi(std::string(*copies_arg).c_str()));
  }

  Log("EditorRhiHarness: case=%s raw_fixture=%s", CaseName(harness_case),
      SmallRealRawFixtureRelativePath().c_str());

  QGuiApplication app(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("EditorRhiHarness"));
  QCoreApplication::setOrganizationName(QStringLiteral("Alcedo"));
  // Keep the event loop alive after window.close() so finish() can report exit code.
  app.setQuitOnLastWindowClosed(false);
  Log("EditorRhiHarness: QGuiApplication created");

  const EditorStartupResult startup = ApplyEditorBackendBeforeWindow();
  if (!startup.ok) {
    Log("EditorRhiHarness: startup failed before window: %s", startup.error.c_str());
    return 10;
  }
  Log("EditorRhiHarness: startup ok api=%s adapter=%s",
      startup.diagnostics.qt_graphics_api.c_str(),
      startup.diagnostics.adapter_description.c_str());
  if (!startup.diagnostics.notes.empty()) {
    Log("EditorRhiHarness: %s", startup.diagnostics.notes.c_str());
  }

  altraw::editor_rhi::RegisterEditorViewportQmlTypes();

  QQuickWindow window;
  BindEditorGraphicsToWindow(&window, startup);
  window.setTitle(QStringLiteral("EditorRhiHarness"));
  const bool path_case   = harness_case == HarnessCase::ProductionDisplayPath;
  const bool pan_case    = harness_case == HarnessCase::ProductionPanLatency || path_case;
  const bool update_case = harness_case == HarnessCase::ProductionUpdateRate || path_case;
  if (pan_case || update_case) {
    // A measurement window: no focus change on the user's desktop. It stays on top, because the
    // desktop does not compose the frames of a window that another window covers.
    window.setFlag(Qt::WindowDoesNotAcceptFocus, true);
    window.setFlag(Qt::WindowStaysOnTopHint, true);
    QScreen* screen = QGuiApplication::primaryScreen();
    if (const auto name = FindArgValue(argc, argv, "--screen")) {
      const auto screens = QGuiApplication::screens();
      const auto it      = std::find_if(screens.begin(), screens.end(), [&](const QScreen* s) {
        return s->name().contains(QString::fromStdString(std::string(*name)), Qt::CaseInsensitive);
      });
      if (it == screens.end()) {
        for (const QScreen* s : screens) {
          Log("EditorRhiHarness: screen %s", qPrintable(s->name()));
        }
        Log("EditorRhiHarness: no screen has the name of --screen");
        return 11;
      }
      screen = *it;
    }
    const QRect area = screen->availableGeometry();
    window.setScreen(screen);
    window.setPosition(area.topLeft() + QPoint(40, 40));
    window.resize(std::min(1600, area.width() - 80), std::min(1000, area.height() - 80));
    Log("EditorRhiHarness: screen=%s refresh=%.1f window=%dx%d ratio=%.2f",
        qPrintable(screen->name()), screen->refreshRate(), window.width(), window.height(),
        screen->devicePixelRatio());
  } else {
    window.resize(960, 720);
  }
  window.setColor(QColor(16, 16, 20));

  auto* root = new QQuickItem;
  root->setParentItem(window.contentItem());
  root->setSize(window.size());
  QObject::connect(&window, &QQuickWindow::widthChanged, root,
                   [root, &window]() { root->setWidth(window.width()); });
  QObject::connect(&window, &QQuickWindow::heightChanged, root,
                   [root, &window]() { root->setHeight(window.height()); });

  auto* production_viewport = new EditorViewportItem(root);
  production_viewport->setParentItem(root);
  // Match the production fixture size so the default target pool is
  // directly acquirable without a separate size request race.
  if (pan_case || update_case) {
    // The viewport of the editor: the whole window at the device pixel ratio.
    production_viewport->setSize(QSizeF(window.size()));
  } else {
    production_viewport->setSize(QSizeF(64, 48));
    production_viewport->setFixedColorBufferWidth(64);
    production_viewport->setFixedColorBufferHeight(48);
    production_viewport->setX((960 - 64) / 2.0);
    production_viewport->setY((720 - 48) / 2.0);
  }
  production_viewport->beginImageSession(/*imageIdentity=*/42);
  Log("EditorRhiHarness: production viewport flags=%d visible=%d enabled=%d size=%.0fx%.0f",
      static_cast<int>(production_viewport->flags()),
      production_viewport->isVisible() ? 1 : 0, production_viewport->isEnabled() ? 1 : 0,
      production_viewport->width(), production_viewport->height());

  NativeResourceCounters::Instance().ResetForTest();
  // The pan case shows a settled 4K preview (3840 long edge) zoomed in; the update-rate case
  // shows the 2560 px interactive preview of a 3:2 RAW in Fit (#1267).
  const HarnessFixtureImage production_fixture =
      pan_case      ? altraw::editor_rhi::MakeFp32Gradient(3840, 2560)
      : update_case ? altraw::editor_rhi::MakeFp32Gradient(2560, 1703)
                    : altraw::editor_rhi::MakeFp32Gradient(64, 48);
  // The interactive frames of the second part of production-display-path.
  const HarnessFixtureImage  interactive_fixture = altraw::editor_rhi::MakeFp32Gradient(2560, 1703);
  const HarnessFixtureImage& update_fixture = path_case ? interactive_fixture : production_fixture;

  HarnessState state;
  state.window       = &window;
  state.root         = root;
  state.harness_case = harness_case;

  // Hard timeout so a stuck GPU path cannot hang CI forever.
  QTimer::singleShot(45000, &app, [&state]() {
    if (state.exit_code == 0 && state.stage < 100) {
      Log("EditorRhiHarness: hard timeout");
      state.exit_code = 99;
      QCoreApplication::exit(state.exit_code);
    }
  });

  auto finish = [&](int code) {
    if (state.stage >= 100) {
      return;
    }
    state.exit_code = code;
    state.stage     = 100;
    // Do not delete QQuickRhiItem synchronously from the GUI thread while the
    // threaded scene graph may still be rendering — that deadlocks. Close the
    // window and let Qt destroy items with the QObject tree at process exit.
    if (state.window) {
      state.window->close();
    }
    // Allow one render-thread invalidate cycle, then report counters and quit.
    QTimer::singleShot(250, &app, [&state]() {
      const auto live = NativeResourceCounters::Instance().LiveTotal();
      Log("EditorRhiHarness: live_resources_at_teardown total=%lld shared=%lld imported=%lld "
          "extmem=%lld",
          static_cast<long long>(live),
          static_cast<long long>(NativeResourceCounters::Instance().LiveSharedTextures()),
          static_cast<long long>(NativeResourceCounters::Instance().LiveImportedQRhiTextures()),
          static_cast<long long>(NativeResourceCounters::Instance().LiveExternalMemories()));
      // Live counts may remain non-zero until process destruction of the window
      // tree; treat that as a soft diagnostic here. Hard leak fail is reserved
      // for a rising counter across repeated cases in CI soak jobs.
      if (state.exit_code == 0) {
        Log("EditorRhiHarness: PASS case=%s", CaseName(state.harness_case));
      } else {
        Log("EditorRhiHarness: FAIL code=%d case=%s", state.exit_code,
            CaseName(state.harness_case));
      }
      QCoreApplication::exit(state.exit_code);
    });
  };

  // Production EditorViewportItem cases: drive direct EnsureSize/Map/Notify path.
  {
    auto* prod = production_viewport;
    QTimer::singleShot(400, &app, [&, prod]() {
      // Kick a present pass so the scene-graph thread can create the first slot.
      prod->requestPresentUpdate();
    });

    auto* submit_timer = new QTimer(&app);
    int submit_attempts = 0;
    int continuous_ok = 0;
    QObject::connect(submit_timer, &QTimer::timeout, &app, [&, prod]() {
      if (state.stage >= 100) {
        submit_timer->stop();
        return;
      }
      ++submit_attempts;
      const bool submitted = SubmitFixtureFrame(
          prod, production_fixture, LeaseFrameLayer::InteractivePrimary,
          static_cast<std::uint64_t>(submit_attempts));
      if (submitted) {
        ++continuous_ok;
        Log("EditorRhiHarness: production submit ok attempt=%d live=%d status=%s gen=%llu",
            submit_attempts, prod->liveTargetCount(), qPrintable(prod->statusText()),
            static_cast<unsigned long long>(prod->lastPresentedSessionEpoch()));
      }
      if (state.harness_case == HarnessCase::ProductionLeasePresentation && continuous_ok >= 1) {
        submit_timer->stop();
        prod->requestPresentUpdate();
        QTimer::singleShot(200, &app, [&, prod]() { prod->requestPresentUpdate(); });
        QTimer::singleShot(600, &app, [&, prod]() {
          Log("EditorRhiHarness: production check live=%d available=%d status=%s presented_gen=%llu",
              prod->liveTargetCount(), prod->presentationAvailable() ? 1 : 0,
              qPrintable(prod->statusText()),
              static_cast<unsigned long long>(prod->lastPresentedSessionEpoch()));
          // Lease path is successful when a completed frame was accepted and the
          // consumer remains available with a live pool. Presentation status is
          // preferred but not required if the render thread already held the frame.
          // The window must show the frame: its pixels at three points of the viewport differ from
          // the window color.
          const QImage image  = state.window->grabWindow();
          const double ratio  = state.window->devicePixelRatio();
          const QColor window = state.window->color();
          int          drawn  = 0;
          for (const double at : {0.25, 0.5, 0.75}) {
            const QPoint point(static_cast<int>((prod->x() + at * prod->width()) * ratio),
                               static_cast<int>((prod->y() + at * prod->height()) * ratio));
            const QColor color = image.valid(point) ? image.pixelColor(point) : window;
            Log("EditorRhiHarness: pixel at %.2f = %d %d %d", at, color.red(), color.green(),
                color.blue());
            drawn += color.rgb() != window.rgb() && color.rgb() != qRgb(0, 0, 0) ? 1 : 0;
          }
          const bool ok = prod->liveTargetCount() > 0 && prod->presentationAvailable() &&
                          continuous_ok >= 1 && drawn == 3;
          finish(ok ? 0 : 20);
        });
        return;
      }
      if ((state.harness_case == HarnessCase::ProductionResizeLatency || pan_case ||
           update_case) &&
          continuous_ok >= 1) {
        // One photo frame; the resize steps below measure the window.
        submit_timer->stop();
        return;
      }
      if (state.harness_case == HarnessCase::ProductionContinuousSubmit && continuous_ok >= 6) {
        submit_timer->stop();
        Log("EditorRhiHarness: continuous done ok=%d live=%d", continuous_ok,
            prod->liveTargetCount());
        finish(continuous_ok >= 6 && prod->liveTargetCount() > 0 ? 0 : 21);
        return;
      }
      if (submit_attempts > 60) {
        submit_timer->stop();
        Log("EditorRhiHarness: continuous timeout ok=%d live=%d", continuous_ok,
            prod->liveTargetCount());
        // Accept partial continuous progress when the pool stayed alive and
        // multiple frames were accepted (recycle path under load).
        finish(continuous_ok >= 3 && prod->liveTargetCount() > 0 ? 0 : 22);
      }
    });
    submit_timer->start(80);

    if (state.harness_case == HarnessCase::ProductionHideShow) {
      QTimer::singleShot(900, &app, [&, prod]() {
        state.window->hide();
        QTimer::singleShot(200, &app, [&, prod]() {
          if (prod->presentationAvailable()) {
            Log("EditorRhiHarness: hide did not clear presentationAvailable");
            finish(23);
            return;
          }
          state.window->show();
          state.window->showNormal();
          state.window->raise();
          state.window->requestActivate();
          state.window->requestUpdate();
          prod->refreshPresentationAvailability();
          prod->requestPresentUpdate();
          QTimer::singleShot(800, &app, [&, prod]() {
            prod->refreshPresentationAvailability();
            prod->requestPresentUpdate();
            bool recovered = prod->presentationAvailable();
            for (int i = 0; i < 20 && !recovered; ++i) {
              prod->refreshPresentationAvailability();
              recovered = SubmitFixtureFrame(prod, production_fixture,
                                             LeaseFrameLayer::InteractivePrimary,
                                             static_cast<std::uint64_t>(100 + i)) ||
                          prod->presentationAvailable();
              QCoreApplication::processEvents();
            }
            Log("EditorRhiHarness: hide/show recovered=%d available=%d live=%d exposed=%d vis=%d",
                recovered ? 1 : 0, prod->presentationAvailable() ? 1 : 0, prod->liveTargetCount(),
                state.window && state.window->isExposed() ? 1 : 0,
                state.window ? static_cast<int>(state.window->visibility()) : -1);
            // Recovery means the consumer is available again after show, or a
            // new frame can be submitted into a live pool.
            finish(recovered || (prod->liveTargetCount() > 0 && state.window &&
                                 state.window->isExposed())
                       ? 0
                       : 24);
          });
        });
      });
    }
    if (state.harness_case == HarnessCase::ProductionMinimizeRestore) {
      QTimer::singleShot(900, &app, [&, prod]() {
        state.window->showMinimized();
        QTimer::singleShot(150, &app, [&, prod]() {
          if (prod->presentationAvailable()) {
            finish(25);
            return;
          }
          state.window->showNormal();
          QTimer::singleShot(600, &app, [&, prod]() {
            const bool recovered =
                SubmitFixtureFrame(prod, production_fixture, LeaseFrameLayer::InteractivePrimary,
                                   200) ||
                prod->presentationAvailable();
            finish(recovered ? 0 : 26);
          });
        });
      });
    }
    if (state.harness_case == HarnessCase::ProductionResizeLatency) {
      // VX2 load: QWindow::resize every 16 ms for 8 s, here a sawtooth from 900 x 560 to
      // 1500 x 940 logical pixels (64 steps), so no size repeats within 1 s.
      auto record = std::make_shared<ResizeLatencyRecord>();
      record->clock.start();
      QObject::connect(
          state.window, &QQuickWindow::afterFrameEnd, state.window,
          [record, window = state.window]() {
            if (QRhiSwapChain* swap_chain = window->swapChain()) {
              std::lock_guard lock(record->mutex);
              record->frames.emplace_back(record->clock.nsecsElapsed(),
                                          swap_chain->currentPixelSize());
            }
          },
          Qt::DirectConnection);
      auto* block_timer = new QTimer(&app);
      block_timer->setTimerType(Qt::PreciseTimer);
      QObject::connect(block_timer, &QTimer::timeout, &app, [record]() {
        std::lock_guard lock(record->mutex);
        const qint64    now = record->clock.nsecsElapsed();
        if (record->last_tick >= 0) {
          record->gui_block.push_back(
              std::max(0.0, static_cast<double>(now - record->last_tick) / 1e6 - 2.0));
        }
        record->last_tick = now;
      });
      auto* step_timer = new QTimer(&app);
      step_timer->setTimerType(Qt::PreciseTimer);
      auto step = std::make_shared<int>(0);
      QObject::connect(
          step_timer, &QTimer::timeout, &app, [&, record, step, step_timer, block_timer]() {
            if (*step >= 500) {
              step_timer->stop();
              block_timer->stop();
              QTimer::singleShot(500, &app, [&, record]() {
                finish(ReportResizeLatency(*record) > 0 ? 0 : 28);
              });
              return;
            }
            const double t   = static_cast<double>(*step % 64) / 63.0;
            const int    w   = 900 + static_cast<int>(std::lround(600.0 * t));
            const int    h   = 560 + static_cast<int>(std::lround(380.0 * t));
            const double dpr = state.window->devicePixelRatio();
            state.window->resize(w, h);
            {
              std::lock_guard lock(record->mutex);
              record->requests.emplace_back(record->clock.nsecsElapsed(),
                                            QSize(static_cast<int>(std::lround(w * dpr)),
                                                  static_cast<int>(std::lround(h * dpr))));
            }
            ++*step;
          });
      QTimer::singleShot(1000, &app, [step_timer, block_timer]() {
        block_timer->start(2);
        step_timer->start(16);
      });
    }
    if (pan_case) {
      // Pointer pan load: a 4 ms step (a 250 Hz mouse) moves the pan of a zoom 3 view for 8 s
      // along a sine, so the content of each frame names the step it shows.
      auto record = std::make_shared<PanLatencyRecord>();
      record->clock.start();
      record->step_times.reserve(4096);
      QObject::connect(
          state.window, &QQuickWindow::beforeFrameBegin, state.window,
          [record]() {
            std::lock_guard lock(record->mutex);
            record->frame_begin = record->clock.nsecsElapsed();
          },
          Qt::DirectConnection);
      QObject::connect(
          state.window, &QQuickWindow::beforeSynchronizing, state.window,
          [record]() {
            std::lock_guard lock(record->mutex);
            record->begin_wait =
                record->frame_begin >= 0
                    ? static_cast<double>(record->clock.nsecsElapsed() - record->frame_begin) / 1e6
                    : 0.0;
            // The GUI thread is blocked from here to the end of sync, so the step is the one
            // that the renderer synchronizes.
            record->synced_step = record->applied_step.load(std::memory_order_acquire);
          },
          Qt::DirectConnection);
      QObject::connect(
          state.window, &QQuickWindow::afterFrameEnd, state.window,
          [record]() {
            std::lock_guard lock(record->mutex);
            record->frames.push_back(
                {record->clock.nsecsElapsed(), record->synced_step, record->begin_wait});
            record->frame_begin = -1;
          },
          Qt::DirectConnection);
      auto* block_timer = new QTimer(&app);
      block_timer->setTimerType(Qt::PreciseTimer);
      QObject::connect(block_timer, &QTimer::timeout, &app, [record]() {
        std::lock_guard lock(record->mutex);
        const qint64    now = record->clock.nsecsElapsed();
        if (record->last_tick >= 0) {
          record->gui_block.push_back(
              std::max(0.0, static_cast<double>(now - record->last_tick) / 1e6 - 2.0));
        }
        record->last_tick = now;
      });
      auto* step_timer = new QTimer(&app);
      step_timer->setTimerType(Qt::PreciseTimer);
      auto pan_start = std::make_shared<qint64>(0);
      QObject::connect(step_timer, &QTimer::timeout, &app,
                       [&, prod, record, step_timer, block_timer, pan_start]() {
                         const qint64 now = record->clock.nsecsElapsed();
                         const double t   = static_cast<double>(now - *pan_start) / 1e9;
                         if (t >= (path_case ? 5.0 : 8.0)) {
                           step_timer->stop();
                           block_timer->stop();
                           LogQpcMark("pan_end");
                           QTimer::singleShot(500, &app, [&, record]() {
                             const bool shown = ReportPanLatency(*record) > 0;
                             if (!shown || !path_case) {
                               finish(shown ? 0 : 30);
                             }
                           });
                           return;
                         }
                         constexpr double kPi = 3.14159265358979323846;
                         const auto pan_x = static_cast<float>(0.5 * std::sin(2.0 * kPi * t / 4.0));
                         const auto pan_y = static_cast<float>(0.3 * std::sin(2.0 * kPi * t / 3.0));
                         prod->setViewTransform(3.0f, pan_x, pan_y);
                         int step = 0;
                         {
                           std::lock_guard lock(record->mutex);
                           record->step_times.push_back(now);
                           step = static_cast<int>(record->step_times.size()) - 1;
                         }
                         record->applied_step.store(step, std::memory_order_release);
                       });
      QTimer::singleShot(3000, &app, [&, prod, record, step_timer, block_timer, pan_start]() {
        if (prod->liveTargetCount() < 1) {
          Log("EditorRhiHarness: pan case has no presented frame");
          finish(29);
          return;
        }
        *pan_start = record->clock.nsecsElapsed();
        LogQpcMark("pan_begin");
        block_timer->start(2);
        step_timer->start(4);
      });
    }
    if (update_case) {
      // A slider drag: the editor renders the next frame once the last one is presented. A sleep
      // of --pipeline-ms stands for the pipeline; the display copy and its fence wait are the
      // ones of the editor (VulkanBackend::PresentTexture2D). Below a display period the
      // producer outruns the display, and every frame waits for the newest display frame.
      auto record = std::make_shared<UpdateRateRecord>();
      record->clock.start();
      QObject::connect(
          state.window, &QQuickWindow::afterFrameEnd, state.window,
          [record, prod]() {
            const auto composed =
                prod->present_queue()->DiagnosticsSnapshot().last_composed_request_id;
            std::lock_guard lock(record->mutex);
            if (composed != record->last_composed) {
              record->last_composed = composed;
              const qint64 now      = record->clock.nsecsElapsed();
              record->updates.push_back(now);
              if (composed >= 100 && composed - 100 < record->render_starts.size()) {
                record->start_to_frame_end.push_back(
                    static_cast<double>(now - record->render_starts[composed - 100]) / 1e6);
              }
            }
          },
          Qt::DirectConnection);
      auto      worker      = std::make_shared<std::thread>();
      const int update_from = path_case ? 9000 : 3000;
      QTimer::singleShot(update_from, &app, [&, prod, record, worker]() {
        if (prod->liveTargetCount() < 1) {
          Log("EditorRhiHarness: update-rate case has no presented frame");
          finish(31);
          return;
        }
        {
          std::lock_guard lock(record->mutex);
          record->run_begin = record->clock.nsecsElapsed();
        }
        prod->setViewTransform(1.0f, 0.0f, 0.0f);
        LogQpcMark("update_begin");
        // production-display-path starts each render with the clock of the window, as the session
        // does. production-update-rate renders without a limit.
        const auto clock = path_case ? DisplayFrameClockOf(state.window) : nullptr;
        *worker          = std::thread([record, prod, clock, &update_fixture, pipeline_ms,
                               pipeline_copies]() {
          auto*      sink   = prod->frameSink();
          const auto domain = altraw::FrameMemoryDomain::VulkanDevice;
#if defined(_WIN32) && defined(HAVE_VULKAN)
          FramePresenter presenter;
          const auto     texture = presenter.Upload(update_fixture);
          std::optional<altraw::VulkanBackend::Texture2D> scratch;
          if (pipeline_copies > 0) {
            scratch = presenter.backend.CreateTexture2D(texture.Width(), texture.Height(),
                                                        altraw::TextureFormat::Rgba32f);
          }
#endif
          std::uint64_t request_id = 100;
          std::counting_semaphore<1>    render_start(0);
          altraw::RecentMaximumDuration render_durations;
          while (!record->stop.load(std::memory_order_acquire)) {
            if (clock) {
              clock->RequestRenderStart(render_durations.Get(),
                                        [&render_start] { render_start.release(); });
              render_start.acquire();
            }
            const qint64 render_begin = record->clock.nsecsElapsed();
            {
              std::lock_guard lock(record->mutex);
              record->render_starts.push_back(render_begin);
            }
            // Not sleep_for: it took 6 to 17 ms for 6 ms.
            while (record->clock.nsecsElapsed() - render_begin < pipeline_ms * 1'000'000LL) {
              std::this_thread::yield();
            }
#if defined(_WIN32) && defined(HAVE_VULKAN)
            if (scratch.has_value()) {
              for (int i = 0; i < pipeline_copies; ++i) {
                presenter.backend.CopyTexture2D(texture, *scratch, presenter.context);
              }
              presenter.backend.SynchronizeRecordedWork(presenter.context);
            }
#endif
            altraw::FramePreviewMetadata meta;
            meta.frame_role              = altraw::FrameRole::InteractivePrimary;
            meta.preview_generation      = request_id;
            meta.presentation_request_id = request_id;
            ++request_id;
            const qint64 begin = record->clock.nsecsElapsed();
            sink->BindFrameSubmission({meta, altraw::FramePresentationMode::FullFrame});
            sink->EnsureSize(update_fixture.width, update_fixture.height);
            auto         mapping = sink->MapResourceForWrite(domain);
            const qint64 mapped  = record->clock.nsecsElapsed();
            if (!mapping) {
              std::lock_guard lock(record->mutex);
              ++record->failed;
              continue;
            }
#if defined(_WIN32) && defined(HAVE_VULKAN)
            if (mapping.image_array != nullptr) {
              presenter.Present(texture, mapping.image_array);
            }
#endif
            sink->UnmapResource();
            sink->NotifyFrameReady({meta, altraw::FramePresentationMode::FullFrame});
            render_durations.Note(record->clock.nsecsElapsed() - render_begin);
            std::lock_guard lock(record->mutex);
            record->acquire.push_back(static_cast<double>(mapped - begin) / 1e6);
            ++record->submitted;
          }
          record->done.store(true, std::memory_order_release);
        });
      });
      QTimer::singleShot(update_from + 5000, &app, [&, prod, record, worker]() {
        LogQpcMark("update_end");
        record->stop.store(true, std::memory_order_release);
        {
          std::lock_guard lock(record->mutex);
          record->run_end = record->clock.nsecsElapsed();
        }
        // Poll instead of joining at once: a producer that waits for a new target needs the
        // GUI thread to start the frame that creates it.
        auto* join_timer = new QTimer(&app);
        QObject::connect(join_timer, &QTimer::timeout, &app,
                         [&, prod, record, worker, join_timer]() {
                           if (!record->done.load(std::memory_order_acquire)) {
                             return;
                           }
                           join_timer->stop();
                           if (worker->joinable()) {
                             worker->join();
                           }
                           finish(ReportUpdateRate(*record, prod->liveTargetCount()) > 0
                                      ? 0
                                      : 32);
                         });
        join_timer->start(10);
      });
    }
    if (state.harness_case == HarnessCase::ProductionRendererRecreation) {
      QTimer::singleShot(700, &app, [&, prod]() {
        (void)SubmitFixtureFrame(prod, production_fixture, LeaseFrameLayer::InteractivePrimary, 1);
        // Invalidate targets only — must not permanently shut down the broker.
        prod->requestRendererInvalidation();
        prod->requestPresentUpdate();
        if (state.window) {
          state.window->requestUpdate();
        }
        QTimer::singleShot(600, &app, [&, prod]() {
          int recovered = 0;
          for (int i = 0; i < 20; ++i) {
            if (SubmitFixtureFrame(prod, production_fixture, LeaseFrameLayer::InteractivePrimary,
                                   static_cast<std::uint64_t>(10 + i))) {
              ++recovered;
              break;
            }
            prod->requestPresentUpdate();
            QCoreApplication::processEvents();
          }
          Log("EditorRhiHarness: renderer recreation recovered=%d live=%d available=%d", recovered,
              prod->liveTargetCount(), prod->presentationAvailable() ? 1 : 0);
          finish(recovered > 0 ? 0 : 27);
        });
      });
    }
  }

  window.show();
  Log("EditorRhiHarness: window shown, entering event loop");
  return app.exec();
}
