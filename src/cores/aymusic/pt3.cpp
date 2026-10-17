// SPDX-License-Identifier: LGPL-3.0-only AND GPL-3.0-or-later
// Copyright (c) Vitamin/CAIG (ZXTune)
// Derived from: ZXTune src/formats/chiptune/aym/protracker3_compiled.cpp, protracker3_detail.h,
//               src/module/players/aym/vortex.cpp, aym_base_track.cpp, freq_tables.cpp
//               (https://github.com/vitamin-caig/zxtune, LGPL-3.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// ZXTune reads the module into its own pattern model and plays that; here the pattern streams are
// decoded as the module plays, a channel at a time, as the original Z80 replay routine does, with
// ZXTune's per-channel logic (vortex.cpp) for what each line does.

#include "cores/aymusic/pt3.h"

#include <algorithm>
#include <cctype>

namespace vitrine::cores::ay {

namespace {

using Table = std::array<std::uint16_t, 96>;

// clang-format off
constexpr Table kProTracker33 = {
  0x0c21, 0x0b73, 0x0ace, 0x0a33, 0x09a0, 0x0916, 0x0893, 0x0818, 0x07a4, 0x0736, 0x06ce, 0x066d,
  0x0610, 0x05b9, 0x0567, 0x0519, 0x04d0, 0x048b, 0x0449, 0x040c, 0x03d2, 0x039b, 0x0367, 0x0336,
  0x0308, 0x02dc, 0x02b3, 0x028c, 0x0268, 0x0245, 0x0224, 0x0206, 0x01e9, 0x01cd, 0x01b3, 0x019b,
  0x0184, 0x016e, 0x0159, 0x0146, 0x0134, 0x0122, 0x0112, 0x0103, 0x00f4, 0x00e6, 0x00d9, 0x00cd,
  0x00c2, 0x00b7, 0x00ac, 0x00a3, 0x009a, 0x0091, 0x0089, 0x0081, 0x007a, 0x0073, 0x006c, 0x0066,
  0x0061, 0x005b, 0x0056, 0x0051, 0x004d, 0x0048, 0x0044, 0x0040, 0x003d, 0x0039, 0x0036, 0x0033,
  0x0030, 0x002d, 0x002b, 0x0028, 0x0026, 0x0024, 0x0022, 0x0020, 0x001e, 0x001c, 0x001b, 0x0019,
  0x0018, 0x0016, 0x0015, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010, 0x000f, 0x000e, 0x000d, 0x000c};
constexpr Table kProTracker34 = {
  0x0c22, 0x0b73, 0x0acf, 0x0a33, 0x09a1, 0x0917, 0x0894, 0x0819, 0x07a4, 0x0737, 0x06cf, 0x066d,
  0x0611, 0x05ba, 0x0567, 0x051a, 0x04d0, 0x048b, 0x044a, 0x040c, 0x03d2, 0x039b, 0x0367, 0x0337,
  0x0308, 0x02dd, 0x02b4, 0x028d, 0x0268, 0x0246, 0x0225, 0x0206, 0x01e9, 0x01ce, 0x01b4, 0x019b,
  0x0184, 0x016e, 0x015a, 0x0146, 0x0134, 0x0123, 0x0112, 0x0103, 0x00f5, 0x00e7, 0x00da, 0x00ce,
  0x00c2, 0x00b7, 0x00ad, 0x00a3, 0x009a, 0x0091, 0x0089, 0x0082, 0x007a, 0x0073, 0x006d, 0x0067,
  0x0061, 0x005c, 0x0056, 0x0052, 0x004d, 0x0049, 0x0045, 0x0041, 0x003d, 0x003a, 0x0036, 0x0033,
  0x0031, 0x002e, 0x002b, 0x0029, 0x0027, 0x0024, 0x0022, 0x0020, 0x001f, 0x001d, 0x001b, 0x001a,
  0x0018, 0x0017, 0x0016, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010, 0x000f, 0x000e, 0x000d, 0x000c};
constexpr Table kSoundTracker = {
  0x0EF8, 0x0E10, 0x0D60, 0x0C80, 0x0BD8, 0x0B28, 0x0A88, 0x09F0, 0x0960, 0x08E0, 0x0858, 0x07E0,
  0x077C, 0x0708, 0x06B0, 0x0640, 0x05EC, 0x0594, 0x0544, 0x04F8, 0x04B0, 0x0470, 0x042C, 0x03FD,
  0x03BE, 0x0384, 0x0358, 0x0320, 0x02F6, 0x02CA, 0x02A2, 0x027C, 0x0258, 0x0238, 0x0216, 0x01F8,
  0x01DF, 0x01C2, 0x01AC, 0x0190, 0x017B, 0x0165, 0x0151, 0x013E, 0x012C, 0x011C, 0x010A, 0x00FC,
  0x00EF, 0x00E1, 0x00D6, 0x00C8, 0x00BD, 0x00B2, 0x00A8, 0x009F, 0x0096, 0x008E, 0x0085, 0x007E,
  0x0077, 0x0070, 0x006B, 0x0064, 0x005E, 0x0059, 0x0054, 0x004F, 0x004B, 0x0047, 0x0042, 0x003F,
  0x003B, 0x0038, 0x0035, 0x0032, 0x002F, 0x002C, 0x002A, 0x0027, 0x0025, 0x0023, 0x0021, 0x001F,
  0x001D, 0x001C, 0x001A, 0x0019, 0x0017, 0x0016, 0x0015, 0x0013, 0x0012, 0x0011, 0x0010, 0x000F};
constexpr Table kAsm33 = {
  0x0d3e, 0x0c80, 0x0bcc, 0x0b22, 0x0a82, 0x09ec, 0x095c, 0x08d6, 0x0858, 0x07e0, 0x076e, 0x0704,
  0x069f, 0x0640, 0x05e6, 0x0591, 0x0541, 0x04f6, 0x04ae, 0x046b, 0x042c, 0x03f0, 0x03b7, 0x0382,
  0x034f, 0x0320, 0x02f3, 0x02c8, 0x02a1, 0x027b, 0x0257, 0x0236, 0x0216, 0x01f8, 0x01dc, 0x01c1,
  0x01a8, 0x0190, 0x0179, 0x0164, 0x0150, 0x013d, 0x012c, 0x011b, 0x010b, 0x00fc, 0x00ee, 0x00e0,
  0x00d4, 0x00c8, 0x00bd, 0x00b2, 0x00a8, 0x009f, 0x0096, 0x008d, 0x0085, 0x007e, 0x0077, 0x0070,
  0x006a, 0x0064, 0x005e, 0x0059, 0x0054, 0x0050, 0x004b, 0x0047, 0x0043, 0x003f, 0x003c, 0x0038,
  0x0035, 0x0032, 0x002f, 0x002d, 0x002a, 0x0028, 0x0026, 0x0024, 0x0022, 0x0020, 0x001e, 0x001d,
  0x001b, 0x001a, 0x0019, 0x0018, 0x0015, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010, 0x000f, 0x000e};
constexpr Table kAsm34 = {
  0x0d10, 0x0c55, 0x0ba4, 0x0afc, 0x0a5f, 0x09ca, 0x093d, 0x08b8, 0x083b, 0x07c5, 0x0755, 0x06ec,
  0x0688, 0x062a, 0x05d2, 0x057e, 0x052f, 0x04e5, 0x049e, 0x045c, 0x041d, 0x03e2, 0x03ab, 0x0376,
  0x0344, 0x0315, 0x02e9, 0x02bf, 0x0298, 0x0272, 0x024f, 0x022e, 0x020f, 0x01f1, 0x01d5, 0x01bb,
  0x01a2, 0x018b, 0x0174, 0x0160, 0x014c, 0x0139, 0x0128, 0x0117, 0x0107, 0x00f9, 0x00eb, 0x00dd,
  0x00d1, 0x00c5, 0x00ba, 0x00b0, 0x00a6, 0x009d, 0x0094, 0x008c, 0x0084, 0x007c, 0x0075, 0x006f,
  0x0069, 0x0063, 0x005d, 0x0058, 0x0053, 0x004e, 0x004a, 0x0046, 0x0042, 0x003e, 0x003b, 0x0037,
  0x0034, 0x0031, 0x002f, 0x002c, 0x0029, 0x0027, 0x0025, 0x0023, 0x0021, 0x001f, 0x001d, 0x001c,
  0x001a, 0x0019, 0x0017, 0x0016, 0x0015, 0x0014, 0x0012, 0x0011, 0x0010, 0x000f, 0x000e, 0x000d};
// 3.3 and 3.4's "real" tables differ in one entry (a sharp at 3.4)
constexpr Table kReal33 = {
  0x0cda, 0x0c22, 0x0b73, 0x0acf, 0x0a33, 0x09a1, 0x0917, 0x0894, 0x0819, 0x07a4, 0x0737, 0x06cf,
  0x066d, 0x0611, 0x05ba, 0x0567, 0x051a, 0x04d0, 0x048b, 0x044a, 0x040c, 0x03d2, 0x039b, 0x0367,
  0x0337, 0x0308, 0x02dd, 0x02b4, 0x028d, 0x0268, 0x0246, 0x0225, 0x0206, 0x01e9, 0x01ce, 0x01b4,
  0x019b, 0x0184, 0x016e, 0x015a, 0x0146, 0x0134, 0x0123, 0x0113, 0x0103, 0x00f5, 0x00e7, 0x00da,
  0x00ce, 0x00c2, 0x00b7, 0x00ad, 0x00a3, 0x009a, 0x0091, 0x0089, 0x0082, 0x007a, 0x0073, 0x006d,
  0x0067, 0x0061, 0x005c, 0x0056, 0x0052, 0x004d, 0x0049, 0x0045, 0x0041, 0x003d, 0x003a, 0x0036,
  0x0033, 0x0031, 0x002e, 0x002b, 0x0029, 0x0027, 0x0024, 0x0022, 0x0020, 0x001f, 0x001d, 0x001b,
  0x001a, 0x0018, 0x0017, 0x0016, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010, 0x000f, 0x000e, 0x000d};
constexpr Table kReal34 = {
  0x0cda, 0x0c22, 0x0b73, 0x0acf, 0x0a33, 0x09a1, 0x0917, 0x0894, 0x0819, 0x07a4, 0x0737, 0x06cf,
  0x066d, 0x0611, 0x05ba, 0x0567, 0x051a, 0x04d0, 0x048b, 0x044a, 0x040c, 0x03d2, 0x039b, 0x0367,
  0x0337, 0x0308, 0x02dd, 0x02b4, 0x028d, 0x0268, 0x0246, 0x0225, 0x0206, 0x01e9, 0x01ce, 0x01b4,
  0x019b, 0x0184, 0x016e, 0x015a, 0x0146, 0x0134, 0x0123, 0x0112, 0x0103, 0x00f5, 0x00e7, 0x00da,
  0x00ce, 0x00c2, 0x00b7, 0x00ad, 0x00a3, 0x009a, 0x0091, 0x0089, 0x0082, 0x007a, 0x0073, 0x006d,
  0x0067, 0x0061, 0x005c, 0x0056, 0x0052, 0x004d, 0x0049, 0x0045, 0x0041, 0x003d, 0x003a, 0x0036,
  0x0033, 0x0031, 0x002e, 0x002b, 0x0029, 0x0027, 0x0024, 0x0022, 0x0020, 0x001f, 0x001d, 0x001b,
  0x001a, 0x0018, 0x0017, 0x0016, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010, 0x000f, 0x000e, 0x000d};
constexpr Table kNatural = {
  2880, 2700, 2560, 2400, 2304, 2160, 2025, 1920, 1800, 1728, 1620, 1536,
  1440, 1350, 1280, 1200, 1152, 1080, 1013,  960,  900,  864,  810,  768,
   720,  675,  640,  600,  576,  540,  506,  480,  450,  432,  405,  384,
   360,  338,  320,  300,  288,  270,  253,  240,  225,  216,  203,  192,
   180,  169,  160,  150,  144,  135,  127,  120,  113,  108,  101,   96,
    90,   84,   80,   75,   72,   68,   63,   60,   56,   54,   51,   48,
    45,   42,   40,   38,   36,   34,   32,   30,   28,   27,   25,   24,
    23,   21,   20,   19,   18,   17,   16,   15,   14,   14,   13,   12};

// The channel volume (0-15) times the sample's level (0-15), as the tracker's tables give it:
// ProTracker 3.3-3.4 and 3.5+ round differently.
constexpr std::array<std::uint8_t, 256> kVolume3334 = {
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
  0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x01,0x01,0x01,0x01,0x02,0x02,0x02,0x02,0x02,
  0x00,0x00,0x00,0x00,0x01,0x01,0x01,0x01,0x02,0x02,0x02,0x02,0x03,0x03,0x03,0x03,
  0x00,0x00,0x00,0x00,0x01,0x01,0x01,0x02,0x02,0x02,0x03,0x03,0x03,0x04,0x04,0x04,
  0x00,0x00,0x00,0x01,0x01,0x01,0x02,0x02,0x03,0x03,0x03,0x04,0x04,0x04,0x05,0x05,
  0x00,0x00,0x00,0x01,0x01,0x02,0x02,0x03,0x03,0x03,0x04,0x04,0x05,0x05,0x06,0x06,
  0x00,0x00,0x01,0x01,0x02,0x02,0x03,0x03,0x04,0x04,0x05,0x05,0x06,0x06,0x07,0x07,
  0x00,0x00,0x01,0x01,0x02,0x02,0x03,0x03,0x04,0x05,0x05,0x06,0x06,0x07,0x07,0x08,
  0x00,0x00,0x01,0x01,0x02,0x03,0x03,0x04,0x05,0x05,0x06,0x06,0x07,0x08,0x08,0x09,
  0x00,0x00,0x01,0x02,0x02,0x03,0x04,0x04,0x05,0x06,0x06,0x07,0x08,0x08,0x09,0x0a,
  0x00,0x00,0x01,0x02,0x03,0x03,0x04,0x05,0x06,0x06,0x07,0x08,0x09,0x09,0x0a,0x0b,
  0x00,0x00,0x01,0x02,0x03,0x04,0x04,0x05,0x06,0x07,0x08,0x08,0x09,0x0a,0x0b,0x0c,
  0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,
  0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,
  0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f};
constexpr std::array<std::uint8_t, 256> kVolume35 = {
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
  0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,
  0x00,0x00,0x00,0x00,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x02,0x02,0x02,0x02,
  0x00,0x00,0x00,0x01,0x01,0x01,0x01,0x01,0x02,0x02,0x02,0x02,0x02,0x03,0x03,0x03,
  0x00,0x00,0x01,0x01,0x01,0x01,0x02,0x02,0x02,0x02,0x03,0x03,0x03,0x03,0x04,0x04,
  0x00,0x00,0x01,0x01,0x01,0x02,0x02,0x02,0x03,0x03,0x03,0x04,0x04,0x04,0x05,0x05,
  0x00,0x00,0x01,0x01,0x02,0x02,0x02,0x03,0x03,0x04,0x04,0x04,0x05,0x05,0x06,0x06,
  0x00,0x00,0x01,0x01,0x02,0x02,0x03,0x03,0x04,0x04,0x05,0x05,0x06,0x06,0x07,0x07,
  0x00,0x01,0x01,0x02,0x02,0x03,0x03,0x04,0x04,0x05,0x05,0x06,0x06,0x07,0x07,0x08,
  0x00,0x01,0x01,0x02,0x02,0x03,0x04,0x04,0x05,0x05,0x06,0x07,0x07,0x08,0x08,0x09,
  0x00,0x01,0x01,0x02,0x03,0x03,0x04,0x05,0x05,0x06,0x07,0x07,0x08,0x09,0x09,0x0a,
  0x00,0x01,0x01,0x02,0x03,0x04,0x04,0x05,0x06,0x07,0x07,0x08,0x09,0x0a,0x0a,0x0b,
  0x00,0x01,0x02,0x02,0x03,0x04,0x05,0x06,0x06,0x07,0x08,0x09,0x0a,0x0a,0x0b,0x0c,
  0x00,0x01,0x02,0x03,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0a,0x0b,0x0c,0x0d,
  0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,
  0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f};
// clang-format on

const Table& table_for(int note_table, int version) {
  switch (note_table) {
  case 1: return kSoundTracker;
  case 2: return version <= 3 ? kAsm33 : kAsm34;
  case 3: return version <= 3 ? kReal33 : kReal34;
  case 4: return kNatural;
  default: return version <= 3 ? kProTracker33 : kProTracker34;
  }
}

// The cell commands a line can carry, in the order they take effect.
enum class Command { Gliss, GlissNote, SampleOffset, OrnamentOffset, Vibrate, SlideEnvelope, NoEnvelope, Envelope, NoiseBase };
struct Effect {
  Command type;
  int p1 = 0, p2 = 0, p3 = -1;
};

std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 1 < d.size() ? static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8)) : 0;
}

