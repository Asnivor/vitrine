// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Rml {
class Context;
}

namespace vitrine::frontend {

// The tape-to-+3-disk tool's window (opened from the tape panel): the tape's loading screen, how the
// disk will be made (or why it can't be yet), the files as they go on the disk and the rewritten DISK
// loader, and Save. The work is cores/zxspectrum/tools/tape_to_disk; this only shows it.
class TapeDiskTool {
public:
  struct Callbacks {
    std::function<void(bool insert)> save;  // save the disk (and put it in the drive)
    std::function<void()> close;
    std::function<void()> capture;  // the snapshot route: take the running game as it is now
  };
  struct File {
    std::string tape_name, disk_name, type, size;
    bool bad = false;
  };
  struct View {
    std::string tape;                // the tape's name
    std::filesystem::path screen;    // a PNG of the loading screen, or empty
    bool can_make = false;
    std::string route;               // "File copy" / "Needs the snapshot route"
    std::vector<std::string> notes;
    std::vector<File> files;
    std::vector<std::string> listing;
    bool has_drive = false;          // the machine has a disk drive to put it in
    bool can_capture = false;        // the snapshot route is open: Capture takes the game
  };

  TapeDiskTool(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks);
  ~TapeDiskTool();
  TapeDiskTool(const TapeDiskTool&) = delete;
  TapeDiskTool& operator=(const TapeDiskTool&) = delete;

  void open(const View& view);
  void close();
  [[nodiscard]] bool is_open() const;
  void raise();

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::frontend
