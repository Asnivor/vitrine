// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/cd_image.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>

namespace vitrine::devices::optical {

namespace {

// ---- ECMA-130's EDC and ECC ----

// The EDC: a 32-bit CRC, x^32 + x^31 + x^16 + x^15 + x^4 + x^3 + x + 1, taken least significant bit first.
const std::array<std::uint32_t, 256>& edc_table() {
  static const std::array<std::uint32_t, 256> table = [] {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t edc = i;
      for (int bit = 0; bit < 8; ++bit) {
        edc = (edc >> 1) ^ ((edc & 1) != 0 ? 0xD8018001u : 0u);
      }
      t[i] = edc;
    }
    return t;
  }();
  return table;
}

std::uint32_t edc(std::span<const std::uint8_t> data) {
  std::uint32_t value = 0;
  for (const std::uint8_t byte : data) {
    value = (value >> 8) ^ edc_table()[(value ^ byte) & 0xFF];
  }
  return value;
}

// The ECC: Reed-Solomon product code over GF(2^8) with the field polynomial x^8 + x^4 + x^3 + x^2 + 1. `forward`
// multiplies by alpha; `backward` undoes the step that turns the running sums into the parity pair.
struct Gf {
  std::array<std::uint8_t, 256> forward{};
  std::array<std::uint8_t, 256> backward{};
  Gf() {
    for (int i = 0; i < 256; ++i) {
      const int f = (i << 1) ^ ((i & 0x80) != 0 ? 0x11D : 0);
      forward[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(f);
      backward[static_cast<std::size_t>(i ^ f)] = static_cast<std::uint8_t>(i);
    }
  }
};

const Gf& gf() {
  static const Gf table;
  return table;
}

// One set of parity bytes (P: 86 vectors of 24 bytes; Q: 52 of 43), over the sector from its header (offset 12).
void ecc_block(std::uint8_t* data, std::size_t major_count, std::size_t minor_count, std::size_t major_mult,
               std::size_t minor_inc, std::uint8_t* out) {
  const std::size_t size = major_count * minor_count;
  for (std::size_t major = 0; major < major_count; ++major) {
    std::size_t index = (major >> 1) * major_mult + (major & 1);
    std::uint8_t a = 0;
    std::uint8_t b = 0;
    for (std::size_t minor = 0; minor < minor_count; ++minor) {
      const std::uint8_t value = data[index];
      index += minor_inc;
      if (index >= size) {
        index -= size;
      }
      a ^= value;
      b ^= value;
      a = gf().forward[a];
    }
    a = gf().backward[gf().forward[a] ^ b];
    out[major] = a;
    out[major + major_count] = static_cast<std::uint8_t>(a ^ b);
  }
}

std::uint8_t bcd(int value) { return static_cast<std::uint8_t>(((value / 10) << 4) | (value % 10)); }

void write_sync_and_header(std::span<std::uint8_t, kRawSectorBytes> sector, std::int32_t lba, std::uint8_t mode) {
  sector[0] = 0x00;
  std::fill(sector.begin() + 1, sector.begin() + 11, std::uint8_t{0xFF});
  sector[11] = 0x00;
  const Msf at = Msf::from_frames(lba + kLeadInFrames);
  sector[12] = bcd(at.minute);
  sector[13] = bcd(at.second);
  sector[14] = bcd(at.frame);
  sector[15] = mode;
}

// ---- cue sheets ----

std::string upper(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return out;
}

// The line's words; a quoted one may hold spaces.
std::vector<std::string> words(std::string_view line) {
  std::vector<std::string> out;
  std::size_t at = 0;
  while (at < line.size()) {
    while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at])) != 0) {
      ++at;
    }
    if (at >= line.size()) {
      break;
    }
    if (line[at] == '"') {
      const std::size_t end = line.find('"', at + 1);
      out.emplace_back(line.substr(at + 1, (end == std::string_view::npos ? line.size() : end) - at - 1));
      at = end == std::string_view::npos ? line.size() : end + 1;
    } else {
      std::size_t end = at;
      while (end < line.size() && std::isspace(static_cast<unsigned char>(line[end])) == 0) {
        ++end;
      }
      out.emplace_back(line.substr(at, end - at));
      at = end;
    }
  }
  return out;
}

