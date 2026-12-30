// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/specnext/file_calls.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <span>
#include <tuple>

namespace vitrine::cores::specnext {
namespace {

using devices::FatFile;
using devices::FatResult;
using devices::FatVolume;

enum Call : std::uint8_t {
  kFileMap = 0x85,
  kStreamStart = 0x86,
  kStreamEnd = 0x87,
  kDosVersion = 0x88,
  kDrive = 0x89,
  kOwnHandle = 0x8D,
  kDate = 0x8E,
  kCapabilities = 0x91,
  kDriver = 0x92,
  kDosCall = 0x94,
  kOpen = 0x9A,
  kClose = 0x9B,
  kSync = 0x9C,
  kRead = 0x9D,
  kWrite = 0x9E,
  kSeek = 0x9F,
  kPosition = 0xA0,
  kFileStatus = 0xA1,
  kFileResize = 0xA2,
  kOpenFolder = 0xA3,
  kReadFolder = 0xA4,
  kTellFolder = 0xA5,
  kSeekFolder = 0xA6,
  kRewindFolder = 0xA7,
  kCurrentFolder = 0xA8,
  kChangeFolder = 0xA9,
  kMakeFolder = 0xAA,
  kRemoveFolder = 0xAB,
  kStatus = 0xAC,
  kDelete = 0xAD,
  kResize = 0xAE,
  kAttributes = 0xAF,
  kRename = 0xB0,
  kFreeSpace = 0xB1,
};

enum : std::uint8_t {
  kDone = 0,
  kNotFound = 5,
  kInputOutput = 6,
  kBadName = 7,
  kDenied = 8,
  kFull = 9,
  kTooManyOpen = 12,
  kBadHandle = 13,
  kNoDevice = 14,
  kIsFolder = 16,
  kNotFolder = 17,
  kExists = 18,
  kNoCommand = 22,
};

// F_OPEN's modes
constexpr int kWantsToRead = 0x01;
constexpr int kWantsToWrite = 0x02;
constexpr int kHeader = 0x40;
constexpr int kCreation = 0x0C;
constexpr int kOpenOrCreate = 0x08;
constexpr int kCreateNew = 0x04;
constexpr int kCreateEmpty = 0x0C;

// F_OPENDIR's
constexpr int kLongNames = 0x10;
constexpr int kBothNames = 0x18;
constexpr int kWildcards = 0x20;
constexpr int kSorting = 0x80;
// and its other ones, for sorting
constexpr int kNoFiles = 0x80;
constexpr int kNoFolders = 0x40;
constexpr int kNoDots = 0x20;
constexpr int kNoHidden = 0x10;
constexpr int kSorted = 0x08;
constexpr int kReversed = 0x04;

constexpr std::uint8_t kDriveC = 2 << 3;
constexpr std::uint16_t kVersion = 0x0207; // of NextZXOS, in decimal digits
constexpr std::uint16_t kEnglish = ('n' << 8) | 'e';
constexpr std::uint16_t kSignature = ('N' << 8) | 'X';
constexpr std::uint32_t kFreeBlocks = 0x10000; // it isn't counted
constexpr std::uint32_t kHeaderBytes = 128;
constexpr int kFolderAttribute = 0x10;
constexpr int kHiddenOrSystem = 0x06;

constexpr devices::FatTime kNow{((2020 - 1980) << 9) | (1 << 5) | 1, 12 << 11}; // the machine has no clock

constexpr std::uint16_t kBankCall = 0x01BD; // IDE_BANK
constexpr int kSystemPages = 18;            // that NextZXOS keeps for itself

std::uint8_t error_for(FatResult result) {
  switch (result) {
  case FatResult::kDone:
    return kDone;
  case FatResult::kNotFound:
    return kNotFound;
  case FatResult::kExists:
    return kExists;
  case FatResult::kBadName:
    return kBadName;
  case FatResult::kFull:
    return kFull;
  case FatResult::kNoCard:
    return kInputOutput;
  default:
    return kDenied;
  }
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool matches(std::string_view name, std::string_view pattern) {
  if (pattern.empty()) {
    return name.empty();
  }
  if (pattern.front() == '*') {
    for (std::size_t skip = 0; skip <= name.size(); ++skip) {
      if (matches(name.substr(skip), pattern.substr(1))) {
        return true;
      }
    }
    return false;
  }
  return !name.empty() && (pattern.front() == '?' || lower(pattern.front()) == lower(name.front())) &&
         matches(name.substr(1), pattern.substr(1));
}

std::string parent_of(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return std::string(slash == std::string_view::npos ? std::string_view{} : path.substr(0, slash));
}

std::uint32_t number(const FileCalls::Registers& r) { return (static_cast<std::uint32_t>(r.bc) << 16) | r.de; }
void set_number(FileCalls::Registers& r, std::uint32_t value) {
  r.bc = static_cast<std::uint16_t>(value >> 16);
  r.de = static_cast<std::uint16_t>(value);
}

} // namespace

void FileCalls::reset(std::string_view program) {
  handles_.fill({});
  folder_ = parent_of(program);
  pages_used_.fill(0);
  std::fill_n(pages_used_.begin(), kSystemPages, std::uint8_t{1});
}

std::uint8_t FileCalls::open(std::string_view path, std::uint32_t position) {
  const std::uint8_t which = free_handle();
  if (which == 0 || card_ == nullptr || !FatVolume(std::as_const(*card_)).find(path)) {
    return 0;
  }
  handles_[which] = {true, false, kWantsToRead, 0, position, std::string(path)};
  return which;
}

FileCalls::Answer FileCalls::call(std::uint8_t number_of_call, Registers& r) {
  Answer answer;
  Error error = kDone;
  if (card_ == nullptr) {
    r.a = kNoDevice;
    r.carry = true;
    return answer;
  }
  const auto file = [&] { return handle(r.a, false); };
  const auto folder = [&] { return handle(r.a, true); };
  FatVolume volume(*card_);

  switch (number_of_call) {
  case kFileMap:
    error = map_file(r);
    break;
  case kStreamStart:
    answer.streaming = Streaming::kStart;
    answer.block = (static_cast<std::uint32_t>(r.ix) << 16) | r.de;
    answer.waits = (r.a & 0x80) == 0;
    r.bc = 0x00EB; // SD's protocol, and the port with the bytes
    break;
  case kStreamEnd:
    answer.streaming = Streaming::kStop;
    break;
  case kDosVersion:
    r.bc = kSignature;
    r.de = kVersion;
    r.hl = kEnglish;
    r.a = 0; // with all of NextZXOS there
    break;
  case kDrive:
    r.a = kDriveC;
    break;
  case kOwnHandle:
    break;
  case kDate:
    r.bc = 0;
    r.de = 0;
    error = kNoDevice;
    break;
  case kCapabilities:
    r.de &= 0xFF00;
    break;
  case kDriver:
    r.a = 0; // no such driver
    r.carry = true;
    return answer;
  case kDosCall:
    error = memory_banks(r);
    r.carry = error == kDone; // the other way round from the rest
    r.a = error;
    return answer;
  case kOpen:
    error = open_file(r, answer);
    break;
  case kClose:
    if (r.a == 0 || r.a >= handles_.size() || !handles_[r.a].open) {
      error = kBadHandle;
    } else {
      handles_[r.a] = {};
      r.a = 0;
    }
    break;
  case kSync:
    error = file() != nullptr ? kDone : kBadHandle;
    break;
  case kRead:
    error = read_file(r, answer);
    break;
  case kWrite:
    error = write_file(r, answer);
    break;
  case kSeek:
    error = seek(r);
    break;
  case kPosition:
    if (const Handle* open = file()) {
      set_number(r, open->position);
    } else {
      error = kBadHandle;
    }
    break;
  case kFileStatus:
    error = file() != nullptr ? describe(file()->path, r.ix) : Error{kBadHandle};
    break;
  case kFileResize:
    error = file() != nullptr ? resize(file()->path, number(r), answer) : Error{kBadHandle};
    break;
  case kOpenFolder:
    error = open_folder(r);
    break;
  case kReadFolder:
    error = read_folder(r);
    break;
  case kTellFolder:
    if (const Handle* open = folder()) {
      set_number(r, open->position);
    } else {
      error = kBadHandle;
    }
    break;
  case kSeekFolder:
  case kRewindFolder:
    if (Handle* open = folder()) {
      open->position = number_of_call == kSeekFolder ? number(r) : 0;
    } else {
      error = kBadHandle;
    }
    break;
  case kCurrentFolder: {
    const std::string path = r.a == 0xFF ? parent_of(path_at(r.de)) : folder_;
    std::uint16_t at = r.ix;
    put_text(at, "C:/" + path + (path.empty() ? "" : "/"));
    break;
  }
  case kChangeFolder:
    error = change_folder(path_at(r.ix));
    break;
  case kMakeFolder:
    error = error_for(volume.make_folder(path_at(r.ix), kNow));
    break;
  case kRemoveFolder:
  case kDelete: {
    const std::string path = path_at(r.ix);
    const auto found = volume.find(path);
    if (!found) {
      error = kNotFound;
    } else if (found->folder() != (number_of_call == kRemoveFolder)) {
      error = found->folder() ? kIsFolder : kNotFolder;
    } else {
      error = error_for(volume.remove(path));
    }
    break;
  }
  case kStatus:
    error = describe(path_at(r.ix), r.de);
    break;
  case kResize:
    error = resize(path_at(r.ix), number(r), answer);
    break;
  case kAttributes: // which are left as they are
    error = volume.find(path_at(r.ix)) ? kDone : kNotFound;
    break;
  case kRename: {
    const std::string to = path_at(r.de);
    error = error_for(volume.rename(path_at(r.ix), to));
    break;
  }
  case kFreeSpace:
    set_number(r, kFreeBlocks);
    break;
  default:
    error = kNoCommand;
    break;
  }
  r.carry = error != kDone;
  if (r.carry) {
    r.a = error;
  }
  return answer;
}

// ---- names ----
std::string FileCalls::text(std::uint16_t address) const {
  constexpr std::size_t kLongest = 512;
  std::string out;
  while (out.size() < kLongest) {
    const auto c = static_cast<char>(memory_.read(address++));
    if (c == 0) {
      break;
    }
    out += c;
  }
  return out;
}

std::string FileCalls::path_at(std::uint16_t address) const {
  std::string given = text(address);
  std::ranges::replace(given, '\\', '/');
  std::string_view left = given;
  if (left.size() >= 2 && left[1] == ':') {
    left.remove_prefix(2);
  }
  std::string path = left.starts_with('/') ? std::string{} : folder_;
  while (!left.empty()) {
    const std::size_t slash = std::min(left.find('/'), left.size());
    const std::string_view name = left.substr(0, slash);
    left.remove_prefix(std::min(slash + 1, left.size()));
    if (name == "..") {
      path = parent_of(path);
    } else if (!name.empty() && name != ".") {
      path += (path.empty() ? "" : "/") + std::string(name);
    }
  }
  return path;
}

void FileCalls::put(std::uint16_t address, std::uint32_t value, int bytes) {
  for (int index = 0; index < bytes; ++index) {
    memory_.write(static_cast<std::uint16_t>(address + index), static_cast<std::uint8_t>(value >> (8 * index)));
  }
}

void FileCalls::put_text(std::uint16_t& address, std::string_view text) {
  for (const char c : text) {
    memory_.write(address++, static_cast<std::uint8_t>(c));
  }
  memory_.write(address++, 0);
}

// ---- files ----
std::uint8_t FileCalls::free_handle() const {
  const auto found = std::ranges::find_if(std::next(handles_.begin()), handles_.end(),
                                          [](const Handle& candidate) { return !candidate.open; });
  return found == handles_.end() ? std::uint8_t{0} : static_cast<std::uint8_t>(found - handles_.begin());
}

FileCalls::Handle* FileCalls::handle(std::uint8_t number_of_handle, bool folder) {
  if (number_of_handle == 0 || number_of_handle >= handles_.size()) {
    return nullptr;
  }
  Handle& found = handles_[number_of_handle];
  return found.open && found.folder == folder ? &found : nullptr;
}

FileCalls::Error FileCalls::open_file(Registers& r, Answer& answer) {
  const int mode = r.bc >> 8;
  const std::string path = path_at(r.ix);
  const std::uint8_t which = free_handle();
  if (which == 0) {
    return kTooManyOpen;
  }
  FatVolume volume(*card_);
  auto file = volume.find(path);
  if (file && file->folder()) {
    return kIsFolder;
  }
  const int creation = mode & kCreation;
  if (file && creation == kCreateNew) {
    return kExists;
  }
  if (!file && creation != kOpenOrCreate && creation != kCreateNew && creation != kCreateEmpty) {
    return kNotFound;
  }
  if (!file || creation == kCreateEmpty) {
    FatFile made;
    if (const FatResult result = volume.create(path, kNow, made); result != FatResult::kDone) {
      return error_for(result);
    }
    file = made;
  }
  std::uint32_t position = 0;
  if ((mode & kHeader) != 0) {
    // +3DOS's: the eight bytes about a BASIC program or a block of memory
    constexpr std::string_view kPlus3Dos = "PLUS3DOS\x1A";
    constexpr std::size_t kAbout = 15;
    std::array<std::uint8_t, kHeaderBytes> header{};
    const bool there = volume.read(*file, 0, header) == header.size() &&
                       std::equal(kPlus3Dos.begin(), kPlus3Dos.end(), header.begin());
    for (std::size_t index = 0; index < 8; ++index) {
      const std::uint8_t none = index == 0 ? 0xFF : 0;
      memory_.write(static_cast<std::uint16_t>(r.de + index), there ? header[kAbout + index] : none);
    }
    position = there ? kHeaderBytes : 0;
    answer.bytes = kHeaderBytes;
  }
  handles_[which] = {true, false, static_cast<std::uint8_t>(mode), 0, position, path};
  r.a = which;
  return kDone;
}

FileCalls::Error FileCalls::read_file(Registers& r, Answer& answer) {
  Handle* open = handle(r.a, false);
  const std::uint16_t wanted = r.bc;
  r.bc = 0;
  if (open == nullptr) {
    return kBadHandle;
  }
  const FatVolume volume(std::as_const(*card_));
  const auto file = volume.find(open->path);
  if (!file) {
    return kInputOutput;
  }
  std::vector<std::uint8_t> bytes(wanted);
  const std::size_t done = volume.read(*file, open->position, bytes);
  for (std::size_t index = 0; index < done; ++index) {
    memory_.write(static_cast<std::uint16_t>(r.ix + index), bytes[index]);
  }
  open->position += static_cast<std::uint32_t>(done);
  answer.bytes = static_cast<std::uint32_t>(done);
  r.bc = static_cast<std::uint16_t>(done);
  r.de = r.bc;
  r.hl = static_cast<std::uint16_t>(r.ix + done);
  return kDone;
}

FileCalls::Error FileCalls::write_file(Registers& r, Answer& answer) {
  Handle* open = handle(r.a, false);
  std::vector<std::uint8_t> bytes(r.bc);
  r.bc = 0;
  if (open == nullptr) {
    return kBadHandle;
  }
  if ((open->mode & (kWantsToWrite | kCreation)) == 0) { // who makes a file may write it
    return kDenied;
  }
  FatVolume volume(*card_);
  auto file = volume.find(open->path);
  if (!file) {
    return kInputOutput;
  }
  for (std::size_t index = 0; index < bytes.size(); ++index) {
    bytes[index] = memory_.read(static_cast<std::uint16_t>(r.ix + index));
  }
  const std::size_t done = volume.write(*file, open->position, bytes, kNow);
  open->position += static_cast<std::uint32_t>(done);
  answer.bytes = static_cast<std::uint32_t>(done);
  r.bc = static_cast<std::uint16_t>(done);
  r.hl = static_cast<std::uint16_t>(r.ix + done);
  return done == bytes.size() ? kDone : kFull;
}

FileCalls::Error FileCalls::seek(Registers& r) {
  Handle* open = handle(r.a, false);
  if (open == nullptr) {
    return kBadHandle;
  }
  const auto file = FatVolume(std::as_const(*card_)).find(open->path);
  const std::uint64_t size = file ? file->size : 0;
  const std::uint64_t by = number(r);
  std::uint64_t to = by;
  switch (r.ix & 0xFF) {
  case 0:
    break;
  case 1:
    to = open->position + by;
    break;
  case 2:
    to = by > open->position ? 0 : open->position - by;
    break;
  default:
    return kDenied;
  }
  open->position = static_cast<std::uint32_t>(std::min(to, size));
  set_number(r, open->position);
  return kDone;
}

FileCalls::Error FileCalls::describe(const std::string& path, std::uint16_t address) {
  const auto file = FatVolume(std::as_const(*card_)).find(path);
  if (!file) {
    return kNotFound;
  }
  constexpr std::uint8_t kDriveMark = '*';
  constexpr std::uint8_t kDeviceMark = 0x81;
  put(address, kDriveMark | (kDeviceMark << 8), 2);
  put(static_cast<std::uint16_t>(address + 2), file->attributes, 1);
  put(static_cast<std::uint16_t>(address + 3), file->time, 2);
  put(static_cast<std::uint16_t>(address + 5), file->date, 2);
  put(static_cast<std::uint16_t>(address + 7), file->size, 4);
  return kDone;
}

FileCalls::Error FileCalls::resize(const std::string& path, std::uint32_t size, Answer& answer) {
  FatVolume volume(*card_);
  auto file = volume.find(path);
  if (!file) {
    return kNotFound;
  }
  if (file->folder()) {
    return kIsFolder;
  }
  constexpr std::uint32_t kLargest = 64U << 20;
  if (size > kLargest) {
    return kFull;
  }
  const std::uint32_t before = file->size;
  std::uint32_t from = before;
  std::vector<std::uint8_t> bytes(size > before ? size - before : size);
  if (size < before) {
    bytes.resize(volume.read(*file, 0, bytes));
    if (const FatResult result = volume.create(path, kNow, *file); result != FatResult::kDone) {
      return error_for(result);
    }
    from = 0;
  }
  answer.bytes = static_cast<std::uint32_t>(bytes.size());
  return volume.write(*file, from, bytes, kNow) == bytes.size() ? kDone : kFull;
}

// ---- folders ----
FileCalls::Error FileCalls::open_folder(Registers& r) {
  const std::string path = path_at(r.ix);
  const auto folder = FatVolume(std::as_const(*card_)).find(path);
  if (!folder) {
    return kNotFound;
  }
  if (!folder->folder()) {
    return kNotFolder;
  }
  const std::uint8_t which = free_handle();
  if (which == 0) {
    return kTooManyOpen;
  }
  const auto mode = static_cast<std::uint8_t>(r.bc >> 8);
  const auto sorting = static_cast<std::uint8_t>((mode & kSorting) != 0 ? r.bc : 0);
  handles_[which] = {true, true, mode, sorting, 0, path};
  r.a = which;
  r.bc = static_cast<std::uint16_t>((r.bc & 0xFF00) | 1); // sorted, if that was wanted
  return kDone;
}

std::vector<FatFile> FileCalls::entries(const Handle& open) const {
  auto files = FatVolume(std::as_const(*card_)).list(open.path).value_or(std::vector<FatFile>{});
  std::erase_if(files, [&](const FatFile& file) {
    return ((open.sorting & kNoFiles) != 0 && !file.folder()) || ((open.sorting & kNoFolders) != 0 && file.folder()) ||
           ((open.sorting & kNoHidden) != 0 && (file.attributes & kHiddenOrSystem) != 0);
  });
  if ((open.sorting & kSorted) != 0) {
    const auto small = [](std::string name) {
      std::ranges::transform(name, name.begin(), lower);
      return name;
    };
    std::ranges::stable_sort(files, [&](const FatFile& first, const FatFile& second) {
      const auto key = [&](const FatFile& file) {
        const std::uint32_t when = (static_cast<std::uint32_t>(file.date) << 16) | file.time;
        const int by = open.sorting & 3;
        return std::tuple(by == 2 ? when : by == 3 ? file.size : 0, small(by == 1 ? file.short_name : file.name));
      };
      return (open.sorting & kReversed) != 0 ? key(second) < key(first) : key(first) < key(second);
    });
  }
  if (!open.path.empty() && (open.sorting & kNoDots) == 0) {
    for (const std::string_view name : {"..", "."}) {
      FatFile dots;
      dots.name = dots.short_name = name;
      dots.attributes = kFolderAttribute;
      dots.date = kNow.date;
      files.insert(files.begin(), dots);
    }
  }
  return files;
}

FileCalls::Error FileCalls::read_folder(Registers& r) {
  Handle* open = handle(r.a, true);
  if (open == nullptr) {
    return kBadHandle;
  }
  const std::vector<FatFile> files = entries(*open);
  const std::string pattern = (open->mode & kWildcards) != 0 ? text(r.de) : "*";
  const bool every = pattern == "*" || pattern == "*.*";
  while (open->position < files.size() && !every && !matches(files[open->position].name, pattern)) {
    ++open->position;
  }
  if (open->position >= files.size()) {
    r.a = 0;
    return kDone;
  }
  const FatFile& file = files[open->position++];
  std::uint16_t at = r.ix;
  memory_.write(at++, file.attributes);
  const int names = open->mode & kBothNames;
  if ((names & kLongNames) != 0) {
    put_text(at, file.name);
  }
  if (names != kLongNames) {
    put_text(at, file.short_name);
  }
  put(at, file.time, 2);
  put(static_cast<std::uint16_t>(at + 2), file.date, 2);
  put(static_cast<std::uint16_t>(at + 4), file.size, 4);
  if ((open->mode & kHeader) != 0) {
    put(static_cast<std::uint16_t>(at + 8), 0xFF, 4); // which isn't looked for
    put(static_cast<std::uint16_t>(at + 12), 0, 4);
  }
  r.a = 1;
  return kDone;
}

FileCalls::Error FileCalls::change_folder(const std::string& path) {
  const auto folder = FatVolume(std::as_const(*card_)).find(path);
  if (!folder) {
    return kNotFound;
  }
  if (!folder->folder()) {
    return kNotFolder;
  }
  folder_ = path;
  return kDone;
}

// ---- the rest ----
// Where a file's blocks are on the card: stretches of a block's number and how many follow it.
FileCalls::Error FileCalls::map_file(Registers& r) {
  Handle* open = handle(r.a, false);
  if (open == nullptr) {
    return kBadHandle;
  }
  constexpr std::uint32_t kLongestStretch = 0xFFFF;
  const FatVolume volume(std::as_const(*card_));
  const auto file = volume.find(open->path);
  std::uint32_t skip = open->position / devices::DiskImage::kSectorBytes;
  std::uint16_t at = r.ix;
  for (FatVolume::Stretch stretch : file ? volume.stretches(*file) : std::vector<FatVolume::Stretch>{}) {
    const std::uint32_t before = std::min(skip, stretch.sectors);
    skip -= before;
    stretch.first += before;
    stretch.sectors -= before;
    while (stretch.sectors > 0 && r.de > 0) {
      const std::uint32_t count = std::min(stretch.sectors, kLongestStretch);
      put(at, stretch.first, 4);
      put(static_cast<std::uint16_t>(at + 4), count, 2);
      at = static_cast<std::uint16_t>(at + 6);
      --r.de;
      stretch.first += count;
      stretch.sectors -= count;
      open->position += count * static_cast<std::uint32_t>(devices::DiskImage::kSectorBytes);
    }
  }
  r.hl = at;
  r.a = 0x02; // the first card, which counts in blocks
  return kDone;
}

// Of +3DOS's calls only the one that gives out memory.
FileCalls::Error FileCalls::memory_banks(Registers& r) {
  constexpr Error kBadParameter = 21;
  constexpr Error kInUse = 24;
  if (r.de != kBankCall) {
    return kBadParameter;
  }
  const int kind = r.hl2 >> 8;
  const int reason = r.hl2 & 0xFF;
  const auto page = static_cast<std::size_t>(r.de2 & 0xFF);
  const auto give = [&](std::ptrdiff_t value) { r.de = static_cast<std::uint16_t>((r.de & 0xFF00) | (value & 0xFF)); };
  if (kind != 0) {
    return reason == 1 ? kInUse : kBadParameter; // no memory of divMMC's is given out
  }
  switch (reason) {
  case 0:
    give(std::ssize(pages_used_));
    return kDone;
  case 1: {
    const auto free = std::find(pages_used_.rbegin(), pages_used_.rend(), std::uint8_t{0});
    if (free == pages_used_.rend()) {
      return kInUse;
    }
    *free = 1;
    give(std::ssize(pages_used_) - 1 - (free - pages_used_.rbegin()));
    return kDone;
  }
  case 2:
  case 3:
    if (page >= pages_used_.size()) {
      return kBadParameter;
    }
    if (reason == 2 && pages_used_[page] != 0) {
      return kInUse;
    }
    pages_used_[page] = reason == 2 ? 1 : 0;
    return kDone;
  case 4:
    give(std::ranges::count(pages_used_, 0));
    return kDone;
  default:
    return kBadParameter;
  }
}

void FileCalls::sync_state(emu::StateArchive& archive) {
  archive.sync("folder", folder_);
  archive.sync_array("pages_used", std::span(pages_used_));
  for (Handle& each : handles_) {
    archive.sync("open", each.open);
    archive.sync("is_folder", each.folder);
    archive.sync("mode", each.mode);
    archive.sync("sorting", each.sorting);
    archive.sync("position", each.position);
    archive.sync("path", each.path);
  }
}

} // namespace vitrine::cores::specnext
