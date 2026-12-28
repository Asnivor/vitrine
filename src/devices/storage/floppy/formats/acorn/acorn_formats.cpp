// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The Acorn BBC Micro's sector images, as b2 lays them out (DiscGeometry.cpp, GPL-3.0): DFS's SSD and
// DSD (FM, 10 sectors of 256 bytes a track, sectors 0-9), and ADFS's ADF/ADS/ADM/ADL (MFM, 16 sectors of
// 256 bytes, sectors 0-15). Double-sided images interleave by track: track 0 side 0, track 0 side 1...
//
// FSD (load_fsd) Derived from: beebjit by Chris Evans (github.com/scarybeasts/beebjit) @ 0470fbca06, disc_fsd.c,
// GPL-3.0.

#include "devices/storage/floppy/formats/acorn/acorn_formats.h"

#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace vitrine::devices {

namespace {

std::string lower_extension(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string ext = dot == std::string::npos ? std::string() : name.substr(dot);
  for (auto& c : ext) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return ext;
}

struct Layout {
  int sectors = 10;
  bool mfm = false;
  bool double_sided = false;
  int max_tracks = 80;
  bool sides_in_turn = false; // the whole of one side, then the other
};

FluxDisk build(std::span<const std::uint8_t> d, const Layout& l) {
  constexpr int kSectorSize = 256;
  const int track_bytes = l.sectors * kSectorSize;
  const int sides = l.double_sided ? 2 : 1;
  const int filled = std::min(l.max_tracks, static_cast<int>((d.size() + static_cast<std::size_t>(track_bytes * sides) - 1) /
                                                              static_cast<std::size_t>(track_bytes * sides)));
  const int tracks = l.sides_in_turn ? l.max_tracks : filled; // the first side is whole
  if (tracks <= 0) {
    throw DiskFormatError("the disc image is empty");
  }
  FluxDisk disk;
  for (int t = 0; t < tracks; ++t) {
    for (int s = 0; s < sides; ++s) {
      std::vector<TrackSector> sectors;
      for (int r = 0; r < l.sectors; ++r) {
        TrackSector sec;
        sec.c = static_cast<std::uint8_t>(t);
        // DFS formats both sides with head 0 (the side is the drive's select); ADFS with the side
        sec.h = static_cast<std::uint8_t>(l.mfm ? s : 0);
        sec.r = static_cast<std::uint8_t>(r);
        sec.n = 1;
        const int position = l.sides_in_turn ? s * l.max_tracks + t : t * sides + s;
        const std::size_t at = (static_cast<std::size_t>(position) * static_cast<std::size_t>(l.sectors) +
                                static_cast<std::size_t>(r)) * kSectorSize;
        sec.data.assign(kSectorSize, 0xE5);
        if (at < d.size()) {
          const auto n = std::min<std::size_t>(kSectorSize, d.size() - at);
          std::copy_n(d.begin() + static_cast<std::ptrdiff_t>(at), n, sec.data.begin());
        }
        sectors.push_back(std::move(sec));
      }
      // 10 x 256 in FM: gap 3 of 21 (the 8271 DFS's format); 16 x 256 in MFM: gap 3 of 22 (ADFS)
      disk.set_track(t, s, l.mfm ? mfm_format::build_standard_track(sectors, 22) : fm_format::build_standard_track(sectors, 21));
    }
  }
  return disk;
}

// ---- FSD ----
//
// The header "FSD" and five bytes (the date and the creator), the title to a zero byte, then the last
// track's number. Each track: its number and its sector count (0: unformatted), then a readable flag
// (&FF; &00 for a track that read as nothing), and per sector its ID (track, head, sector, size code)
// and, when readable, the size actually read (a code), the 8271's result for it, and that many bytes.
// The results: &20 deleted data, &0E a CRC error (and weak bits, on the known protected sectors), &2E
// both, &E0-&E2 a CRC error with the sector really 128, 256 or 512 bytes long and the rest read past it.

constexpr int kTrackBytes = 3125;  // FM at 125 kbit/s, 300 rpm

struct FsdSector {
  std::uint8_t c = 0, h = 0, r = 0, n = 0;
  std::uint8_t error = 0;
  const std::uint8_t* data = nullptr;
  int actual = 0, truncated = 0, write = 0;
  bool deleted = false, crc_error = false, crc_included = false, format_bytes = false;
};

int total_bytes(int sectors, int data_bytes, int gap1, int gap2, int gap3) {
  return data_bytes + sectors * 3 + sectors * 7 + sectors * (gap2 + 6) + (sectors - 1) * (gap3 + 6) + gap1 + 6;
}

// Where a sector's weak bits start, if it is one of the known weak-bit protections (Sherston Software's
// track 39 sector 9 or track 0 sector 2, Folio's later in the sector); -1 if not.
int weak_start(const FsdSector& s, int length) {
  if (!s.crc_error || s.error != 0x0E || length < 128) {
    return -1;
  }
  if (s.c == 39 && s.r == 9) {
    return length > 128 && std::memcmp(s.data + 0x20, "Folio", 6) == 0 ? 128 : 24;
  }
  return s.c == 0 && s.r == 2 ? 24 : -1;
}

FluxDisk load_fsd(std::span<const std::uint8_t> d) {
  const auto fail = [](const std::string& why) { return DiskFormatError("FSD: " + why); };
  if (d.size() < 9 || std::memcmp(d.data(), "FSD", 3) != 0) {
    throw fail("not an FSD file");
  }
  std::size_t at = 8;
  while (at < d.size() && d[at] != 0) {
    ++at;  // the title
  }
  ++at;
  if (at >= d.size()) {
    throw fail("no tracks");
  }
  const int tracks = d[at++] + 1;  // the last track's number
  if (tracks > 84) {
    throw fail("too many tracks");
  }
  const auto need = [&](std::size_t n) {
    if (d.size() - at < n) {
      throw fail("cut short");
    }
  };
  FluxDisk disk;
  for (int t = 0; t < tracks; ++t) {
    if (at == d.size()) {
      break;  // some end cleanly early: the rest unformatted
    }
    need(2);
    if (d[at] != t) {
      throw fail("track " + std::to_string(t) + " out of order");
    }
    const int count = d[at + 1];
    at += 2;
    FmTrackWriter w;
    if (count == 0) {
      // no IDs to find: a genuinely blank track
      for (int i = 0; i < kTrackBytes; ++i) {
        w.write_byte(0x00, 0x00);
      }
      disk.set_track(t, 0, w.build());
      continue;
    }
    if (count > 32) {
      throw fail("too many sectors on track " + std::to_string(t));
    }
    need(1);
    const bool readable = d[at++] != 0;
    std::vector<FsdSector> sectors(static_cast<std::size_t>(count));
    int data_bytes = 0, truncatable_bytes = 0, truncatable = 0;
    for (auto& s : sectors) {
      need(4);
      s.c = d[at];
      s.h = d[at + 1];
      s.r = d[at + 2];
      s.n = d[at + 3];
      at += 4;
      if (!readable) {
        s.format_bytes = true;  // as the unreadable tracks read: format bytes
        s.write = count <= 10 ? 256 : 128;
        continue;
      }
      need(2);
      if (d[at] > 4) {
        throw fail("a sector bigger than 2K");
      }
      s.actual = 128 << d[at];
      s.error = d[at + 1];
      at += 2;
      need(static_cast<std::size_t>(s.actual));
      s.data = d.data() + at;
      at += static_cast<std::size_t>(s.actual);
      s.truncated = s.write = s.actual;
      data_bytes += s.actual;
      if (s.n <= 4 && (128 << s.n) < s.actual) {
        s.truncated = 128 << s.n;  // read past a sector smaller than the dump's size
      }
      switch (s.error) {
      case 0x00:
      case 0x18: break;  // (a spurious "sector not found" some dumps carry)
      case 0x20: s.deleted = true; break;
      case 0x0E: s.crc_error = true; break;
      case 0x2E: s.crc_error = s.deleted = true; break;
      case 0xE0:
      case 0xE1:
      case 0xE2:
        s.crc_error = true;
        s.truncated = 128 << (s.error - 0xE0);
        if (s.actual < s.truncated) {
          throw fail("a sector shorter than its error says");
        }
        break;
      default: throw fail("sector error &" + std::to_string(s.error) + " unknown");
      }
      if (s.truncated != s.actual) {
        ++truncatable;
        truncatable_bytes += s.actual - s.truncated;
      }
    }
    // the gaps (Acorn's format for 256-byte sectors), closer for crowded tracks
    int gap1 = 16, gap3 = 16;
    const int gap2 = 11;  // (the controllers are fussy about gap 2: left alone)
    if (count > 18) {
      gap1 = 6;
      gap3 = 3;
    } else if (count > 10) {
      gap3 = 11;
    }
    if (total_bytes(count, data_bytes, gap1, gap2, gap3) > kTrackBytes) {
      gap1 = gap3 = 3;
      int total = total_bytes(count, data_bytes, gap1, gap2, gap3);
      if (total > kTrackBytes) {
        // the dump's sizes are the next size up, read past a short sector: cut each back to its real
        // size, and share what room is left between them as bytes read past it (the CRC among them)
        if (total - kTrackBytes >= truncatable_bytes) {
          throw fail("track " + std::to_string(t) + "'s sectors can't fit");
        }
        total -= truncatable_bytes;
        const int overread = (kTrackBytes - total - 1) / truncatable;
        for (auto& s : sectors) {
          if (s.write != s.truncated) {
            s.write = s.truncated + overread;
            s.crc_included = true;
          }
        }
      }
    }
    w.write_bytes(0xFF, gap1);
    w.write_bytes(0x00, 6);
    for (std::size_t i = 0; i < sectors.size(); ++i) {
      const auto& s = sectors[i];
      const std::uint8_t id[4] = {s.c, s.h, s.r, s.n};
      w.write_byte(0xFE, FmTrackWriter::kMarkClock);
      w.write_bytes(std::span(id));
      const auto id_crc = fm_format::crc(0xFE, id, 4);
      w.write_byte(static_cast<std::uint8_t>(id_crc >> 8));
      w.write_byte(static_cast<std::uint8_t>(id_crc));
      w.write_bytes(0xFF, gap2);
      w.write_bytes(0x00, 6);
      const std::uint8_t mark = s.deleted ? 0xF8 : 0xFB;
      w.write_byte(mark, FmTrackWriter::kMarkClock);
      std::vector<std::uint8_t> body(static_cast<std::size_t>(s.write), 0xE5);
      if (!s.format_bytes) {
        std::copy_n(s.data, std::min(s.write, s.actual), body.begin());
      }
      const int weak = s.format_bytes ? -1 : weak_start(s, s.write);
      if (weak < 0) {
        w.write_bytes(std::span(body));
      } else {
        // the protection reads the sector twice and wants it to differ: the code at its start runs, so
        // the weak bits begin a little way in
        w.write_bytes(std::span(body).first(static_cast<std::size_t>(weak)));
        for (int k = weak; k < s.write; ++k) {
          w.write_byte_weak(0x00);
        }
      }
      if (!s.crc_included) {
        auto crc = fm_format::crc(mark, body.data(), body.size());
        if (s.crc_error) {
          crc = static_cast<std::uint16_t>(~crc);
        }
        w.write_byte(static_cast<std::uint8_t>(crc >> 8));
        w.write_byte(static_cast<std::uint8_t>(crc));
      }
      if (sectors.size() == 1 && data_bytes == 256) {
        // a lone 256-byte sector: its protection reads past it and wants zeros, which the dump doesn't keep
        // (ending on &FF so a 512-byte read can't find a good CRC)
        w.write_bytes(0x00, 254);
        w.write_bytes(0xFF, 2);
      }
      if (i + 1 < sectors.size()) {
        w.write_bytes(0xFF, gap3);
        w.write_bytes(0x00, 6);
      }
    }
    w.pad_to(std::max(kTrackBytes * FmTrackWriter::kCellsPerByte, w.cell_count()));
    disk.set_track(t, 0, w.build());
  }
  return disk;
}

} // namespace

