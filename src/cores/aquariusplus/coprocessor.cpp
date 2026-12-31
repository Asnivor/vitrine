// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 Frank van den Hoef
// Derived from: aquarius-plus @ d6e72df81b System/emulator/esp32/UartProtocol.cpp, VFS/VFS.cpp, VFS/EspVFS.cpp and
//               FpgaCores/AquariusPlus/CoreAquariusPlus.cpp, System/esp32/main/VFS/SDCardVFS.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "cores/aquariusplus/coprocessor.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::aquariusplus {
namespace {

using devices::FatFile;
using devices::FatResult;
using devices::FatVolume;

enum Command : std::uint8_t {
  kReset = 0x01,
  kVersion = 0x02,
  kGetDateTime = 0x03,
  kKeyMode = 0x08,
  kGetMouse = 0x0C,
  kGetGamePad = 0x0E,
  kGetMidi = 0x0F,
  kOpen = 0x10,
  kClose = 0x11,
  kRead = 0x12,
  kWrite = 0x13,
  kSeek = 0x14,
  kTell = 0x15,
  kOpenFolder = 0x16,
  kCloseFolder = 0x17,
  kReadFolder = 0x18,
  kDelete = 0x19,
  kRename = 0x1A,
  kMakeFolder = 0x1B,
  kChangeFolder = 0x1C,
  kStat = 0x1D,
  kCurrentFolder = 0x1E,
  kCloseAll = 0x1F,
  kOpenFolderShort = 0x20,
  kReadLine = 0x21,
  kOpenFolderFull = 0x22,
  kSeekFrom = 0x23,
  kLoadFpga = 0x40,
};

constexpr int kNotFound = -1;
constexpr int kTooManyOpen = -2;
constexpr int kBadParameter = -3;
constexpr int kEndOfFile = -4;
constexpr int kExists = -5;
constexpr int kOther = -6;
constexpr int kNoDisk = -7;
constexpr int kWriteProtected = -9;

constexpr std::uint8_t kAccess = 0x03;
constexpr std::uint8_t kReadOnly = 0x00;
constexpr std::uint8_t kReadWrite = 0x02;
constexpr std::uint8_t kAppend = 0x04;
constexpr std::uint8_t kCreate = 0x08;
constexpr std::uint8_t kOnlyNew = 0x20;

constexpr std::uint8_t kAlwaysFolders = 0x01;
constexpr std::uint8_t kHiddenToo = 0x02;
constexpr std::uint8_t kFolderAbove = 0x04;
constexpr std::uint8_t kShortNames = 0x08;

constexpr std::string_view kBuiltInPrefix = "esp:";
constexpr std::string_view kFirmwareVersion = "V1.8";
constexpr std::size_t kLongestCommand = 0x10010;

constexpr int kMouseDivider = 4;
constexpr std::array<int, 2> kMouseSpace = {320, 200};

char lower(char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter; }
bool same_name(std::string_view first, std::string_view second) {
  return std::ranges::equal(first, second, {}, lower, lower);
}

int error_of(FatResult result) {
  switch (result) {
  case FatResult::kDone:
    return 0;
  case FatResult::kNotFound:
  case FatResult::kBadName:
    return kNotFound;
  case FatResult::kExists:
    return kExists;
  case FatResult::kNoCard:
    return kNoDisk;
  default:
    return kOther; // as FatFs says of a folder that isn't empty and a card that is full
  }
}

void add_parts(std::vector<std::string>& parts, std::string_view path) {
  while (!path.empty()) {
    const std::size_t end = std::min(path.find_first_of("/\\"), path.size());
    if (end > 0) {
      parts.emplace_back(path.substr(0, end));
    }
    path.remove_prefix(std::min(end + 1, path.size()));
  }
}

// "*" takes characters up to the first that is the one after it in the pattern, and never tries a later one.
bool matches(std::string_view text, std::string_view pattern) {
  std::size_t at = 0;
  std::size_t place = 0;
  while (at < text.size() && place < pattern.size()) {
    if (pattern[place] == '*') {
      place = std::min(pattern.find_first_not_of('*', place), pattern.size());
      if (place == pattern.size()) {
        return true;
      }
      while (lower(text[at]) != lower(pattern[place])) {
        if (++at == text.size()) {
          return false;
        }
      }
      continue;
    }
    if (pattern[place] != '?' && lower(text[at]) != lower(pattern[place])) {
      return false;
    }
    ++at;
    ++place;
  }
  return at == text.size() && place == pattern.size();
}

struct ListedFile {
  std::string name;
  std::uint16_t date = 0;
  std::uint16_t time = 0;
  std::uint32_t size = 0;
  bool folder = false;
};

} // namespace

