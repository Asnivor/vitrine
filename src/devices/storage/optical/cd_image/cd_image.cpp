// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/cd_image.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <libchdr/cdrom.h>
#include <libchdr/chd.h>
#include <limits>
#include <stdexcept>
#include <utility>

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

// The same vectors, to put one wrong byte in each right: the sum of all its bytes is what was added to it, and the sum
// weighted with the powers of alpha tells which it was.
void correct_block(std::uint8_t* data, std::size_t major_count, std::size_t minor_count, std::size_t major_mult,
                   std::size_t minor_inc, std::uint8_t* parity) {
  const std::size_t size = major_count * minor_count;
  const auto place = [&](std::size_t major, std::size_t minor) -> std::uint8_t& {
    if (minor >= minor_count) {
      return parity[major + (minor - minor_count) * major_count];
    }
    return data[((major >> 1) * major_mult + (major & 1) + minor * minor_inc) % size];
  };
  const std::size_t length = minor_count + 2;
  for (std::size_t major = 0; major < major_count; ++major) {
    std::uint8_t sum = 0;
    std::uint8_t weighted = 0;
    for (std::size_t minor = 0; minor < length; ++minor) {
      const std::uint8_t value = place(major, minor);
      sum ^= value;
      weighted = static_cast<std::uint8_t>(gf().forward[weighted] ^ value);
    }
    if (sum == 0) {
      continue;
    }
    std::uint8_t power = sum;
    for (std::size_t from_end = 0; from_end < length; ++from_end) {
      if (power == weighted) {
        place(major, length - 1 - from_end) ^= sum;
        break;
      }
      power = gf().forward[power];
    }
  }
}

// From where a session's lead-out begins to its successor's first INDEX 01, as the Multisession CD's standard has them:
// a lead-out of 90 seconds after the first session and of 30 after each later one, a lead-in of 60, and the first
// track's pause of two. An image of a disc leaves all of it out. The header of a raw data sector in a later session
// tells if a disc keeps to this; a disc of sound alone has none.
constexpr std::int32_t kFirstLeadOut = 90 * 75;
constexpr std::int32_t kLaterLeadOut = 30 * 75;
constexpr std::int32_t kLeadIn = 60 * 75;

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
  if (m > 999) {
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

bool correct_mode1_sector(std::span<std::uint8_t, kRawSectorBytes> sector, bool q, bool p) {
  const auto right = [&] {
    std::uint32_t kept = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      kept |= static_cast<std::uint32_t>(sector[0x810 + i]) << (8 * i);
    }
    return edc(std::span<const std::uint8_t>(sector.data(), 0x810)) == kept;
  };
  if (right()) {
    return true;
  }
  if (q) {
    correct_block(sector.data() + 12, 52, 43, 86, 88, sector.data() + 0x8C8);
  }
  if (p) {
    correct_block(sector.data() + 12, 86, 24, 2, 86, sector.data() + 0x81C);
  }
  return right();
}

int head_radius(std::int32_t lba) {
  // (r / 34 mm)^2 = (24^2 + part * (58^2 - 24^2)) / 34^2, in units of 1/1024 squared
  constexpr std::int64_t kSectors = 344'250;
  constexpr std::int64_t kLeadIn = 7500;
  constexpr std::int64_t kInner = std::int64_t{24} * 24 * 1024 * 1024 / (34 * 34);
  constexpr std::int64_t kRing = std::int64_t{58 * 58 - 24 * 24} * 1024 * 1024 / (34 * 34);
  const std::int64_t square = kInner + (lba + kLeadIn) * kRing / kSectors;
  std::int64_t root = 0;
  for (std::int64_t bit = 2048; bit != 0; bit /= 2) {
    if ((root + bit) * (root + bit) <= square) {
      root += bit;
    }
  }
  return static_cast<int>(root);
}

// ---- CHD ----

struct CdImage::Chd {
  std::vector<std::uint8_t> data;
  DiscFile::Ptr stream;
  std::size_t position = 0;
  chd_file* file = nullptr;
  std::uint32_t frames_per_hunk = 0;
  std::vector<std::uint8_t> hunk;
  std::int64_t cached = -1;

  ~Chd() {
    if (file != nullptr) {
      chd_close(file);
    }
  }

