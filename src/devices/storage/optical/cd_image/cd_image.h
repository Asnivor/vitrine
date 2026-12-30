// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// A CD as an image: its tracks, data and audio sectors and the Q subcode a drive reports, from a cue sheet with its
// BINARY or WAVE files, or a plain ISO. For the CD-based machines to come (the CD32, the CDTV; README.md).

#pragma once

#include "devices/storage/optical/cd_image/disc_file.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices::optical {

// Sectors are counted as logical block addresses: 0 is the first track's INDEX 01 (MSF 00:02:00).
inline constexpr std::int32_t kLeadInFrames = 150;
inline constexpr std::size_t kRawSectorBytes = 2352;
inline constexpr std::size_t kDataSectorBytes = 2048;

struct Msf {
  std::uint8_t minute = 0, second = 0, frame = 0;
  [[nodiscard]] static Msf from_frames(std::int32_t frames);
  [[nodiscard]] std::int32_t frames() const { return (minute * 60 + second) * 75 + frame; }
  friend bool operator==(const Msf&, const Msf&) = default;
};

enum class TrackKind : std::uint8_t { Audio, Mode1, Mode2 };

struct CdTrack {
  int number = 1;
  TrackKind kind = TrackKind::Mode1;
  std::int32_t pregap_start = 0; // INDEX 00 (or the PREGAP's first sector): the pause before the track
  std::int32_t start = 0;        // INDEX 01
  std::int32_t end = 0;          // one past its last sector
  int session = 1;
};

// The Q channel's position data (mode 1), as a drive reports it while reading or playing (ECMA-130 22.3.3).
struct QSubcode {
  std::uint8_t control = 0; // 4: a data track, 0: audio
  std::uint8_t track = 0;   // 1-99, or 0xAA in the lead-out
  std::uint8_t index = 0;   // 0 in a pregap
  Msf relative;             // from the track's INDEX 01 (counting down through the pregap)
  Msf absolute;             // from the disc's start (LBA + 150)
};

class CdImage {
public:
  // A file the cue sheet names, by its name as written there; nullopt if it can't be found.
  using FileSource = std::function<std::optional<std::vector<std::uint8_t>>(std::string_view name)>;

  // A cue sheet and its files. Throws std::runtime_error when the sheet can't be read or a file is missing.
  [[nodiscard]] static CdImage from_cue(std::string_view cue, const FileSource& files);
  // The same with files that are read as the disc turns, null for one that isn't there. BINARY and MOTOROLA only.
  using StreamSource = std::function<DiscFile::Ptr(std::string_view name)>;
  [[nodiscard]] static CdImage from_cue_streams(std::string_view cue, const StreamSource& files);
  // An ISO 9660 image: one Mode 1 data track of 2048-byte sectors.
  [[nodiscard]] static CdImage from_iso(std::vector<std::uint8_t> data);
  // A CHD (MAME's compressed format, through libchdr), its hunks decoded as they are read. Throws std::runtime_error
  // when it isn't a CD CHD.
  [[nodiscard]] static CdImage from_chd(std::vector<std::uint8_t> data);
  // For inspecting a few sectors without loading the entire disc.
  [[nodiscard]] static CdImage from_chd_stream(DiscFile::Ptr file);
  [[nodiscard]] static bool is_chd(std::span<const std::uint8_t> data);

  [[nodiscard]] const std::vector<CdTrack>& tracks() const { return tracks_; }
  [[nodiscard]] std::int32_t leadout() const { return leadout_; }
  // How many sessions the cue sheet's REM SESSION lines name; a sheet without them, an ISO and a CHD have one.
  [[nodiscard]] int sessions() const { return tracks_.empty() ? 1 : tracks_.back().session; }
  // Where the lead-out of a session begins: at the end of its last track.
  [[nodiscard]] std::int32_t session_leadout(int session) const;
  // The track holding a sector (its pregap included), or nullptr past the last.
  [[nodiscard]] const CdTrack* track_at(std::int32_t lba) const;

