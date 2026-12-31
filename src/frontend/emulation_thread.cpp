// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/emulation_thread.h"

#include <algorithm>
#include <utility>

namespace vitrine::frontend {

EmulationThread::EmulationThread(Step step, Wait wait) : step_(std::move(step)), wait_(std::move(wait)) {}

EmulationThread::~EmulationThread() { stop(); }

void EmulationThread::start() {
  if (thread_.joinable()) {
    return;
  }
  quit_ = false;
  thread_ = std::thread([this] { run(); });
}

void EmulationThread::stop() {
  quit_ = true;
  if (thread_.joinable()) {
    thread_.join();
    id_ = std::thread::id{};
  }
}

void EmulationThread::handoff() {
  // A step waiting for the lock gets it now; the main thread waits (briefly: a step is a few frames at most) until it
  // has been through.
  while (wanting_.load(std::memory_order_acquire) && !quit_.load()) {
    std::this_thread::yield();
  }
}

void EmulationThread::run() {
  id_ = std::this_thread::get_id();
  while (!quit_.load()) {
    std::int64_t next = 0;
    {
      wanting_.store(true, std::memory_order_release);
      std::lock_guard<std::mutex> lock(mutex_);
      wanting_.store(false, std::memory_order_release);
      if (quit_.load()) {
        break;
      }
      next = step_();
      ++steps_;
    }
    wait_(next > 0 ? std::min(next, kMaxWaitNs) : kMaxWaitNs);
  }
  wanting_.store(false, std::memory_order_release);
}

} // namespace vitrine::frontend
