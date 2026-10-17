// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amstradcpc/m4_board.h"

#include "devices/storage/floppy/filesystems/cpm/cpm_volume.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <set>

namespace vitrine::cores::cpc {

namespace {

constexpr int kResponse = 0x2800;  // &E800
constexpr int kConfig = 0x3400;    // &F400

constexpr std::uint16_t kOpen = 0x4301, kRead = 0x4302, kClose = 0x4304, kSeek = 0x4305, kReadDir = 0x4306,
                        kEof = 0x4307, kCd = 0x4308, kFree = 0x4309, kFtell = 0x430A, kReadSector = 0x430B,
                        kWriteSector = 0x430C, kFsize = 0x4311, kRead2 = 0x4312, kGetPath = 0x4313,
                        kDirSetArgs = 0x4325, kVersion = 0x4326, kRomWrite = 0x43FD, kConfigCmd = 0x43FE;

std::string upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

std::string trim(const std::string& s) {
  const auto a = s.find_first_not_of(' ');
  if (a == std::string::npos) {
    return {};
  }
  return s.substr(a, s.find_last_not_of(' ') - a + 1);
}

std::string text(const std::vector<std::uint8_t>& args, std::size_t start) {
  std::string s;
  for (std::size_t i = start; i < args.size() && args[i] != 0; ++i) {
    s += static_cast<char>(args[i]);
  }
  return s;
}

std::vector<std::uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }

std::vector<std::uint8_t> le32(int v) {
  return {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v >> 16),
          static_cast<std::uint8_t>(v >> 24)};
}

// CP/M-style wildcards, * and ?, on an 8.3 name.
bool matches(std::string pattern, const std::string& name) {
  pattern = upper(pattern.substr(pattern.find_last_of('/') == std::string::npos ? 0 : pattern.find_last_of('/') + 1));
  std::string n;
  for (const char c : name) {
    if (c != ' ') {
      n += c;
    }
  }
  // a simple glob match
  std::size_t p = 0, s = 0, star = std::string::npos, mark = 0;
  while (s < n.size()) {
    if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == n[s])) {
      ++p;
      ++s;
    } else if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      mark = s;
    } else if (star != std::string::npos) {
      p = star + 1;
      s = ++mark;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') {
    ++p;
  }
  return p == pattern.size();
}

} // namespace

// Short 8.3 names for the disc images, unique, as the CPC will type them.
std::vector<std::string> M4Board::names() const {
  const auto raw = card_.names ? card_.names() : std::vector<std::string>{};
  std::vector<std::string> out;
  std::set<std::string> used;
  for (const auto& r : raw) {
    std::string stem;
    for (const char c : upper(r)) {
      if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
        stem += c;
      }
    }
    if (stem.empty()) {
      stem = "DISC";
    }
    stem = stem.substr(0, 8);
    std::string name = stem + ".DSK";
    for (int n = 2; !used.insert(name).second; ++n) {
      const auto suffix = std::to_string(n);
      name = stem.substr(0, std::min(stem.size(), 8 - suffix.size())) + suffix + ".DSK";
    }
    out.push_back(name);
  }
  return out;
}

std::string M4Board::sd_name(int disk) const {
  const auto n = names();
  return disk >= 0 && disk < static_cast<int>(n.size()) ? n[static_cast<std::size_t>(disk)] : std::string{};
}

int M4Board::cwd() const {
  const auto count = static_cast<int>(card_.names ? card_.names().size() : 0);
  return cwd_ >= 0 && cwd_ < count ? cwd_ : -1;
}

bool M4Board::write_port(std::uint16_t port, std::uint8_t value, std::uint64_t frame) {
  switch (port >> 8) {
  case 0xFE: packet_.push_back(value); return true;
  case 0xFC:
    execute(frame);
    packet_.clear();
    return true;
  default: return false;
  }
}

void M4Board::respond(std::uint16_t cmd, const std::vector<std::uint8_t>& payload) {
  rom_[kResponse] = static_cast<std::uint8_t>(payload.size() + 2);
  rom_[kResponse + 1] = static_cast<std::uint8_t>(cmd);
  rom_[kResponse + 2] = static_cast<std::uint8_t>(cmd >> 8);
  const auto n = std::min<std::size_t>(payload.size(), kConfig - kResponse - 3);
  std::copy_n(payload.begin(), n, rom_.begin() + kResponse + 3);
}

