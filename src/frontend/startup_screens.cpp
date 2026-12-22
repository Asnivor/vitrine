// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/startup_screens.h"

#include <SDL3/SDL_thread.h>

#include <exception>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace vitrine::frontend {

namespace {

// A slow machine's picture (an Amiga's, an animated screen that never settles) is taken as it is by then.
constexpr double kSecondsAtMost = 15.0;

void write_picture(const std::filesystem::path& path, const std::vector<std::byte>& png) {
  std::filesystem::create_directories(path.parent_path());
  // written beside it, then renamed: a picture is never half there
  auto part = path;
  part += ".part";
  {
    std::ofstream out(part, std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    if (!out) {
      throw std::runtime_error("could not write " + part.string());
    }
  }
  std::filesystem::rename(part, path);
}

} // namespace

StartupScreens::~StartupScreens() {
  {
    const std::lock_guard lock(mutex_);
    quit_ = true;
    cancel_ = true;
  }
  wake_.notify_all();
  if (thread_.joinable()) {
    thread_.join();
  }
}

void StartupScreens::request(Request request) {
  {
    const std::lock_guard lock(mutex_);
    next_ = std::move(request);
    done_.reset();
    cancel_ = true;  // the one being taken, if any
  }
  if (!thread_.joinable()) {
    thread_ = std::thread([this] { work(); });
  }
  wake_.notify_all();
}

void StartupScreens::stop() {
  std::unique_lock lock(mutex_);
  next_.reset();
  cancel_ = true;
  idle_.wait(lock, [this] { return !busy_; });
  done_.reset();
}

std::optional<StartupScreens::Done> StartupScreens::take() {
  const std::lock_guard lock(mutex_);
  return std::exchange(done_, std::nullopt);
}

StartupScreens::Done StartupScreens::take_picture(const Request& request) {
  Done done{request.factory->info().id, request.model, {}, {}};
  try {
    for (const auto& requirement : request.factory->firmware()) {
      const auto it = request.firmware.find(requirement.id);
      firmware_.set_override(requirement.id, it == request.firmware.end() ? std::filesystem::path() : it->second);
    }
    firmware_.rescan();  // the user may have added some
    host::StartupScreenLimits limits;
    limits.seconds = kSecondsAtMost;
    const auto screen = host::capture_startup_screen(*request.factory, request.sync,
                                                     firmware_.provider(request.factory->firmware()), limits, &cancel_);
    if (screen.result == host::StartupScreen::Result::Shown) {
      write_picture(request.path, screen.png);
      done.path = request.path;
    }
  } catch (const std::exception& e) {
    done.error = e.what();
  }
  return done;
}

void StartupScreens::work() {
  SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
  std::unique_lock lock(mutex_);
  for (;;) {
    wake_.wait(lock, [this] { return quit_ || next_; });
    if (quit_) {
      return;
    }
    const auto request = *std::exchange(next_, std::nullopt);
    busy_ = true;
    cancel_ = false;
    lock.unlock();
    auto done = take_picture(request);
    lock.lock();
    busy_ = false;
    if (!cancel_) {
      done_ = std::move(done);
    }
    idle_.notify_all();
  }
}

} // namespace vitrine::frontend