Coprocessor::Coprocessor(std::vector<BuiltInFile> files, int byte_ticks, int answer_ticks)
    : built_in_(std::move(files)), byte_ticks_(byte_ticks), answer_ticks_(answer_ticks) {}

void Coprocessor::power_on(const Calendar& clock) {
  clock_ = clock;
  in_.clear();
  out_.clear();
  out_at_ = 0;
  answer_start_ = 0;
  close_all();
  folder_.clear();
  key_mode_ = 3;
  mouse_ = {};
  mouse_wheel_ = 0;
  mouse_buttons_ = 0;
  mouse_seen_ = false;
  pads_ = {};
}

void Coprocessor::insert(std::shared_ptr<devices::DiskImage> card, bool restored) {
  card_ = std::move(card);
  if (restored) {
    return;
  }
  for (Open& file : files_) {
    if (file.where == Open::kCard) {
      file.where = Open::kGone;
    }
  }
}

// ---- the line ----

void Coprocessor::start_command() { in_.clear(); }

void Coprocessor::write(std::uint8_t value, std::int64_t now) {
  if (in_.size() < kLongestCommand) {
    in_.push_back(value);
  }
  if (out_at_ == out_.size()) {
    out_.clear();
    out_at_ = 0;
  }
  const bool idle = out_.empty();
  if (command()) {
    in_.clear();
  }
  if (idle && !out_.empty()) {
    answer_start_ = now + byte_ticks_ + answer_ticks_;
  }
}

std::uint8_t Coprocessor::read(std::int64_t now) { return has_answer(now) ? out_[out_at_++] : 0; }

std::string_view Coprocessor::text_from(std::size_t at) const {
  const auto start = in_.begin() + static_cast<std::ptrdiff_t>(at);
  return {reinterpret_cast<const char*>(in_.data()) + at,
          static_cast<std::size_t>(std::find(start, in_.end(), std::uint8_t{0}) - start)};
}

void Coprocessor::answer_number(std::uint32_t value, int bytes) {
  for (int index = 0; index < bytes; ++index) {
    answer(static_cast<int>(value >> (8 * index)) & 0xFF);
  }
}

void Coprocessor::answer_text(std::string_view text) {
  out_.insert(out_.end(), text.begin(), text.end());
  answer(0);
}

