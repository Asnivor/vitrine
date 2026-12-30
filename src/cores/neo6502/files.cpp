// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/fileinterface.cpp
//               and core/firmware/sources/hardware/fileimplementation.cpp

#include "cores/neo6502/files.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace vitrine::neo6502 {

namespace {

using devices::FatFile;
using devices::FatResult;
using devices::FatVolume;

enum Error : std::uint8_t {
  kGood = 0x00,
  kUnknown = 0x01,
  kEndOfFile = 0x02,
  kNoFile = 0x11,
  kNoPath = 0x12,
  kInvalidDrive = 0x13,
  kInvalidName = 0x14,
  kInvalidParameter = 0x15,
  kDenied = 0x21,
  kExists = 0x22,
  kNotEnabled = 0x34,
  kNoFileSystem = 0x35,
  kNoRoom = 0x43,
};

enum Mode : std::uint8_t { kRead, kWrite, kReadWrite, kCreate };

constexpr int kObjects = 0xFFFF; // the address that stands for the object memory
constexpr int kDrives = 4;

constexpr std::uint8_t kReadOnly = 0x01; // FAT's
constexpr std::uint8_t kHidden = 0x02;
constexpr std::uint8_t kArchive = 0x20;

// The board has no clock: every file is of 1 January 2022.
constexpr devices::FatTime kNow = {static_cast<std::uint16_t>((2022 - 1980) << 9 | 1 << 5 | 1), 0};

Files::Details details_of(const FatFile& file) {
  Files::Details details;
  details.bytes = file.folder() ? 0 : file.size;
  details.attributes = static_cast<std::uint8_t>(
      (file.folder() ? Files::kFolder : 0) | ((file.attributes & kArchive) != 0 ? 0x04 : 0) |
      ((file.attributes & kReadOnly) != 0 ? 0x08 : 0) | ((file.attributes & kHidden) != 0 ? 0x10 : 0));
  return details;
}

std::string_view parent_of(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? std::string_view() : path.substr(0, slash);
}

std::uint8_t error_of(FatResult result) {
  switch (result) {
  case FatResult::kDone:
    return kGood;
  case FatResult::kNotFound:
    return kNoFile;
  case FatResult::kExists:
    return kExists;
  case FatResult::kBadName:
    return kInvalidName;
  case FatResult::kNoCard:
    return kNotEnabled;
  case FatResult::kDenied:
  case FatResult::kNotEmpty:
  case FatResult::kFull:
    break;
  }
  return kDenied;
}

bool is_dots(std::string_view name) { return name == "." || name == ".."; }

} // namespace

void Files::insert(std::shared_ptr<devices::DiskImage> stick, bool restored) {
  stick_ = std::move(stick);
  if (!restored) {
    reset();
  }
}

void Files::reset() {
  handles_ = {};
  folder_.clear();
  listing_ = false;
  listed_.clear();
  entry_ = 0;
}

void Files::sync_state(emu::StateArchive& s) {
  s.section("files", 1, [&] {
    for (Handle& handle : handles_) {
      s.sync("open", handle.open);
      s.sync("mode", handle.mode);
      s.sync("place", handle.place);
      s.sync("path", handle.path);
    }
    s.sync("folder", folder_);
    s.sync("listing", listing_);
    s.sync("listed", listed_);
    s.sync("entry", entry_);
  });
}

// A name in the current folder, or a path from the root, to one that FatVolume takes.
std::uint8_t Files::resolve(std::string_view name, std::string& path) const {
  if (const std::size_t colon = name.find(':'); colon != std::string_view::npos) {
    const std::string_view drive = name.substr(0, colon);
    if (drive.size() != 1 || drive[0] < '0' || drive[0] >= '0' + kDrives) {
      return kInvalidDrive;
    }
    if (drive[0] != '0') {
      return kNotEnabled;
    }
    name.remove_prefix(colon + 1);
  }
  if (stick_ == nullptr) {
    return kNotEnabled;
  }
  path = !name.empty() && (name[0] == '/' || name[0] == '\\') ? std::string() : folder_;
  while (!name.empty()) {
    const std::size_t end = std::min(name.find_first_of("/\\"), name.size());
    const std::string_view part = name.substr(0, end);
    name.remove_prefix(std::min(end + 1, name.size()));
    if (part == "..") {
      path = parent_of(path);
    } else if (!part.empty() && part != ".") {
      path += path.empty() ? "" : "/";
      path += part;
    }
  }
  return kGood;
}

std::uint8_t Files::find(std::string_view path, FatFile& file) const {
  const FatVolume volume(std::as_const(*stick_));
  if (!volume.good()) {
    return kNoFileSystem;
  }
  if (const auto found = volume.find(path)) {
    file = *found;
    return kGood;
  }
  const auto folder = volume.find(parent_of(path));
  return folder && folder->folder() ? kNoFile : kNoPath;
}