std::int32_t parse_msf(const std::string& text) {
  int m = 0;
  int s = 0;
  int f = 0;
  char c1 = 0;
  char c2 = 0;
  if (std::sscanf(text.c_str(), "%d%c%d%c%d", &m, &c1, &s, &c2, &f) != 5 || c1 != ':' || c2 != ':' || s > 59 ||
      f > 74 || m < 0 || s < 0 || f < 0) {
    throw std::runtime_error("The cue sheet has a bad time: " + text);
  }
  return (m * 60 + s) * 75 + f;
}

// A WAVE file's sample data (PCM, as CD audio: 16-bit stereo at 44.1 kHz), its chunks skipped.
std::vector<std::uint8_t> wave_data(const std::vector<std::uint8_t>& file) {
  if (file.size() < 12 || std::memcmp(file.data(), "RIFF", 4) != 0 || std::memcmp(file.data() + 8, "WAVE", 4) != 0) {
    throw std::runtime_error("A WAVE file in the cue sheet is not a RIFF WAVE file");
  }
  std::size_t at = 12;
  while (at + 8 <= file.size()) {
    const std::uint32_t size =
        file[at + 4] | (file[at + 5] << 8) | (file[at + 6] << 16) | (static_cast<std::uint32_t>(file[at + 7]) << 24);
    if (std::memcmp(file.data() + at, "data", 4) == 0) {
      const std::size_t end = std::min(file.size(), at + 8 + static_cast<std::size_t>(size));
      return {file.begin() + static_cast<std::ptrdiff_t>(at + 8), file.begin() + static_cast<std::ptrdiff_t>(end)};
    }
    at += 8 + size + (size & 1);
  }
  throw std::runtime_error("A WAVE file in the cue sheet has no sample data");
}

} // namespace

Msf Msf::from_frames(std::int32_t frames) {
  if (frames < 0) {
    frames = 0;
  }
  return {static_cast<std::uint8_t>(frames / (60 * 75)), static_cast<std::uint8_t>(frames / 75 % 60),
          static_cast<std::uint8_t>(frames % 75)};
}

void encode_mode1_sector(std::span<std::uint8_t, kRawSectorBytes> sector) {
  const std::uint32_t value = edc(std::span<const std::uint8_t>(sector.data(), 0x810));
  for (int i = 0; i < 4; ++i) {
    sector[0x810 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (8 * i));
  }
  std::fill(sector.begin() + 0x814, sector.begin() + 0x81C, std::uint8_t{0});
  ecc_block(sector.data() + 12, 86, 24, 2, 86, sector.data() + 0x81C);
  ecc_block(sector.data() + 12, 52, 43, 86, 88, sector.data() + 0x8C8);
}

CdImage CdImage::from_iso(std::vector<std::uint8_t> data) {
  CdImage image;
  const auto sectors = static_cast<std::int32_t>(data.size() / kDataSectorBytes);
  image.tracks_.push_back({1, TrackKind::Mode1, 0, 0, sectors});
  image.sources_.push_back(
      {std::make_shared<const std::vector<std::uint8_t>>(std::move(data)), 0, 0, kDataSectorBytes, false});
  image.leadout_ = sectors;
  return image;
}