bool is_acorn_disc_name(const std::string& name) {
  const auto ext = lower_extension(name);
  return ext == ".ssd" || ext == ".dsd" || ext == ".adf" || ext == ".ads" || ext == ".adm" || ext == ".adl" ||
         ext == ".bbc" || ext == ".fsd";
}

namespace {

// CPN's directory: sixteen bytes a file, the first sector's number in two (FFFF: erased), its length in the next two,
// the user's number, then the name and the extension with their attributes in the top bits.
constexpr std::size_t kCpnEntry = 16, kCpnName = 5, kCpnExtension = 13, kCpnDirectory = 0x800;

std::string cpn_text(std::span<const std::uint8_t> entry, std::size_t from, std::size_t to) {
  std::string text;
  for (std::size_t i = from; i < to; ++i) {
    const auto c = static_cast<char>(entry[i] & 0x7F);
    if (c < ' ' || c > '~') {
      return {};
    }
    text += c;
  }
  text.erase(text.find_last_not_of(' ') + 1);
  return text;
}

} // namespace

bool is_torch_cpn_disc(std::span<const std::uint8_t> d) {
  constexpr std::uint8_t kLastUser = 31;
  if (d.size() < kCpnEntry || d[3] > 1 || d[4] > kLastUser || (d[0] | d[1]) == 0) {
    return false;
  }
  const auto name = cpn_text(d, kCpnName, kCpnExtension);
  // an extension of printable characters too, or of nothing but spaces
  const bool extension = !cpn_text(d, kCpnExtension, kCpnEntry).empty() || (d[kCpnExtension] & 0x7F) == ' ';
  return !name.empty() && name.front() != ' ' && extension;
}