std::string text(std::span<const std::uint8_t> d, std::size_t at, std::size_t n) {
  std::string s;
  for (std::size_t i = at; i < at + n && i < d.size(); ++i) {
    const auto c = static_cast<char>(d[i]);
    s.push_back(c >= 32 && c < 127 ? c : ' ');
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  while (!s.empty() && s.front() == ' ') {
    s.erase(s.begin());
  }
  return s;
}

} // namespace

std::optional<Pt3Module> parse_pt3(std::span<const std::uint8_t> d, std::string* error) {
  auto fail = [&](const char* why) -> std::optional<Pt3Module> {
    if (error != nullptr) {
      *error = why;
    }
    return std::nullopt;
  };
  const auto id = text(d, 0, 13);
  const bool pt3 = id == "ProTracker 3.";
  const bool vortex = text(d, 0, 17) == "Vortex Tracker II";
  if (d.size() < 202 || (!pt3 && !vortex)) {
    return fail("not a ProTracker 3 module");
  }
  Pt3Module m;
  m.data.assign(d.begin(), d.end());
  m.version = std::isdigit(d[13]) != 0 ? d[13] - '0' : 6;
  m.program = pt3 ? "ProTracker 3." + std::string(1, static_cast<char>(d[13])) : text(d, 0, 21);
  if (text(d, 62, 4) == "by" || text(d, 62, 4) == "BY") {
    m.title = text(d, 30, 32);
    m.author = text(d, 66, 32);
  } else {
    m.title = text(d, 30, 68);
  }
  m.note_table = d[99] <= 4 ? d[99] : 0;
  m.tempo = d[100] != 0 ? d[100] : 3;
  m.loop = d[102];
  const std::size_t patterns_at = le16(d, 103);
  for (std::size_t i = 201; i < d.size() && d[i] != 0xFF; ++i) {
    if (d[i] % 3 != 0) {
      return fail("a ProTracker 3 module with a bad position list");
    }
    m.positions.push_back(d[i] / 3);
  }
  if (m.positions.empty()) {
    return fail("a ProTracker 3 module with no positions");
  }
  m.loop = std::min(m.loop, m.positions.size() - 1);
  const int max_pattern = *std::max_element(m.positions.begin(), m.positions.end());
  for (int p = 0; p <= max_pattern; ++p) {
    const auto at = patterns_at + static_cast<std::size_t>(p) * 6;
    if (at + 6 > d.size()) {
      return fail("a ProTracker 3 module whose patterns are cut short");
    }
    m.patterns.push_back({le16(d, at), le16(d, at + 2), le16(d, at + 4)});
  }
  for (std::size_t s = 0; s < 32; ++s) {
    const std::size_t at = le16(d, 105 + s * 2);
    if (at == 0 || at + 2 > d.size()) {
      continue;
    }
    auto& sample = m.samples[s];
    const std::size_t size = d[at + 1];
    for (std::size_t i = 0; i < size && at + 2 + i * 4 + 3 < d.size(); ++i) {
      const auto b0 = d[at + 2 + i * 4], b1 = d[at + 2 + i * 4 + 1];
      Pt3Module::SampleLine l;
      l.envelope_mask = (b0 & 1) != 0;
      const auto off = static_cast<std::uint8_t>((b0 & 62) >> 1);
      l.noise_or_envelope_offset = static_cast<std::int8_t>((off & 16) != 0 ? (off | 0xF0) : off);
      l.volume_slide = (b0 & 128) != 0 ? ((b0 & 64) != 0 ? 1 : -1) : 0;
      l.level = b1 & 15;
      l.tone_mask = (b1 & 16) != 0;
      l.keep_noise_or_envelope_offset = (b1 & 32) != 0;
      l.keep_tone_offset = (b1 & 64) != 0;
      l.noise_mask = (b1 & 128) != 0;
      l.tone_offset = static_cast<std::int16_t>(le16(d, at + 2 + i * 4 + 2));
      sample.lines.push_back(l);
    }
    sample.loop = std::min<std::size_t>(d[at], sample.lines.size());
  }
  for (std::size_t o = 0; o < 16; ++o) {
    const std::size_t at = le16(d, 169 + o * 2);
    if (at == 0 || at + 2 > d.size()) {
      continue;
    }
    auto& orn = m.ornaments[o];
    const std::size_t size = d[at + 1];
    for (std::size_t i = 0; i < size && at + 2 + i < d.size(); ++i) {
      orn.lines.push_back(static_cast<std::int8_t>(d[at + 2 + i]));
    }
    orn.loop = std::min<std::size_t>(d[at], orn.lines.size());
  }
  return m;
}