void M4Board::execute(std::uint64_t frame) {
  if (packet_.size() < 3) {
    return;
  }
  const auto cmd = static_cast<std::uint16_t>(packet_[1] | (packet_[2] << 8));
  const std::vector<std::uint8_t> args(packet_.begin() + 3, packet_.end());
  if (cmd == kOpen || cmd == kRead || cmd == kRead2 || cmd == kReadDir || cmd == kReadSector || cmd == kWriteSector ||
      cmd == kCd || cmd == kFree) {
    last_activity_frame_ = static_cast<std::int64_t>(frame);
  }
  const auto volume = [&]() -> std::optional<devices::CpmVolume> {
    const int c = cwd();
    if (c < 0 || !card_.disk) {
      return std::nullopt;
    }
    return devices::CpmVolume::open(card_.disk(c).get());
  };
  switch (cmd) {
  case kConfigCmd:
    for (std::size_t i = 1; i < args.size() && args[0] + i - 1 < 0x100; ++i) {
      rom_[kConfig + args[0] + i - 1] = args[i];
    }
    break;
  case kRomWrite:
    // dest(2) size(2) rom(1) data: rom 0 is this ROM, &FF the hack-menu ROM the card also holds
    if (args.size() >= 5 && args[4] == 0) {
      const int dest = args[0] | (args[1] << 8);
      for (std::size_t i = 5; i < args.size() && dest + static_cast<int>(i) - 5 < kRomSize; ++i) {
        rom_[static_cast<std::size_t>(dest) + i - 5] = args[i];
      }
    }
    break;
  case kVersion: {
    auto v = bytes("M4 (Vitrine)");
    v.push_back(0);
    respond(cmd, v);
    break;
  }
  case kClose:
    if (!args.empty() && file_open_ && args[0] == fd_) {
      file_open_ = false;
      file_.clear();
      respond(cmd, {0});
    } else {
      respond(cmd, {0xFF});  // closing what was never open (the ROM counts these at start-up)
    }
    break;
  case kOpen: open(cmd, args); break;
  case kRead: {
    const int size = args.size() >= 3 ? args[1] | (args[2] << 8) : 0;
    std::vector<std::uint8_t> payload(static_cast<std::size_t>(1 + size), 0);
    if (!file_open_) {
      payload[0] = 0xFF;
    } else {
      for (int i = 0; i < size; ++i) {
        const auto at = static_cast<std::size_t>(file_pos_ + i);
        payload[static_cast<std::size_t>(1 + i)] = at < file_.size() ? file_[at] : 0;
      }
      file_pos_ += size;
    }
    respond(cmd, payload);
    break;
  }
  case kRead2: {
    // ASCII reads: result, the count actually read, two spare bytes, then the data
    const int size = args.size() >= 3 ? args[1] | (args[2] << 8) : 0;
    const int n = !file_open_ ? 0 : std::max(0, std::min(size, static_cast<int>(file_.size()) - file_pos_));
    std::vector<std::uint8_t> payload(static_cast<std::size_t>(5 + n), 0);
    payload[0] = static_cast<std::uint8_t>(!file_open_ || file_pos_ + n >= static_cast<int>(file_.size()) ? 20 : 0);
    payload[1] = static_cast<std::uint8_t>(n);
    payload[2] = static_cast<std::uint8_t>(n >> 8);
    if (n > 0) {
      std::copy_n(file_.begin() + file_pos_, n, payload.begin() + 5);
    }
    file_pos_ += n;
    respond(cmd, payload);
    break;
  }
  case kSeek:
    if (args.size() >= 5) {
      file_pos_ = args[1] | (args[2] << 8) | (args[3] << 16) | (args[4] << 24);
    }
    respond(cmd, {0});
    break;
  case kEof: respond(cmd, {static_cast<std::uint8_t>(!file_open_ || file_pos_ >= static_cast<int>(file_.size()) ? 1 : 0)}); break;
  case kFtell: respond(cmd, le32(file_pos_)); break;
  case kFsize: respond(cmd, le32(file_open_ ? static_cast<int>(file_.size()) : 0)); break;
  case kCd: respond(cmd, {static_cast<std::uint8_t>(change_directory(text(args, 0)) ? 0 : 0xFF)}); break;
  case kGetPath: {
    const int c = cwd();
    auto p = bytes(c < 0 ? "/" : "/" + names()[static_cast<std::size_t>(c)]);
    p.push_back(0);
    respond(cmd, p);
    break;
  }
  case kDirSetArgs:
    dir_entries_ = list_directory(text(args, 0));
    dir_pos_ = 0;
    break;
  case kReadDir:
    if (dir_pos_ + 20 <= static_cast<int>(dir_entries_.size())) {
      respond(cmd, std::vector<std::uint8_t>(dir_entries_.begin() + dir_pos_, dir_entries_.begin() + dir_pos_ + 20));
      dir_pos_ += 20;
    } else {
      respond(cmd, {});  // the end: nothing after the command
    }
    break;
  case kFree: {
    auto f = bytes("\r\n" + std::to_string(free_kilobytes()) + "K free\r\n\r\n");
    f.push_back(0);
    respond(cmd, f);
    break;
  }
  case kReadSector: {
    std::vector<std::uint8_t> payload(1 + 512, 0);
    std::optional<std::vector<std::uint8_t>> data;
    if (args.size() >= 2) {
      if (auto v = volume()) {
        data = v->read_sector(args[0], args[1]);
      }
    }
    if (data && args[0] > highest_track_read) {
      highest_track_read = args[0];
    }
    if (!data) {
      payload[0] = 0xFF;
    } else {
      std::copy_n(data->begin(), std::min<std::size_t>(512, data->size()), payload.begin() + 1);
    }
    respond(cmd, payload);
    break;
  }
  case kWriteSector: {
    bool ok = false;
    if (args.size() >= 3 + 512) {
      if (auto v = volume()) {
        ok = v->write_sector(args[0], args[1], std::vector<std::uint8_t>(args.begin() + 3, args.begin() + 3 + 512));
      }
    }
    respond(cmd, {static_cast<std::uint8_t>(ok ? 0 : 0xFF)});
    break;
  }
  default: respond(cmd, {}); break;  // the network, the ROM board, the hack menu: nothing to answer with
  }
}