CdImage CdImage::from_cue(std::string_view cue, const FileSource& files) {
  struct Pending {
    int number = 0;
    TrackKind kind = TrackKind::Audio;
    std::size_t sector_size = kRawSectorBytes;
    std::int32_t pregap = 0;  // PREGAP: not in the file
    std::int32_t index0 = -1; // in the file's frames
    std::int32_t index1 = -1;
    std::int32_t postgap = 0;
  };
  struct File {
    std::shared_ptr<const std::vector<std::uint8_t>> data;
    bool swap = false;
    std::vector<Pending> tracks;
  };
  std::vector<File> sheet;

  std::size_t at = 0;
  while (at < cue.size()) {
    std::size_t end = cue.find_first_of("\r\n", at);
    if (end == std::string_view::npos) {
      end = cue.size();
    }
    const auto w = words(cue.substr(at, end - at));
    at = end + 1;
    if (w.empty()) {
      continue;
    }
    const std::string command = upper(w[0]);
    if (command == "FILE" && w.size() >= 3) {
      auto bytes = files(w[1]);
      if (!bytes) {
        throw std::runtime_error("The cue sheet's file is missing: " + w[1]);
      }
      const std::string type = upper(w[2]);
      if (type == "WAVE") {
        *bytes = wave_data(*bytes);
      } else if (type != "BINARY" && type != "MOTOROLA") {
        throw std::runtime_error("The cue sheet's file type is not supported: " + w[2]);
      }
      sheet.push_back({std::make_shared<const std::vector<std::uint8_t>>(std::move(*bytes)), type == "MOTOROLA", {}});
    } else if (command == "TRACK" && w.size() >= 3) {
      if (sheet.empty()) {
        throw std::runtime_error("The cue sheet has a TRACK before any FILE");
      }
      Pending track;
      track.number = std::atoi(w[1].c_str());
      const std::string type = upper(w[2]);
      if (type == "AUDIO") {
        track.kind = TrackKind::Audio;
      } else if (type == "MODE1/2048") {
        track.kind = TrackKind::Mode1;
        track.sector_size = 2048;
      } else if (type == "MODE1/2352") {
        track.kind = TrackKind::Mode1;
      } else if (type == "MODE2/2336") {
        track.kind = TrackKind::Mode2;
        track.sector_size = 2336;
      } else if (type == "MODE2/2352") {
        track.kind = TrackKind::Mode2;
      } else {
        throw std::runtime_error("The cue sheet's track type is not supported: " + w[2]);
      }
      sheet.back().tracks.push_back(track);
    } else if ((command == "INDEX" || command == "PREGAP" || command == "POSTGAP") && !sheet.empty() &&
               !sheet.back().tracks.empty()) {
      Pending& track = sheet.back().tracks.back();
      if (command == "PREGAP" && w.size() >= 2) {
        track.pregap = parse_msf(w[1]);
      } else if (command == "POSTGAP" && w.size() >= 2) {
        track.postgap = parse_msf(w[1]);
      } else if (command == "INDEX" && w.size() >= 3) {
        const int number = std::atoi(w[1].c_str());
        if (number == 0) {
          track.index0 = parse_msf(w[2]);
        } else if (number == 1) {
          track.index1 = parse_msf(w[2]);
        }
      }
    }
  }
  if (sheet.empty() || sheet.front().tracks.empty()) {
    throw std::runtime_error("The cue sheet has no tracks");
  }

  CdImage image;
  // LBA 0 is the first track's INDEX 01: a pause stored before it in the first file lies before the disc's start.
  const Pending& first = sheet.front().tracks.front();
  std::int32_t cursor = first.index1 > 0 ? -first.index1 : 0; // where the next file's frame 0 lands
  for (const File& file : sheet) {
    const std::int32_t base = cursor;
    std::int32_t inserted = 0; // PREGAPs so far in this file (not in it)
    std::size_t bytes_at = 0;  // the byte offset of the previous track's first stored frame
    std::int32_t frame_at = 0; // and that frame
    std::size_t size_at = 0;   // and its sector size
    for (std::size_t i = 0; i < file.tracks.size(); ++i) {
      const Pending& p = file.tracks[i];
      if (p.index1 < 0) {
        throw std::runtime_error("A track in the cue sheet has no INDEX 01");
      }
      const std::int32_t first_stored = p.index0 >= 0 ? p.index0 : p.index1;
      if (i > 0) {
        bytes_at += static_cast<std::size_t>(first_stored - frame_at) * size_at;
      } else {
        bytes_at = static_cast<std::size_t>(first_stored) * p.sector_size;
      }
      frame_at = first_stored;
      size_at = p.sector_size;
      inserted += p.pregap;
      CdTrack track;
      track.number = p.number;
      track.kind = p.kind;
      track.start = base + inserted + p.index1;
      track.pregap_start = base + inserted + first_stored - p.pregap;
      image.tracks_.push_back(track);
      image.sources_.push_back({file.data, bytes_at, base + inserted + first_stored, p.sector_size, file.swap});
    }
    // The file's last track runs to its end.
    const std::size_t left = file.data->size() > bytes_at ? file.data->size() - bytes_at : 0;
    const std::int32_t file_end = base + inserted + frame_at + static_cast<std::int32_t>(left / size_at);
    cursor = file_end + file.tracks.back().postgap;
  }
  for (std::size_t i = 0; i < image.tracks_.size(); ++i) {
    image.tracks_[i].end = i + 1 < image.tracks_.size() ? image.tracks_[i + 1].pregap_start : cursor;
  }
  image.leadout_ = cursor;
  return image;
}

