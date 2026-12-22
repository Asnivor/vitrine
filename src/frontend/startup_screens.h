// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "host/firmware/firmware_manager.h"
#include "host/startup_screen.h"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace vitrine::frontend {

// Takes the start screen's pictures on a thread of its own: one machine at a time, the newest request replacing the
// one before. The user's machine never runs beside it (stop() before starting one).
class StartupScreens {
public:
  struct Request {
    const emu::CoreFactory* factory = nullptr;
    emu::SettingsValues sync;
    std::map<std::string, std::filesystem::path> firmware;  // the files the user chose for firmware ids
    std::string model;
    std::filesystem::path path;  // the PNG to write
  };
  struct Done {
    std::string core;
    std::string model;
    std::filesystem::path path;  // empty: no picture
    std::string error;           // the machine couldn't start
  };

  // The thread has a firmware manager of its own, for the same folders as the app's.
  StartupScreens(std::filesystem::path user_firmware, std::filesystem::path bundled_firmware)
      : firmware_(std::move(user_firmware), std::move(bundled_firmware)) {}
  ~StartupScreens();
  StartupScreens(const StartupScreens&) = delete;
  StartupScreens& operator=(const StartupScreens&) = delete;

  void request(Request request);
  // Gives up the current picture and waits for its machine to be gone (a frame's time).
  void stop();
  // The last picture finished since the last call.
  [[nodiscard]] std::optional<Done> take();

private:
  void work();
  [[nodiscard]] Done take_picture(const Request& request);

  std::mutex mutex_;
  std::condition_variable wake_;
  std::condition_variable idle_;
  std::optional<Request> next_;
  std::optional<Done> done_;
  bool busy_ = false;
  bool quit_ = false;
  std::atomic<bool> cancel_{false};
  host::FirmwareManager firmware_;  // the thread's
  std::thread thread_;  // started by the first request
};

} // namespace vitrine::frontend
