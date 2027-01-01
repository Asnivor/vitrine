// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/create/hard_disk.h"
#include "media/medium/medium.h"
#include "media/volume/edit_source.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Changing what is on a disk image: files and folders added, deleted and renamed. Large file-backed images keep changed
// blocks in an overlay; image() gives the changed image, and only after reading it back and finding every file on it as
// it should be.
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

  // A file's bytes changed for others: its name, type and date stay as far as the disk can have them again.
  void replace(std::size_t volume, std::string_view path, std::vector<std::uint8_t> bytes);
  // A volume formatted anew, as the filing system it has or, for a partition that has none yet, the one its table says.
  void format_volume(std::size_t volume, const std::string& name, std::uint32_t serial);
  // A partition added to or taken off a PC's MBR hard disk. Existing partition ranges and the boot code stay as they
  // are.
  void add_partition(const NewPartition& partition);
  void remove_partition(std::size_t volume);
  // Which that would be; empty if Vitrine can't.
  [[nodiscard]] std::optional<DiskSystem> formats_as(std::size_t volume) const;
  // Bytes of the disk itself, whatever they belong to. Throws, and changes nothing, if they end past the disk.
  void write(std::uint64_t offset, std::span<const std::uint8_t> bytes);

  // A volume's filing system changes the disk as it sees fit (media/check). What files it then has, nobody knows before.
  void work_on(std::size_t volume, const std::function<void(const FilingSystem& files, EditSource& disk)>& work);

  // Everything `work` changes counts as one step, called `name` ("Delete GAME"). If it throws, none of it is done, and
  // the error goes on.
  void step(std::string name, const std::function<void()>& work);
  // The same, but it is all taken back afterwards: a trial, that leaves no trace.
  void trial(const std::function<void()>& work);

  // The steps taken back and made again; each names the step, or is empty where there is none.
  [[nodiscard]] std::string undo_name() const;
  [[nodiscard]] std::string redo_name() const;
  void undo();
  void redo();

  [[nodiscard]] bool changed() const { return done_ != saved_; }
  // The image has been written to a file as it is now: that is what changed() goes by from here on.
  void saved() { saved_ = done_; }
  // Changed 128-byte units for a file-backed image, kept as an overlay while it is open.
  [[nodiscard]] const EditSource::Units& changed_units() const { return disk_->changed_units(); }
  [[nodiscard]] std::uint64_t size() const { return disk_->size(); }
  // The changed image, in the format it had. Throws std::runtime_error if what it holds isn't what it should.
  [[nodiscard]] std::vector<std::uint8_t> image() const;

private:
  struct Known {
    std::shared_ptr<const std::vector<std::uint8_t>> bytes;
    bool added = false; // a machine that counts in whole records may have made it longer
  };
  using Files = std::multimap<std::string, Known>; // by path; a folder's ends with "/"
  using Expected = std::map<std::size_t, Files>;   // by volume
  struct Step {
    std::string name;
    EditSource::Units before, after;
    Expected files_before, files_after;
  };

  [[nodiscard]] const FilingSystem& files(std::size_t volume) const;
  template <typename F>
  void change(std::string name, F&& apply);
  [[nodiscard]] std::vector<std::uint8_t> put_back() const;
  static void look(const FilingSystem& files, const FileEntry* folder, const std::string& path, int depth, Files& out);

  Medium original_;
  std::shared_ptr<EditSource> disk_;
  Medium medium_;
  Expected expected_; // what each volume that was changed should hold
  std::vector<Step> steps_;
  std::size_t at_ = 0; // how many of them are done
  // Which state of the image this is, each with a number of its own, and which was last saved.
  std::uint64_t done_ = 0, saved_ = 0, last_ = 0;
  std::vector<std::uint64_t> states_{0}; // after each number of steps
};

} // namespace vitrine::media
