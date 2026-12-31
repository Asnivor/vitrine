// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace vitrine::frontend {

// The machine's own thread (docs/emulation-thread.md, backlog 29).
//
// One mutex guards the session and everything a frame touches (the app's state, its audio and A/V dump, the UI it
// notifies). The thread takes it to run whatever frames are due; the main thread holds it for its whole loop except
// the wait for the display (SDL's swapchain acquire), which is where a slow present used to hold the machine back.
// The machine still runs one frame at a time on one thread at a time, so nothing about emulation changes.
//
// The main thread re-taking the lock straight after its wait could starve this thread (the lock is not fair): it
// calls handoff() first, which lets a waiting step through.
class EmulationThread {
public:
  // Runs the frames due, with the lock held. Returns how long until it next wants to run, in nanoseconds; 0 or less
  // when it has nothing to do (it is asked again shortly).
  using Step = std::function<std::int64_t()>;
  // Sleeps, without the lock, for about that long (the app's precise delay; tests pass their own).
  using Wait = std::function<void(std::int64_t nanoseconds)>;

  EmulationThread(Step step, Wait wait);
  ~EmulationThread();
  EmulationThread(const EmulationThread&) = delete;
  EmulationThread& operator=(const EmulationThread&) = delete;

  void start();
  void stop(); // joins; the thread steps no more

  // The lock the main thread holds through its loop.
  [[nodiscard]] std::mutex& mutex() { return mutex_; }
  // Before re-taking the lock after a wait: lets a step that is waiting for it go first.
  void handoff();
  [[nodiscard]] bool on_thread() const { return std::this_thread::get_id() == id_.load(); }
  [[nodiscard]] std::uint64_t steps() const { return steps_.load(); } // (for tests and logs)
  [[nodiscard]] bool waiting() const { return wanting_.load(); }      // a step is waiting for the lock

  // Never asleep for longer than this, so a change (the machine resumed, a setting) is taken up promptly.
  static constexpr std::int64_t kMaxWaitNs = 2'000'000;

private:
  void run();

  Step step_;
  Wait wait_;
  std::mutex mutex_;
  std::thread thread_;
  std::atomic<std::thread::id> id_{}; // set by the thread itself, which can run before `thread_` is assigned
  std::atomic<bool> quit_{false};
  std::atomic<bool> wanting_{false}; // the thread is waiting for the lock
  std::atomic<std::uint64_t> steps_{0};
};

} // namespace vitrine::frontend