// Reading only: the card's disc images are read-only folders on the real thing too.
void M4Board::open(std::uint16_t cmd, const std::vector<std::uint8_t>& args) {
  const std::uint8_t mode = args.empty() ? 0 : args[0];
  const auto name = text(args, 1);
  if ((mode & 0x0E) != 0) {
    respond(cmd, {0, 7});
    return;
  }
  auto data = read_file(name);
  if (!data) {
    respond(cmd, {0, 4});  // FatFs "no file", which the ROM reports as not found
    return;
  }
  file_ = std::move(*data);
  file_open_ = true;
  file_pos_ = 0;
  fd_ = (mode & 0x80) != 0 ? 3 : 1;
  respond(cmd, {static_cast<std::uint8_t>(fd_), 0});
}

// A file by name in the current folder, trying .BAS and .BIN after a bare name as the card does.
std::optional<std::vector<std::uint8_t>> M4Board::read_file(std::string path) {
  const int saved = cwd_;
  struct Restore {
    std::int32_t& cwd;
    int saved;
    ~Restore() { cwd = saved; }
  } restore{cwd_, saved};
  if (const auto slash = path.find_last_of('/'); slash != std::string::npos) {
    if (!change_directory(slash == 0 ? "/" : path.substr(0, slash))) {
      return std::nullopt;
    }
    path = path.substr(slash + 1);
  }
  const auto name = upper(trim(path));
  std::vector<std::string> candidates{name};
  if (name.find('.') == std::string::npos) {
    candidates = {name, name + ".BAS", name + ".BIN"};
  }
  const auto n = names();
  for (const auto& candidate : candidates) {
    const int c = cwd();
    if (c < 0) {
      const auto it = std::find(n.begin(), n.end(), candidate);
      if (it != n.end() && card_.image) {
        return card_.image(static_cast<int>(it - n.begin()));
      }
    } else if (card_.disk) {
      if (const auto v = devices::CpmVolume::open(card_.disk(c).get())) {
        if (auto data = v->read_file(candidate)) {
          return data;
        }
      }
    }
  }
  return std::nullopt;
}

