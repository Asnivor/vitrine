// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/edit/edit.h"
#include "media/edit/tape_edit.h"
#include "media/medium/medium.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace vitrine::host {

// An image or a tape open in the media tool, with the changes made to it that aren't in its file yet.
class OpenMedium {
public:
  explicit OpenMedium(const std::filesystem::path& path); // throws std::runtime_error if it can't be read

  [[nodiscard]] const std::filesystem::path& path() const { return path_; }
  [[nodiscard]] const std::string& name() const { return opened_->name; }
  // As it is with its changes. Out of date after one.
  [[nodiscard]] const media::Medium& medium() const;
  // Its files on a volume; null: none Vitrine reads.
  [[nodiscard]] const media::FilingSystem* files(std::size_t volume) const;

  // What changes it: a disk's files and sectors, or a tape's blocks. Null if it can't be changed; why_not() says why.
  [[nodiscard]] media::ImageEdit* disk();
  [[nodiscard]] media::TapeEdit* tape();
  [[nodiscard]] const std::string& why_not() const { return why_not_; }

  [[nodiscard]] bool changed() const;
  [[nodiscard]] std::string undo_name() const;
  [[nodiscard]] std::string redo_name() const;
  void undo();
  void redo();

  // The image as it is now, read back and checked. Throws std::runtime_error if it doesn't hold what it should.
  [[nodiscard]] std::vector<std::uint8_t> image() const;
  // Over its file, whose first version is kept beside it; or to a new file, which is then the one that is open. Throws.
  void save();
  void save_as(const std::filesystem::path& path);
  void discard(); // every change since it was opened or saved

private:
  void look_for_edit();

  std::filesystem::path path_;
  std::unique_ptr<media::Medium> opened_;
  std::vector<std::uint8_t> in_file_; // what the file holds, if that can be written over
  std::unique_ptr<media::ImageEdit> disk_;
  std::unique_ptr<media::TapeEdit> tape_;
  bool looked_ = false;
  std::string why_not_;
};

} // namespace vitrine::host