  // A frame's 2352 bytes (its subcode after them), decoding its hunk if it isn't the last one read.
  const std::uint8_t* frame(std::uint32_t index) {
    const std::uint32_t hunk_index = index / frames_per_hunk;
    if (cached != hunk_index) {
      if (chd_read(file, hunk_index, hunk.data()) != CHDERR_NONE) {
        cached = -1;
        return nullptr;
      }
      cached = hunk_index;
    }
    return hunk.data() + static_cast<std::size_t>(index % frames_per_hunk) * CD_FRAME_SIZE;
  }

  static std::uint64_t size(void* self) {
    const auto& chd = *static_cast<Chd*>(self);
    return chd.stream ? chd.stream->size() : chd.data.size();
  }
  static std::size_t read(void* buffer, std::size_t size, std::size_t count, void* self) {
    auto& chd = *static_cast<Chd*>(self);
    const std::size_t want = size * count;
    const auto length = static_cast<std::size_t>(Chd::size(self));
    if (chd.position >= length || size == 0 || want / size != count) {
      return 0;
    }
    const std::size_t n = std::min(want, length - chd.position);
    if (chd.stream) {
      if (!chd.stream->read(chd.position, {static_cast<std::uint8_t*>(buffer), n})) {
        return 0;
      }
    } else {
      std::memcpy(buffer, chd.data.data() + chd.position, n);
    }
    chd.position += n;
    return size == 0 ? 0 : n / size;
  }
  static int close(void*) { return 0; }
  static int seek(void* self, std::int64_t offset, int whence) {
    auto& chd = *static_cast<Chd*>(self);
    const std::int64_t base = whence == SEEK_SET   ? 0
                              : whence == SEEK_CUR ? static_cast<std::int64_t>(chd.position)
                                                   : static_cast<std::int64_t>(Chd::size(self));
    const std::int64_t at = base + offset;
    if (at < 0) {
      return -1;
    }
    chd.position = static_cast<std::size_t>(at);
    return 0;
  }
};

bool CdImage::is_chd(std::span<const std::uint8_t> data) {
  return data.size() >= 8 && std::memcmp(data.data(), "MComprHD", 8) == 0;
}

// MAME's CD layout in a CHD: each track's frames (2352 bytes of sector, then 96 of subcode) one after another, each
// track padded to a whole number of four frames; a track's metadata gives its type, its frames, and its pregap, which
// is in the frames when its type starts with V (otherwise it is silence the image doesn't hold). Audio is big-endian.
CdImage CdImage::from_chd(std::vector<std::uint8_t> data) {
  auto chd = std::make_shared<Chd>();
  chd->data = std::move(data);
  return open_chd(std::move(chd));
}

CdImage CdImage::from_chd_stream(DiscFile::Ptr file) {
  auto chd = std::make_shared<Chd>();
  chd->stream = std::move(file);
  return open_chd(std::move(chd));
}

