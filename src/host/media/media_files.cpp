// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/media_files.h"

#include "common/archive_reader.h"
#include "common/long_path.h"
#include "common/sha1.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/hard_disk/profile/profile_image.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstring>
#include <format>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace vitrine::host {

namespace {

std::string lower(std::string s) {
  std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string extension_of(std::string_view name) {
  const auto dot = name.find_last_of('.');
  const auto slash = name.find_last_of("/\\");
  if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash)) {
    return {};
  }
  return lower(std::string(name.substr(dot + 1)));
}

std::string file_part(std::string_view name) {
  const auto slash = name.find_last_of("/\\");
  return std::string(slash == std::string_view::npos ? name : name.substr(slash + 1));
}

bool takes(const emu::MediaSlot& slot, std::string_view name) {
  const auto ext = extension_of(name);
  return !ext.empty() && std::ranges::find(slot.extensions, ext) != slot.extensions.end();
}

std::vector<std::uint8_t> to_bytes(std::span<const std::byte> b) {
  std::vector<std::uint8_t> out(b.size());
  if (!b.empty()) {
    std::memcpy(out.data(), b.data(), b.size());
  }
  return out;
}

std::string utf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return {u.begin(), u.end()};
}

// A D88's or D77's name, the only ones looked at for several disks in one file.
bool may_be_joined(std::string_view name) {
  const auto ext = extension_of(name);
  return ext == "d88" || ext == "88d" || ext == "d77";
}

// A medium; or, from a file with several disks one after another, each of them.
void add_disks(std::vector<MediaFile>& out, MediaFile file) {
  const auto disks = may_be_joined(file.name) ? devices::joined_d88(file.data) : decltype(devices::joined_d88({})){};
  if (disks.empty()) {
    out.push_back(std::move(file));
    return;
  }
  const auto dot = file.name.rfind('.');
  for (std::size_t n = 0; n < disks.size(); ++n) {
    const auto name = std::format("{} (disk {}){}", file.name.substr(0, dot), n + 1, file.name.substr(dot));
    out.push_back({name, file.path + "|" + name, {disks[n].begin(), disks[n].end()}});
  }
}

// The disk of that name in a file with several.
std::optional<std::vector<std::uint8_t>> joined_disk(std::span<const std::uint8_t> file, std::string_view name) {
  constexpr std::string_view kMark = " (disk ";
  const auto mark = name.rfind(kMark);
  std::size_t number = 0;
  if (mark == std::string_view::npos ||
      std::from_chars(name.data() + mark + kMark.size(), name.data() + name.size(), number).ec != std::errc{}) {
    return std::nullopt;
  }
  const auto disks = devices::joined_d88(file);
  if (number == 0 || number > disks.size()) {
    return std::nullopt;
  }
  return std::vector<std::uint8_t>(disks[number - 1].begin(), disks[number - 1].end());
}

// Those of an archive's files that a slot takes. Texts only when there is nothing else: where a program may come as a
// .txt, a readme beside a game is still none.
std::vector<std::size_t> taken(const emu::MediaSlot& slot, std::span<const std::string> names) {
  std::vector<std::size_t> games;
  std::vector<std::size_t> texts;
  for (std::size_t i = 0; i < names.size(); ++i) {
    if (!names[i].ends_with('/') && !is_macintosh_extra(names[i]) && takes(slot, names[i])) {
      (extension_of(names[i]) == "txt" ? texts : games).push_back(i);
    }
  }
  return games.empty() ? texts : games;
}

// An archive's files, in the order of their names.
struct Unpacked {
  std::vector<std::string> names;
  std::vector<std::vector<std::uint8_t>> contents;
  std::vector<emu::NamedFile> files; // the two together
};

Unpacked unpack(const ArchiveReader& archive) {
  Unpacked out;
  out.names = archive.names();
  std::erase_if(out.names, is_macintosh_extra);
  std::ranges::sort(out.names);
  out.contents.reserve(out.names.size());
  for (const auto& name : out.names) {
    out.contents.push_back(to_bytes(*archive.read(name)));
    out.files.push_back({name, out.contents.back()});
  }
  return out;
}