std::uint32_t pt3_length(const Pt3Module& module, std::uint32_t limit) {
  Pt3Player player(&module);
  for (std::uint32_t frame = 0; frame < limit; ++frame) {
    (void)player.next_frame();
    if (player.loops() > 0) {
      return frame;
    }
  }
  return 0;
}

void Pt3Player::reset(const Pt3Module* module) {
  m_ = module;
  channels_ = {};
  position_ = 0;
  tempo_ = m_ != nullptr ? m_->tempo : 3;
  tempo_counter_ = 0;
  envelope_base_ = noise_base_ = noise_addon_ = 0;
  envelope_slider_ = {};
  loops_ = 0;
  first_line_ = true;
  registers_ = {};
  if (m_ != nullptr) {
    start_position();
  }
}

void Pt3Player::start_position() {
  const auto& offsets = m_->patterns[static_cast<std::size_t>(m_->positions[position_])];
  for (std::size_t c = 0; c < 3; ++c) {
    channels_[c].offset = offsets[c];
    channels_[c].skip_period = channels_[c].skip_counter = 0;
  }
  noise_base_ = 0;  // a pattern's first line starts the noise base afresh
}

int Pt3Player::frequency(int half_tone) const {
  const auto& t = table_for(m_->note_table, m_->version);
  return t[static_cast<std::size_t>(std::clamp(half_tone, 0, 95))];
}