CdImage CdImage::open_chd(std::shared_ptr<Chd> chd) {
  static const core_file_callbacks kCallbacks{&Chd::size, &Chd::read, &Chd::close, &Chd::seek};
  if (chd_open_core_file_callbacks(&kCallbacks, chd.get(), CHD_OPEN_READ, nullptr, &chd->file) != CHDERR_NONE) {
    chd->file = nullptr;
    throw std::runtime_error("The CHD could not be opened");
  }
  const chd_header* header = chd_get_header(chd->file);
  if (header == nullptr || header->hunkbytes == 0 || header->hunkbytes % CD_FRAME_SIZE != 0) {
    throw std::runtime_error("The CHD is not a CD image");
  }
  constexpr std::uint32_t kLargestHunk = 64u << 20;
  if (header->hunkbytes > kLargestHunk) {
    throw std::runtime_error("The CHD has an unreasonable hunk size");
  }
  chd->frames_per_hunk = header->hunkbytes / CD_FRAME_SIZE;
  chd->hunk.resize(header->hunkbytes);

  CdImage image;
  std::int32_t lba = 0;
  std::uint32_t chd_frame = 0;
  for (std::uint32_t index = 0;; ++index) {
    char meta[256] = {};
    std::uint32_t length = 0;
    int number = 0, frames = 0, pregap = 0, postgap = 0;
    char type[32] = {}, subtype[32] = {}, pgtype[32] = {}, pgsub[32] = {};
    if (chd_get_metadata(chd->file, CDROM_TRACK_METADATA2_TAG, index, meta, sizeof(meta) - 1, &length, nullptr,
                         nullptr) == CHDERR_NONE) {
      if (std::sscanf(meta, CDROM_TRACK_METADATA2_FORMAT, &number, type, subtype, &frames, &pregap, pgtype, pgsub,
                      &postgap) < 4) {
        throw std::runtime_error("The CHD's track list can't be read");
      }
    } else if (chd_get_metadata(chd->file, CDROM_TRACK_METADATA_TAG, index, meta, sizeof(meta) - 1, &length, nullptr,
                                nullptr) == CHDERR_NONE) {
      if (std::sscanf(meta, CDROM_TRACK_METADATA_FORMAT, &number, type, subtype, &frames) < 4) {
        throw std::runtime_error("The CHD's track list can't be read");
      }
    } else {
      break;
    }
    constexpr int kLargestTrackFrames = 5'000'000;
    if (frames < 0 || frames > kLargestTrackFrames || pregap < 0 || pregap > kLargestTrackFrames || postgap < 0 ||
        postgap > kLargestTrackFrames) {
      throw std::runtime_error("The CHD has unreasonable track lengths");
    }
    const std::string kind(type);
    TrackKind track_kind = TrackKind::Mode1;
    std::size_t sector_size = kRawSectorBytes;
    if (kind == "AUDIO") {
      track_kind = TrackKind::Audio;
    } else if (kind == "MODE1" || kind == "MODE2_FORM1") {
      sector_size = kDataSectorBytes;
    } else if (kind == "MODE1_RAW") {
      sector_size = kRawSectorBytes;
    } else if (kind == "MODE2") {
      track_kind = TrackKind::Mode2;
      sector_size = 2336;
    } else if (kind == "MODE2_RAW" || kind == "MODE2_FORM_MIX") {
      track_kind = TrackKind::Mode2;
    } else {
      throw std::runtime_error("The CHD's track type is not supported: " + kind);
    }
    const bool pregap_stored = pgtype[0] == 'V';
    if (index == 0 && !pregap_stored) {
      lba = -pregap; // the first track's unstored pause is the disc's lead-in, before LBA 0
    }
    CdTrack track;
    track.number = number;
    track.kind = track_kind;
    track.pregap_start = lba;
    track.start = lba + pregap;
    track.end = lba + (pregap_stored ? frames : pregap + frames) + postgap;
    image.tracks_.push_back(track);
    Source source;
    source.chd = chd;
    source.chd_frame = chd_frame;
    source.chd_frames = frames;
    if (std::string_view(subtype) == "RW_RAW") {
      source.subcode = Source::Subcode::Interleaved;
    } else if (std::string_view(subtype) == "RW") {
      source.subcode = Source::Subcode::Packed;
    }
    source.first = pregap_stored ? lba : lba + pregap;
    source.sector_size = sector_size;
    source.swap = track_kind == TrackKind::Audio; // a CHD keeps CD audio big-endian
    image.sources_.push_back(source);
    lba = track.end;
    chd_frame += static_cast<std::uint32_t>((frames + 3) / 4 * 4);
  }
  if (image.tracks_.empty()) {
    throw std::runtime_error("The CHD has no CD tracks");
  }
  image.leadout_ = lba;
  return image;
}

CdImage CdImage::from_iso(std::vector<std::uint8_t> data) {
  CdImage image;
  const auto sectors = static_cast<std::int32_t>(data.size() / kDataSectorBytes);
  image.tracks_.push_back({1, TrackKind::Mode1, 0, 0, sectors});
  Source source;
  source.file = DiscFile::of(std::move(data));
  source.sector_size = kDataSectorBytes;
  image.sources_.push_back(source);
  image.leadout_ = sectors;
  return image;
}

CdImage CdImage::from_cue(std::string_view cue, const FileSource& files) {
  return from_sheet(cue, [&files](std::string_view name, std::string_view type) -> DiscFile::Ptr {
    std::optional<std::vector<std::uint8_t>> bytes = files(name);
    if (!bytes) {
      return nullptr;
    }
    return DiscFile::of(type == "WAVE" ? wave_data(*bytes) : std::move(*bytes));
  });
}

CdImage CdImage::from_cue_streams(std::string_view cue, const StreamSource& files) {
  return from_sheet(cue, [&files](std::string_view name, std::string_view type) {
    if (type == "WAVE") {
      throw std::runtime_error("The cue sheet's file type is not supported here: WAVE");
    }
    return files(name);
  });
}