std::vector<std::string> torch_cpn_programs(std::span<const std::uint8_t> d) {
  std::vector<std::string> programs;
  if (!is_torch_cpn_disc(d)) {
    return programs;
  }
  for (std::size_t at = 0; at + kCpnEntry <= std::min(d.size(), kCpnDirectory); at += kCpnEntry) {
    const auto entry = d.subspan(at, kCpnEntry);
    const auto name = cpn_text(entry, kCpnName, kCpnExtension);
    if ((entry[0] & entry[1]) != 0xFF && !name.empty() && cpn_text(entry, kCpnExtension, kCpnEntry) == "COM") {
      programs.push_back(name);
    }
  }
  return programs;
}

std::vector<std::uint8_t> acorn_disc_from_flux(const FluxDisk& disk, const std::string& name) {
  const auto ext = lower_extension(name);
  const bool two = disk.sides() > 1;
  Layout l{10, false, two, 80};
  if (ext == ".ssd" || ext == ".bbc") {
    l.double_sided = false;
  } else if (ext == ".dsd") {
    l.double_sided = true;
  } else if (ext == ".adl" || ext == ".ads" || ext == ".adm" || ext == ".adf") {
    l = {16, true, ext == ".adl" || (ext == ".adf" && two), 80};
  }
  const int sides = l.double_sided ? 2 : 1;
  const int tracks = std::min(l.max_tracks, disk.cylinders());
  constexpr std::size_t kSectorSize = 256;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(tracks * sides * l.sectors) * kSectorSize, 0);
  WeakBitRng rng;
  for (int t = 0; t < tracks; ++t) {
    for (int s = 0; s < sides; ++s) {
      const auto track = disk.track(t, s);
      if (!track) {
        continue;
      }
      const auto sectors = l.mfm ? mfm_format::decode_sectors(*track, rng) : fm_format::decode_sectors(*track, rng);
      for (const auto& sec : sectors) {
        if (!sec.has_data || sec.r >= l.sectors) {
          continue;
        }
        const std::size_t at =
            (static_cast<std::size_t>(t * sides + s) * static_cast<std::size_t>(l.sectors) + sec.r) * kSectorSize;
        std::copy_n(sec.data.begin(), std::min(kSectorSize, sec.data.size()), out.begin() + static_cast<std::ptrdiff_t>(at));
      }
    }
  }
  return out;
}