void Pt3Player::read_line(Frame& frame) {
  const auto& d = m_->data;
  // the pattern ends where channel A, due a cell, finds &00 (or any channel runs out of module)
  bool ended = false;
  for (std::size_t c = 0; c < 3; ++c) {
    const auto& ch = channels_[c];
    if (ch.skip_counter == 0 && (ch.offset >= d.size() || (c == 0 && d[ch.offset] == 0x00))) {
      ended = true;
    }
  }
  if (ended && !first_line_) {
    if (++position_ >= m_->positions.size()) {
      position_ = m_->loop;
      ++loops_;
    }
    start_position();
  } else if (ended) {
    return;  // an empty first pattern: nothing to play
  }
  first_line_ = false;
  for (auto& ch : channels_) {
    read_channel(ch, frame);
  }
}

void Pt3Player::read_channel(Channel& c, Frame& frame) {
  if (c.skip_counter > 0) {
    --c.skip_counter;
    return;
  }
  const auto& d = m_->data;
  // the cell, read as ZXTune's ProTracker3 reader does (protracker3_compiled.cpp, ParseChannel)
  std::optional<bool> enabled;
  std::optional<int> note_set, sample, ornament, volume;
  std::vector<Effect> effects;
  std::vector<int> codes;  // the commands 1-9, whose parameters follow the cell, last first
  int note = -1;
  auto byte = [&]() -> int { return c.offset < d.size() ? d[c.offset++] : 0; };
  while (c.offset < d.size()) {
    const int cmd = byte();
    if (cmd < 0x10) {
      codes.push_back(cmd);
    } else if (cmd < 0x20 || (cmd >= 0xB2 && cmd <= 0xBF) || cmd >= 0xF0) {
      const bool has_env = cmd >= 0x11 && cmd <= 0xBF;
      const bool has_orn = cmd >= 0xF0;
      const bool has_smp = cmd < 0xB2 || cmd > 0xBF;
      if (has_env) {
        const int type = cmd - (cmd >= 0xB2 ? 0xB1 : 0x10);
        const int hi = byte(), lo = byte();
        effects.push_back({Command::Envelope, type, (hi << 8) | lo});
      } else {
        effects.push_back({Command::NoEnvelope});
      }
      if (has_orn) {
        ornament = cmd - 0xF0;
      }
      if (has_smp) {
        const int doubled = byte();
        sample = doubled < 64 && (doubled & 1) == 0 ? doubled / 2 : 0;
      }
    } else if (cmd < 0x40) {
      effects.push_back({Command::NoiseBase, cmd - 0x20});
    } else if (cmd < 0x50) {
      ornament = cmd - 0x40;
    } else if (cmd < 0xB0) {
      note = cmd - 0x50;
      break;
    } else if (cmd == 0xB0) {
      effects.push_back({Command::NoEnvelope});
    } else if (cmd == 0xB1) {
      c.skip_period = static_cast<std::uint8_t>(byte() - 1);
    } else if (cmd == 0xC0) {
      enabled = false;
      break;
    } else if (cmd < 0xD0) {
      volume = cmd - 0xC0;
    } else if (cmd == 0xD0) {
      break;
    } else {
      sample = cmd - 0xD0;
    }
  }
  for (auto it = codes.rbegin(); it != codes.rend(); ++it) {
    switch (*it) {
    case 1: {
      const int period = byte();
      const int step = static_cast<std::int16_t>(byte() | (byte() << 8));
      effects.push_back({Command::Gliss, period, step});
      break;
    }
    case 2: {
      const int period = byte();
      byte(), byte();  // the limit, unused
      const int step = static_cast<std::int16_t>(byte() | (byte() << 8));
      effects.push_back({Command::GlissNote, period, step});
      break;
    }
    case 3: effects.push_back({Command::SampleOffset, byte()}); break;
    case 4: effects.push_back({Command::OrnamentOffset, byte()}); break;
    case 5: {
      const int on = byte();
      effects.push_back({Command::Vibrate, on, byte()});
      break;
    }
    case 8: {
      const int period = byte();
      const int step = static_cast<std::int16_t>(byte() | (byte() << 8));
      effects.push_back({Command::SlideEnvelope, period, step});
      break;
    }
    case 9: {
      const int tempo = byte();
      if (tempo != 0) {
        tempo_ = tempo;
      }
      break;
    }
    default: break;
    }
  }
  if (note != -1) {
    enabled = true;
    const auto gliss = std::find_if(effects.begin(), effects.end(), [](const Effect& e) { return e.type == Command::GlissNote; });
    if (gliss != effects.end()) {
      gliss->p3 = note;
    } else {
      note_set = note;
    }
  }
  c.skip_counter = c.skip_period;

  // what the cell does (ZXTune vortex.cpp, GetNewChannelState)
  const int previous_slide = c.tone_slider.value;
  if (enabled) {
    c.sample_pos = c.ornament_pos = 0;
    c.volume_slide = c.envelope_sliding = c.noise_sliding = 0;
    c.tone_slider.reset();
    c.tone_accumulator = 0;
    c.vibrate_counter = 0;
    c.enabled = *enabled;
  }
  if (note_set) {
    c.note = *note_set;
  }
  if (sample) {
    c.sample = *sample;
  }
  if (ornament) {
    c.ornament = *ornament;
    c.ornament_pos = 0;
  }
  if (volume) {
    c.volume = *volume;
  }
  for (const auto& e : effects) {
    switch (e.type) {
    case Command::Gliss:
      c.tone_slider.period = c.tone_slider.counter = e.p1;
      c.tone_slider.delta = e.p2;
      c.sliding_target = -1;
      c.vibrate_counter = 0;
      if (c.tone_slider.counter == 0 && m_->version >= 7) {
        ++c.tone_slider.counter;
      }
      break;
    case Command::GlissNote:
      c.vibrate_counter = 0;
      c.tone_slider.period = c.tone_slider.counter = e.p1;
      c.tone_slider.delta = std::abs(e.p2);
      c.sliding_target = e.p3;
      c.sliding_delta = e.p3 >= 0 ? frequency(e.p3) - frequency(c.note) : 0;
      if (m_->version >= 6) {
        c.tone_slider.value = previous_slide;
      }
      if (c.sliding_delta - c.tone_slider.value < 0) {
        c.tone_slider.delta = -c.tone_slider.delta;
      }
      break;
    case Command::SampleOffset: c.sample_pos = e.p1; break;
    case Command::OrnamentOffset: c.ornament_pos = e.p1; break;
    case Command::Vibrate:
      c.vibrate_counter = c.vibrate_on = e.p1;
      c.vibrate_off = e.p2;
      c.tone_slider.value = 0;
      c.tone_slider.counter = 0;
      break;
    case Command::SlideEnvelope:
      envelope_slider_.period = envelope_slider_.counter = e.p1;
      envelope_slider_.delta = e.p2;
      break;
    case Command::Envelope:
      frame.registers[13] = static_cast<std::uint8_t>(e.p1);
      frame.write_envelope_shape = true;
      envelope_base_ = e.p2;
      c.envelope = true;
      envelope_slider_.reset();
      c.ornament_pos = 0;
      break;
    case Command::NoEnvelope:
      c.envelope = false;
      c.ornament_pos = 0;
      break;
    case Command::NoiseBase: noise_base_ = e.p1; break;
    }
  }
}