CdImage CdImage::from_sheet(std::string_view cue,
                            const std::function<DiscFile::Ptr(std::string_view name, std::string_view type)>& files) {
  struct Pending {
    int number = 0;
    TrackKind kind = TrackKind::Audio;
    std::size_t sector_size = kRawSectorBytes;
    std::int32_t pregap = 0;  // PREGAP: not in the file
    std::int32_t index0 = -1; // in the file's frames
    std::int32_t index1 = -1;
    std::int32_t postgap = 0;
    std::int32_t lead_out = -1; // of the session before, in the file's frames, if the sheet says it
    int session = 1;
  };
  struct File {
    DiscFile::Ptr data;
    bool swap = false;
    std::vector<Pending> tracks;
  };
  std::vector<File> sheet;
  int session = 1;
  std::int32_t lead_out = -1;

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
      const std::string type = upper(w[2]);
      if (type != "WAVE" && type != "BINARY" && type != "MOTOROLA") {
        throw std::runtime_error("The cue sheet's file type is not supported: " + w[2]);
      }
      DiscFile::Ptr file = files(w[1], type);
      if (!file) {
        throw std::runtime_error("The cue sheet's file is missing: " + w[1]);
      }
      sheet.push_back({std::move(file), type == "MOTOROLA", {}});
      lead_out = -1;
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
      track.session = session;
      track.lead_out = std::exchange(lead_out, -1);
      sheet.back().tracks.push_back(track);
    } else if (command == "REM" && w.size() >= 3 && upper(w[1]) == "SESSION") {
      session = std::clamp(std::atoi(w[2].c_str()), session, session + 1);
    } else if (command == "REM" && w.size() >= 3 && upper(w[1]) == "LEAD-OUT") {
      lead_out = parse_msf(w[2]);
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
  int current_session = first.session;
  for (const File& file : sheet) {
    const std::int32_t base = cursor;
    std::int32_t inserted = 0; // PREGAPs so far in this file (not in it)
    std::size_t bytes_at = 0;  // the byte offset of the previous track's first stored frame
    std::int32_t frame_at = 0; // and that frame
    std::size_t size_at = 0;   // and its sector size
    for (std::size_t i = 0; i < file.tracks.size(); ++i) {
      Pending p = file.tracks[i];
      if (p.index1 < 0) {
        throw std::runtime_error("A track in the cue sheet has no INDEX 01");
      }
      const bool new_session = p.session != current_session;
      const std::int32_t between = (current_session == 1 ? kFirstLeadOut : kLaterLeadOut) + kLeadIn;
      // Some images hold what is between the sessions too, and their sheets say where the lead-out begins.
      const bool holds_all = new_session && i > 0 && p.lead_out >= frame_at && p.index1 - p.lead_out >= between;
      if (holds_all && p.index0 < 0) {
        p.index0 = p.index1 - kLeadInFrames;
      }
      const std::int32_t first_stored = p.index0 >= 0 ? p.index0 : p.index1;
      if (i > 0) {
        if (first_stored < frame_at) {
          throw std::runtime_error("The cue sheet tracks go backwards");
        }
        const std::int32_t advance = first_stored - frame_at;
        if (static_cast<std::uint64_t>(advance) > (std::numeric_limits<std::size_t>::max() - bytes_at) / size_at) {
          throw std::runtime_error("The cue sheet is too large");
        }
        bytes_at += static_cast<std::size_t>(advance) * size_at;
      } else {
        bytes_at = static_cast<std::size_t>(first_stored) * p.sector_size;
      }
      frame_at = first_stored;
      size_at = p.sector_size;
      if (holds_all) {
        image.tracks_.back().end = base + inserted + p.lead_out;
      } else if (new_session) {
        image.tracks_.back().end = i > 0 ? base + inserted + first_stored : base;
        inserted += between;
        if (p.index0 < 0 && p.pregap == 0) {
          p.pregap = kLeadInFrames; // the sheet says nothing of the pause, which has to be there
        }
      }
      current_session = p.session;
      inserted += p.pregap;
      CdTrack track;
      track.session = p.session;
      track.number = p.number;
      track.kind = p.kind;
      track.start = base + inserted + p.index1;
      track.pregap_start = base + inserted + first_stored - p.pregap;
      image.tracks_.push_back(track);
      Source source;
      source.file = file.data;
      source.offset = bytes_at;
      source.first = base + inserted + first_stored;
      source.sector_size = p.sector_size;
      source.swap = file.swap;
      image.sources_.push_back(source);
    }
    // The file's last track runs to its end.
    const std::uint64_t left = file.data->size() > bytes_at ? file.data->size() - bytes_at : 0;
    const std::int32_t file_end = base + inserted + frame_at + static_cast<std::int32_t>(left / size_at);
    cursor = file_end + file.tracks.back().postgap;
  }
  for (std::size_t i = 0; i + 1 < image.tracks_.size(); ++i) {
    if (image.tracks_[i].session == image.tracks_[i + 1].session) {
      image.tracks_[i].end = image.tracks_[i + 1].pregap_start;
    }
  }
  image.tracks_.back().end = cursor;
  image.leadout_ = cursor;
  return image;
}