const Files::Handle* Files::opened(int handle) const {
  if (handle >= static_cast<int>(handles_.size()) || !handles_[static_cast<std::size_t>(handle)].open) {
    return nullptr;
  }
  return &handles_[static_cast<std::size_t>(handle)];
}
Files::Handle* Files::opened(int handle) { return const_cast<Handle*>(std::as_const(*this).opened(handle)); }

std::uint32_t Files::size_of(const Handle& handle) const {
  FatFile file;
  return stick_ != nullptr && find(handle.path, file) == kGood ? file.size : 0;
}

std::uint8_t Files::open(int number, std::string_view name, int mode) {
  if (number >= static_cast<int>(handles_.size())) {
    return kUnknown;
  }
  Handle& handle = handles_[static_cast<std::size_t>(number)];
  if (handle.open || mode > kCreate) {
    return kInvalidParameter;
  }
  std::string path;
  if (const std::uint8_t error = resolve(name, path); error != kGood) {
    return error;
  }
  used_ = true;
  FatFile file;
  const std::uint8_t found = find(path, file);
  if (mode == kCreate) {
    if (found == kGood && (file.folder() || (file.attributes & kReadOnly) != 0)) {
      return kDenied;
    }
    if (found != kGood && found != kNoFile) {
      return found;
    }
    FatVolume volume(*stick_);
    if (const std::uint8_t error = error_of(volume.create(path, kNow, file)); error != kGood) {
      return error;
    }
  } else {
    if (found != kGood) {
      return found;
    }
    if (file.folder()) {
      return kNoFile;
    }
    if (mode != kRead && (file.attributes & kReadOnly) != 0) {
      return kDenied;
    }
  }
  handle = {true, static_cast<std::uint8_t>(mode), 0, path};
  return kGood;
}

std::uint8_t Files::close(int number) {
  if (number == kAll) {
    handles_ = {};
    return kGood;
  }
  Handle* handle = opened(number);
  if (handle == nullptr) {
    return kInvalidParameter;
  }
  *handle = {};
  return kGood;
}

bool Files::extend(FatFile& file, std::uint32_t bytes) {
  static constexpr std::array<std::uint8_t, 512> kEmpty{};
  FatVolume volume(*stick_);
  while (file.size < bytes) {
    const std::size_t count = std::min<std::size_t>(kEmpty.size(), bytes - file.size);
    if (volume.write(file, file.size, std::span(kEmpty).first(count), kNow) != count) {
      return false;
    }
  }
  return true;
}

std::uint8_t Files::seek(int number, std::uint32_t place) {
  Handle* handle = opened(number);
  if (handle == nullptr) {
    return kUnknown;
  }
  FatFile file;
  if (const std::uint8_t error = find(handle->path, file); error != kGood) {
    return error;
  }
  if (place > file.size) {
    // Past the end, a file that is written to grows, as far as the stick has room.
    if (handle->mode == kRead || !extend(file, place)) {
      place = file.size;
    }
  }
  handle->place = place;
  return kGood;
}

std::uint8_t Files::tell(int number, std::uint32_t& place) const {
  const Handle* handle = opened(number);
  if (handle == nullptr) {
    return kInvalidParameter;
  }
  place = handle->place;
  return kGood;
}

std::uint8_t Files::size(int number, std::uint32_t& bytes) const {
  const Handle* handle = opened(number);
  if (handle == nullptr) {
    return kInvalidParameter;
  }
  bytes = size_of(*handle);
  return kGood;
}

std::uint8_t Files::at_end(int number, bool& end) const {
  std::uint32_t bytes = 0;
  if (const std::uint8_t error = size(number, bytes); error != kGood) {
    return error;
  }
  end = bytes == opened(number)->place;
  return kGood;
}

std::uint8_t Files::set_size(int number, std::uint32_t bytes) {
  Handle* handle = opened(number);
  if (handle == nullptr) {
    return kInvalidParameter;
  }
  if (handle->mode == kRead) {
    return kDenied;
  }
  used_ = true;
  FatFile file;
  if (const std::uint8_t error = find(handle->path, file); error != kGood) {
    return error;
  }
  if (bytes < file.size) {
    FatVolume volume(*stick_);
    std::vector<std::uint8_t> kept(bytes);
    volume.read(file, 0, kept);
    if (volume.create(handle->path, kNow, file) != FatResult::kDone ||
        volume.write(file, 0, kept, kNow) != kept.size()) {
      return kDenied;
    }
  } else if (!extend(file, bytes)) {
    return kDenied;
  }
  handle->place = std::min(handle->place, bytes);
  return kGood;
}

