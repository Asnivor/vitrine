// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace vitrine::host {

// One running copy of a program per folder: a second start hands its files to the first and ends. The first holds a
// lock on a file there, which goes with it however it ends; the others leave notes beside it.
class SingleInstance {
public:
  explicit SingleInstance(const std::filesystem::path& folder);
  ~SingleInstance();
  SingleInstance(const SingleInstance&) = delete;
  SingleInstance& operator=(const SingleInstance&) = delete;

  // Whether this is the running one. Also true where the folder can't be written, as nothing can be handed over there.
  [[nodiscard]] bool first() const { return first_; }
  // To the one that is running: these files, or none, which only brings it to the front. False if that can't be
  // written.
  bool hand_over(const std::vector<std::filesystem::path>& files) const;
  // What others have handed over since the last call; nothing: none came.
  [[nodiscard]] std::optional<std::vector<std::filesystem::path>> take() const;

private:
  std::filesystem::path folder_;
  bool first_ = true;
  std::intptr_t lock_ = -1;
};

} // namespace vitrine::host