bool Coprocessor::command() {
  const std::size_t size = in_.size();
  const bool text_done = size > 1 && in_.back() == 0;
  const auto word = [this](std::size_t at) { return static_cast<std::uint32_t>(in_[at] | (in_[at + 1] << 8)); };
  const auto long_word = [&](std::size_t at) { return word(at) | (word(at + 2) << 16); };
  // Commands on an open file, by its number.
  const auto with_file = [&](std::size_t whole, const auto& use) {
    if (size < whole) {
      return false;
    }
    if (Open* file = opened(in_[1])) {
      use(*file);
    } else {
      answer(kBadParameter);
    }
    return true;
  };
  const auto answer_place = [this](int place) {
    if (place < 0) {
      answer(place);
    } else {
      answer(0);
      answer_number(static_cast<std::uint32_t>(place), 4);
    }
  };
  const auto with_text = [&](int result) {
    answer(result);
    return true;
  };

  switch (in_[0]) {
  case kReset:
    close_all();
    folder_.clear();
    key_mode_ = 3;
    return true;
  case kVersion:
    answer_text(kFirmwareVersion);
    return true;
  case kGetDateTime: {
    if (size < 2) {
      return false;
    }
    if (in_[1] != 0) {
      answer(kBadParameter);
      return true;
    }
    const auto digits = [this](int number, int divider) {
      for (; divider > 0; divider /= 10) {
        answer('0' + number / divider % 10);
      }
    };
    answer(0);
    digits(clock_.year, 1000);
    for (const int number : {clock_.month, clock_.day, clock_.hour, clock_.minute, clock_.second}) {
      digits(number, 10);
    }
    answer(0);
    return true;
  }
  case kKeyMode:
    if (size < 2) {
      return false;
    }
    key_mode_ = in_[1];
    answer(0);
    return true;
  case kGetMouse:
    if (!mouse_seen_) {
      answer(kNotFound);
      return true;
    }
    answer(0);
    answer_number(static_cast<std::uint32_t>(mouse_[0] / kMouseDivider), 2);
    answer(mouse_[1] / kMouseDivider);
    answer(mouse_buttons_);
    answer(static_cast<std::uint8_t>(mouse_wheel_));
    return true;
  case kGetGamePad:
    if (size < 2) {
      return false;
    }
    if (in_[1] >= kPads) {
      answer(kNotFound);
      return true;
    }
    answer(0);
    for (const std::int8_t stick : pads_[in_[1]].sticks) {
      answer(stick);
    }
    for (const std::uint16_t trigger : pads_[in_[1]].triggers) {
      answer_number(trigger, 2);
    }
    answer_number(pads_[in_[1]].buttons, 2);
    return true;
  case kGetMidi:
    if (size < 3) {
      return false;
    }
    answer_number(0, 3); // no MIDI device
    return true;
  case kOpen:
    return size >= 3 && text_done && with_text(open(in_[1], text_from(2)));
  case kClose:
    return with_file(2, [this](Open& file) {
      file = {};
      answer(0);
    });
  case kRead:
    return with_file(4, [&](Open& file) {
      const std::size_t head = out_.size();
      const std::size_t most = word(2);
      out_.resize(head + 3 + most);
      const int count = read_file(file, std::span(out_).subspan(head + 3, most));
      if (count < 0) {
        out_.resize(head);
        answer(count);
        return;
      }
      out_[head] = 0;
      out_[head + 1] = static_cast<std::uint8_t>(count);
      out_[head + 2] = static_cast<std::uint8_t>(count >> 8);
      out_.resize(head + 3 + static_cast<std::size_t>(count));
    });
  case kReadLine:
    return with_file(4, [&](Open& file) { read_line(file, word(2)); });
  case kWrite:
    if (size < 4 || size < 4 + word(2)) {
      return false;
    }
    return with_file(4, [&](Open& file) {
      const int count = write_file(file, std::span<const std::uint8_t>(in_).subspan(4, word(2)));
      answer(count < 0 ? count : 0);
      if (count >= 0) {
        answer_number(static_cast<std::uint32_t>(count), 2);
      }
    });
  case kSeek:
    return with_file(6, [&](Open& file) { answer(std::min(seek(file, long_word(2)), 0)); });
  case kSeekFrom:
    return with_file(7, [&](Open& file) {
      constexpr std::uint8_t kFromHere = 1;
      constexpr std::uint8_t kFromEnd = 2;
      if (in_[6] > kFromEnd || file.where == Open::kBuiltIn) {
        answer(kBadParameter);
        return;
      }
      const std::int64_t from = in_[6] == kFromHere ? file.offset : in_[6] == kFromEnd ? size_of(file) : 0;
      answer_place(seek(file, std::max<std::int64_t>(from + static_cast<std::int32_t>(long_word(2)), 0)));
    });
  case kTell:
    return with_file(2, [&](const Open& file) { answer_place(static_cast<int>(file.offset)); });
  case kOpenFolder:
    return text_done && with_text(open_folder(0, 0, text_from(1)));
  case kOpenFolderShort:
    return text_done && with_text(open_folder(kShortNames, 0, text_from(1)));
  case kOpenFolderFull:
    return size >= 5 && in_.back() == 0 && with_text(open_folder(in_[1], word(2), text_from(4)));
  case kCloseFolder:
    if (size < 2) {
      return false;
    }
    if (in_[1] < listings_.size() && listings_[in_[1]].open) {
      listings_[in_[1]] = {};
      answer(0);
    } else {
      answer(kBadParameter);
    }
    return true;
  case kReadFolder:
    if (size < 2) {
      return false;
    }
    read_folder(in_[1]);
    return true;
  case kDelete:
    return text_done && with_text(remove(text_from(1)));
  case kRename: {
    const std::size_t second = 1 + text_from(1).size() + 1;
    return size > second && in_.back() == 0 && with_text(rename(text_from(1), text_from(second)));
  }
  case kMakeFolder:
    return text_done && with_text(make_folder(text_from(1)));
  case kChangeFolder:
    return text_done && with_text(change_folder(text_from(1)));
  case kStat:
    if (text_done) {
      tell_about(text_from(1));
    }
    return text_done;
  case kCurrentFolder:
    answer(0);
    answer('/');
    answer_text(folder_);
    return true;
  case kCloseAll:
    close_all();
    answer(0);
    return true;
  case kLoadFpga:
    if (text_done) {
      answer(resolve(text_from(1)).text.empty() ? kBadParameter : kOther);
    }
    return text_done;
  default:
    return true; // unknown: it says nothing
  }
}

