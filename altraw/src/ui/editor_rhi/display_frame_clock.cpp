//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/editor_rhi/display_frame_clock.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h comes first.
#include <dwmapi.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#endif

#include <QCoreApplication>
#include <QEvent>
#include <QQuickWindow>
#include <QScreen>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "ui/editor_rhi/display_frame_schedule.hpp"

namespace altraw::editor_rhi {
namespace {

auto NowNs() -> std::int64_t {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

#ifdef _WIN32

/// The period and the next vertical blank of the composition by DWM. DWM has one clock for all
/// screens: on a computer with a 60 Hz and a 240 Hz screen it composed both at 60 Hz, so the
/// vertical blank of the screen that shows the window is not the time at which a frame is taken.
struct Composition {
  std::int64_t period_ns = 0;
  std::int64_t vblank_ns = 0;
};

auto ReadComposition() -> std::optional<Composition> {
  DWM_TIMING_INFO info{};
  info.cbSize = sizeof(info);
  LARGE_INTEGER frequency{};
  QueryPerformanceFrequency(&frequency);
  if (FAILED(DwmGetCompositionTimingInfo(nullptr, &info)) || info.qpcRefreshPeriod == 0) {
    return std::nullopt;
  }
  // std::chrono::steady_clock is the performance counter in nanoseconds.
  const auto to_ns = [&frequency](std::uint64_t ticks) {
    const auto rate = static_cast<std::uint64_t>(frequency.QuadPart);
    return static_cast<std::int64_t>(ticks / rate * 1'000'000'000 +
                                     ticks % rate * 1'000'000'000 / rate);
  };
  return Composition{to_ns(info.qpcRefreshPeriod), to_ns(info.qpcVBlank)};
}

/// True when @p monitor is on the adapter @p luid.
auto MonitorIsOnAdapter(HMONITOR monitor, const std::array<std::uint8_t, 8>& luid) -> bool {
  LUID adapter_luid{};
  static_assert(sizeof(adapter_luid) == sizeof(luid));
  std::memcpy(&adapter_luid, luid.data(), sizeof(adapter_luid));
  // A new factory knows the screens of this moment.
  Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
  Microsoft::WRL::ComPtr<IDXGIAdapter>  adapter;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
      FAILED(factory->EnumAdapterByLuid(adapter_luid, IID_PPV_ARGS(&adapter)))) {
    return false;
  }
  Microsoft::WRL::ComPtr<IDXGIOutput> output;
  for (UINT i = 0; SUCCEEDED(adapter->EnumOutputs(i, output.ReleaseAndGetAddressOf())); ++i) {
    DXGI_OUTPUT_DESC description{};
    if (SUCCEEDED(output->GetDesc(&description)) && description.Monitor == monitor) {
      return true;
    }
  }
  return false;
}

/// A wait that ends at a time or at a wake. std::condition_variable has the 15.6 ms steps of the
/// system timer.
class DeadlineWait {
 public:
  DeadlineWait()
      : wake_(CreateEventW(nullptr, FALSE, FALSE, nullptr)),
        timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS)) {}
  ~DeadlineWait() {
    CloseHandle(timer_);
    CloseHandle(wake_);
  }
  DeadlineWait(const DeadlineWait&)                    = delete;
  auto operator=(const DeadlineWait&) -> DeadlineWait& = delete;

  void Wake() { SetEvent(wake_); }

  void WaitUntil(std::unique_lock<std::mutex>& lock, std::optional<std::int64_t> deadline) {
    lock.unlock();
    if (!deadline) {
      WaitForSingleObject(wake_, INFINITE);
    } else if (const std::int64_t left = *deadline - NowNs(); left > 0) {
      LARGE_INTEGER due{};
      due.QuadPart = -std::max<std::int64_t>(left / 100, 1);
      SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE);
      const HANDLE handles[] = {wake_, timer_};
      WaitForMultipleObjects(2, handles, FALSE, INFINITE);
    }
    lock.lock();
  }

 private:
  HANDLE wake_  = nullptr;
  HANDLE timer_ = nullptr;
};

#else