  // A data sector's 2048 user bytes (Mode 1, or Mode 2 form 1). False for an audio sector or one off the disc.
  bool read_data(std::int32_t lba, std::span<std::uint8_t, kDataSectorBytes> out) const;
  // The whole 2352-byte sector: an audio sector's 588 stereo samples (16-bit little-endian, left first), a data
  // sector with its sync, header, user data, EDC and ECC (rebuilt when the image keeps only the 2048 bytes). A pregap
  // or a sector off the disc reads as silence or zeros. The two seconds before the first track, from -150 on, are its
  // gap: a drive that comes down before sector 0 reads their headers. False off the disc.
  bool read_raw(std::int32_t lba, std::span<std::uint8_t, kRawSectorBytes> out) const;
  [[nodiscard]] QSubcode subcode_q(std::int32_t lba) const;
  // The ten Q bytes before the CRC. Preserve non-BCD positions from the
  // medium for drives which report the received bytes directly.
  using QBytes = std::array<std::uint8_t, 10>;
  [[nodiscard]] QBytes position_q(std::int32_t lba) const;
  // Whether those bytes agree with their CRC. LibCrypt's altered sectors don't, and a drive passes over them.
  [[nodiscard]] bool position_valid(std::int32_t lba) const;
  // What a drive over the sector reports: the last position with a good CRC, at the sector or before it.
  [[nodiscard]] QBytes reported_q(std::int32_t lba) const;
  // The altered Q data of a disc's few protected sectors, from an .sbi or an .lsd file.
  void load_subcode(std::span<const std::uint8_t> bytes, bool sbi);
  // Whether the image has subchannel data of its own: such a file's, or a CHD's.
  [[nodiscard]] bool has_subcode() const;

private:
  static CdImage from_sheet(std::string_view cue,
                            const std::function<DiscFile::Ptr(std::string_view name, std::string_view type)>& files);
  struct Chd; // a CHD and the hunk last decoded (cd_image.cpp)
  static CdImage open_chd(std::shared_ptr<Chd> chd);
  struct Source {
    DiscFile::Ptr file;
    std::shared_ptr<Chd> chd; // instead of `file`: the CHD and the frame of the stored first sector
    std::uint32_t chd_frame = 0;
    std::int32_t chd_frames = 0; // the frames it holds (a POSTGAP after them is silence)
    std::size_t offset = 0;      // of the track's first stored sector (its INDEX 00 when the file holds the pregap)
    std::int32_t first = 0;      // the LBA stored there
    std::size_t sector_size = 0; // 2048, 2336 or 2352
    bool swap = false;           // audio stored big-endian (a MOTOROLA file)
    enum class Subcode { None, Packed, Interleaved } subcode = Subcode::None;
  };

  std::vector<CdTrack> tracks_;
  struct AlteredPosition {
    QBytes q;
    bool valid = false;
  };
  std::map<std::int32_t, AlteredPosition> positions_;
  static bool good_crc(const QBytes& q, std::uint8_t high, std::uint8_t low);
  [[nodiscard]] std::optional<AlteredPosition> stored_q(std::int32_t lba) const; // from the CHD's subcode
  std::vector<Source> sources_; // one a track
  std::int32_t leadout_ = 0;
};

// The EDC and ECC of a Mode 1 sector whose sync, header and user data are in place (ECMA-130 Annex A and 14.3).
void encode_mode1_sector(std::span<std::uint8_t, kRawSectorBytes> sector);

// Puts a Mode 1 sector right by its ECC, as a decoder does in one pass: a wrong byte in each of the Q vectors and then
// of the P vectors, whichever are asked for. A sector whose EDC is right stays as it is. True if it is right in the
// end.
bool correct_mode1_sector(std::span<std::uint8_t, kRawSectorBytes> sector, bool q, bool p);

// Where a sector is between the disc's inner and outer edge, as a part of 1024: the root of the area inside it.
[[nodiscard]] int head_radius(std::int32_t lba);

} // namespace vitrine::devices::optical