// ---- paths ----

bool Coprocessor::on_network(std::string_view path) {
  return path.starts_with("http://") || path.starts_with("https://") || path.starts_with("tcp://");
}

Coprocessor::Path Coprocessor::resolve(std::string_view path, bool wildcards) const {
  Path result;
  std::vector<std::string> parts;
  if (path.starts_with(kBuiltInPrefix)) {
    result.built_in = true;
    path.remove_prefix(kBuiltInPrefix.size());
  } else if (path.empty() || (path.front() != '/' && path.front() != '\\')) {
    std::string_view folder = folder_;
    if (folder.starts_with(kBuiltInPrefix)) {
      result.built_in = true;
      folder.remove_prefix(kBuiltInPrefix.size());
    }
    add_parts(parts, folder);
  }
  add_parts(parts, path);
  std::vector<std::string> kept;
  for (std::string& part : parts) {
    if (part == "..") {
      if (!kept.empty()) {
        kept.pop_back();
      }
    } else if (part != ".") {
      kept.push_back(std::move(part));
    }
  }
  if (wildcards && !kept.empty() && kept.back().find_first_of("?*") != std::string::npos) {
    result.wildcard = std::move(kept.back());
    kept.pop_back();
  }
  for (const std::string& part : kept) {
    result.text += (result.text.empty() ? "" : "/") + part;
  }
  return result;
}

// ---- files ----

void Coprocessor::close_all() {
  files_.fill({});
  for (Listing& listing : listings_) {
    listing = {};
  }
}

Coprocessor::Open* Coprocessor::opened(std::uint8_t number) {
  return number < files_.size() && files_[number].where != Open::kNothing ? &files_[number] : nullptr;
}

devices::FatTime Coprocessor::now() const {
  return {static_cast<std::uint16_t>((clock_.year - 1980) << 9 | clock_.month << 5 | clock_.day),
          static_cast<std::uint16_t>(clock_.hour << 11 | clock_.minute << 5 | clock_.second / 2)};
}

int Coprocessor::open(std::uint8_t flags, std::string_view name) {
  const auto free = std::ranges::find(files_, std::uint8_t{Open::kNothing}, &Open::where);
  if (free == files_.end()) {
    return kTooManyOpen;
  }
  if (on_network(name)) {
    return kNotFound;
  }
  const Path path = resolve(name);
  Open file;
  file.flags = flags;
  if (path.built_in) {
    const auto found = std::ranges::find_if(
        built_in_, [&](const BuiltInFile& candidate) { return same_name(candidate.name, path.text); });
    if (found == built_in_.end()) {
      return kNotFound;
    }
    if (std::ranges::any_of(files_, [](const Open& other) { return other.where == Open::kBuiltIn; })) {
      return kTooManyOpen; // it has room to unpack one
    }
    file.where = Open::kBuiltIn;
    file.file = static_cast<std::uint32_t>(found - built_in_.begin());
  } else {
    if (!card_) {
      return kNoDisk;
    }
    const std::uint8_t access = flags & kAccess;
    if (access > kReadWrite) {
      return kBadParameter;
    }
    card_used_ = true;
    FatVolume volume(*card_);
    if (!volume.good()) {
      return kNoDisk;
    }
    auto found = volume.find(path.text);
    if (found && found->folder()) {
      return access == kReadOnly ? kNotFound : kOther;
    }
    const bool make = access != kReadOnly && (flags & (kCreate | kAppend)) != 0;
    if (!found && !make) {
      return kNotFound;
    }
    if (make && (flags & kAppend) == 0 && (flags & kOnlyNew) != 0 && found) {
      return kExists;
    }
    if (make && ((flags & kAppend) == 0 || !found)) {
      FatFile made;
      if (const FatResult result = volume.create(path.text, now(), made); result != FatResult::kDone) {
        return error_of(result);
      }
      found = std::move(made);
    }
    file.where = Open::kCard;
    file.place = found->place;
    file.offset = access != kReadOnly && (flags & kAppend) != 0 ? found->size : 0;
  }
  *free = file;
  return static_cast<int>(free - files_.begin());
}

