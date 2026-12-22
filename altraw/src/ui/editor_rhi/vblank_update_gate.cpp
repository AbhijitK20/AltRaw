//  Copyright 2026 Yurun Zi
//  SPDX-License-Identifier: Apache-2.0

#include "ui/editor_rhi/vblank_update_gate.hpp"

#include <QQuickWindow>

#ifdef _WIN32

#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>

#include <QCoreApplication>
#include <QEvent>
#include <QSurfaceFormat>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace altraw::editor_rhi {
namespace {

using Microsoft::WRL::ComPtr;

/// A wait in beginFrame above this time means that the swapchain has no free image.
constexpr std::chrono::milliseconds kFullQueueWait{2};

/// The DXGI output that shows a monitor; null when no adapter reports it.
auto FindOutput(HMONITOR monitor) -> ComPtr<IDXGIOutput> {
  ComPtr<IDXGIFactory1> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
    return nullptr;
  }
  ComPtr<IDXGIAdapter1> adapter;
  for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
    ComPtr<IDXGIOutput> output;
    for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
      DXGI_OUTPUT_DESC desc{};
      if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor) {
        return output;
      }
    }
  }
  return nullptr;
}

/// Holds the update requests of one window and delivers them at the vertical blank.
class VblankUpdateGate final : public QObject {
 public:
  explicit VblankUpdateGate(QQuickWindow* window) : QObject(window), window_(window) {
    window_->installEventFilter(this);
    // Both signals come from the render thread, before and after the wait for a swapchain image.
    connect(
        window_, &QQuickWindow::beforeFrameBegin, this,
        [this] { frame_begin_ = std::chrono::steady_clock::now(); }, Qt::DirectConnection);
    connect(
        window_, &QQuickWindow::beforeSynchronizing, this,
        [this] {
          if (std::chrono::steady_clock::now() - frame_begin_ > kFullQueueWait) {
            queue_full_ = true;
          }
        },
        Qt::DirectConnection);
    thread_ = std::thread([this] { Run(); });
  }

  ~VblankUpdateGate() override {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  auto eventFilter(QObject* watched, QEvent* event) -> bool override {
    if (watched != window_ || event->type() != QEvent::UpdateRequest || delivering_) {
      return false;
    }
    if (!held_) {
      held_ = true;
      {
        std::lock_guard lock(mutex_);
        // The native window can change (QWindow::destroy and create), so it is read each time.
        hwnd_  = reinterpret_cast<HWND>(window_->winId());
        armed_ = true;
        // One period without a frame lets the display take a frame from the full queue. Without
        // it, each later frame waits for an image while the GUI thread is locked.
        vertical_blanks_ = queue_full_.exchange(false) ? 2 : 1;
      }
      wake_.notify_all();
    }
    return true;
  }

 private:
  /// GUI thread, after a vertical blank: starts the held frame.
  void Deliver() {
    if (!held_) {
      return;
    }
    held_       = false;
    delivering_ = true;
    QEvent request(QEvent::UpdateRequest);
    QCoreApplication::sendEvent(window_, &request);
    delivering_ = false;
  }

  void Run() {
    HMONITOR            monitor = nullptr;
    ComPtr<IDXGIOutput> output;
    for (;;) {
      HWND hwnd            = nullptr;
      int  vertical_blanks = 1;
      {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [this] { return armed_ || stop_; });
        if (stop_) {
          return;
        }
        armed_          = false;
        hwnd            = hwnd_;
        vertical_blanks = vertical_blanks_;
      }
      const HMONITOR current = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
      if (current != monitor || !output) {
        monitor = current;
        output  = FindOutput(monitor);
      }
      for (int blank = 0; blank < vertical_blanks; ++blank) {
        if (!output || FAILED(output->WaitForVBlank())) {
          // A monitor that sleeps or was removed has no vertical blank: one 60 Hz period instead.
          output.Reset();
          Sleep(16);
        }
      }
      QMetaObject::invokeMethod(this, [this] { Deliver(); }, Qt::QueuedConnection);
    }
  }

  QQuickWindow*           window_     = nullptr;
  /// GUI thread: a request waits for the vertical blank; the gate sends the request itself.
  bool                    held_       = false;
  bool                    delivering_ = false;

  /// Render thread: the start of the present frame, before its wait for a swapchain image.
  std::chrono::steady_clock::time_point frame_begin_{};
  /// Set by the render thread, taken by the GUI thread.
  std::atomic<bool>       queue_full_{false};

  std::mutex              mutex_;
  std::condition_variable wake_;
  bool                    armed_ = false;
  bool                    stop_  = false;
  HWND                    hwnd_  = nullptr;
  int                     vertical_blanks_ = 1;
  std::thread             thread_;
};

}  // namespace

void PrepareVblankUpdateGate() {
  // QWindow::requestUpdate() delivers the request after this idle time (5 ms by default); the
  // gate decides the time of the frame, so the request reaches it at once.
  if (!qEnvironmentVariableIsSet("QT_QPA_UPDATE_IDLE_TIME")) {
    qputenv("QT_QPA_UPDATE_IDLE_TIME", "0");
  }
}

void InstallVblankUpdateGate(QQuickWindow* window) {
  if (!window) {
    return;
  }
  // Swap interval 1: a synchronized present (FIFO), which each driver has. With swap interval 0
  // the NVIDIA driver copies the frames to the window without synchronization, which tears and
  // drops frames, and the Intel driver has only the immediate mode, which also tears.
  QSurfaceFormat format = window->requestedFormat();
  format.setSwapInterval(1);
  window->setFormat(format);
  new VblankUpdateGate(window);
}

}  // namespace altraw::editor_rhi

#else

namespace altraw::editor_rhi {

void PrepareVblankUpdateGate() {}

void InstallVblankUpdateGate(QQuickWindow* /*window*/) {}

}  // namespace altraw::editor_rhi

#endif