class DeadlineWait {
 public:
  void Wake() { wake_.notify_all(); }
  void WaitUntil(std::unique_lock<std::mutex>& lock, std::optional<std::int64_t> deadline) {
    if (deadline) {
      wake_.wait_until(lock, std::chrono::steady_clock::time_point(
                                 std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                     std::chrono::nanoseconds(*deadline))));
    } else {
      wake_.wait(lock);
    }
  }

 private:
  std::condition_variable wake_;
};

#endif

class DisplayFrameClockThread final : public DisplayFrameClock {
 public:
  /// @p on_window_frame is called on the clock thread with the start time of each requested window
  /// frame.
  explicit DisplayFrameClockThread(std::function<void(std::int64_t)> on_window_frame)
      : on_window_frame_(std::move(on_window_frame)) {
    thread_ = std::thread([this] { Run(); });
  }

  ~DisplayFrameClockThread() override { Stop(); }

  /// Ends the thread and calls the render start that waits. GUI thread.
  void Stop() {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    wait_.Wake();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  /// The refresh period of the screen, for a display without a composition clock.
  void SetScreenPeriod(std::int64_t period_ns) {
    std::lock_guard lock(mutex_);
    screen_period_ns_ = period_ns;
  }

  void SetScreenOnRenderAdapter(bool on_render_adapter) {
    std::lock_guard lock(mutex_);
    schedule_.SetScreenOnRenderAdapter(on_render_adapter);
  }

  void NoteWindowFrameDuration(std::int64_t duration_ns) {
    std::lock_guard lock(mutex_);
    schedule_.NoteWindowFrameDuration(duration_ns);
  }

  void RequestRenderStart(std::int64_t render_ns, std::function<void()> start) override {
    {
      std::lock_guard lock(mutex_);
      if (!stop_) {
        render_start_ = std::exchange(start, nullptr);
        render_ns_    = render_ns;
        render_at_.reset();
      }
    }
    if (start) {
      start();
      return;
    }
    wait_.Wake();
  }

  void RequestWindowFrame() override {
#ifdef _WIN32
    {
      std::lock_guard lock(mutex_);
      window_frame_requested_ = true;
    }
    wait_.Wake();
#endif
  }

 private:
  void Run() {
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#endif
    std::unique_lock lock(mutex_);
    while (!stop_) {
      const std::int64_t now = NowNs();
      if ((render_start_ && !render_at_) || (window_frame_requested_ && !window_frame_at_)) {
        ReadDisplay();
      }
      if (render_start_ && !render_at_) {
        render_at_ = schedule_.NextRender(now, render_ns_);
      }
      if (window_frame_requested_ && !window_frame_at_) {
        window_frame_at_ = schedule_.NextWindowFrame(now);
      }
      if (render_at_ && *render_at_ <= now) {
        schedule_.NoteRender(now, render_ns_);
        render_at_.reset();
        const auto start = std::exchange(render_start_, nullptr);
        lock.unlock();
        start();
        lock.lock();
        continue;
      }
      if (window_frame_at_ && *window_frame_at_ <= now) {
        schedule_.NoteWindowFrame(now);
        window_frame_at_.reset();
        window_frame_requested_ = false;
        lock.unlock();
        on_window_frame_(now);
        lock.lock();
        continue;
      }
      auto deadline = window_frame_at_;
      if (render_at_ && (!deadline || *render_at_ < *deadline)) {
        deadline = render_at_;
      }
      wait_.WaitUntil(lock, deadline);
    }
    const auto start = std::exchange(render_start_, nullptr);
    lock.unlock();
    if (start) {
      start();
    }
  }

  /// Read the clock of the display for the start times that the thread calculates next.
  void ReadDisplay() {
#ifdef _WIN32
    if (const auto composition = ReadComposition()) {
      schedule_.SetDisplay(composition->period_ns, composition->vblank_ns);
      return;
    }
#endif
    schedule_.SetDisplay(screen_period_ns_, std::nullopt);
  }

  std::function<void(std::int64_t)> on_window_frame_;
  std::mutex                        mutex_;
  DeadlineWait                      wait_;
  DisplayFrameSchedule              schedule_;
  std::int64_t                      screen_period_ns_       = 16'666'667;
  bool                              stop_                   = false;
  bool                              window_frame_requested_ = false;
  std::optional<std::int64_t>       window_frame_at_;
  std::function<void()>             render_start_;
  std::int64_t                      render_ns_ = 0;
  std::optional<std::int64_t>       render_at_;
  std::thread                       thread_;
};

/// The connection of a window with its clock; a child object of the window.
class WindowFrameSource final : public QObject {
 public:
  WindowFrameSource(QQuickWindow*                              window,
                    std::optional<std::array<std::uint8_t, 8>> render_adapter_luid)
      : QObject(window),
        window_(window),
        render_adapter_luid_(render_adapter_luid),
        clock_(std::make_shared<DisplayFrameClockThread>([this](std::int64_t start_ns) {
          QMetaObject::invokeMethod(
              this, [this, start_ns] { StartWindowFrame(start_ns); }, Qt::QueuedConnection);
        })) {
    ReadScreen();
    connect(window_, &QWindow::screenChanged, this, [this] { ReadScreen(); });
#ifdef _WIN32
    window_->installEventFilter(this);
    // Emitted on the render thread after the present of the frame.
    connect(
        window_, &QQuickWindow::afterFrameEnd, this,
        [this] {
          if (const auto start_ns = window_frame_start_ns_.exchange(0); start_ns != 0) {
            clock_->NoteWindowFrameDuration(NowNs() - start_ns);
          }
        },
        Qt::DirectConnection);
#endif
  }