std::uint32_t Coprocessor::size_of(const Open& file) const {
  if (file.where == Open::kBuiltIn) {
    return static_cast<std::uint32_t>(built_in_[file.file].data.size());
  }
  const auto found =
      file.where == Open::kCard && card_ ? FatVolume(std::as_const(*card_)).at(file.place) : std::nullopt;
  return found ? found->size : 0;
}

int Coprocessor::read_file(Open& file, std::span<std::uint8_t> bytes) {
  std::size_t count = 0;
  if (file.where == Open::kBuiltIn) {
    const auto rest = std::span(built_in_[file.file].data).subspan(file.offset);
    count = std::min(rest.size(), bytes.size());
    std::copy_n(rest.begin(), count, bytes.begin());
  } else if (file.where == Open::kCard && card_ && (file.flags & kAccess) != 1) {
    const FatVolume volume(std::as_const(*card_));
    const auto found = volume.at(file.place);
    if (!found) {
      return kOther;
    }
    count = volume.read(*found, file.offset, bytes);
    card_used_ = true;
  } else {
    return kOther;
  }
  file.offset += static_cast<std::uint32_t>(count);
  return static_cast<int>(count);
}

int Coprocessor::write_file(Open& file, std::span<const std::uint8_t> bytes) {
  if (file.where == Open::kBuiltIn) {
    return kWriteProtected;
  }
  if (file.where != Open::kCard || !card_ || (file.flags & kAccess) == kReadOnly) {
    return kOther;
  }
  FatVolume volume(*card_);
  auto found = volume.at(file.place);
  if (!found) {
    return kOther;
  }
  card_used_ = true;
  const std::size_t count = volume.write(*found, file.offset, bytes, now());
  file.offset += static_cast<std::uint32_t>(count);
  return static_cast<int>(count);
}

void Coprocessor::read_line(Open& file, std::size_t most) {
  if (file.where == Open::kBuiltIn) {
    answer(kBadParameter);
    return;
  }
  constexpr std::size_t kPart = 256;
  const std::uint32_t start = file.offset;
  std::string line;
  std::uint32_t used = 0;
  bool ended = false;
  while (!ended && used + 1 < most) {
    std::array<std::uint8_t, kPart> part{};
    const int count = read_file(file, std::span(part).first(std::min(kPart, most - 1 - used)));
    if (count < 0) {
      answer(count);
      return;
    }
    if (count == 0) {
      break;
    }
    for (int index = 0; index < count && !ended; ++index) {
      ++used;
      const auto letter = static_cast<char>(part[static_cast<std::size_t>(index)]);
      ended = letter == '\n';
      line += letter;
    }
  }
  file.offset = start + used;
  if (used == 0 && !ended) {
    answer(kEndOfFile);
    return;
  }
  answer(0);
  answer_text(std::string_view(line).substr(0, line.find_first_of(std::string_view("\r\n\0", 3))));
}

// Where it then is, or an error. A place past the end of a file that may be written makes it longer.
int Coprocessor::seek(Open& file, std::int64_t offset) {
  if (file.where == Open::kGone) {
    return kOther;
  }
  const std::uint32_t size = size_of(file);
  if (offset > size && file.where == Open::kCard && (file.flags & kAccess) != kReadOnly && card_) {
    file.offset = size;
    const std::vector<std::uint8_t> filler(static_cast<std::size_t>(std::min<std::int64_t>(offset - size, 1 << 24)));
    if (const int result = write_file(file, filler); result < 0) {
      return result;
    }
  } else {
    file.offset = static_cast<std::uint32_t>(std::min<std::int64_t>(offset, size));
  }
  return static_cast<int>(file.offset);
}

// ---- folders ----