const CdTrack* CdImage::track_at(std::int32_t lba) const {
  for (const CdTrack& track : tracks_) {
    if (lba >= track.pregap_start && lba < track.end) {
      return &track;
    }
  }
  return nullptr;
}

bool CdImage::read_raw(std::int32_t lba, std::span<std::uint8_t, kRawSectorBytes> out) const {
  std::fill(out.begin(), out.end(), std::uint8_t{0});
  if (lba < 0 || lba >= leadout_) {
    return false;
  }
  const CdTrack* track = track_at(lba);
  if (track == nullptr) {
    return true; // a POSTGAP: silence
  }
  const Source& source = sources_[static_cast<std::size_t>(track - tracks_.data())];
  if (lba < source.first) {
    // a PREGAP the image doesn't hold: silence, or an empty data sector
    if (track->kind != TrackKind::Audio) {
      write_sync_and_header(out, lba, track->kind == TrackKind::Mode1 ? 1 : 2);
      if (track->kind == TrackKind::Mode1) {
        encode_mode1_sector(out);
      }
    }
    return true;
  }
  const std::size_t offset = source.offset + static_cast<std::size_t>(lba - source.first) * source.sector_size;
  const std::vector<std::uint8_t>& file = *source.file;
  const std::size_t available = offset < file.size() ? std::min(source.sector_size, file.size() - offset) : 0;
  if (source.sector_size == kRawSectorBytes) {
    std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(offset), available, out.begin());
    if (source.swap && track->kind == TrackKind::Audio) {
      for (std::size_t i = 0; i + 1 < kRawSectorBytes; i += 2) {
        std::swap(out[i], out[i + 1]);
      }
    }
    return true;
  }
  if (source.sector_size == kDataSectorBytes) {
    write_sync_and_header(out, lba, 1);
    std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(offset), available, out.begin() + 16);
    encode_mode1_sector(out);
    return true;
  }
  // Mode 2 stored as 2336 bytes: everything after the header
  write_sync_and_header(out, lba, 2);
  std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(offset), available, out.begin() + 16);
  return true;
}

bool CdImage::read_data(std::int32_t lba, std::span<std::uint8_t, kDataSectorBytes> out) const {
  const CdTrack* track = track_at(lba);
  if (track == nullptr || track->kind == TrackKind::Audio) {
    return false;
  }
  std::array<std::uint8_t, kRawSectorBytes> raw{};
  if (!read_raw(lba, raw)) {
    return false;
  }
  // Mode 1: user data after the header; Mode 2 form 1: after the 8-byte subheader too.
  const std::size_t from = track->kind == TrackKind::Mode1 ? 16 : 24;
  std::copy_n(raw.begin() + static_cast<std::ptrdiff_t>(from), kDataSectorBytes, out.begin());
  return true;
}

QSubcode CdImage::subcode_q(std::int32_t lba) const {
  QSubcode q;
  q.absolute = Msf::from_frames(lba + kLeadInFrames);
  if (lba >= leadout_) {
    q.track = 0xAA;
    q.index = 1;
    q.relative = Msf::from_frames(lba - leadout_);
    q.control = !tracks_.empty() && tracks_.back().kind != TrackKind::Audio ? 4 : 0;
    return q;
  }
  const CdTrack* track = track_at(lba);
  if (track == nullptr) {
    track = &tracks_.back(); // a POSTGAP counts as the last track
  }
  q.control = track->kind == TrackKind::Audio ? 0 : 4;
  q.track = static_cast<std::uint8_t>(track->number);
  q.index = lba < track->start ? 0 : 1;
  q.relative = Msf::from_frames(lba < track->start ? track->start - lba : lba - track->start);
  return q;
}

} // namespace vitrine::devices::optical