// The files that a cue sheet names, beside it: they have names and sizes of their own.
std::vector<std::filesystem::path> cue_sheet_files(const std::filesystem::path& sheet) {
  std::vector<std::filesystem::path> files{sheet};
  const auto bytes = read_file(sheet);
  std::istringstream lines(std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
  for (std::string line; std::getline(lines, line);) {
    std::istringstream words(line);
    std::string command;
    if (!(words >> command) || lower(command) != "file") {
      continue;
    }
    const auto open = line.find('"');
    const auto close = line.rfind('"');
    std::string name;
    if (open != close) {
      name = line.substr(open + 1, close - open - 1);
    } else {
      words >> name;
    }
    const auto folder = name.find_last_of("/\\");
    const std::u8string file(name.begin() + (folder == std::string::npos ? 0 : static_cast<std::ptrdiff_t>(folder) + 1),
                             name.end());
    const auto path = sheet.parent_path() / std::filesystem::path(file);
    std::error_code ec;
    if (std::filesystem::is_regular_file(long_path(path), ec) && std::ranges::find(files, path) == files.end()) {
      files.push_back(path);
    }
  }
  return files;
}

// A track's file without its number: "track" of "track07.1", and "Game (Disk 1)" of "Game (Disk 1)07.1", so that two
// disks' files in one folder stay two disks.
std::string dump_name(std::string stem) {
  constexpr std::size_t kSide = 2;
  stem.resize(stem.size() - std::min(stem.size(), kSide));
  const auto letters = stem.find_last_not_of("0123456789");
  const std::size_t digits = stem.size() - (letters == std::string::npos ? 0 : letters + 1);
  const bool track = stem.substr(0, stem.size() - digits).ends_with("track");
  stem.resize(stem.size() - (track ? digits : std::min<std::size_t>(digits, 2)));
  return stem;
}

// The folder of a program that opens files of its own as it runs, whole: a Spectrum Next's. Empty if the folder looks
// like a collection instead: it holds another program, or too much.
std::vector<std::filesystem::path> program_folder(const std::filesystem::path& program) {
  constexpr std::size_t kMostFiles = 3000;
  constexpr std::uintmax_t kMostBytes = 256u << 20;
  std::vector<std::filesystem::path> files;
  std::uintmax_t bytes = 0;
  std::error_code ec;
  const auto extension = lower(utf8(program.extension()));
  using Walk = std::filesystem::recursive_directory_iterator;
  Walk at(long_path(program.parent_path()), std::filesystem::directory_options::skip_permission_denied, ec);
  for (; !ec && at != Walk(); at.increment(ec)) {
    if (!at->is_regular_file(ec)) {
      continue;
    }
    const bool other = at.depth() == 0 && lower(utf8(at->path().extension())) == extension &&
                       at->path().filename() != program.filename();
    bytes += at->file_size(ec);
    if (ec || other || files.size() == kMostFiles || bytes > kMostBytes) {
      return {};
    }
    files.push_back(at->path());
  }
  return ec ? std::vector<std::filesystem::path>{} : files;
}

} // namespace

bool is_archive(const std::filesystem::path& path) { return has_archive_name(utf8(path.filename())); }

bool is_archive(const std::filesystem::path& path, const emu::MediaBay& bay) {
  const auto name = utf8(path.filename());
  return has_archive_name(name) &&
         std::ranges::none_of(bay.slots(), [&](const emu::MediaSlot& slot) { return takes(slot, name); });
}