int Coprocessor::open_folder(std::uint8_t flags, std::size_t skip, std::string_view name) {
  const auto free = std::ranges::find(listings_, false, &Listing::open);
  if (free == listings_.end()) {
    return kTooManyOpen;
  }
  if (on_network(name)) {
    return kBadParameter;
  }
  const Path path = resolve(name, true);
  std::vector<ListedFile> files;
  if (path.built_in) {
    if ((flags & kShortNames) != 0) {
      return kBadParameter;
    }
    for (const BuiltInFile& file : built_in_) {
      files.push_back({file.name, file.date, file.time, static_cast<std::uint32_t>(file.data.size()), false});
    }
  } else {
    if (!card_) {
      return kNoDisk;
    }
    card_used_ = true;
    const FatVolume volume(std::as_const(*card_));
    const auto found = volume.good() ? volume.list(path.text) : std::nullopt;
    if (!found) {
      return volume.good() ? kNotFound : kNoDisk;
    }
    for (const FatFile& file : *found) {
      constexpr std::uint8_t kHiddenOrSystem = 0x06;
      if ((flags & kHiddenToo) == 0 && ((file.attributes & kHiddenOrSystem) != 0 || file.name.starts_with('.'))) {
        continue;
      }
      files.push_back(
          {(flags & kShortNames) != 0 ? file.short_name : file.name, file.date, file.time, file.size, file.folder()});
    }
  }
  if (!path.text.empty() && (flags & kFolderAbove) != 0) {
    files.push_back({"..", 0, 0, 0, true});
  }
  if (!path.wildcard.empty()) {
    std::erase_if(files, [&](const ListedFile& file) {
      return !(file.folder && (flags & kAlwaysFolders) != 0) && !matches(file.name, path.wildcard);
    });
  }
  std::ranges::stable_sort(files, [](const ListedFile& first, const ListedFile& second) {
    if (first.folder != second.folder) {
      return first.folder;
    }
    return std::ranges::lexicographical_compare(first.name, second.name, {}, lower, lower);
  });
  *free = {};
  free->open = true;
  std::vector<std::uint8_t> bytes;
  std::swap(out_, bytes); // the answers are made as any others are
  for (std::size_t index = skip; index < files.size(); ++index) {
    const ListedFile& file = files[index];
    answer(0);
    answer_number(file.date, 2);
    answer_number(file.time, 2);
    answer(file.folder ? 1 : 0);
    answer_number(file.size, 4);
    answer_text(file.name);
  }
  std::swap(out_, bytes);
  free->answers = std::move(bytes);
  return static_cast<int>(free - listings_.begin());
}

void Coprocessor::read_folder(std::uint8_t number) {
  constexpr std::size_t kNamePlace = 10;
  if (number >= listings_.size() || !listings_[number].open) {
    answer(kBadParameter);
    return;
  }
  Listing& listing = listings_[number];
  if (listing.at >= listing.answers.size()) {
    answer(kEndOfFile);
    return;
  }
  const auto start = listing.answers.begin() + static_cast<std::ptrdiff_t>(listing.at);
  const auto end = std::find(start + kNamePlace, listing.answers.end(), std::uint8_t{0}) + 1;
  out_.insert(out_.end(), start, end);
  listing.at = static_cast<std::uint32_t>(end - listing.answers.begin());
}

int Coprocessor::remove(std::string_view name) {
  const Path path = resolve(name);
  if (on_network(name) || path.built_in) {
    return kWriteProtected;
  }
  card_used_ = true;
  return card_ ? error_of(FatVolume(*card_).remove(path.text)) : kNoDisk;
}

int Coprocessor::rename(std::string_view name, std::string_view new_name) {
  const Path path = resolve(name);
  const Path new_path = resolve(new_name);
  if (on_network(name) || on_network(new_name) || path.built_in != new_path.built_in) {
    return kBadParameter;
  }
  if (path.built_in) {
    return kWriteProtected;
  }
  if (path.text == new_path.text) {
    return 0;
  }
  card_used_ = true;
  return card_ ? error_of(FatVolume(*card_).rename(path.text, new_path.text)) : kNoDisk;
}

int Coprocessor::make_folder(std::string_view name) {
  const Path path = resolve(name);
  if (on_network(name) || path.built_in) {
    return kWriteProtected;
  }
  card_used_ = true;
  return card_ ? error_of(FatVolume(*card_).make_folder(path.text, now())) : kNoDisk;
}

int Coprocessor::change_folder(std::string_view name) {
  if (on_network(name)) {
    return kBadParameter;
  }
  const Path path = resolve(name);
  if (path.built_in) {
    if (!path.text.empty()) {
      return kNotFound;
    }
    folder_ = kBuiltInPrefix;
    return 0;
  }
  if (!path.text.empty()) {
    if (!card_) {
      return kNoDisk;
    }
    const auto found = FatVolume(std::as_const(*card_)).find(path.text);
    if (!found || !found->folder()) {
      return kNotFound;
    }
  }
  folder_ = path.text;
  return 0;
}