std::int32_t CdImage::session_leadout(int session) const {
  std::int32_t end = leadout_;
  for (const CdTrack& track : tracks_) {
    if (track.session == session) {
      end = track.end;
    }
  }
  return end;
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
  if (lba < -kLeadInFrames || lba >= leadout_ || tracks_.empty()) {
    return false;
  }
  const CdTrack* track = lba < 0 ? &tracks_.front() : track_at(lba); // the first two seconds are the first track's gap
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
  // the stored bytes: from the file, or from the CHD's frame
  std::array<std::uint8_t, kRawSectorBytes> stored{};
  const std::uint8_t* bytes = nullptr;
  std::size_t available = 0;
  if (source.chd) {
    bytes = lba - source.first < source.chd_frames
                ? source.chd->frame(source.chd_frame + static_cast<std::uint32_t>(lba - source.first))
                : nullptr;
    available = bytes != nullptr ? source.sector_size : 0;
  } else {
    const std::uint64_t offset =
        source.offset + static_cast<std::uint64_t>(lba - source.first) * std::uint64_t{source.sector_size};
    static_cast<void>(source.file->read(offset, std::span(stored).first(source.sector_size)));
    available = source.sector_size; // past the file's end there is nothing but zeros
    bytes = stored.data();
  }
  if (source.sector_size == kRawSectorBytes) {
    std::copy_n(bytes, available, out.begin());
    if (source.swap && track->kind == TrackKind::Audio) {
      for (std::size_t i = 0; i + 1 < kRawSectorBytes; i += 2) {
        std::swap(out[i], out[i + 1]);
      }
    }
    return true;
  }
  if (source.sector_size == kDataSectorBytes) {
    write_sync_and_header(out, lba, 1);
    std::copy_n(bytes, available, out.begin() + 16);
    encode_mode1_sector(out);
    return true;
  }
  // Mode 2 stored as 2336 bytes: everything after the header
  write_sync_and_header(out, lba, 2);
  std::copy_n(bytes, available, out.begin() + 16);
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

// ECMA-130 22.3.6: x^16 + x^12 + x^5 + 1 from zero, written inverted.
bool CdImage::good_crc(const QBytes& q, std::uint8_t high, std::uint8_t low) {
  constexpr unsigned kPolynomial = 0x1021;
  unsigned crc = 0;
  for (const auto byte : q) {
    crc ^= static_cast<unsigned>(byte) << 8;
    for (int bit = 0; bit < 8; ++bit) {
      crc = ((crc << 1) ^ ((crc & 0x8000) != 0 ? kPolynomial : 0)) & 0xFFFF;
    }
  }
  return ((static_cast<unsigned>(high) << 8) | low) == (crc ^ 0xFFFF);
}

std::optional<CdImage::AlteredPosition> CdImage::stored_q(std::int32_t lba) const {
  const auto* track = track_at(lba);
  if (track == nullptr) {
    return std::nullopt;
  }
  const auto& source = sources_[static_cast<std::size_t>(track - tracks_.data())];
  if (source.subcode == Source::Subcode::None || lba < source.first || lba - source.first >= source.chd_frames) {
    return std::nullopt;
  }
  const auto* frame = source.chd->frame(source.chd_frame + static_cast<unsigned>(lba - source.first));
  if (frame == nullptr) {
    return std::nullopt;
  }
  const auto* symbols = frame + kRawSectorBytes;
  std::array<std::uint8_t, 12> received{}; // with the CRC
  if (source.subcode == Source::Subcode::Packed) {
    std::copy_n(symbols + received.size(), received.size(), received.begin());
  } else {
    for (unsigned bit = 0; bit < received.size() * 8; ++bit) {
      received[bit / 8] |= static_cast<std::uint8_t>(((symbols[bit] >> 6) & 1) << (7 - bit % 8));
    }
  }
  if ((received[0] & 15) != 1) {
    return std::nullopt;
  }
  AlteredPosition position;
  std::copy_n(received.begin(), position.q.size(), position.q.begin());
  const bool no_crc = received[10] == 0 && received[11] == 0; // an image made without it
  position.valid = no_crc || good_crc(position.q, received[10], received[11]);
  return position;
}

bool CdImage::position_valid(std::int32_t lba) const {
  if (const auto altered = positions_.find(lba); altered != positions_.end()) {
    return altered->second.valid;
  }
  const auto stored = stored_q(lba);
  return !stored || stored->valid;
}

CdImage::QBytes CdImage::reported_q(std::int32_t lba) const {
  constexpr int kFurthestBack = 75;
  for (int back = 0; back < kFurthestBack; ++back) {
    if (position_valid(lba - back)) {
      return position_q(lba - back);
    }
  }
  return position_q(lba);
}

CdImage::QBytes CdImage::position_q(std::int32_t lba) const {
  if (const auto altered = positions_.find(lba); altered != positions_.end()) {
    return altered->second.q;
  }
  if (const auto stored = stored_q(lba)) {
    return stored->q;
  }
  const auto q = subcode_q(lba);
  return {static_cast<std::uint8_t>((q.control << 4) | 1), q.track == 0xaa ? q.track : bcd(q.track),
          bcd(q.index), bcd(q.relative.minute), bcd(q.relative.second), bcd(q.relative.frame), 0,
          bcd(q.absolute.minute), bcd(q.absolute.second), bcd(q.absolute.frame)};
}

bool CdImage::has_subcode() const {
  return !positions_.empty() ||
         std::ranges::any_of(sources_, [](const Source& s) { return s.subcode != Source::Subcode::None; });
}

void CdImage::load_subcode(std::span<const std::uint8_t> bytes, bool sbi) {
  constexpr std::array<std::uint8_t, 4> kHeader{'S', 'B', 'I', 0};
  if (sbi) {
    if (bytes.size() < kHeader.size() || !std::ranges::equal(bytes.first(4), kHeader)) {
      throw std::runtime_error("Invalid SBI header");
    }
    bytes = bytes.subspan(4);
  }
  const auto decimal = [](unsigned value, unsigned limit) {
    const unsigned n = (value >> 4) * 10 + (value & 15);
    if ((value & 15) > 9 || n >= limit) {
      throw std::runtime_error("Invalid subcode sector address");
    }
    return static_cast<int>(n);
  };
  std::map<std::int32_t, AlteredPosition> records;
  while (!bytes.empty()) {
    if (bytes.size() < 4) {
      throw std::runtime_error("Truncated subcode address");
    }
    const int lba = (decimal(bytes[0], 100) * 60 + decimal(bytes[1], 60)) * 75 +
                    decimal(bytes[2], 75) - kLeadInFrames;
    const unsigned type = sbi ? bytes[3] : 1;
    const unsigned size = !sbi ? 15 : type == 1 ? 14 : 7;
    if (type < 1 || type > 3 || bytes.size() < size || lba < -kLeadInFrames || lba >= leadout_) {
      throw std::runtime_error("Invalid subcode record");
    }
    auto [it, inserted] = records.try_emplace(lba);
    if (inserted && type != 1) {
      it->second.q = position_q(lba);
    }
    // An .lsd has the whole packet with its CRC. An .sbi leaves the CRC out, since it lists only sectors where it is wrong.
    const unsigned start = type == 1 ? 0 : type == 2 ? 3 : 7;
    std::copy_n(bytes.data() + (sbi ? 4 : 3), type == 1 ? 10 : 3, it->second.q.begin() + start);
    it->second.valid = !sbi && good_crc(it->second.q, bytes[13], bytes[14]);
    bytes = bytes.subspan(size);
  }
  positions_ = std::move(records);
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
  const CdTrack* track = lba < 0 ? &tracks_.front() : track_at(lba);
  if (track == nullptr) { // between two sessions: the lead-out of the one before
    const auto after = std::ranges::find_if(tracks_, [lba](const CdTrack& t) { return lba < t.pregap_start; });
    const std::int32_t end = after == tracks_.begin() ? 0 : std::prev(after)->end;
    q.track = 0xAA;
    q.index = 1;
    q.relative = Msf::from_frames(lba - end);
    q.control = after != tracks_.begin() && std::prev(after)->kind != TrackKind::Audio ? 4 : 0;
    return q;
  }
  q.control = track->kind == TrackKind::Audio ? 0 : 4;
  q.track = static_cast<std::uint8_t>(track->number);
  q.index = lba < track->start ? 0 : 1;
  q.relative = Msf::from_frames(lba < track->start ? track->start - lba : lba - track->start);
  return q;
}

} // namespace vitrine::devices::optical
