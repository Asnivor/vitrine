// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/cd_image/cd_image.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

using namespace vitrine::devices::optical;

namespace {

std::uint8_t times_alpha(std::uint8_t x) { return static_cast<std::uint8_t>((x << 1) ^ ((x & 0x80) != 0 ? 0x1D : 0)); }

// The two syndromes of a Reed-Solomon codeword with two parity bytes: zero for a valid one.
bool valid_codeword(const std::vector<std::uint8_t>& word) {
  std::uint8_t sum = 0;
  std::uint8_t horner = 0;
  for (const std::uint8_t byte : word) {
    sum ^= byte;
    horner = static_cast<std::uint8_t>(times_alpha(horner) ^ byte);
  }
  return sum == 0 && horner == 0;
}

std::array<std::uint8_t, kRawSectorBytes> mode1_sector(std::int32_t lba, std::uint8_t seed) {
  std::vector<std::uint8_t> iso(kDataSectorBytes * static_cast<std::size_t>(lba + 1));
  for (std::size_t i = 0; i < iso.size(); ++i) {
    iso[i] = static_cast<std::uint8_t>(i * 7 + seed);
  }
  const CdImage image = CdImage::from_iso(std::move(iso));
  std::array<std::uint8_t, kRawSectorBytes> raw{};
  REQUIRE(image.read_raw(lba, raw));
  return raw;
}

std::vector<std::uint8_t> wav(std::size_t sample_frames, std::uint8_t fill) {
  std::vector<std::uint8_t> file = {'R',  'I',  'F', 'F', 0,    0,    0, 0, 'W', 'A', 'V', 'E',
                                    'f',  'm',  't', ' ', 16,   0,    0, 0, 1,   0,   2,   0,
                                    0x44, 0xAC, 0,   0,   0x10, 0xB1, 2, 0, 4,   0,   16,  0};
  const auto bytes = static_cast<std::uint32_t>(sample_frames * 4);
  file.insert(file.end(), {'d', 'a', 't', 'a', static_cast<std::uint8_t>(bytes), static_cast<std::uint8_t>(bytes >> 8),
                           static_cast<std::uint8_t>(bytes >> 16), static_cast<std::uint8_t>(bytes >> 24)});
  file.insert(file.end(), bytes, fill);
  return file;
}

} // namespace

TEST_CASE("CD image: a Mode 1 sector rebuilt from 2048 bytes has its sync, header, EDC and ECC", "[optical]") {
  const auto raw = mode1_sector(300, 3);
  CHECK(raw[0] == 0x00);
  CHECK(raw[1] == 0xFF);
  CHECK(raw[11] == 0x00);
  CHECK(raw[12] == 0x00); // 00:06:00 is LBA 300 + 150
  CHECK(raw[13] == 0x06);
  CHECK(raw[14] == 0x00);
  CHECK(raw[15] == 0x01);
  // The EDC: the CRC over the sector's first 0x810 bytes and the EDC itself (least significant byte first) leaves
  // nothing over.
  std::uint32_t crc = 0;
  for (std::size_t i = 0; i < 0x814; ++i) {
    crc ^= raw[i];
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xD8018001u : 0u);
    }
  }
  CHECK(crc == 0);
  // The P codewords: 86 columns of 24 bytes from the header on, with their two parity bytes.
  const std::uint8_t* from = raw.data() + 12;
  bool p_ok = true;
  for (std::size_t major = 0; major < 86; ++major) {
    std::vector<std::uint8_t> word;
    std::size_t index = (major >> 1) * 2 + (major & 1);
    for (int minor = 0; minor < 24; ++minor) {
      word.push_back(from[index]);
      index = (index + 86) % (86 * 24);
    }
    word.push_back(raw[0x81C + major]);
    word.push_back(raw[0x81C + major + 86]);
    p_ok = p_ok && valid_codeword(word);
  }
  CHECK(p_ok);
  // The Q codewords: 52 diagonals of 43 bytes over the header, data and P parity.
  bool q_ok = true;
  for (std::size_t major = 0; major < 52; ++major) {
    std::vector<std::uint8_t> word;
    std::size_t index = (major >> 1) * 86 + (major & 1);
    for (int minor = 0; minor < 43; ++minor) {
      word.push_back(from[index]);
      index = (index + 88) % (52 * 43);
    }
    word.push_back(raw[0x8C8 + major]);
    word.push_back(raw[0x8C8 + major + 52]);
    q_ok = q_ok && valid_codeword(word);
  }
  CHECK(q_ok);
}