void Coprocessor::tell_about(std::string_view name) {
  const auto tell = [this](std::uint16_t date, std::uint16_t time, bool folder, std::size_t size) {
    answer(0);
    answer_number(date, 2);
    answer_number(time, 2);
    answer(folder ? 1 : 0);
    answer_number(static_cast<std::uint32_t>(size), 4);
  };
  constexpr std::uint16_t kNoDate = 1 << 5 | 1;
  const Path path = resolve(name);
  if (on_network(name)) {
    answer(kNotFound);
  } else if (path.text.empty()) {
    tell(kNoDate, 0, true, 0);
  } else if (path.built_in) {
    const auto found =
        std::ranges::find_if(built_in_, [&](const BuiltInFile& file) { return same_name(file.name, path.text); });
    if (found == built_in_.end()) {
      answer(kNotFound);
    } else {
      tell(found->date, found->time, false, found->data.size());
    }
  } else if (!card_) {
    answer(kNoDisk);
  } else if (const auto found = FatVolume(std::as_const(*card_)).find(path.text)) {
    tell(found->date, found->time, found->folder(), found->size);
  } else {
    answer(kNotFound);
  }
}

// ---- the mouse ----

void Coprocessor::move_mouse(int x, int y, int wheel, std::uint8_t buttons) {
  const std::array<int, 2> steps = {x, y};
  for (std::size_t axis = 0; axis < mouse_.size(); ++axis) {
    mouse_[axis] = std::clamp(mouse_[axis] + steps[axis], 0, (kMouseSpace[axis] - 1) * kMouseDivider);
  }
  mouse_wheel_ = std::clamp(mouse_wheel_ + wheel, -128, 127);
  mouse_buttons_ = buttons;
  mouse_seen_ = mouse_seen_ || x != 0 || y != 0 || wheel != 0 || buttons != 0;
}

void Coprocessor::sync_state(emu::StateArchive& archive) {
  archive.section("aqplus_coprocessor", 2, [&] {
    archive.sync_vector("in", in_);
    archive.sync_vector("out", out_);
    auto out_at = static_cast<std::uint64_t>(out_at_);
    archive.sync("out_at", out_at);
    out_at_ = static_cast<std::size_t>(out_at);
    archive.sync("answer_start", answer_start_);
    for (Open& file : files_) {
      archive.sync("where", file.where);
      archive.sync("flags", file.flags);
      archive.sync("file", file.file);
      archive.sync("folder", file.place.folder);
      archive.sync("entry", file.place.entry);
      archive.sync("offset", file.offset);
      if (file.where == Open::kBuiltIn && (file.file >= built_in_.size() || file.offset > size_of(file))) {
        file = {}; // a state made with other firmware
      }
    }
    for (Listing& listing : listings_) {
      archive.sync("open", listing.open);
      archive.sync_vector("answers", listing.answers);
      archive.sync("at", listing.at);
    }
    archive.sync("current_folder", folder_);
    clock_.sync_state(archive);
    archive.sync("key_mode", key_mode_);
    archive.sync_array("mouse", std::span(mouse_));
    archive.sync("mouse_buttons", mouse_buttons_);
    archive.sync("mouse_seen", mouse_seen_);
    if (archive.section_version() >= 2) {
      archive.sync("mouse_wheel", mouse_wheel_);
      for (std::size_t index = 0; index < pads_.size(); ++index) {
        for (std::size_t stick = 0; stick < pads_[index].sticks.size(); ++stick) {
          archive.sync("pad_" + std::to_string(index) + "_stick_" + std::to_string(stick), pads_[index].sticks[stick]);
        }
        for (std::size_t trigger = 0; trigger < pads_[index].triggers.size(); ++trigger) {
          archive.sync("pad_" + std::to_string(index) + "_trigger_" + std::to_string(trigger),
                       pads_[index].triggers[trigger]);
        }
        archive.sync("pad_" + std::to_string(index) + "_buttons", pads_[index].buttons);
      }
    }
    archive.sync("card_used", card_used_);
  });
}

} // namespace vitrine::cores::aquariusplus
