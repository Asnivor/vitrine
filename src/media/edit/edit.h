// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/medium/medium.h"
#include "media/volume/edit_source.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// Changing what is on a disk image: files and folders added, deleted and renamed. All of it happens in memory; image()
// gives the changed image, and only after reading it back and finding every file on it as it should be.
namespace vitrine::media {

class ImageEdit {
public:
  // Throws std::runtime_error, with a message for the user, if it isn't an image that can be changed.
  explicit ImageEdit(const Medium& medium);

  // The disk as it now is. What it gave before a change is out of date after one.
  [[nodiscard]] const Medium& medium() const { return medium_; }
  // Whether the files on a volume can be changed.
  [[nodiscard]] bool can_change(std::size_t volume) const;

  // Each throws std::runtime_error, with a reason for the user, and then nothing has changed. `folder`: the path of one
  // ("Tools/Disk"), or empty for the top. add() and make_folder() give the name as the disk has it: a machine's names
  // are shorter, and in fewer letters.
  std::string add(std::size_t volume, std::string_view folder, const NewFile& file);
  std::string make_folder(std::size_t volume, std::string_view folder, std::string_view name);
  void remove(std::size_t volume, std::string_view path);
  std::string rename(std::size_t volume, std::string_view path, std::string_view name);

  [[nodiscard]] bool changed() const { return changed_; }
  // The changed image, in the format it had. Throws std::runtime_error if what it holds isn't what it should.
  [[nodiscard]] std::vector<std::uint8_t> image() const;

private:
  struct Known {
    std::vector<std::uint8_t> bytes;
    bool added = false; // a machine that counts in whole records may have made it longer
  };
  using Files = std::multimap<std::string, Known>; // by path; a folder's ends with "/"

  [[nodiscard]] const FilingSystem& files(std::size_t volume) const;
  template <typename F>
  void change(F&& apply);
  [[nodiscard]] std::vector<std::uint8_t> put_back() const;
  static void look(const FilingSystem& files, const FileEntry* folder, const std::string& path, int depth, Files& out);

  Medium original_;
  std::shared_ptr<EditSource> disk_;
  Medium medium_;
  std::map<std::size_t, Files> expected_; // what each volume that was changed should hold
  bool changed_ = false;
};

} // namespace vitrine::media
