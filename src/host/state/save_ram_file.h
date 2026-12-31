// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::host {

// The file that a machine's saved games are in: what it keeps by battery or on its memory cards. It is written soon
// after a game has saved, not only as the machine stops. When a state or rewinding has put older ones into the machine,
// the file as it was is copied to the "older" folder beside it before they are written over it.
class SaveRamFile {
public:
  using Clock = std::chrono::steady_clock;
  using Bytes = std::vector<std::uint8_t>;

  // Copies kept of one file; the oldest goes first.
  static constexpr std::size_t kCopies = 20;

  explicit SaveRamFile(std::filesystem::path path) : path_(std::move(path)) {}

  [[nodiscard]] const std::filesystem::path& path() const { return path_; }
  // What it holds; nullopt if there is none. Throws std::runtime_error if it can't be read.
  [[nodiscard]] std::optional<Bytes> read();

  // What the machine holds now. Written once it has stayed the same from one call to the next, so not in the middle of
  // a save, or has kept changing for half a minute; `now`: at once. Throws std::runtime_error if it can't be.
  void keep(std::span<const std::uint8_t> memory, bool now, Clock::time_point time = Clock::now());

  // The machine is about to get what it held earlier. The caller has it kept first.
  void going_back() { went_back_ = true; }
  [[nodiscard]] bool went_back() const { return went_back_; }

private:
  std::filesystem::path path_;
  std::optional<Bytes> written_; // what the file holds, once that is known
  Bytes seen_;                   // at the last call, if it wasn't that
  std::optional<Clock::time_point> changed_;
  bool went_back_ = false;
};

// Copies a file of saved games to the "older" folder beside it, with the date in its name. Throws std::runtime_error.
void copy_to_older(const std::filesystem::path& path);

} // namespace vitrine::host