std::optional<std::vector<std::uint8_t>> merge_siblings(const std::filesystem::path& file, const emu::MediaBay& bay,
                                                        std::size_t slot) {
  std::error_code ec;
  const auto dir = file.parent_path();
  const auto ext = lower(utf8(file.extension()));
  const bool flux = ext == ".hxcstream" || ext == ".raw";
  const auto stem = lower(utf8(file.stem()));
  const auto dump = flux ? dump_name(stem) : stem;
  constexpr std::size_t kMaxFiles = 400;          // (a double-sided 84-track dump is 168)
  constexpr std::uintmax_t kMaxBytes = 32u << 20; // each
  const bool sheet = ext == ".cue";
  const bool program = ext == ".nex" && !dir.empty();
  const bool visual_memory = ext == ".vmi";
  // A Super Nintendo game with the MSU-1's files, <game>.msu and its music, <game>-<number>.pcm
  const bool msu = ext == ".sfc" || ext == ".smc" || ext == ".swc" || ext == ".fig";
  constexpr std::uintmax_t kMaxMusic = 1536u << 20; // altogether: it is all held in memory
  std::uintmax_t music = 0;
  auto set = sheet ? cue_sheet_files(file)
             : program
                 ? program_folder(file)
                 : (visual_memory ? std::vector<std::filesystem::path>{file} : std::vector<std::filesystem::path>{});
  // A disc's subcode is a companion of the image, not a track that the cue sheet names.
  const bool disc = sheet || ext == ".chd" || ext == ".iso";
  bool subcode = false;
  for (const auto& e :
       std::filesystem::directory_iterator(dir.empty() ? std::filesystem::path(".") : long_path(dir), ec)) {
    if (program) {
      break;
    }
    if (!e.is_regular_file(ec)) {
      continue;
    }
    const auto& p = e.path();
    if (msu) {
      const auto other = lower(utf8(p.stem()));
      const auto type = lower(utf8(p.extension()));
      if ((type == ".msu" && other == stem) || (type == ".pcm" && other.starts_with(stem + "-"))) {
        music += e.file_size(ec);
        if (music > kMaxMusic) {
          throw std::runtime_error(utf8(file.filename()) + " has more than 1.5 GB of MSU-1 files beside it");
        }
        set.push_back(p);
        continue;
      }
      if (p.filename() != file.filename()) {
        continue;
      }
    }
    if (e.file_size(ec) > kMaxBytes) {
      continue;
    }
    if (visual_memory) {
      if (lower(utf8(p.extension())) == ".vms") {
        set.push_back(p);
        if (set.size() > kMaxFiles) {
          return std::nullopt;
        }
      }
      continue;
    }
    const auto name = lower(utf8(p.stem()));
    if (disc && name == stem) {
      const auto suffix = lower(utf8(p.extension()));
      if (suffix == ".sbi" || suffix == ".lsd") {
        subcode = true;
        if (sheet && std::ranges::find(set, p) == set.end()) {
          set.push_back(p);
        }
      }
    }
    if (sheet) {
      continue;
    }
    if (flux ? lower(utf8(p.extension())) == ext && dump_name(name) == dump : name == stem) {
      set.push_back(p);
      if (set.size() > kMaxFiles) {
        return std::nullopt;
      }
    }
  }
  if (ext == ".lvr" && set.size() == 1) { // a PK-01 Lviv's BASIC program that wants one of two extensions loaded first
    for (const char* extension : {"rashir.lvt", "rashir2.lvt"}) {
      if (auto path = dir / extension; std::filesystem::is_regular_file(path, ec)) {
        set.push_back(std::move(path));
      }
    }
  }
  if (subcode && !sheet && std::filesystem::file_size(long_path(file), ec) > kMaxBytes && !ec) {
    set.push_back(file); // larger than a sibling may be
  }
  if (set.size() < 2 && !visual_memory) {
    return std::nullopt;
  }
  std::ranges::sort(set);
  std::vector<std::vector<std::uint8_t>> contents;
  std::vector<emu::NamedFile> files;
  contents.reserve(set.size());
  for (const auto& p : set) {
    contents.push_back(to_bytes(read_file(p)));
  }
  for (std::size_t i = 0; i < set.size(); ++i) {
    auto name = utf8(program ? set[i].lexically_relative(long_path(dir)) : set[i].filename());
    std::ranges::replace(name, '\\', '/');
    files.push_back({std::move(name), contents[i]});
  }
  return bay.merge_files(slot, files);
}