void Pt3Player::synthesize(Channel& c, int index, Frame& frame, int& envelope_addon) {
  auto& r = frame.registers;
  if (!c.enabled) {
    r[static_cast<std::size_t>(8 + index)] = 0;
    return;
  }
  static const Pt3Module::Sample kEmptySample{};
  static const Pt3Module::Ornament kEmptyOrnament{};
  const auto& sample = c.sample >= 0 && c.sample < 32 ? m_->samples[static_cast<std::size_t>(c.sample)] : kEmptySample;
  const auto& ornament = c.ornament >= 0 && c.ornament < 16 ? m_->ornaments[static_cast<std::size_t>(c.ornament)] : kEmptyOrnament;
  const Pt3Module::SampleLine line = !sample.lines.empty() ? sample.lines[static_cast<std::size_t>(c.sample_pos) % sample.lines.size()]
                                                           : Pt3Module::SampleLine{};
  const int orn = !ornament.lines.empty() ? ornament.lines[static_cast<std::size_t>(c.ornament_pos) % ornament.lines.size()] : 0;

  // the tone
  const int tone_addon = line.tone_offset + c.tone_accumulator;
  if (line.keep_tone_offset) {
    c.tone_accumulator = tone_addon;
  }
  const int tone = (frequency(c.note + orn) + c.tone_slider.value + tone_addon) & 0xFFF;
  r[static_cast<std::size_t>(index * 2)] = static_cast<std::uint8_t>(tone & 0xFF);
  r[static_cast<std::size_t>(index * 2 + 1)] = static_cast<std::uint8_t>(tone >> 8);
  if (line.tone_mask) {
    r[7] = static_cast<std::uint8_t>(r[7] | (1 << index));
  }
  // the level, and the envelope
  c.volume_slide = std::clamp(c.volume_slide + line.volume_slide, -15, 15);
  const auto& volumes = m_->version <= 4 ? kVolume3334 : kVolume35;
  const int level = std::clamp(c.volume_slide + line.level, 0, 15);
  r[static_cast<std::size_t>(8 + index)] = volumes[static_cast<std::size_t>(c.volume * 16 + level)];
  if (c.envelope && !line.envelope_mask) {
    r[static_cast<std::size_t>(8 + index)] |= 0x10;
  }
  // the noise, or (with the noise off) the envelope's period
  if (line.noise_mask) {
    const int env = line.noise_or_envelope_offset + c.envelope_sliding;
    if (line.keep_noise_or_envelope_offset) {
      c.envelope_sliding = env;
    }
    envelope_addon += env;
    r[7] = static_cast<std::uint8_t>(r[7] | (8 << index));
  } else {
    noise_addon_ = line.noise_or_envelope_offset + c.noise_sliding;
    if (line.keep_noise_or_envelope_offset) {
      c.noise_sliding = noise_addon_;
    }
  }
  // a glide reaching its note
  if (c.tone_slider.update() && c.sliding_target >= 0) {
    if ((c.tone_slider.delta < 0 && c.tone_slider.value <= c.sliding_delta) ||
        (c.tone_slider.delta >= 0 && c.tone_slider.value >= c.sliding_delta)) {
      c.note = c.sliding_target;
      c.tone_slider.value = 0;
      c.tone_slider.counter = 0;
    }
  }
  if (static_cast<std::size_t>(++c.sample_pos) >= sample.lines.size()) {
    c.sample_pos = static_cast<int>(sample.loop);
  }
  if (static_cast<std::size_t>(++c.ornament_pos) >= ornament.lines.size()) {
    c.ornament_pos = static_cast<int>(ornament.loop);
  }
}