  ~WindowFrameSource() override { clock_->Stop(); }

  auto clock() const -> std::shared_ptr<DisplayFrameClock> { return clock_; }

  auto eventFilter(QObject* watched, QEvent* event) -> bool override {
    if (watched != window_ || event->type() != QEvent::UpdateRequest || starting_) {
      return false;
    }
    clock_->RequestWindowFrame();
    return true;
  }

 private:
  void ReadScreen() {
    const QScreen* screen  = window_->screen();
    const double   refresh = screen != nullptr ? screen->refreshRate() : 0.0;
    clock_->SetScreenPeriod(static_cast<std::int64_t>(1.0e9 / (refresh > 1.0 ? refresh : 60.0)));
#ifdef _WIN32
    if (screen != nullptr && render_adapter_luid_) {
      if (const auto* native = screen->nativeInterface<QNativeInterface::QWindowsScreen>()) {
        clock_->SetScreenOnRenderAdapter(
            MonitorIsOnAdapter(native->handle(), *render_adapter_luid_));
      }
    }
#endif
  }

  void StartWindowFrame(std::int64_t start_ns) {
    window_frame_start_ns_.store(start_ns);
    starting_ = true;
    QEvent request(QEvent::UpdateRequest);
    QCoreApplication::sendEvent(window_, &request);
    starting_ = false;
  }

  QQuickWindow*                              window_ = nullptr;
  std::optional<std::array<std::uint8_t, 8>> render_adapter_luid_;
  /// GUI thread: the update request comes from the clock, not from Qt.
  bool                                       starting_ = false;
  /// The start of the window frame that the render thread has not ended yet; 0 without one.
  std::atomic<std::int64_t>                  window_frame_start_ns_{0};
  std::shared_ptr<DisplayFrameClockThread>   clock_;
};

}  // namespace

void InstallDisplayFrameClock(QQuickWindow*                              window,
                              std::optional<std::array<std::uint8_t, 8>> render_adapter_luid) {
  if (window != nullptr) {
    new WindowFrameSource(window, render_adapter_luid);
  }
}

auto DisplayFrameClockOf(const QQuickWindow* window) -> std::shared_ptr<DisplayFrameClock> {
  if (window == nullptr) {
    return nullptr;
  }
  for (QObject* child : window->children()) {
    if (const auto* source = dynamic_cast<const WindowFrameSource*>(child)) {
      return source->clock();
    }
  }
  return nullptr;
}

}  // namespace altraw::editor_rhi
