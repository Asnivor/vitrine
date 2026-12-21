// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/emulation_thread.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

using vitrine::frontend::EmulationThread;

namespace {

void sleep_ns(std::int64_t ns) { std::this_thread::sleep_for(std::chrono::nanoseconds(ns)); }

// Waits (up to two seconds) for a condition another thread makes true.
template <class F>
bool eventually(F&& f) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!f()) {
    if (std::chrono::steady_clock::now() > until) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return true;
}

} // namespace

TEST_CASE("Emulation thread: steps run on their own thread, again and again", "[emuthread]") {
  std::atomic<int> calls{0};
  std::atomic<bool> elsewhere{true};
  EmulationThread* self = nullptr;
  EmulationThread thread(
      [&] {
        elsewhere = elsewhere && self->on_thread();
        ++calls;
        return std::int64_t{100'000};
      },
      sleep_ns);
  self = &thread;
  thread.start();
  CHECK(eventually([&] { return calls.load() >= 5; }));
  thread.stop();
  CHECK(elsewhere.load());
  CHECK_FALSE(thread.on_thread());
}

TEST_CASE("Emulation thread: the main thread's lock keeps steps out", "[emuthread]") {
  std::atomic<bool> inside{false};
  std::atomic<bool> overlapped{false};
  EmulationThread thread(
      [&] {
        if (inside.load()) {
          overlapped = true;
        }
        return std::int64_t{0};
      },
      sleep_ns);
  thread.start();
  for (int round = 0; round < 20; ++round) {
    std::lock_guard<std::mutex> lock(thread.mutex());
    inside = true;
    const auto before = thread.steps();
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    CHECK(thread.steps() == before); // nothing stepped while held
    inside = false;
  }
  thread.stop();
  CHECK_FALSE(overlapped.load());
}

TEST_CASE("Emulation thread: a step waiting for the lock goes first after the main thread's wait", "[emuthread]") {
  EmulationThread thread([] { return std::int64_t{0}; }, sleep_ns);
  thread.start();
  for (int round = 0; round < 20; ++round) {
    std::unique_lock<std::mutex> lock(thread.mutex());
    REQUIRE(eventually([&] { return thread.waiting(); }));
    const auto before = thread.steps(); // the thread is waiting for the lock
    lock.unlock();                      // the main thread's wait for the display...
    thread.handoff();                   // ...and before it takes the lock back
    lock.lock();
    CHECK(thread.steps() > before);
  }
  thread.stop();
}

TEST_CASE("Emulation thread: nothing steps once stopped", "[emuthread]") {
  EmulationThread thread([] { return std::int64_t{0}; }, sleep_ns);
  thread.start();
  CHECK(eventually([&] { return thread.steps() > 0; }));
  thread.stop();
  const auto after = thread.steps();
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  CHECK(thread.steps() == after);
  thread.stop(); // (twice is harmless)
}