Pt3Player::Frame Pt3Player::next_frame() {
  Frame frame;
  if (m_ == nullptr) {
    return frame;
  }
  frame.registers = registers_;
  frame.registers[7] = 0;  // the mixer is made afresh each frame
  if (tempo_counter_ <= 0) {
    read_line(frame);
    tempo_counter_ = tempo_;
  }
  --tempo_counter_;
  int envelope_addon = 0;
  for (int i = 0; i < 3; ++i) {
    auto& c = channels_[static_cast<std::size_t>(i)];
    synthesize(c, i, frame, envelope_addon);
    if (c.vibrate_counter > 0 && --c.vibrate_counter == 0) {
      c.enabled = !c.enabled;
      c.vibrate_counter = c.enabled ? c.vibrate_on : c.vibrate_off;
    }
  }
  frame.registers[6] = static_cast<std::uint8_t>((noise_base_ + noise_addon_) & 31);
  const int envelope = envelope_addon + envelope_slider_.value + envelope_base_;
  frame.registers[11] = static_cast<std::uint8_t>(envelope & 0xFF);
  frame.registers[12] = static_cast<std::uint8_t>((envelope >> 8) & 0xFF);
  envelope_slider_.update();
  registers_ = frame.registers;
  return frame;
}

void Pt3Player::sync_state(emu::StateArchive& ar) {
  ar.section("pt3", 1, [&] {
    auto position = static_cast<std::uint64_t>(position_);
    ar.sync("position", position);
    position_ = static_cast<std::size_t>(position);
    ar.sync("tempo", tempo_);
    ar.sync("tempo_counter", tempo_counter_);
    ar.sync("envelope_base", envelope_base_);
    ar.sync("noise_base", noise_base_);
    ar.sync("noise_addon", noise_addon_);
    ar.sync("env_period", envelope_slider_.period);
    ar.sync("env_value", envelope_slider_.value);
    ar.sync("env_counter", envelope_slider_.counter);
    ar.sync("env_delta", envelope_slider_.delta);
    ar.sync("loops", loops_);
    ar.sync("first_line", first_line_);
    ar.sync_array("registers", std::span(registers_));
    for (auto& c : channels_) {
      auto offset = static_cast<std::uint64_t>(c.offset);
      ar.sync("offset", offset);
      c.offset = static_cast<std::size_t>(offset);
      for (int* v : {&c.skip_period, &c.skip_counter, &c.note, &c.sample, &c.sample_pos, &c.ornament, &c.ornament_pos,
                     &c.volume, &c.volume_slide, &c.tone_slider.period, &c.tone_slider.value, &c.tone_slider.counter,
                     &c.tone_slider.delta, &c.sliding_target, &c.sliding_delta, &c.tone_accumulator,
                     &c.envelope_sliding, &c.noise_sliding, &c.vibrate_counter, &c.vibrate_on, &c.vibrate_off}) {
        ar.sync("v", *v);
      }
      ar.sync("enabled", c.enabled);
      ar.sync("envelope", c.envelope);
    }
  });
}

} // namespace vitrine::cores::ay