std::size_t Files::read_bytes(Handle& handle, std::span<std::uint8_t> bytes) {
  FatFile file;
  if (find(handle.path, file) != kGood) {
    return 0;
  }
  const std::size_t done = FatVolume(std::as_const(*stick_)).read(file, handle.place, bytes);
  handle.place += static_cast<std::uint32_t>(done);
  moved_ += static_cast<std::uint32_t>(done);
  used_ = true;
  return done;
}

std::uint8_t Files::read(int number, int address, std::uint16_t& count) {
  Handle* handle = opened(number);
  if (handle == nullptr) {
    return kInvalidParameter;
  }
  std::span<std::uint8_t> room =
      address == kObjects ? std::span<std::uint8_t>(memory_.objects) : std::span(memory_.ram).subspan(address & 0xFFFF);
  room = room.first(std::min<std::size_t>(room.size(), count));
  count = 0;
  if (handle->mode == kWrite) {
    return kDenied;
  }
  count = static_cast<std::uint16_t>(read_bytes(*handle, room));
  return count == 0 ? kEndOfFile : kGood;
}

std::uint8_t Files::write(int number, int address, std::uint16_t& count) {
  if (address == kObjects) {
    return kUnknown;
  }
  Handle* handle = opened(number);
  if (handle == nullptr) {
    return kInvalidParameter;
  }
  const std::size_t wanted = std::min<std::size_t>(count, memory_.ram.size() - static_cast<std::size_t>(address));
  count = 0;
  if (handle->mode == kRead) {
    return kDenied;
  }
  FatFile file;
  if (const std::uint8_t error = find(handle->path, file); error != kGood) {
    return error;
  }
  const std::span<const std::uint8_t> bytes = std::span(memory_.ram).subspan(static_cast<std::size_t>(address), wanted);
  count = static_cast<std::uint16_t>(FatVolume(*stick_).write(file, handle->place, bytes, kNow));
  handle->place += count;
  moved_ += count;
  used_ = true;
  return count < wanted ? kDenied : kGood;
}

std::uint8_t Files::load(std::string_view name, int address, std::optional<std::uint16_t>& start) {
  constexpr std::array<std::uint8_t, 4> kMark = {0x03, 'N', 'E', 'O'};
  start.reset();
  if (const std::uint8_t error = open(0, name, kRead); error != kGood) {
    return error;
  }
  Handle& handle = handles_[0];
  std::array<std::uint8_t, 8> header{};
  read_bytes(handle, header);
  std::uint8_t error = kGood;
  if (std::ranges::equal(std::span(header).first<4>(), kMark)) {
    error = load_blocks(handle);
    if (const int first = header[6] | header[7] << 8; first != 0xFFFF) {
      start = static_cast<std::uint16_t>(first);
    }
  } else {
    handle.place = 0;
    auto count =
        static_cast<std::uint16_t>(address == kObjects ? memory_.objects.size() : std::min(0xFFFF, 0x10000 - address));
    error = read(0, address, count);
    if (error != kGood) {
      return error; // the firmware leaves an empty file open
    }
  }
  close(0);
  return error;
}

// Each block: whether another follows, its address and size, a comment to a zero byte, and the bytes.
std::uint8_t Files::load_blocks(Handle& handle) {
  constexpr int kBasicProgram = 0xFFFD; // where BASIC says that its program goes
  constexpr int kBasicPointer = 0x820;
  std::vector<std::uint8_t> bytes(size_of(handle) - std::min(size_of(handle), handle.place));
  read_bytes(handle, bytes);
  std::size_t at = 0;
  const auto next = [&] { return at < bytes.size() ? bytes[at++] : std::uint8_t{0}; };
  bool more = true;
  while (more) {
    more = (next() & 0x80) != 0;
    int address = next();
    address |= next() << 8;
    int count = next();
    count |= next() << 8;
    if (address == kBasicProgram) {
      address = memory_.word(kBasicPointer);
    }
    while (next() != 0) {
    }
    for (int i = 0; i < count; ++i) {
      const std::uint8_t value = next();
      if (address != kObjects && address + i < 0x10000) {
        memory_.write(address + i, value);
      } else if (address == kObjects && i < static_cast<int>(memory_.objects.size())) {
        memory_.objects[static_cast<std::size_t>(i)] = value;
      }
    }
  }
  return kGood;
}

std::uint8_t Files::save(std::string_view name, int address, int count) {
  if (address == kObjects) {
    return kUnknown;
  }
  if (const std::uint8_t error = open(0, name, kCreate); error != kGood) {
    return error;
  }
  auto done = static_cast<std::uint16_t>(count);
  if (const std::uint8_t error = write(0, address, done); error != kGood) {
    return error;
  }
  return close(0);
}