TEST_CASE("CD image: wrong bytes in a Mode 1 sector are put right by its ECC", "[optical]") {
  const auto good = mode1_sector(300, 3);
  // in the data, the header, the EDC, both kinds of parity
  for (const std::size_t place : {std::size_t{16}, std::size_t{64}, std::size_t{2063}, std::size_t{13},
                                  std::size_t{0x811}, std::size_t{0x830}, std::size_t{0x8A0}, std::size_t{0x8E0}}) {
    INFO(place);
    auto bad = good;
    bad[place] ^= 0x5A;
    if (place < 0x814) { // the check doesn't see the parity
      CHECK_FALSE(correct_mode1_sector(bad, false, false));
      CHECK(correct_mode1_sector(bad, true, false));
      CHECK(bad == good);
      bad[place] ^= 0x21;
      CHECK(correct_mode1_sector(bad, false, true));
      CHECK(bad == good);
    } else {
      CHECK(correct_mode1_sector(bad, true, true));
    }
  }
  // A scratch: thirty bytes in a row are in thirty vectors of each kind.
  auto scratched = good;
  for (std::size_t at = 500; at < 530; ++at) {
    scratched[at] ^= 0xFF;
  }
  CHECK(correct_mode1_sector(scratched, true, true));
  CHECK(scratched == good);
}

TEST_CASE("CD image: a cue sheet's tracks, pregaps, audio and Q subcode", "[optical]") {
  std::vector<std::uint8_t> data(kRawSectorBytes * 100);
  for (std::int32_t lba = 0; lba < 100; ++lba) {
    std::array<std::uint8_t, kRawSectorBytes> sector{};
    std::array<std::uint8_t, kDataSectorBytes> user{};
    user.fill(static_cast<std::uint8_t>(lba));
    std::memcpy(sector.data() + 16, user.data(), user.size());
    std::memcpy(data.data() + static_cast<std::size_t>(lba) * kRawSectorBytes, sector.data(), sector.size());
  }
  const std::map<std::string, std::vector<std::uint8_t>> files{
      {"game (Track 1).bin", data},
      {"game (Track 2).wav", wav(588 * 50, 0x5A)},
      {"game (Track 3).bin", std::vector<std::uint8_t>(kRawSectorBytes * 20, 0x11)},
  };
  const std::string cue = "FILE \"game (Track 1).bin\" BINARY\r\n"
                          "  TRACK 01 MODE1/2352\r\n"
                          "    INDEX 01 00:00:00\r\n"
                          "FILE \"game (Track 2).wav\" WAVE\r\n"
                          "  TRACK 02 AUDIO\r\n"
                          "    PREGAP 00:02:00\r\n"
                          "    INDEX 01 00:00:00\r\n"
                          "FILE \"game (Track 3).bin\" BINARY\r\n"
                          "  TRACK 03 AUDIO\r\n"
                          "    INDEX 00 00:00:00\r\n"
                          "    INDEX 01 00:00:10\r\n";
  const CdImage image = CdImage::from_cue(cue, [&](std::string_view name) -> std::optional<std::vector<std::uint8_t>> {
    const auto it = files.find(std::string(name));
    return it == files.end() ? std::nullopt : std::optional(it->second);
  });
  REQUIRE(image.tracks().size() == 3);
  const auto& t = image.tracks();
  CHECK(t[0].start == 0);
  CHECK(t[0].end == 100);
  CHECK(t[1].pregap_start == 100); // the two-second PREGAP isn't in the file
  CHECK(t[1].start == 250);
  CHECK(t[1].end == 300);
  CHECK(t[2].pregap_start == 300); // INDEX 00 is
  CHECK(t[2].start == 310);
  CHECK(image.leadout() == 320);

  std::array<std::uint8_t, kDataSectorBytes> user{};
  REQUIRE(image.read_data(42, user));
  CHECK(user[0] == 42);
  CHECK_FALSE(image.read_data(260, user)); // audio
  std::array<std::uint8_t, kRawSectorBytes> raw{};
  REQUIRE(image.read_raw(260, raw));
  CHECK(raw[0] == 0x5A);
  REQUIRE(image.read_raw(120, raw)); // the PREGAP: silence
  CHECK(raw[0] == 0);
  CHECK_FALSE(image.read_raw(320, raw));

  const QSubcode in_data = image.subcode_q(42);
  CHECK(in_data.control == 4);
  CHECK(in_data.track == 1);
  CHECK(in_data.absolute == Msf{0, 2, 42});
  const QSubcode pregap = image.subcode_q(240);
  CHECK(pregap.track == 2);
  CHECK(pregap.index == 0);
  CHECK(pregap.relative.frames() == 10);       // counting down to INDEX 01
  const QSubcode before = image.subcode_q(-1); // the first track's own gap
  CHECK(before.track == 1);
  CHECK(before.index == 0);
  CHECK(before.absolute == Msf{0, 1, 74});
  REQUIRE(image.read_raw(-1, raw));
  CHECK(raw[1] == 0xFF); // its first track is data: the sync, and a header
  CHECK(raw[13] == 0x01);
  CHECK(raw[14] == 0x74);
  CHECK_FALSE(image.read_raw(-151, raw));
  const QSubcode lead_out = image.subcode_q(325);
  CHECK(lead_out.track == 0xAA);

  CHECK_THROWS(CdImage::from_cue("FILE \"missing.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n",
                                 [](std::string_view) -> std::optional<std::vector<std::uint8_t>> { return {}; }));
}