std::vector<MediaFile> read_media_files(const std::filesystem::path& path, const emu::MediaBay& bay, std::size_t slot) {
  if (slot >= bay.slots().size()) {
    throw std::runtime_error("no such media slot");
  }
  const bool archive = is_archive(path, bay);
  if (!archive) {
    // a disk image of gigabytes: left in its file for the core to read as it goes (Session::add_media_file)
    std::error_code ec;
    if (const auto size = std::filesystem::file_size(long_path(path), ec); !ec && size >= kStreamedMediaBytes) {
      return {{utf8(path.filename()), utf8(path), {}, true}};
    }
  }
  auto data = read_file(path);
  if (!archive) {
    if (auto merged = merge_siblings(path, bay, slot)) {
      // a flux set by its folder's name (TOSEC's game), a multipart game by its first file's
      const auto ext = lower(utf8(path.extension()));
      const auto name = (ext == ".hxcstream" || ext == ".raw") && !path.parent_path().filename().empty()
                            ? utf8(path.parent_path().filename())
                            : utf8(path.filename());
      return {{name, utf8(path) + "|+", std::move(*merged)}};
    }
    std::vector<MediaFile> out;
    add_disks(out, {utf8(path.filename()), utf8(path), to_bytes(data)});
    return out;
  }
  ArchiveReader files_in(std::move(data), utf8(path.filename()));
  std::vector<MediaFile> out;
  do {
    auto unpacked = unpack(files_in);
    // Files that make one medium only together come first: the core decides. They are offered with the archive's
    // folders (names ending in '/', no bytes), as merge_archive offers them when the medium is read again: an empty
    // folder can matter (a WHDLoad pack's save folder).
    if (auto merged = bay.merge_files(slot, unpacked.files)) {
      return {{utf8(path.filename()), utf8(path) + "|*", std::move(*merged)}};
    }
    for (const std::size_t i : taken(bay.slots()[slot], unpacked.names)) {
      const auto& name = unpacked.names[i];
      add_disks(out, {file_part(name), utf8(path) + "|" + name, std::move(unpacked.contents[i])});
    }
  } while (out.empty() && files_in.open_inner());
  if (out.empty()) {
    throw std::runtime_error(utf8(path.filename()) + " holds nothing the " + bay.slots()[slot].label + " slot takes");
  }
  return out;
}

namespace {

// A Lisa's floppies and its ProFile hard disks come in files with the same extensions: the contents choose the slot.
std::optional<std::size_t> profile_slot(const std::filesystem::path& path, const emu::MediaBay& bay) {
  const auto slots = bay.slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (!takes(slots[i], "x.profile") || !takes(slots[i], utf8(path.filename()))) {
      continue;
    }
    constexpr std::size_t kHead = 1024;
    std::vector<std::uint8_t> head(kHead);
    std::ifstream in(path, std::ios::binary);
    in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (!error && devices::ProfileImage::fits(head, size)) {
      return i;
    }
  }
  return std::nullopt;
}

} // namespace

std::string missing_media(const emu::MediaBay& bay) {
  std::string needed;
  const auto slots = bay.slots();
  for (std::size_t slot = 0; slot < slots.size(); ++slot) {
    if (bay.current(slot).has_value()) {
      return {};
    }
    if (needed.empty()) {
      needed = slots[slot].needed;
    }
  }
  return needed;
}