FluxDisk load_acorn_disc(const std::string& name, std::span<const std::uint8_t> d) {
  const auto ext = lower_extension(name);
  if (ext == ".fsd") {
    return load_fsd(d);
  }
  if (d.empty() || d.size() % 256 != 0) {
    throw DiskFormatError(name + ": not a whole number of 256-byte sectors");
  }
  if (ext == ".ssd" || ext == ".bbc") {
    constexpr std::size_t kOneSide = 80 * 10 * 256;
    if (d.size() > kOneSide) {
      return build(d, {10, false, true, 80, true});
    }
    return build(d, {10, false, false, 80});
  }
  if (ext == ".dsd") {
    return build(d, {10, false, true, 80});
  }
  if (ext == ".adl") {
    return build(d, {16, true, true, 80});
  }
  if (ext == ".ads" || ext == ".adm") {
    return build(d, {16, true, false, ext == ".ads" ? 40 : 80});
  }
  if (ext == ".adf") {
    // ADFS S (160K), M (320K) or L (640K, interleaved), as the size says
    if (d.size() > 327'680) {
      return build(d, {16, true, true, 80});
    }
    return build(d, {16, true, false, d.size() > 163'840 ? 80 : 40});
  }
  throw DiskFormatError(name + ": not an Acorn disc image");
}

} // namespace vitrine::devices