std::uint8_t Files::stat(std::string_view name, Details& details) const {
  std::string path;
  std::uint8_t error = resolve(name, path);
  if (error == kGood && path.empty()) {
    error = kInvalidName; // the root has no entry
  }
  FatFile file;
  if (error == kGood) {
    error = find(path, file);
  }
  if (error == kGood) {
    details = details_of(file);
  }
  return error;
}

std::uint8_t Files::rename(std::string_view name, std::string_view new_name) {
  std::string from;
  std::string to;
  Details details;
  if (stat(new_name, details) == kGood) {
    return kUnknown;
  }
  if (const std::uint8_t error = stat(name, details); error != kGood) {
    return error;
  }
  if (const std::uint8_t error = std::max(resolve(name, from), resolve(new_name, to)); error != kGood) {
    return error;
  }
  used_ = true;
  return error_of(FatVolume(*stick_).rename(from, to));
}

std::uint8_t Files::copy(std::string_view name, std::string_view new_name) {
  std::string from;
  std::string to;
  Details details;
  if (const std::uint8_t error = stat(name, details); error != kGood) {
    return error;
  }
  if ((details.attributes & kFolder) != 0) {
    return kNoFile;
  }
  if (const std::uint8_t error = std::max(resolve(name, from), resolve(new_name, to)); error != kGood) {
    return error;
  }
  used_ = true;
  FatVolume volume(*stick_);
  const auto source = volume.find(from);
  if (!source || volume.find(to).value_or(FatFile{}).folder()) {
    return kDenied;
  }
  std::vector<std::uint8_t> bytes(source->size);
  volume.read(*source, 0, bytes);
  moved_ += source->size * 2;
  FatFile made;
  if (const std::uint8_t error = error_of(volume.create(to, kNow, made)); error != kGood) {
    return error;
  }
  return volume.write(made, 0, bytes, kNow) == bytes.size() ? kGood : kDenied;
}

std::uint8_t Files::remove(std::string_view name) {
  std::string path;
  Details details;
  if (const std::uint8_t error = stat(name, details); error != kGood) {
    return error;
  }
  static_cast<void>(resolve(name, path));
  used_ = true;
  return error_of(FatVolume(*stick_).remove(path));
}

std::uint8_t Files::make_folder(std::string_view name) {
  std::string path;
  Details details;
  const std::uint8_t found = stat(name, details);
  if (found != kNoFile) {
    return found == kGood ? static_cast<std::uint8_t>(kExists) : found;
  }
  static_cast<void>(resolve(name, path));
  used_ = true;
  return error_of(FatVolume(*stick_).make_folder(path, kNow));
}

std::uint8_t Files::change_folder(std::string_view name) {
  std::string path;
  if (const std::uint8_t error = resolve(name, path); error != kGood) {
    return error;
  }
  FatFile file;
  const std::uint8_t error = find(path, file);
  if (error == kNoFile || (error == kGood && !file.folder())) {
    return kNoPath;
  }
  if (error == kGood) {
    folder_ = path;
  }
  return error;
}

std::uint8_t Files::current_folder(std::string& name, std::size_t room) const {
  name.clear();
  if (stick_ == nullptr) {
    return kNotEnabled;
  }
  const std::string full = "0:/" + folder_;
  if (full.size() >= room) {
    return kNoRoom;
  }
  name = full;
  return kGood;
}

std::uint8_t Files::open_folder(std::string_view name) {
  listing_ = false;
  std::string path;
  if (const std::uint8_t error = resolve(name, path); error != kGood) {
    return error;
  }
  FatFile file;
  const std::uint8_t error = find(path, file);
  if (error == kNoFile || (error == kGood && !file.folder())) {
    return kNoPath;
  }
  if (error == kGood) {
    listing_ = true;
    listed_ = path;
    entry_ = 0;
  }
  return error;
}

std::uint8_t Files::next_entry(std::string& name, Details& details) {
  if (!listing_) {
    return kUnknown;
  }
  used_ = true;
  const auto files = stick_ != nullptr ? FatVolume(std::as_const(*stick_)).list(listed_) : std::nullopt;
  while (files && entry_ < files->size()) {
    const FatFile& file = (*files)[entry_++];
    if (!is_dots(file.name)) {
      name = file.name;
      details = details_of(file);
      return kGood;
    }
  }
  listing_ = false;
  return kEndOfFile;
}

std::uint8_t Files::close_folder() {
  listing_ = false;
  return kGood;
}

void Files::list(const Show& show) const {
  if (stick_ == nullptr) {
    return;
  }
  if (const auto files = FatVolume(std::as_const(*stick_)).list(folder_)) {
    for (const FatFile& file : *files) {
      show(file.name, details_of(file));
    }
  }
}

} // namespace vitrine::neo6502