bool M4Board::change_directory(const std::string& path) {
  int c = cwd();
  if (!path.empty() && path[0] == '/') {
    c = -1;
  }
  const auto n = names();
  std::size_t start = 0;
  while (start <= path.size()) {
    const auto end = path.find('/', start);
    const auto part = upper(trim(path.substr(start, end == std::string::npos ? std::string::npos : end - start)));
    start = end == std::string::npos ? path.size() + 1 : end + 1;
    if (part.empty() || part == ".") {
      continue;
    }
    if (part == "..") {
      c = -1;
      continue;
    }
    if (c >= 0) {
      return false;  // a disc image has no folders in it
    }
    const auto it = std::find(n.begin(), n.end(), part);
    if (it == n.end()) {
      return false;
    }
    c = static_cast<int>(it - n.begin());
  }
  cwd_ = c;
  return true;
}

// The current folder's entries in the 20-byte form C_READDIR hands back.
std::vector<std::uint8_t> M4Board::list_directory(const std::string& pattern) {
  std::vector<devices::CpmVolume::Entry> entries;
  const int c = cwd();
  if (c < 0) {
    const auto n = names();
    for (std::size_t i = 0; i < n.size(); ++i) {
      const auto dot = n[i].find('.');
      const auto size = card_.image ? card_.image(static_cast<int>(i)).size() : 0;
      entries.push_back({n[i].substr(0, dot), n[i].substr(dot + 1), static_cast<int>(size), false});
    }
  } else if (card_.disk) {
    if (const auto v = devices::CpmVolume::open(card_.disk(c).get())) {
      entries = v->list();
    }
  }
  std::stable_sort(entries.begin(), entries.end(),
                   [](const auto& a, const auto& b) { return a.name != b.name ? a.name < b.name : a.ext < b.ext; });
  std::vector<std::uint8_t> out;
  for (const auto& e : entries) {
    if (!pattern.empty() && !matches(pattern, e.name + "." + e.ext)) {
      continue;
    }
    std::array<std::uint8_t, 20> row{};
    const auto pad = [](std::string s, std::size_t w) {
      s.resize(w, ' ');
      return s;
    };
    const auto nm = pad(e.name, 8), ex = pad(e.ext, 3);
    std::copy_n(nm.begin(), 8, row.begin());
    row[8] = '.';
    std::copy_n(ex.begin(), 3, row.begin() + 9);
    if (e.read_only) {
      row[9] |= 0x80;
    }
    auto size = std::to_string((e.size + 1023) / 1024);
    size = std::string(size.size() < 3 ? 3 - size.size() : 0, ' ') + size + "K ";
    size = size.substr(size.size() - 5);
    std::copy_n(size.begin(), 5, row.begin() + 12);
    row[17] = 0;
    row[18] = static_cast<std::uint8_t>(e.size);
    row[19] = static_cast<std::uint8_t>(e.size >> 8);
    out.insert(out.end(), row.begin(), row.end());
  }
  return out;
}

int M4Board::free_kilobytes() {
  const int c = cwd();
  if (c < 0) {
    return 1048576;
  }
  if (card_.disk) {
    if (const auto v = devices::CpmVolume::open(card_.disk(c).get())) {
      return v->free_kilobytes();
    }
  }
  return 0;
}

void M4Board::sync_state(emu::StateArchive& ar) {
  ar.section("M4Board", 1, [&] {
    ar.sync_vector("rom", rom_);
    ar.sync_vector("packet", packet_);
    ar.sync("cwd", cwd_);
    ar.sync("file_open", file_open_);
    ar.sync_vector("file", file_);
    ar.sync("file_pos", file_pos_);
    ar.sync("fd", fd_);
    ar.sync_vector("dir_entries", dir_entries_);
    ar.sync("dir_pos", dir_pos_);
  });
}

} // namespace vitrine::cores::cpc