std::optional<std::size_t> media_slot_for(const std::filesystem::path& path, const emu::MediaBay& bay) {
  const auto slots = bay.slots();
  if (!is_archive(path, bay)) {
    if (const auto slot = profile_slot(path, bay)) {
      return slot;
    }
    for (std::size_t i = 0; i < slots.size(); ++i) {
      if (!takes(slots[i], utf8(path.filename()))) {
        continue;
      }
      // a file that is a tape and a program too: the program's slot starts it at once
      const auto program = std::ranges::find(slots, "program", &emu::MediaSlot::id);
      if (slots[i].id == "tape" && program != slots.end() && takes(*program, utf8(path.filename()))) {
        return static_cast<std::size_t>(program - slots.begin());
      }
      // a game's or a saved one's by its extension, and not of the card's size
      if (const auto card = bay.card(i)) {
        std::error_code unknown;
        if (std::filesystem::file_size(path, unknown) != card->image.size() && !unknown) {
          const auto game = std::find_if(slots.begin() + static_cast<std::ptrdiff_t>(i) + 1, slots.end(),
                                         [&](const auto& slot) { return takes(slot, utf8(path.filename())); });
          if (game != slots.end()) {
            return static_cast<std::size_t>(game - slots.begin());
          }
        }
      }
      // a cartridge's or a disk's by its extension, and too big for a cartridge
      constexpr std::uintmax_t kLargestCartridge = 128 * 1024;
      const auto disk = std::ranges::find(slots, "disk1", &emu::MediaSlot::id);
      std::error_code no_size;
      if (slots[i].id == "cartridge" && disk != slots.end() && takes(*disk, utf8(path.filename())) &&
          std::filesystem::file_size(path, no_size) > kLargestCartridge && !no_size) {
        return static_cast<std::size_t>(disk - slots.begin());
      }
      return i;
    }
    return std::nullopt;
  }
  try {
    ArchiveReader archive(read_file(path), utf8(path.filename()));
    do {
      auto names = archive.names();
      std::ranges::sort(names);
      std::optional<std::size_t> for_texts;
      std::optional<std::size_t> for_cards;
      for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto files = taken(slots[i], names);
        if (!files.empty() && extension_of(names[files.front()]) != "txt") {
          if (!bay.card(i)) {
            return i;
          }
          for_cards = for_cards.value_or(i);
          continue;
        }
        for_texts = for_texts || files.empty() ? for_texts : std::optional(i);
      }
      if (for_texts && !for_cards) {
        return for_texts;
      }
      // nothing by extension: a set of files a slot merges (a flux dump's track files)
      const auto unpacked = unpack(archive);
      for (std::size_t i = 0; i < slots.size(); ++i) {
        if (bay.merge_files(i, unpacked.files)) {
          return i;
        }
      }
      if (for_cards) { // a game's ROMs may be .bin files as well, so a card's slot comes last
        return for_cards;
      }
    } while (archive.open_inner());
  } catch (const std::exception&) {
  }
  return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> merge_archive(std::span<const std::uint8_t> bytes, std::string_view name,
                                                       const emu::MediaBay& bay, std::size_t slot) {
  try {
    ArchiveReader archive(std::as_bytes(bytes), name);
    do {
      if (auto merged = bay.merge_files(slot, unpack(archive).files)) {
        return merged;
      }
    } while (archive.open_inner());
  } catch (const std::exception&) {
  }
  return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> read_media_path(std::string_view path) {
  try {
    const auto bar = path.find('|');
    const std::filesystem::path file(std::u8string(reinterpret_cast<const char8_t*>(path.data()),
                                                   bar == std::string_view::npos ? path.size() : bar));
    std::error_code ec;
    if (file.empty() || !std::filesystem::exists(long_path(file), ec)) {
      return std::nullopt;
    }
    auto data = read_file(file);
    if (bar == std::string_view::npos || path.substr(bar + 1) == "*" || path.substr(bar + 1) == "+") {
      return to_bytes(data);
    }
    const auto entry = path.substr(bar + 1);
    if (!is_archive(file)) {
      return joined_disk(to_bytes(data), entry);
    }
    const ArchiveReader archive(std::move(data), utf8(file.filename()));
    if (const auto whole = archive.read(entry)) {
      return to_bytes(*whole);
    }
    if (const auto last = entry.rfind('|'); last != std::string_view::npos) {
      if (const auto joined = archive.read(entry.substr(0, last))) {
        return joined_disk(to_bytes(*joined), entry.substr(last + 1));
      }
    }
  } catch (const std::exception&) {
  }
  return std::nullopt;
}

std::optional<std::string> sampled_sha1(const std::filesystem::path& path) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(long_path(path), ec);
  if (ec) {
    return std::nullopt;
  }
  std::ifstream in(long_path(path), std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  constexpr std::uint64_t kSamples = 64;
  constexpr std::uint64_t kBlock = 64 * 1024;
  Sha1 sha;
  std::array<std::byte, 8> length{};
  for (std::size_t b = 0; b < length.size(); ++b) {
    length[b] = static_cast<std::byte>(size >> (8 * b));
  }
  sha.update(length);
  std::vector<char> block(kBlock);
  const std::uint64_t span = size > kBlock ? size - kBlock : 0;
  for (std::uint64_t i = 0; i < kSamples; ++i) {
    const std::uint64_t at = span * i / (kSamples - 1);
    in.seekg(static_cast<std::streamoff>(at));
    in.read(block.data(), static_cast<std::streamsize>(std::min<std::uint64_t>(kBlock, size - std::min<std::uint64_t>(at, size))));
    if (in.bad()) {
      return std::nullopt;
    }
    sha.update(std::as_bytes(std::span(block.data(), static_cast<std::size_t>(in.gcount()))));
    in.clear();
  }
  static constexpr char kHex[] = "0123456789abcdef";
  std::string hex;
  for (const auto byte : sha.digest()) {
    hex.push_back(kHex[byte >> 4]);
    hex.push_back(kHex[byte & 15]);
  }
  return hex;
}

} // namespace vitrine::host