TEST_CASE("CD image: a Redump CD32 disc's sectors are rebuilt byte for byte from their user data (local)",
          "[optical]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/amiga/cd32";
  const auto cue_path = dir / "International Karate + (Europe).cue";
  if (!std::filesystem::exists(cue_path)) {
    SKIP("Missing the local CD32 disc");
  }
  const auto read = [](const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
  };
  const auto cue_bytes = read(cue_path);
  const CdImage image = CdImage::from_cue(
      std::string(cue_bytes.begin(), cue_bytes.end()),
      [&](std::string_view name) -> std::optional<std::vector<std::uint8_t>> { return read(dir / std::string(name)); });
  REQUIRE(!image.tracks().empty());
  REQUIRE(image.tracks().front().kind == TrackKind::Mode1);
  int mismatched = 0;
  for (std::int32_t lba = 0; lba < image.tracks().front().end; ++lba) {
    std::array<std::uint8_t, kRawSectorBytes> raw{};
    REQUIRE(image.read_raw(lba, raw));
    std::array<std::uint8_t, kRawSectorBytes> rebuilt = raw;
    std::fill(rebuilt.begin() + 0x810, rebuilt.end(), std::uint8_t{0});
    encode_mode1_sector(rebuilt);
    mismatched += rebuilt == raw ? 0 : 1;
  }
  CHECK(mismatched == 0);
  // Its file system: ISO 9660, the primary volume descriptor at sector 16.
  std::array<std::uint8_t, kDataSectorBytes> user{};
  REQUIRE(image.read_data(16, user));
  CHECK(user[0] == 1);
  CHECK(std::string(user.begin() + 1, user.begin() + 6) == "CD001");
}

TEST_CASE("CD image: a CHD reads every sector as its cue sheet and BIN files do (local)", "[optical]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/amiga/cd32";
  const auto read = [](const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
  };
  struct Disc {
    std::filesystem::path chd, cue_dir, cue;
  };
  const std::vector<Disc> discs{
      {dir / "International Karate + (Europe).chd", dir, dir / "International Karate + (Europe).cue"},
      {dir / "Pinball Fantasies (Europe).chd", dir / "Pinball Fantasies (Europe)",
       dir / "Pinball Fantasies (Europe)/Pinball Fantasies (Europe).cue"},
  };
  int checked = 0;
  for (const auto& disc : discs) {
    if (!std::filesystem::exists(disc.chd) || !std::filesystem::exists(disc.cue)) {
      continue;
    }
    INFO(disc.chd.filename().string());
    auto chd_bytes = read(disc.chd);
    REQUIRE(CdImage::is_chd(chd_bytes));
    const CdImage chd = CdImage::from_chd(std::move(chd_bytes));
    const auto cue_bytes = read(disc.cue);
    const CdImage cue = CdImage::from_cue(std::string(cue_bytes.begin(), cue_bytes.end()),
                                          [&](std::string_view name) -> std::optional<std::vector<std::uint8_t>> {
                                            return read(disc.cue_dir / std::string(name));
                                          });
    REQUIRE(chd.tracks().size() == cue.tracks().size());
    for (std::size_t t = 0; t < chd.tracks().size(); ++t) {
      CHECK(chd.tracks()[t].start == cue.tracks()[t].start);
      CHECK(chd.tracks()[t].kind == cue.tracks()[t].kind);
    }
    CHECK(chd.leadout() == cue.leadout());
    int mismatched = 0;
    for (std::int32_t lba = 0; lba < cue.leadout(); ++lba) {
      std::array<std::uint8_t, kRawSectorBytes> a{};
      std::array<std::uint8_t, kRawSectorBytes> b{};
      chd.read_raw(lba, a);
      cue.read_raw(lba, b);
      mismatched += a == b ? 0 : 1;
    }
    CHECK(mismatched == 0);
    ++checked;
  }
  if (checked == 0) {
    SKIP("Missing the local CD32 discs");
  }
}
