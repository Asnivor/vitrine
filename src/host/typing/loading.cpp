// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/typing/loading.h"

#include "devices/storage/cartridge/exelmemoire/exelmemoire_image.h"
#include "devices/storage/cartridge/psion_datapack/psion_programs.h"
#include "devices/storage/floppy/controllers/northstar_mdsad/mdsad.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/cgd/cgd.h"
#include "devices/storage/floppy/formats/exeldos/exeldos.h"
#include "devices/storage/floppy/formats/m20/m20_disks.h"
#include "devices/storage/floppy/formats/nas_dos/nas_dos.h"
#include "devices/storage/floppy/formats/twiggy/twiggy_image.h"
#include "devices/storage/program/amsdos/amsdos.h"
#include "devices/storage/program/apple1/apple1_program.h"
#include "devices/storage/tape/analysis/fsk_reader.h"
#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"
#include "devices/storage/tape/formats/cjr/cjr.h"
#include "devices/storage/tape/formats/ct2_tape/ct2_tape.h"
#include "devices/storage/tape/formats/dai_tape/dai_tape.h"
#include "devices/storage/tape/formats/homelab_htp/homelab_htp.h"
#include "devices/storage/tape/formats/jr100_prg/jr100_prg.h"
#include "devices/storage/tape/formats/kc_cas/kc_cas_format.h"
#include "devices/storage/tape/formats/l3_tape/l3_tape.h"
#include "devices/storage/tape/formats/mc1000_tape/mc1000_tape.h"
#include "devices/storage/tape/formats/nascom_cas/nascom_cas.h"
#include "devices/storage/tape/formats/orao_tap/orao_tap.h"
#include "devices/storage/tape/formats/pc_tape/pc_tape.h"
#include "devices/storage/tape/formats/phc_tape/phc_tape.h"
#include "devices/storage/tape/formats/pmd85_tape/pmd85_tape.h"
#include "devices/storage/tape/formats/sorcerer_tape/sorcerer_tape.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/core.h"
#include "host/core_settings.h"
#include "host/typing/ace_tapes.h"
#include "host/typing/apple2_tapes.h"
#include "host/typing/risc_os_desktop.h"
#include "host/typing/st_desktop.h"
#include "media/medium/medium.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <exception>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <vector>

namespace vitrine::host {

namespace {

using Bytes = std::span<const std::uint8_t>;

std::string lower(std::string_view s) {
  std::string out(s);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool one_of(std::string_view word, std::string_view words) { // words between spaces
  const auto padded = " " + std::string(words) + " ";
  return padded.find(" " + std::string(word) + " ") != std::string::npos;
}

// ---- what a tape holds ----

// Whether a DAI's memory file is a BASIC program with its machine code: it goes over BASIC's own variables from &029B,
// and the start of the program's text, which one of them gives, is in it.
bool dai_basic_in_memory(const devices::DaiFile& file) {
  constexpr std::uint16_t kVariables = 0x029B;
  constexpr std::size_t kTextStart = 4;
  if (file.address() != kVariables || file.second.size() < kTextStart + 2) {
    return false;
  }
  const int text = file.second[kTextStart] | file.second[kTextStart + 1] << 8;
  return text >= kVariables && text < kVariables + static_cast<int>(file.second.size());
}

// A DAI's: the title page waits for a key. BASIC loads its own programs and the utility loads memory.
std::string dai_command(Bytes data) {
  const auto files = devices::is_dai_tape(data) ? devices::dai_tape_files(data) : std::vector<devices::DaiFile>{};
  if (files.empty() || files.front().kind != devices::DaiFile::Kind::Memory) {
    return "~150\nLOAD\n{Play}{Tape}RUN\n";
  }
  const std::string load = "~150\nUT\n~50Z3\n~50R\n{Play}";
  return dai_basic_in_memory(files.front()) ? load + "{Tape}~50B\n~50RUN\n" : load;
}

// The single-board computers: a program file stands in memory by itself, and its start in the monitor's place for it.
std::string board_command(std::string_view core, std::string_view model, std::string_view ext, Bytes data) {
  if (core == "lc80" && model != "lc80_2" && one_of(ext, "hex txt bin")) {
    return "~800{ADR}{EX}"; // these monitors play a tune and greet their user first
  }
  if (core == "kim1" && one_of(ext, "kim wav csw")) {
    // the decimal mode off, any program's number, and the monitor's own loader
    std::string script = "~60{AD}00{F}1{DA}00{AD}17{F}9{DA}00{AD}1873{GO}{Play}{Tape}";
    constexpr std::size_t kStart = 4; // after KIM1
    if (ext == "kim" && data.size() > kStart + 1) {
      constexpr std::string_view kFigures = "0123456789ABCDEF";
      script += "{AD}";
      for (const std::uint8_t byte : {data[kStart + 1], data[kStart]}) {
        for (const std::size_t figure : {std::size_t{byte} >> 4, std::size_t{byte} & 0x0F}) {
          script += std::string("{") + kFigures[figure] + "}";
        }
      }
      script += "{GO}";
    }
    return script;
  }
  struct Board {
    std::string_view core;
    std::string_view extensions;
    std::string_view script;
  };
  static constexpr Board kBoards[] = {
      {"kim1", "hex ptp txt bin prg", "~60{GO}"},
      {"sym1", "kim hex ptp txt bin prg", "~60{CR}{GO}{CR}"},
      {"aim65", "kim hex ptp txt bin prg", "~400{G}{RETURN}"},
      {"tec1", "hex txt bin", "~150{GO}"},
      {"pmi80", "hex txt bin", "~60{EX}{EX}{=}"},
      {"et3400", "hex txt bin", "~60{D}{0}{0}{0}{0}"},
      {"lc80", "hex txt bin", "~200{ADR}{EX}"},
      {"mpf1", "hex txt bin", "~100{PC}{GO}"},
      {"mpf1p", "hex txt bin", "~300GF000{Enter}"},
      {"mk14", "hex txt bin", "~60{GO}{TERM}"},
      {"instructor50", "pgm hex txt bin", "~60{RUN}"},
      {"vc4000", "tvc", "~100{P1 7}~15{P1 0}"},
      {"vc4000", "wav csw", "~100{P1 1}~15{P1 0}{Play}{Tape}~60{P1 0}"},
      {"tvgc", "tvc pgm", "~60{Start}~30{PC}~15{Plus}"},
  };
  for (const Board& board : kBoards) {
    if (board.core == core && one_of(ext, board.extensions)) {
      return std::string(board.script);
    }
  }
  return {};
}

enum class Program { Unknown, Basic, Text, Code };

// A Color Computer's, Dragon's or MC-10's CAS: the tape's bits. The first block of a file is 55 3C 00 0F, a name of
// eight letters and the file's type.
Program coco_program(Bytes d) {
  for (std::size_t i = 0; i + 13 < d.size() && i < 4096; ++i) {
    if (d[i] == 0x3C && d[i + 1] == 0x00 && d[i + 2] == 0x0F) {
      return d[i + 11] == 2 ? Program::Code : d[i + 11] == 0 ? Program::Basic : Program::Unknown;
    }
  }
  return Program::Unknown;
}

// Whether that tape's BASIC program is too long for the memory left beside the four pages of graphics that BASIC keeps
// at the start (24,871 bytes on a machine with no disk system). The program is the blocks 55 3C 01 up to the first of
// another type.
bool coco_needs_pages(Bytes d) {
  constexpr std::size_t kRoom = 23'500; // some is for the variables
  const auto next = [&](std::size_t from) {
    while (from + 3 < d.size() && !(d[from] == 0x55 && d[from + 1] == 0x3C)) {
      ++from;
    }
    return from;
  };
  std::size_t length = 0;
  std::size_t at = next(0);
  at = next(at + 5); // past the name
  while (at + 3 < d.size() && d[at + 2] == 0x01) {
    length += d[at + 3];
    at = next(at + 5 + d[at + 3]);
  }
  return length > kRoom;
}

// An MSX's CAS: a mark of eight bytes, then ten of the file's type.
Program msx_program(Bytes d) {
  constexpr std::array<std::uint8_t, 8> kMark{0x1F, 0xA6, 0xDE, 0xBA, 0xCC, 0x13, 0x7D, 0x74};
  for (std::size_t i = 0; i + 18 <= d.size(); i += 8) {
    if (std::equal(kMark.begin(), kMark.end(), d.begin() + static_cast<std::ptrdiff_t>(i))) {
      switch (d[i + 8]) {
      case 0xD0: return Program::Code;
      case 0xD3: return Program::Basic;
      case 0xEA: return Program::Text;
      default: break;
      }
    }
  }
  return Program::Unknown;
}

// A PK8000's tape is an MSX's, but its BASIC wants the file's name as it is written, capitals, Cyrillic and all: the type
// is ten bytes, and the name six, in KOI-8. Shift gives capitals, and the key АЛФ held down the Cyrillic letter that
// shares a key with a Latin one.
std::string pk8000_tape(Bytes d) {
  constexpr std::size_t kName = 18; // after the mark and the type
  constexpr std::size_t kNameLength = 6;
  const Program program = msx_program(d);
  if (program == Program::Unknown || d.size() < kName + kNameLength) {
    return "";
  }
  std::string name;
  for (const std::uint8_t code : d.subspan(kName, kNameLength)) {
    if (code == 0) {
      break;
    }
    const auto letter = static_cast<char>(0x40 | (code & 0x1F));
    if (code >= 0xE0) {
      name += std::format("{{Alf+Shift+{}}}", letter);
    } else if (code >= 0xC0) {
      name += std::format("{{Alf+{}}}", letter);
    } else if (code >= 'A' && code <= 'Z') {
      name += std::format("{{Shift+{}}}", letter);
    } else if (code >= ' ' && code < 0x7F && code != '"' && code != '{' && code != '~') {
      name += static_cast<char>(code);
    } else {
      return ""; // it can't be typed
    }
  }
  name.erase(name.find_last_not_of(' ') + 1);
  switch (program) {
  case Program::Basic: return "~150CLOAD\"" + name + "\"\n{Play}{Tape}RUN\n";
  case Program::Text: {
    // After the tape BASIC puts the lines in one by one, longer for each, and forgets what is typed meanwhile: 435 lines
    // take 75 seconds.
    const auto lines = std::ranges::count(d, std::uint8_t{'\n'});
    return std::format("~150LOAD\"{}\"\n{{Play}}{{Tape*{}}}RUN\n", name, 300 + lines * lines / 40);
  }
  default: return "~150BLOAD\"" + name + "\",R\n{Play}";
  }
}

// A TRS-80's or Colour Genie's CAS: after the leader and its sync byte, 55 and a name of six letters is a program for
// SYSTEM; D3 (three of them on a TRS-80) is BASIC's.
struct SystemTape {
  Program program = Program::Unknown;
  std::string name;
};
SystemTape trs80_program(Bytes d) {
  for (std::size_t i = 0; i + 8 < d.size() && i < 4096; ++i) {
    if (d[i] != 0xA5 && d[i] != 0x66) {
      continue;
    }
    if (d[i + 1] == 0x55) {
      std::string name(d.begin() + static_cast<std::ptrdiff_t>(i) + 2, d.begin() + static_cast<std::ptrdiff_t>(i) + 8);
      name.erase(std::ranges::find_if(name, [](unsigned char c) { return c <= ' ' || c >= 0x7F; }), name.end());
      return {Program::Code, name};
    }
    if (d[i + 1] == 0xD3) {
      return {Program::Basic, {}};
    }
  }
  return {};
}

// A Thomson's K7: 3C 5A, a block of type 0, its length, a name of 8+3 letters and the file's type.
Program thomson_program(Bytes d) {
  for (std::size_t i = 0; i + 16 < d.size() && i < 4096; ++i) {
    if (d[i] == 0x3C && d[i + 1] == 0x5A && d[i + 2] == 0) {
      return d[i + 15] == 2 ? Program::Code : Program::Basic;
    }
  }
  return Program::Unknown;
}

// A Lynx's TAP: a name in quotes, then B for BASIC or M for machine code.
std::string lynx_command(Bytes d) {
  if (d.size() > 2 && d[0] == '"') {
    const auto end = std::find(d.begin() + 1, d.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(d.size(), 64)), '"');
    if (end != d.end() && end + 1 < d.end() && *end == '"') {
      return (end[1] == 'M' ? "MLOAD\"" : "LOAD\"") + std::string(d.begin() + 1, end) + "\"";
    }
  }
  return "LOAD\"\"";
}

// Two hexadecimal digits for each of an address's bytes.
std::string hex_address(int address) {
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string text;
  for (int shift = 12; shift >= 0; shift -= 4) {
    text += kDigits[static_cast<std::size_t>((address >> shift) & 0xF)];
  }
  return text;
}

// A HomeLab's tape: LOAD reads whatever is on it. BASIC is run; machine code is called where the file's name says, as
// the archives have it ("[CALL $5000]"), or where it begins.
std::string homelab_loading(Bytes data, std::string_view name, bool speaks, bool recording) {
  constexpr std::string_view kCall = "CALL $";
  constexpr std::size_t kDigits = 4;
  constexpr int kBasicStart = 0x4016;
  const std::string load = std::string(speaks ? "~1000" : "~200") + "LOAD\n{Play}{Tape}"; // the BraiLab speaks first
  if (const auto call = name.find(kCall); call != std::string_view::npos) {
    const auto address = name.substr(call + kCall.size(), kDigits);
    if (address.size() == kDigits && address.find_first_not_of("0123456789ABCDEF") == std::string_view::npos) {
      return load + "CALL $" + std::string(address) + "\n";
    }
  }
  if (recording) {
    return load + "RUN\n"; // what is on it isn't known, and most are BASIC
  }
  try {
    const int address = devices::read_homelab_htp(data).front().address;
    return load + (address == kBasicStart ? std::string("RUN") : "CALL $" + hex_address(address)) + "\n";
  } catch (const devices::TapeFormatError&) {
    return {};
  }
}

// An Orao's: the monitor's BC starts BASIC, whose two questions are answered with Return. LMEM puts memory where it
// came from, and most such tapes start by themselves.
std::string orao_loading(Bytes data, bool second_model) {
  if (!devices::is_orao_tap(data)) {
    return {};
  }
  try {
    const std::string basic = "~100BC\n~40\n~20\n~40";
    if (devices::read_orao_tap(data).front().basic) {
      return basic + "LOAD\"\"\n{Play}{Tape}RUN\n";
    }
    return second_model ? basic + "LMEM\"\"\n{Play}" : std::string{};
  } catch (const devices::TapeFormatError&) {
    return {};
  }
}

// A TK2000's or MPF-II's: the ROM's LOADT reads a whole tape. One in several files starts itself from the first of them,
// which is loaded over BASIC's own variables; BASIC is run, and the rest is called where it begins, but for two games
// whose instructions give another address.
std::string mpf2_loading(Bytes data) {
  constexpr std::uint16_t kLowMemory = 0x200;
  constexpr std::uint16_t kBasicStart = 0x801;
  const auto files = devices::ct2_files(data);
  if (files.empty()) {
    return {};
  }
  const std::string load = "~120LOADT\n{Play}";
  const auto& first = files.front();
  if (first.start < kLowMemory) {
    return load;
  }
  if (first.start == kBasicStart) {
    return load + "{Tape}RUN\n";
  }
  const int start = first.name == "FATAL" ? 0x8700 : first.name == "PERIGO" ? 0x9880 : first.start;
  return load + "{Tape}CALL " + std::to_string(start) + "\n";
}

// The bytes on a sound recording, for machines whose ones are 2400 Hz and zeros 1200 (or the other way round). None if
// it isn't a recording.
std::vector<std::uint8_t> recorded_bytes(Bytes data, int baud, bool inverted = false) {
  constexpr int kClock = 3'500'000;
  constexpr std::size_t kEnough = 0x10000;
  try {
    devices::FskTones tones;
    tones.bit = kClock / baud;
    tones.inverted = inverted;
    return devices::read_fsk(devices::read_tape(data), tones, kEnough);
  } catch (const devices::TapeFormatError&) {
    return {};
  }
}

// Takes away what comes before a mark, which is near the start: the first tone may give a false byte or two.
bool from_mark(std::vector<std::uint8_t>& bytes, Bytes mark) {
  constexpr std::size_t kNear = 64;
  const auto end = bytes.begin() + static_cast<std::ptrdiff_t>(std::min(bytes.size(), kNear + mark.size()));
  const auto at = std::search(bytes.begin(), end, mark.begin(), mark.end());
  if (at == end) {
    return false;
  }
  bytes.erase(bytes.begin(), at);
  return true;
}

// A JR-100's program: MLOAD and a call for machine code.
std::string jr100_loading(Bytes data) {
  const auto script = [](bool machine_code, int address) {
    return machine_code ? "~120MLOAD\n{Play}{Tape}A=USR($" + hex_address(address) + ")\n"
                        : "~120LOAD\n{Play}{Tape}RUN\n";
  };
  if (devices::is_jr100_prg(data)) {
    const auto program = devices::read_jr100_prg(data);
    return script(program.machine_code, program.address);
  }
  // a recording: the name, the address, the length and the kind, high bytes first
  constexpr std::size_t kHeader = 32;
  constexpr std::size_t kAddress = 16;
  constexpr std::size_t kKind = 20;
  const auto bytes = recorded_bytes(data, 600);
  return bytes.size() > kHeader ? script(bytes[kKind] == 'M', bytes[kAddress] << 8 | bytes[kAddress + 1])
                                : std::string{};
}

// The first file's blocks on a sound recording of a JR-200's tape, as a CJR has them. The header is at 600 baud and
// says whether the rest is at 2400.
std::vector<std::uint8_t> jr200_recording(Bytes data) {
  constexpr std::array<std::uint8_t, 4> kHeader{0x02, 0x2A, 0x00, 0x1A};
  constexpr std::size_t kHeaderSize = 33;
  constexpr std::size_t kSpeed = 23;
  auto bytes = recorded_bytes(data, 600, true);
  if (!from_mark(bytes, kHeader) || bytes.size() < kHeaderSize || bytes[kSpeed] != 0) {
    return bytes;
  }
  bytes.resize(kHeaderSize);
  const auto fast = recorded_bytes(data, 2400, true);
  constexpr std::array<std::uint8_t, 3> kFirst{0x02, 0x2A, 0x01};
  const auto rest = std::search(fast.begin(), fast.end(), kFirst.begin(), kFirst.end());
  bytes.insert(bytes.end(), rest, fast.end());
  return bytes;
}

// A JR-200's: machine code that writes over the ROM's hooks starts itself. The keys are small letters without SHIFT.
std::string jr200_loading(Bytes data) {
  const bool recording = !devices::is_cjr(data);
  const auto files = recording ? devices::cjr_files(jr200_recording(data)) : devices::cjr_files(data);
  if (files.empty()) {
    return {};
  }
  // The ROM only listens 1.8 seconds after it has asked for Play, by when a recording's short leader may have gone.
  const std::string play = recording ? "~120{Play}{Tape}" : "{Play}{Tape}";
  if (!files.front().machine_code) {
    return "~120load\n" + play + "run\n";
  }
  const std::string load = "~120mload\n" + play;
  return files.front().patches_system ? load : load + "a=usr($" + hex_address(files.front().address) + ")\n";
}

// What a Hitachi's records come after.
constexpr std::array<std::uint8_t, 2> kLeader{0xFF, 0xFF};

// A Basic Master's: BASIC loads its own programs, the monitor the others. A tape of machine code doesn't say where it
// starts: it is taken to be where it begins, as it is for all that were found.
std::string basic_master_loading(Bytes data, std::string_view name) {
  std::string file;
  int start = 0;
  std::vector<std::uint8_t> bytes; // of a recording
  if (!devices::is_s_record_program(data) && !devices::is_bmjr_tape(data)) {
    bytes = recorded_bytes(data, 300);
    if (!from_mark(bytes, kLeader)) {
      return {};
    }
    data = bytes;
  }
  if (devices::is_s_record_program(data)) {
    const auto program = devices::read_s_record_program(data);
    start = program.start;
    file = devices::bmjr_tape_file(devices::bmjr_tape_of(program, name)).value_or(devices::BmjrFile{}).name;
  } else if (const auto first = devices::bmjr_tape_file(data)) {
    if (first->type != 'B') {
      return "~250LOAD\"" + first->name + "\"\n{Play}{Tape}RUN\n";
    }
    start = first->address;
    file = first->name;
  }
  return file.empty() ? "" : "~250MON\n~60L~20" + file + "\n{Play}{Tape}G" + hex_address(start) + " ";
}

std::string bml3_loading(Bytes data) {
  auto file = devices::l3_tape_file(data);
  for (const int baud : {600, 1200}) {
    if (!file) {
      auto bytes = recorded_bytes(data, baud);
      if (from_mark(bytes, kLeader)) {
        file = devices::l3_tape_file(bytes);
      }
    }
  }
  if (!file || file->kind == devices::L3File::Kind::Data) {
    return {};
  }
  return file->kind == devices::L3File::Kind::MachineCode ? "~300LOADM\n{Play}{Tape}EXEC\n"
                                                          : "~300LOAD\n{Play}{Tape}RUN\n";
}

// A PMD 85's tape: the number and type of its first program. The tape has no motor control and may hold others behind it,
// so RUN is typed once the first has gone by at 1200 baud, with its leaders.
std::string pmd85_command(Bytes d, bool monitor, const std::string& wait) {
  constexpr std::size_t kNumber = 48;
  constexpr std::size_t kType = 49;
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  try {
    const auto blocks = devices::read_pmd85_tape(d);
    if (blocks.empty() || !blocks.front().header || blocks.front().data.size() <= kType) {
      return {};
    }
    const auto& header = blocks.front().data;
    const std::string number{kDigits[header[kNumber] >> 4], kDigits[header[kNumber] & 0x0F]};
    if (header[kType] == '?') {
      // only the monitor loads machine code, and BASIC has no way back to it
      return monitor ? wait + "MGLD " + number + "\n{Play}" : std::string{};
    }
    if (header[kType] != '>' || monitor || blocks.size() < 2) {
      return {};
    }
    constexpr std::size_t kLeaders = 350; // frames, with some to spare
    constexpr std::size_t kBitsPerByte = 11;
    constexpr std::size_t kBitsPerFrame = 1200 / 50;
    const auto frames = kLeaders + (header.size() + blocks[1].data.size()) * kBitsPerByte / kBitsPerFrame;
    return wait + "LOAD " + number + "\n{Play}~" + std::to_string(frames) + "RUN\n";
  } catch (const std::exception&) {
    return {};
  }
}

// A ZX81's P: its memory from 4009h. NXTLIN (4029h) is the line it goes on with, or D_FILE (400Ch), after the last
// line, for one that was saved by hand. A P81 has the tape's name before it, whose last character has bit 7 set; a P
// starts with a 0.
bool zx81_starts_itself(Bytes d) {
  if (!d.empty() && d[0] != 0) {
    const auto last = std::ranges::find_if(d, [](std::uint8_t c) { return (c & 0x80) != 0; });
    d = last == d.end() ? d : d.subspan(static_cast<std::size_t>(last - d.begin()) + 1);
  }
  const auto word = [&](std::size_t address) { return d[address - 0x4009] | d[address - 0x4008] << 8; };
  return d.size() < 0x80 || word(0x4029) != word(0x400C);
}

// A UT-88's, Micro-80's or Partner's tape: the monitor's command to run what it loaded, which starts at its first
// address.
std::string rk_command(Bytes d) {
  constexpr std::uint8_t kSync = 0xE6; // some files keep the end of the leader
  const std::size_t at = !d.empty() && d[0] == kSync ? 1 : 0;
  return d.size() < at + 2 ? std::string("G\n") : std::format("G{:X}\n", d[at] << 8 | d[at + 1]);
}

constexpr std::string_view kApple1Basic = "E2B3";

// Addresses with their dots and an R, or nothing. Each has four digits: the cassette interface's program shifts them
// into the address before, so that "4A.FFR" would be 004A to 4AFF.
std::string apple1_addresses(std::string_view text) {
  std::string out;
  for (const char character : text) {
    const auto letter = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    if (letter != ' ') {
      out += letter;
    }
  }
  if (out.empty() || out.find_first_not_of("0123456789ABCDEF.R") != std::string::npos ||
      out.find_first_of("0123456789") == std::string::npos) {
    return {};
  }
  if (out.back() != 'R') {
    out += 'R';
  }
  constexpr std::size_t kDigits = 4;
  std::string whole;
  std::string digits;
  for (const char character : out) {
    if (character != '.' && character != 'R') {
      digits += character;
      continue;
    }
    if (!digits.empty() && digits.size() < kDigits) {
      digits.insert(0, kDigits - digits.size(), '0');
    }
    whole += digits + character;
    digits.clear();
  }
  return whole;
}

// An Apple 1's monitor takes a tape's length and what to do with it only as addresses, so its tapes have them on the
// label, and their files in the name: "Life (1976)(Apple)[2000.21FFR, 2000R]", or "[4A.00FFR300.FFFR, E2B3R]" for a
// BASIC program, whose interpreter goes on at E2B3 with what is in memory.
Apple1Tape apple1_label(std::string_view name) {
  for (auto open = name.find('['); open != std::string_view::npos; open = name.find('[', open + 1)) {
    const auto close = name.find(']', open);
    if (close == std::string_view::npos) {
      break;
    }
    std::string label(name.substr(open + 1, close - open - 1));
    for (const std::string_view words : {"load at ", "enter at "}) {
      if (const auto at = label.find(words); at != std::string::npos) {
        label.erase(at, words.size());
      }
    }
    // the two are apart by a comma, or in some names by a full stop and a space
    const auto comma = std::min(label.find(','), label.find(". "));
    if (comma == std::string::npos) {
      continue;
    }
    Apple1Tape tape{apple1_addresses(label.substr(0, comma)), apple1_addresses(label.substr(comma + 1))};
    if (!tape.start.empty() && tape.ranges.find('.') != std::string::npos) {
      return tape;
    }
  }
  return {};
}

std::string apple1_script(std::string_view name, Bytes data, bool csw) {
  auto tape = apple1_label(name);
  if (tape.ranges.empty()) {
    tape = apple1_tape(apple2_records(data, csw));
  }
  if (tape.ranges.empty()) {
    return {};
  }
  const std::string run = tape.start.starts_with(kApple1Basic) ? "~60RUN\n" : "";
  // The tape runs before Return is pressed, as by hand: many recordings begin with a click or some noise, which a
  // program that is already listening takes for data. The tone before the data lasts ten seconds.
  return "~60C100R\n~30{}" + tape.ranges + "{Play}~150\n{Tape}~30{}" + tape.start + "\n" + run;
}

// A program put straight into memory only has to be started: where its text says, at BASIC when it has BASIC's zero
// page, or at its beginning.
std::string apple1_program_script(Bytes data) {
  constexpr std::uint16_t kBasicVariables = 0x4A;
  try {
    const auto program = devices::read_apple1_program(data);
    if (program.run) {
      return std::format("~60{{}}{:X}R\n", *program.run);
    }
    if (program.blocks.empty()) {
      return {};
    }
    const auto first = program.blocks.front().load;
    return first == kBasicVariables ? "~60E2B3R\n~60RUN\n" : std::format("~60{{}}{:X}R\n", first);
  } catch (const std::exception&) {
    return {};
  }
}

// A Z 9001's: BASIC's file (three equal bytes from D3 to D9, then its name) or one for the operating system, which is
// loaded and started by typing its name. Either then asks for the tape to be started, and waits for Enter.
std::string kc87_tape(Bytes data, std::string_view name) {
  std::vector<std::uint8_t> contents;
  try {
    contents = devices::kc_cas_contents(data, name);
  } catch (const std::exception&) {
    return {}; // inserting it said why
  }
  if (contents.size() < 16) {
    return {};
  }
  const bool basic = contents[0] >= 0xD3 && contents[0] <= 0xD9 && contents[1] == contents[0];
  std::string file;
  for (std::size_t i = basic ? 3 : 0; file.size() < 8 && contents[i] > ' ' && contents[i] < 0x7F; ++i) {
    file += static_cast<char>(contents[i]);
  }
  if (basic) {
    return "~120BASIC\n~60\n~60CLOAD\"" + file + "\"\n~20{Play}\n{Tape}~30RUN\n";
  }
  return "~120" + (file.empty() ? "PROGRAM" : file) + "\n~20{Play}\n";
}

// An NC100's card with a program, and a disk that an NC200's ROM starts: each has a mark, and the ROM a key with Function.
std::string nc100_media(Bytes data) {
  const auto marked = [&](std::size_t at, std::string_view mark) {
    return data.size() >= at + mark.size() && std::equal(mark.begin(), mark.end(), data.begin() + static_cast<std::ptrdiff_t>(at));
  };
  constexpr std::size_t kCardMark = 0x200;
  constexpr std::size_t kDiskMark = 4;
  if (marked(kCardMark, "NC100PRG")) {
    return "~300{Function+X}";
  }
  return marked(kDiskMark, "NCBOOT") ? "~300{Function+R}" : "";
}

// A Z88's card: the square key and the letter of its first application, which the card's front DOR (at 3FC0 in the last
// bank) leads to. A letter one of the built-in applications has already needs a Z before it.
std::string z88_card(Bytes data) {
  constexpr std::size_t kBank = 0x4000;
  constexpr std::size_t kFrontDor = 0x3FC0;
  constexpr std::string_view kBuiltIn = "ABCDEFPRSTVX";
  const std::size_t banks = data.size() / kBank; // a bank file has a few bytes more
  if (banks == 0 || data[banks * kBank - 2] != 'O' || data[banks * kBank - 1] != 'Z') {
    return {};
  }
  const std::size_t son = (banks - 1) * kBank + kFrontDor + 6;
  const std::size_t offset = (data[son] | (data[son + 1] << 8)) & (kBank - 1);
  const std::size_t from_top = 0x3F - (data[son + 2] & 0x3Fu);
  if (from_top >= banks) {
    return {};
  }
  const std::size_t dor = (banks - 1 - from_top) * kBank + offset;
  constexpr std::size_t kKeyLetter = 15;
  if (dor + kKeyLetter >= data.size() || data[dor + 9] != 0x83 || data[dor + 11] != '@') {
    return {};
  }
  const char letter = static_cast<char>(data[dor + kKeyLetter]);
  if (letter < 'A' || letter > 'Z') {
    return {};
  }
  const bool taken = kBuiltIn.find(letter) != std::string_view::npos;
  return std::string("~300{Square}") + (taken ? "Z" : "") + letter;
}

// The NEC PC-8201's, whose N82-BASIC has other words for the same, and no way to start a program as it loads.
std::string pc8201_file(std::string_view ext, Bytes data) {
  const std::string basic = "~120\n~60";
  if (one_of(ext, "wav csw")) {
    return basic + "CLOAD\n{Play}{Tape}RUN\n";
  }
  if (one_of(ext, "rom bin bx")) {
    // An option ROM with "AB" at &0040 starts itself; the others by the routine at 62394, told to call the ROM.
    constexpr std::size_t kMark = 0x40;
    const bool starts = data.size() > kMark + 1 && data[kMark] == 'A' && data[kMark + 1] == 'B';
    return starts ? "" : basic + "POKE 63911,1:EXEC 62394\n";
  }
  if (ext != "co") {
    return basic + "RUN\"COM:9N81XN\"\n";
  }
  constexpr std::size_t kHeader = 6;
  if (data.size() < kHeader) {
    return {};
  }
  const int load = data[0] | (data[1] << 8);
  const int start = data[4] | (data[5] << 8);
  return basic + "CLEAR 256," + std::to_string(load) + "\n~30BLOAD\"CAS:\"\n{Play}{Tape}EXEC " +
         std::to_string(start != 0 ? start : load) + "\n";
}

// A Model 100's files, from its menu, where BASIC is the first choice: a listing comes from the computer on its serial
// port at 19200 baud, and machine code from tape, once BASIC has left it room.
std::string m100_file(std::string_view ext, std::string_view model, Bytes data) {
  if (model.starts_with("PC8201")) {
    return pc8201_file(ext, data);
  }
  if (ext != "co") {
    return std::string("~120\n~60RUN\"COM:98N1E") + (model == "T200" ? "NN" : "") + "\"\n";
  }
  constexpr std::size_t kHeader = 6;
  if (data.size() < kHeader) {
    return {};
  }
  const int load = data[0] | (data[1] << 8);
  const int start = data[4] | (data[5] << 8);
  const std::string room = "~120\n~60CLEAR 256," + std::to_string(load) + "\n~30";
  return start != 0 ? room + "RUNM\"CAS:\"\n{Play}"
                    : room + "CLOADM\n{Play}{Tape}~30CALL " + std::to_string(load) + "\n";
}

// A listing for the PC-1500: the question about its new memory, each line, and RUN in the other mode. The signs that
// mean something to the typist are none of the machine's.
std::string pc1500_listing(Bytes data) {
  std::string script = "~250{Key CL}NEW{Key 0}\n";
  for (const std::uint8_t byte : data) {
    if (byte == '\r' || byte == '\n') {
      if (script.back() != '\n') {
        script += '\n';
      }
    } else if (byte >= ' ' && byte < 0x7F && byte != '{' && byte != '}' && byte != '~') {
      script += static_cast<char>(byte);
    }
  }
  if (script.back() != '\n') {
    script += '\n';
  }
  return script + "{Key MODE}RUN\n";
}

// ---- what a disk holds ----

struct DiskFile {
  std::string name, extension, kind;
  bool hidden = false;
};

std::vector<DiskFile> disk_files(Bytes data, std::string_view name) {
  std::vector<DiskFile> out;
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files) {
      return out;
    }
    for (const auto& file : medium.volumes.front().files->list()) {
      const auto dot = file.name.rfind('.');
      out.push_back({file.name.substr(0, dot), dot == std::string::npos ? "" : lower(file.name.substr(dot + 1)),
                     lower(file.kind), file.attributes.find("hidden") != std::string::npos});
    }
  } catch (const std::exception&) {
    out.clear(); // no disk that can be read: nothing to go by
  }
  return out;
}

// The first with one of these extensions ("-" for none) that is wanted.
const DiskFile* first_of(const std::vector<DiskFile>& files, std::string_view extensions, auto&& wanted) {
  const auto it = std::ranges::find_if(
      files, [&](const auto& f) { return one_of(f.extension.empty() ? "-" : f.extension, extensions) && wanted(f); });
  return it == files.end() ? nullptr : &*it;
}

// The letters and figures alone, to hold a file's name against an image's.
std::string letters(std::string_view text) {
  std::string out;
  for (const char c : lower(text)) {
    if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
      out += c;
    }
  }
  return out;
}

// The file its user would run: one of the names in `first_choices`, else the first of BASIC's, else the first that is
// code.
const DiskFile* main_file(const std::vector<DiskFile>& files, std::string_view basic, std::string_view code,
                          std::string_view first_choices) {
  for (const auto& f : files) {
    if (one_of(lower(f.name), first_choices)) {
      return &f;
    }
  }
  constexpr auto kAny = [](const DiskFile&) { return true; };
  const auto* file = first_of(files, basic, kAny);
  return file != nullptr ? file : first_of(files, code, kAny);
}

std::string risc_os_disk(Bytes data, std::string_view name, RiscOs system) {
  std::vector<media::FileEntry> files; // none where the disk can't be read: its folder is opened
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      files = medium.volumes.front().files->list();
    }
  } catch (const std::exception&) {
    files.clear();
  }
  return risc_os_script(files, name, system);
}

// A TI-74's cartridge: its programs are run by name. A list of them is under the name DIR, where there is one, and
// Learn Pascal is PASCAL. The names are in the cartridge backwards, as the machine compares them. On a TI-95, RUN
// offers the cartridge by the third key under the display.
std::string ti74_cartridge(Bytes data, bool ti95) {
  constexpr std::array<std::uint8_t, 2> kMark{0xA5, 0x5A};
  constexpr std::uint8_t kLast = 0x6A; // of a TI-95's
  if (ti95) {
    return !data.empty() && data.back() == kLast ? "~120{Key RUN}~60{F3}" : "";
  }
  if (data.size() < kMark.size() || !std::ranges::equal(data.first(kMark.size()), kMark)) {
    return {};
  }
  const auto holds = [&](std::string_view name) { return !std::ranges::search(data, name).empty(); };
  const std::string_view program = holds("LACSAP") ? "PASCAL" : holds("RID\x03") ? "DIR" : "";
  return program.empty() ? std::string{} : "~120{Clr}~30RUN \"" + std::string(program) + "\"\n";
}

std::string amstrad_disk(Bytes data, std::string_view name) {
  const auto files = disk_files(data, name);
  if (files.empty()) {
    return "~150|CPM\n"; // a disk of its own format, or CP/M's
  }
  constexpr std::size_t kTelling = 3; // letters
  const auto any = [](const DiskFile&) { return true; };
  const auto first = [](const DiskFile& f) { return one_of(lower(f.name), "disc disk"); };
  const auto named = [title = letters(name)](const DiskFile& f) {
    return f.name.size() >= kTelling && title.starts_with(letters(f.name));
  };
  // What CAT doesn't show is a part of the program, unless it shows nothing that runs.
  std::vector<DiskFile> shown;
  std::ranges::copy_if(files, std::back_inserter(shown), [](const DiskFile& f) { return !f.hidden; });
  if (first_of(shown, "bas bin -", any) == nullptr) {
    shown = files;
  }
  const DiskFile* file = first_of(shown, "bas bin -", first);
  file = file != nullptr ? file : first_of(shown, "bas -", named);
  file = file != nullptr ? file : first_of(shown, "bas", any);
  file = file != nullptr ? file : first_of(shown, "bin", named);
  file = file != nullptr ? file : first_of(shown, "bin -", any);
  return file == nullptr ? std::string{} : "~150RUN\"" + file->name + "\n";
}

// An HX-20's: a new machine is set up first (CTRL and the character with the code of @ at its menu, wherever the
// country has it, then a date), and BASIC is the menu's second choice. A listing comes from the computer on its serial
// port, a recording is a microcassette, and an option ROM is the third. A disk is the TF-20's, with the system on it.
std::string hx20_file(Bytes data, std::string_view name, std::string_view ext, std::string_view model,
                      std::string_view country) {
  const std::string key = model != "HX20E"                ? "@"
                          : country.starts_with("france")  ? "0"
                          : country.starts_with("germany") ? "Shift+3"
                                                           : "[";
  const std::string set_up = "~120{Ctrl+" + key + "}~60{}010184000000\n~120";
  if (one_of(ext, "rom bin")) {
    return set_up + "{}3";
  }
  const std::string basic = set_up + "{}2~120";
  if (!one_of(ext, "wav csw asc bas txt")) { // a disk, from which BASIC has loaded Disk BASIC
    const auto files = disk_files(data, name);
    const auto* file = main_file(files, "bas", "bas", "autoexec");
    return basic + (file != nullptr ? "~300RUN\"" + file->name + "\"\n" : "~300FILES\n");
  }
  if (one_of(ext, "wav csw")) {
    return basic + "WIND\n~60LOAD\n~60RUN\n";
  }
  return basic + "LOAD\"COM0:(68N2F)\",R\n";
}

// The Aleste starts MSX-DOS by itself; SHIFT held at the start gives Amstrad's BASIC, for a CPC's disk.
std::string aleste_disk(Bytes data, std::string_view name) {
  for (const auto& file : disk_files(data, name)) {
    if (lower(file.name) == "command" && file.extension == "com") {
      return {};
    }
  }
  constexpr std::string_view kWait = "~150";
  const auto script = amstrad_disk(data, name);
  return script.starts_with(kWait) ? "{SHIFT*150}~20" + script.substr(kWait.size()) : script;
}

// `coco`: a Color Computer or a clone of it, with Disk BASIC; else a Dragon with DragonDOS, whose RUN starts machine
// code as well. A disk of OS-9's, and a Dragon's with "OS" at its third sector, start with the DOS's own command.
std::string dragon_disk(Bytes data, std::string_view name, bool coco) {
  const std::string start = coco ? "~150DOS\n" : "~150BOOT\n";
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      constexpr std::uint64_t kStartSector = 2 * 256;
      const auto& volume = medium.volumes.front();
      const auto mark = volume.source->bytes(kStartSector, 2);
      if (volume.files->name().starts_with("OS-9") || (!coco && mark[0] == 'O' && mark[1] == 'S')) {
        return start;
      }
    }
  } catch (const std::exception&) {
    return start; // no disk that can be read
  }
  const auto files = disk_files(data, name);
  const auto* file = main_file(files, "bas", "bin", "autoexec");
  if (file == nullptr) {
    return start;
  }
  if (file->extension != "bin") {
    return "~150RUN\"" + file->name + "\n";
  }
  return coco ? "~150LOADM\"" + file->name + "\":EXEC\n" : "~150RUN\"" + file->name + ".BIN\n";
}

// A VZ DOS disk's first BASIC program: its directory starts in the first sector, after the mark &C3 &18 &E7 &FE, with
// entries of 16 bytes ("T:" and a name for BASIC's).
std::string vtech_disk(Bytes data) {
  constexpr std::array<std::uint8_t, 4> kMark{0xC3, 0x18, 0xE7, 0xFE};
  constexpr std::size_t kSector = 154, kEntry = 16, kEntries = 8, kName = 8;
  const auto first = data.first(std::min(data.size(), kSector));
  const auto mark = std::ranges::search(first, kMark);
  const auto entries = std::span(mark.end(), first.end());
  for (std::size_t i = 0; i < kEntries && (i + 1) * kEntry <= entries.size(); ++i) {
    const auto e = entries.subspan(i * kEntry, kEntry);
    if (e[0] != 'T' || e[1] != ':') {
      continue;
    }
    std::string file(e.begin() + 2, e.begin() + 2 + kName);
    file.erase(file.find_last_not_of(' ') + 1);
    if (!file.empty() && std::ranges::all_of(file, [](char c) { return c >= ' ' && c <= 'Z' && c != '"'; })) {
      return "~250RUN\"" + file + "\"\n";
    }
  }
  return "~250DIR\n";
}

// A Datapak in an Organiser's slot B. A pack for the first model adds its work to those that MODE goes round, after the
// clock, ENTER, OFF and CALC. One for the II puts itself into the main menu, just before Off, or else has OPL programs to be run.
std::string psion_pack(Bytes data, std::string_view model) {
  if (model == "ORG1") {
    return "~150{Key On}~60{Key Mode}~60{Key Mode}~60{Key Mode}~60{Key Mode}";
  }
  const std::string menu = model.starts_with("LZ") ? "~150{Key Exe}~100" : "~150"; // past the choice of a language
  if (devices::psion_pack_installs(data)) {
    return menu + "{Key Left}~5{Key Left}~10{Key Exe}";
  }
  const auto program = devices::psion_main_program(data);
  return program ? menu + "{Key P}~40{Key R}~40{Key Mode}~20" + *program + "~10{Key Exe}" : std::string{};
}

// A Solid State Disk in a Psion's first drive. The pocket ones find what is on it when "Install" is told of that drive:
// the program becomes the first in the list and Enter opens it. The Workabouts and HCs run a disk's own start-up file,
// and an MC has a disk's programs on its desktop, after two questions that a machine with an empty memory asks.
std::string psion_disk(std::string_view model, std::string_view rom) {
  if (model.starts_with("mc")) {
    return "~900\n~100\n";
  }
  if (model.starts_with("hc") || model.starts_with("workabout")) {
    return {};
  }
  const bool slow_start = one_of(model, "3c 3mx siena");
  const std::string ready =
      rom == "1.91m" || rom == "1.80m" ? "~700\n~900" : (slow_start ? "~1200" : "~1000"); // past its languages
  return ready + "{Psion+I}~80{Down}~20{Left}~20\n~200\n";
}

// A file for a Hunter comes by its serial port: its memory is made ready for files, the page of what it receives set to the
// other computer's speed and to eight bits, and then the file is asked for. BRK ends it, as nothing in the file does.
std::string hunter_file(Bytes data, std::string_view name, std::string_view rate) {
  constexpr std::size_t kLongestName = 8;
  constexpr std::size_t kBitsSent = 10; // to a byte
  const auto dot = name.rfind('.');
  const auto cleaned = [](std::string_view text, std::size_t longest) {
    std::string out;
    for (const char c : text) {
      if (std::isalnum(static_cast<unsigned char>(c)) != 0 && out.size() < longest) {
        out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
      }
    }
    return out;
  };
  const std::string stem = cleaned(name.substr(0, dot), kLongestName);
  const std::string ext = dot == std::string_view::npos ? std::string{} : cleaned(name.substr(dot + 1), 3);
  const std::map<std::string_view, std::string_view> kFrom1200{
      {"300", "{Key Down}~30{Key Down}~30"},
      {"600", "{Key Down}~30"},
      {"1200", ""},
      {"2400", "{Key Up}~30{Key Up}~30"},
      {"4800", "{Key Up}~30{Key Up}~30{Key Up}~30"},
  };
  const auto speed = kFrom1200.find(rate);
  if (stem.empty() || speed == kFrom1200.end()) {
    return {};
  }
  const std::size_t frames = 150 + data.size() * kBitsSent * 50 / std::stoul(std::string(rate));
  std::string script = "~400{Key Enter}~100FORMAT\n~60Y\n~150COMS\n~60\n~60" + std::string(speed->second) +
                       "{Key Right}~20{Key Right}~20{Key Up}~30{Key Up}~30{Key Up}~30\n~60INP 999 " + stem + "." + ext +
                       "\n~100{Send File}~" + std::to_string(frames) + "{Key Shift+Key Esc}~50";
  if (ext == "HBA") {
    script += "BAS\n~50LOAD \"" + stem + "\"\n~" + std::to_string(50 + data.size() / 20) + "RUN\n";
  } else if (ext == "COM") {
    script += stem + "\n";
  }
  return script;
}

// A disc for the Torch Z80 Communicator: *CPN starts its CP/M, at whose prompt the one program, or the one of the disc's
// own name, is named.
std::string torch_disc(Bytes data, std::string_view name) {
  const auto programs = devices::torch_cpn_programs(data);
  std::string stem(name.substr(0, name.rfind('.')));
  std::ranges::transform(stem, stem.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  const auto own = std::ranges::find(programs, stem);
  const bool one = programs.size() == 1;
  return "~100*CPN\n" + (one || own != programs.end() ? "~400" + (one ? programs.front() : *own) + "\n" : std::string{});
}

// An Einstein's disk stops at Xtal DOS's prompt: its game is the one program on it, beside Infocom's two for setting up.
std::string einstein_disk(Bytes data, std::string_view name) {
  std::string program;
  for (const auto& file : disk_files(data, name)) {
    if (file.extension != "com" || file.name == "SEIN40" || file.name == "SEIN80") {
      continue;
    }
    if (!program.empty()) {
      return {}; // a collection: its user chooses
    }
    program = file.name;
  }
  return program.empty() ? std::string{} : "~350" + program + "\n"; // (the prompt is there after 200 to 300)
}

// A Korvet's disk starts its CP/M by itself; the one program on it, if there is only one, is then named at the prompt.
std::string korvet_disk(Bytes data, std::string_view name) {
  std::string program;
  for (const auto& file : disk_files(data, name)) {
    if (file.extension != "com") {
      continue;
    }
    if (!program.empty()) {
      return {}; // a collection: its user chooses
    }
    program = file.name;
  }
  return program.empty() ? std::string{} : "~800" + program + "\n";
}

// A Luxor ABC's: the only BASIC program on the disk, or the one that a disk of several starts with, or the one that lists
// its files. A disk without ABC-DOS's directory (CP/M's) starts by itself.
std::string abc_disk(Bytes data, std::string_view name, bool abc80) {
  const auto files = disk_files(data, name);
  std::vector<const DiskFile*> programs;
  for (const auto& file : files) {
    const bool plain = std::ranges::all_of(file.name, [](unsigned char c) { return std::isalnum(c) != 0; });
    if (plain && file.extension == "bac") {
      programs.push_back(&file);
    }
  }
  const DiskFile* chosen = programs.size() == 1 ? programs.front() : nullptr;
  for (const std::string_view choice : {"start", "meny", "menu", "lib"}) {
    const auto found = std::ranges::find_if(programs, [&](const DiskFile* file) { return lower(file->name) == choice; });
    if (chosen == nullptr && found != programs.end()) {
      chosen = *found;
    }
  }
  if (chosen == nullptr) {
    return {};
  }
  return abc80 ? "~200RUN \"" + chosen->name + "\"\n" : "~300RUN " + chosen->name + "\n";
}

// The words in brackets of a TOSEC name, which for a BBC disk say what to run: "(1984)(Micro Power)[a][STOCK]".
bool named_by(std::string_view name, std::string_view file) {
  const auto dot = file.rfind('.'); // "D.STOCK" is in the directory D
  return lower(name).find("[" + lower(file) + "]") != std::string::npos ||
         (dot != std::string_view::npos && named_by(name, file.substr(dot + 1)));
}

// A Sord M5's. The Brno board's own disk starts from its ROM's menu, and has its programs on drive C. On an FD-5's,
// BASIC-F starts *BOOT* by itself; the first program on another is loaded and run.
std::string m5_disk(Bytes data, std::string_view name, bool brno) {
  if (brno) {
    return "~150\n~100\n~250DIR C:\n";
  }
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      const auto files = medium.volumes.front().files->list();
      if (std::ranges::any_of(files, [](const auto& file) { return file.name == "*BOOT*"; })) {
        return "";
      }
      if (const auto program = std::ranges::find(files, "BASIC", &media::FileEntry::kind); program != files.end()) {
        return "~200OLD \"" + program->name + "\"\n~300RUN\n";
      }
    }
  } catch (const std::exception&) {
    // damaged: whatever is on it can be tried by hand
  }
  return ""; // BASIC-F has no command that lists a disk
}

// An Acorn System's disk, laid out as the BBC's: Break starts one that has a boot option; from another, its BASIC is
// run, or without one its catalogue is shown.
std::string acorn_system_disk(Bytes data) {
  constexpr std::size_t kCount = 0x105;  // eight times the files that there are
  constexpr std::size_t kOption = 0x106; // in bits 5 and 4
  if (data.size() < 0x200) {
    return {};
  }
  if ((data[kOption] >> 4 & 3) != 0) {
    return "~60{Break}";
  }
  for (std::size_t at = 8; at <= data[kCount] && at + 8 <= 0x100; at += 8) {
    std::string name;
    for (std::size_t i = 0; i < 7 && data[at + i] > ' ' && data[at + i] < 0x7F; ++i) {
      name += static_cast<char>(data[at + i]);
    }
    if (name == "FPBASIC" || name == "SBASIC1") {
      return "~100" + name + "\n";
    }
  }
  return "~100CAT\n";
}

// Acorn's DFS. Break with Shift runs !BOOT, if the disk has one and its option says so.
std::string acorn_disk(Bytes data, std::string_view name) {
  const std::string boot = "~60{Shift+Break+}";
  struct Entry {
    std::string name;
    unsigned run = 0;
    bool basic = false;
  };
  std::vector<Entry> files;
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files ||
        !medium.volumes.front().files->name().starts_with("Acorn DFS")) {
      return boot;
    }
    for (const auto& file : medium.volumes.front().files->list()) {
      Entry entry{file.name};
      if (const auto run = file.kind.find("run &"); run != std::string::npos) {
        std::from_chars(file.kind.data() + run + 5, file.kind.data() + file.kind.size(), entry.run, 16);
      }
      // BASIC's by its address, or by its first line: 0D, its number, its length, and 0D again after it
      const auto start = medium.volumes.front().files->read(file).bytes;
      entry.basic = (entry.run & 0xFFFF) == 0x8023 || (entry.run & 0xFFFF) == 0x801F ||
                    (start.size() > 4 && start[0] == 0x0D && start[3] > 3 && start[3] < start.size() && start[start[3]] == 0x0D);
      files.push_back(std::move(entry));
    }
  } catch (const std::exception&) {
    return boot;
  }
  if (std::ranges::any_of(files, [](const Entry& f) { return lower(f.name) == "!boot"; })) {
    const bool option = data.size() > 0x106 && (data[0x106] >> 4 & 3) != 0;
    return option ? boot : "~100*EXEC !BOOT\n";
  }
  auto it = std::ranges::find_if(files, [&](const Entry& f) { return named_by(name, f.name); });
  if (it == files.end()) {
    it = std::ranges::find_if(files, &Entry::basic);
  }
  if (it == files.end()) {
    it = std::ranges::find_if(files, [](const Entry& f) { return f.run != 0; });
  }
  if (it == files.end()) {
    return boot;
  }
  return it->basic ? "~100CHAIN\"" + it->name + "\"\n" : "~100*RUN " + it->name + "\n";
}

// A UEF for the BBC and the Electron: a file saved "locked" can only be started with *RUN, as machine code is.
std::string acorn_tape(Bytes data, std::string_view name, std::string_view core) {
  bool code = false;
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      const auto files = medium.volumes.front().files->list();
      code = !files.empty() && files.front().attributes.find("locked") != std::string::npos;
    }
  } catch (const std::exception&) {
    code = false; // no files that can be read: the machine says what it finds
  }
  return std::string(core == "bbcmicro" ? "~100*TAPE\n" : "~100") + (code ? "*RUN \"\"\n" : "CHAIN\"\"\n") + "{Play}";
}

// An Aquarius's machine code is on a tape as the contents of an array, which a program in BASIC loads and calls. Here
// that is done by hand: the array, CLOAD*, and USR's address (at 14340) seven bytes past the array's (at 14552), where
// its header ends. The carry is worked out, since POKE takes no more than 255.
std::string aquarius_tape(Bytes data) {
  constexpr std::size_t kSync = 13; // twelve times FF, and 00
  constexpr std::string_view kArray = "######";
  constexpr std::size_t kElement = 4; // bytes
  const std::size_t start = kSync + kArray.size();
  if (data.size() < start + kElement || !std::ranges::equal(data.subspan(kSync, kArray.size()), kArray)) {
    return "~150\n~60CLOAD\n~30\n{Play}{Tape}RUN\n"; // Return for "Press RETURN key to start"
  }
  // They run at 3978h, where the length of their own loader puts the array. Without it, where the variables begin
  // (38D6h) is moved up: X takes six bytes and the array's heading seven.
  return std::format("~150\n~60POKE14550,107\nPOKE14551,57\nCLEAR\nX=0\nDIM "
                     "A({})\n~90CLOAD*A\n~30\n{{Play}}{{Tape}}POKE14340,(PEEK(14552)+7)AND255\n"
                     "POKE14341,PEEK(14553)-(PEEK(14552)>248)\nX=USR(0)\n",
                     (data.size() - start) / kElement - 1); // the first is number 0
}

// A Commodore disk's first program: the first of its files, or by its name where a file that is no program comes first.
// The Pentagon's menu ends with TR-DOS, whose RUN alone starts the file "boot". Capitals count in its names.
std::string trdos_disk(Bytes data, std::string_view name, std::string_view model) {
  std::string script = "~350"; // the Hobbit starts at TR-DOS's prompt
  const std::string call = "T{Caps Shift+Symbol Shift}L15616\n~150"; // RANDOMIZE USR 15616, to an interface's ROM
  if (model == "Pentagon128") {
    for (int line = 0; line < 4; ++line) {
      script += "{Caps Shift+6}~10";
    }
    script += "\n~150";
  } else if (one_of(model, "ZXSpectrum16 ZXSpectrum48")) {
    script = "~130" + call;
  } else if (one_of(model, "ZXSpectrum128 ZXSpectrum128Plus2")) {
    script = "~160{Caps Shift+6}~10{Caps Shift+6}~10{Caps Shift+6}~10\n~120" + call; // the menu's 48 BASIC
  } else if (model == "Scorpion256") {                                               // the menu's last line, 48 TR-DOS
    script = "~200{Caps Shift+6}~10{Caps Shift+6}~10{Caps Shift+6}~10{Caps Shift+6}~10\n~250";
  } else if (model == "Kay1024") {
    script = "~150\n~200"; // its menu's first line
  } else if (model == "Profi") {
    script = "~1300{Caps Shift+6}~10\n~250"; // (this TR-DOS starts "boot" itself)
  } else if (model != "Hobbit") {
    script = "~250{Down Cursor}~10\n~250"; // the ATM Turbos' menu: its second line
  }
  script += 'R';
  std::string first;
  for (const auto& file : disk_files(data, name)) {
    if (file.extension != "b") {
      continue; // not a BASIC program
    }
    if (file.name == "boot") {
      return model == "Profi" ? script.substr(0, script.size() - 1) : script + "\n";
    }
    if (first.empty()) {
      first = file.name;
    }
  }
  if (first.empty()) {
    return {};
  }
  script += '"';
  for (const char c : first) {
    script += c >= 'A' && c <= 'Z' ? std::string("{Caps Shift+") + c + "}" : std::string(1, c);
  }
  return script + "\"\n";
}

// An Atom's disk: its DOS is called, and runs the first program in BASIC, which loads the others. Small letters, as in
// "runme", are typed with Shift.
// A Spectrum's name for a file, as it is typed: its capitals count.
std::string spectrum_name(std::string_view name) {
  std::string typed;
  for (const char c : name) {
    typed += c >= 'A' && c <= 'Z' ? std::string("{Caps Shift+") + c + "}" : std::string(1, c);
  }
  return typed;
}

// An Opus Discovery's: RUN alone starts the disk's "run", and any other program needs its name.
std::string opus_disk(Bytes data, std::string_view name) {
  std::string first;
  for (const auto& file : disk_files(data, name)) {
    if (file.name == "run") {
      return "~130R\n";
    }
    if (first.empty() && file.kind.starts_with("basic")) {
      first = file.name;
    }
  }
  return first.empty() ? "" : "~130J*\"m\";1;\"" + spectrum_name(first) + "\"\n";
}

// A +D's or DISCiPLE's: RUN loads the DOS, if the disk has it, and then what is called "auto...", if anything is.
std::string mgt_disk(Bytes data, std::string_view name) {
  bool system = false, starts_itself = false;
  std::string first;
  for (const auto& file : disk_files(data, name)) {
    const auto called = lower(file.name);
    system = system || called.starts_with("+sys") || called.starts_with("system");
    starts_itself = starts_itself || called.starts_with("auto");
    if (first.empty() && file.kind.starts_with("basic")) {
      first = file.name;
    }
  }
  if (!system) {
    return {}; // it wants another disk first
  }
  return starts_itself || first.empty() ? "~130R\n" : "~130R\n~450Jd1\"" + spectrum_name(first) + "\"\n";
}

std::string atom_disk(Bytes data, std::string_view name) {
  const std::string dos = "~150*DOS\n";
  constexpr std::string_view kRunsBasic = "run &CE86";
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files) {
      return dos;
    }
    const auto files = medium.volumes.front().files->list();
    auto it = std::ranges::find_if(files, [&](const auto& f) { return f.kind.find(kRunsBasic) != std::string::npos; });
    if (it == files.end()) {
      it = files.begin();
    }
    if (it == files.end()) {
      return dos;
    }
    std::string script = dos + "~50*RUN ";
    const auto dot = it->name.find('.'); // after the directory, which is a space on the Atom
    for (const char c : it->name.substr(dot == std::string::npos ? 0 : dot + 1)) {
      const bool small = c >= 'a' && c <= 'z';
      script += small ? std::string("{Shift+") + static_cast<char>(c - 'a' + 'A') + "}" : std::string(1, c);
    }
    return script + "\n";
  } catch (const std::exception&) {
    return dos;
  }
}

// A Commodore disk's first program, loaded and run. What is asked for is "*" unless another kind of file comes first.
std::string commodore_disk(Bytes data, std::string_view name, bool c128) {
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      const auto files = medium.volumes.front().files->list();
      const auto first = std::ranges::find(files, "PRG", &media::FileEntry::kind);
      if (first == files.end()) {
        return {};
      }
      if (first != files.begin() && first->name.find('{') == std::string::npos) {
        return c128 ? "~200RUN\"" + first->name + "\"\n" : "~200LOAD\"" + first->name + "\",8\n~300RUN\n";
      }
    }
  } catch (const std::exception&) {
    return {};
  }
  return c128 ? "~200RUN\"*\"\n" : "~200LOAD\"*\",8\n~300RUN\n";
}

// The SuperPET's menu takes a program's name with its drive: one of Waterloo's languages, whose names are in capitals, or
// the loader of Super-OS/9, which is in small letters (that a PET shows as other signs).
std::string superpet_disk(Bytes data, std::string_view name) {
  constexpr auto kLanguages =
      std::to_array<std::string_view>({"BASIC", "APL", "FORTRAN", "PASCAL", "COBOL", "EDIT", "DEVELOPMENT"});
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files) {
      return {};
    }
    for (const auto& file : medium.volumes.front().files->list()) {
      if (file.name == "{6F}{73}9") {
        return "~200disk/0.os9\n";
      }
      if (std::ranges::find(kLanguages, file.name) != kLanguages.end()) {
        std::string keys = "~200disk/0.";
        for (const char letter : file.name) {
          keys += std::string("{Shift+") + letter + "}";
        }
        return keys + "\n";
      }
    }
  } catch (const std::exception&) {
    return {};
  }
  return {};
}

// An SVI tape's first block is named after a leader and a sync byte, by ten of its kind: as on the MSX, a program in
// BASIC, one in machine code, or a listing.
std::string svi_tape(Bytes data) {
  constexpr std::size_t kLeaderBytes = 16;
  constexpr std::uint8_t kSync = 0x7F;
  constexpr std::uint8_t kCode = 0xD0;
  constexpr std::uint8_t kText = 0xEA;
  const std::uint8_t kind =
      data.size() > kLeaderBytes + 1 && data[kLeaderBytes] == kSync ? data[kLeaderBytes + 1] : std::uint8_t{0};
  if (kind == kCode) {
    return "~200BLOAD\"CAS:\",R\n{Play}";
  }
  return kind == kText ? "~200RUN\"CAS:\"\n{Play}" : "~200CLOAD\n{Play}{Tape}RUN\n";
}

// The Poisk's ROM loads the file whose name is typed, and offers to start it. It can't start one of BASIC, which isn't in
// the machine: the name isn't typed then.
std::string poisk_tape(Bytes d, std::string_view ext) {
  std::string script = "~700{F1}";
  try {
    const auto file = devices::decode_pc_tape(ext == "wav"   ? devices::read_wav(d)
                                              : ext == "csw" ? devices::read_csw(d)
                                                             : devices::read_tzx(d));
    if (file && !file->is_basic()) {
      script += "~50";
      for (const char letter : file->name) {
        const bool capital = letter >= 'A' && letter <= 'Z';
        script += capital ? std::string("{Left Shift+") + letter + "}" : std::string(1, letter);
      }
      script += "\n~50\n{Play}{Tape}\n"; // the recorder is on; and the program may start
    }
  } catch (const std::exception&) {
    return script;
  }
  return script;
}

// The MC-1000 has a command for BASIC and one for the games, which start themselves.
std::string mc1000_tape(Bytes d) {
  std::optional<devices::Mc1000TapeFile> file;
  try {
    if (devices::is_wav(d)) {
      file = devices::decode_mc1000_tape(devices::read_wav(d));
    } else if (devices::is_mc1000_cas(d)) {
      file = devices::read_mc1000_cas(d);
    }
  } catch (const std::exception&) {
    file.reset();
  }
  return file && !file->is_basic() ? "~150TLOAD\n{Play}" : "~150LOAD\n{Play}{Tape}RUN\n";
}

// Whether an SPC-1000's BASIC program loads the rest of its tape: by LOAD at the start of a statement, or by the ROM's
// routines for a heading (&0027) and its data (&002A).
bool spc1000_loads_more(Bytes program) {
  constexpr std::uint8_t kLoad = 0xAB;
  constexpr std::size_t kLineStart = 4;                                       // the line's length and its number
  constexpr std::array<std::uint8_t, 3> kHeadingRoutine = {0x11, 0x27, 0x00}; // 11: a number in hexadecimal follows
  constexpr std::array<std::uint8_t, 3> kDataRoutine = {0x11, 0x2A, 0x00};
  if (!std::ranges::search(program, kHeadingRoutine).empty() && !std::ranges::search(program, kDataRoutine).empty()) {
    return true;
  }
  std::size_t line = 0;
  while (line + kLineStart < program.size()) {
    const std::size_t length = program[line] | (std::size_t{program[line + 1]} << 8);
    if (length <= kLineStart || length > program.size() - line) {
      break;
    }
    for (std::size_t at = line + kLineStart; at < line + length; ++at) {
      if (program[at] == kLoad && (at == line + kLineStart || program[at - 1] == ':')) {
        return true;
      }
    }
    line += length;
  }
  return false;
}

// An SPC-1000's tape. LOAD takes one file, whatever its kind, and many games are a BASIC program with its machine code
// before or after it: all of them have to be in before RUN.
std::string spc1000_tape(Bytes d) {
  constexpr std::uint8_t kCode = 1;
  constexpr std::uint16_t kBasicProgram = 0x7C9D;
  int loads = 0;
  bool basic = false;
  if (devices::spc1000_tape_form(d) != devices::Spc1000TapeForm::None) {
    for (const auto& file : devices::spc1000_tape_files(devices::spc1000_tape_bits(d))) {
      if (file.type != kCode) {
        if (basic) {
          break; // the next program on the tape
        }
        basic = true;
      }
      ++loads;
      if (file.type != kCode && spc1000_loads_more(file.data)) {
        break;
      }
      if (!basic && file.load <= kBasicProgram) {
        break; // code over BASIC's own memory starts by itself, and loads what else it needs
      }
    }
  }
  std::string script = "~60B~150LOAD\n{Play}";
  for (int load = 1; load < loads; ++load) {
    script += "{Tape}LOAD\n";
  }
  return basic || loads == 0 ? script + "{Tape}RUN\n" : script;
}

// The Commodore 65 runs a disk's AUTOBOOT.C65 by itself. From any other disk, its first program: BASIC 10's RUN takes
// a name.
std::string c65_disk(Bytes data, std::string_view name) {
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files) {
      return {};
    }
    const auto files = medium.volumes.front().files->list();
    if (std::ranges::any_of(files, [](const auto& file) { return lower(file.name).starts_with("autoboot.c6"); })) {
      return {};
    }
    const auto first = std::ranges::find(files, "PRG", &media::FileEntry::kind);
    if (first == files.end() || first->name.find('{') != std::string::npos) {  // (a sign that can't be typed)
      return {};
    }
    return "~400RUN\"" + first->name + "\"\n";
  } catch (const std::exception&) {
    return {};
  }
}

// A 1541's disk, in the C65's serial drive. Such disks are mostly the C64's, so they run in C64 mode; BASIC 10 runs a
// program that starts where its own programs do.
std::string c65_serial_disk(Bytes data, std::string_view name, const std::string& unit) {
  std::string first = "*";
  bool basic10 = false;
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      const auto& volume = *medium.volumes.front().files;
      const auto files = volume.list();
      const auto program = std::ranges::find(files, "PRG", &media::FileEntry::kind);
      if (program == files.end()) {
        return {};
      }
      if (program != files.begin() && program->name.find('{') == std::string::npos) {
        first = program->name;
      }
      const auto start = volume.read(*program).bytes;
      basic10 = start.size() > 2 && start[0] == 0x01 && start[1] == 0x20;
    }
  } catch (const std::exception&) {
    return {};
  }
  if (basic10) {
    return "~400RUN\"" + first + "\",U" + unit + "\n";
  }
  return "~400GO64\n~60Y\n~200LOAD\"" + first + "\"," + unit + ",1\n~300RUN\n";
}

// ---- HP's Series 80 ----

// A LIF disk: its one program is run, or its programs are listed. The machine starts one called Autost itself.
std::string hp_disk(Bytes data, std::string_view name, bool hp86) {
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files) {
      return {};
    }
    std::vector<std::string> programs;
    for (const auto& file : medium.volumes.front().files->list()) {
      if (file.name == "Autost") {
        return {};
      }
      if (file.kind == "HP-80 BASIC") {
        programs.push_back(file.name);
      }
    }
    if (programs.empty()) {
      return {};
    }
    // the HP-86B and HP-87XM look for a program to start for fifteen seconds, and then has the disk as its mass storage
    const std::string start = hp86 ? "~1000" : "~300MASS STORAGE IS \":D700\"\n~200";
    return start + (programs.size() == 1 ? "LOAD \"" + programs.front() + "\"\n~600RUN\n" : std::string("CAT\n"));
  } catch (const std::exception&) {
    return {};
  }
}

// ---- an IBM PC's disks ----

// How many frames a PC takes from power-on until DOS, on the diskette in drive A, asks for the date. The memory test
// takes the most of it. Each is somewhat more than was seen with vitrine-cli, since what is typed too early is lost.
int pc_frames_to_dos(const emu::SettingsValues& sync, std::string_view model) {
  const auto number = [&](const char* key) { return std::stoi(sync.get_string(key)); };
  const bool searches_disk = one_of(model, "5150 5160 pc1512 pc1640 m24 es1840 to16") && sync.get_string("hard_disk") != "none";
  const int disk_adapter = searches_disk ? 2000 : 0;
  if (model == "5150") {
    return 4500 + disk_adapter;
  }
  if (model == "5160") {
    return (sync.get_string("bios_5160") == "1986" ? 3000 : 4500) + disk_adapter;
  }
  if (model == "pcjr") {
    return 1200 + number("ram_pcjr") * 5 / 2;
  }
  if (model.starts_with("mbc55")) {
    return 1100;
  }
  if (model == "tandy2000") {
    return 1350;
  }
  if (model == "1000sx") {
    return 2300;
  }
  if (model == "pc1512") {
    return 2400 + disk_adapter;
  }
  if (model == "5170") {
    return 1300 + number("ram_5170") * 4 / 5;
  }
  if (model == "at286") {
    return 400 + number("ram_at") * 5 / 8;
  }
  if (model == "at386" || model == "at486") {
    return 1500;
  }
  if (model == "1000tx") {
    return 1200;
  }
  if (model == "1000tl" || model == "1000sl2") {
    return 900;
  }
  if (model == "pc1640") {
    return 1900 + disk_adapter;
  }
  if (model == "m24") {
    return 1400 + disk_adapter;
  }
  if (model.starts_with("es184") || model.starts_with("iskra")) {
    return 4500 + (sync.get_string("hard_disk_in_bios") != "none" && model != "es1840" ? 1000 : 0);
  }
  return 4500 + disk_adapter; // the slowest of them
}

// Whether a disk has DOS on it. Some games only keep its two files' places, with zeros in them or what starts with the
// INT 20h that ends a program.
bool has_dos(const media::FilingSystem& disk, const std::vector<media::FileEntry>& files) {
  bool command = false;
  bool bios = false;
  for (const auto& file : files) {
    const std::string name = lower(file.name);
    command = command || name == "command.com";
    if (name == "ibmbio.com" || name == "io.sys" || name == "ibmio.com" || name == "msbio.com") {
      const auto start = disk.read(file).bytes;
      bios = start.size() > 1 && start[0] != 0 && !(start[0] == 0xCD && start[1] == 0x20);
    }
  }
  return command && bios;
}

// The program on a disk with files of these kinds that the image is named for, or the only one there is. Nothing if
// that doesn't settle it: the prompt is there for the user.
std::string program_on(const std::vector<media::FileEntry>& files, std::string_view image, std::string_view kinds) {
  constexpr std::string_view kNotTheGame = "command ibmbio ibmdos ibmio msbio msdos install uninstal setup config";
  const std::string title = letters(image);
  std::string named;
  std::string only;
  int programs = 0;
  for (const auto& file : files) {
    const auto dot = file.name.rfind('.');
    if (file.folder || dot == std::string::npos || !one_of(lower(file.name.substr(dot + 1)), kinds)) {
      continue;
    }
    const std::string program = file.name.substr(0, dot);
    if (one_of(lower(program), kNotTheGame)) {
      continue;
    }
    if (program != only) { // a batch file beside the program of its name is the same one to DOS
      ++programs;
      only = program;
    }
    constexpr std::size_t kTelling = 3; // letters
    if (program.size() >= kTelling && program.size() > named.size() && title.starts_with(letters(program))) {
      named = program;
    }
  }
  return !named.empty() ? named : programs == 1 ? only : std::string{};
}

// DOS starts by itself from a disk that has it, and asks for the date and the time where no AUTOEXEC.BAT is there to be
// done instead. The Tandy 1000 HX has a DOS in its ROM, so there any disk will do.
std::string pc_disk(Bytes data, std::string_view name, const emu::SettingsValues& sync, std::string_view model) {
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files ||
        !medium.volumes.front().files->name().starts_with("FAT")) {
      return {}; // one that starts in its own way
    }
    const auto& disk = *medium.volumes.front().files;
    const auto files = disk.list();
    const std::string program = program_on(files, name, "bat com exe");
    const std::string run = program.empty() ? std::string{} : program + "\n";
    if (model == "1000hx") {
      return "~1700{Esc}~100 " + run; // a menu, which Escape leaves for the prompt; a space there does no harm
    }
    const bool automatic =
        std::ranges::any_of(files, [](const media::FileEntry& f) { return lower(f.name) == "autoexec.bat"; });
    if (automatic || !has_dos(disk, files)) {
      return {};
    }
    return "~" + std::to_string(pc_frames_to_dos(sync, model)) + "\n~60\n~60 " + run;
  } catch (const std::exception&) {
    return {}; // no disk that can be read: nothing to go by
  }
}

// TRSDOS on the Model III and 4, and LDOS, ask for the date and the time, and then do the disk's AUTO command. Where it
// has none, the program is named for them. A disk whose TRSDOS had the questions taken out is left alone.
std::string trs80_disk(Bytes data, std::string_view name) {
  constexpr std::string_view kPartOfTheSystem = "basic convert xfersys lpc memtest patch backup format log repair";
  // TRSDOS 1.3: LD HL,"Enter Date"; CALL 021Bh, which prints it; LD HL,the answer; CALL the input
  constexpr std::array<std::uint8_t, 12> kAsks = {0x21, 0x2D, 0x51, 0xCD, 0x1B, 0x02,
                                                  0x21, 0x3B, 0x51, 0xCD, 0x84, 0x4F};
  constexpr std::string_view kLdosAsks = "Date ?";
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files ||
        !medium.volumes.front().files->name().starts_with("TRSDOS") ||
        (std::ranges::search(data, kAsks).empty() &&
         std::ranges::search(data, kLdosAsks, {}, [](std::uint8_t c) { return static_cast<char>(c); }).empty())) {
      return {};
    }
    const auto& disk = *medium.volumes.front().files;
    std::string run;
    if (disk.startup_command().empty()) {
      auto files = disk.list();
      std::erase_if(files, [&](const media::FileEntry& f) {
        return !f.attributes.empty() || one_of(lower(f.name.substr(0, f.name.find('/'))), kPartOfTheSystem);
      });
      for (auto& file : files) {
        std::ranges::replace(file.name, '/', '.');
      }
      run = program_on(files, name, "cmd");
    }
    return "~600{}07/01/83\n~60{}12:00:00\n" + (run.empty() ? "" : "~200" + run + "\n");
  } catch (const std::exception&) {
    return {}; // no disk that can be read: nothing to go by
  }
}

// The program among these files with its extension, in small letters, as program_on() finds it.
std::string st_program(const std::vector<media::FileEntry>& files, std::string_view image) {
  const std::string program = lower(program_on(files, image, "prg tos app"));
  for (const auto& file : files) {
    const std::string whole = lower(file.name);
    if (!program.empty() && !file.folder &&
        (whole == program + ".prg" || whole == program + ".tos" || whole == program + ".app")) {
      return whole;
    }
  }
  return {};
}

// The same in the only folder that has programs, on a disk with none in its root: "folder\\program.prg".
std::string st_program_in_folder(const media::FilingSystem& disk, const std::vector<media::FileEntry>& root,
                                 std::string_view image) {
  const auto is_program = [](const media::FileEntry& file) {
    const std::string whole = lower(file.name);
    return !file.folder && (whole.ends_with(".prg") || whole.ends_with(".tos") || whole.ends_with(".app"));
  };
  if (std::ranges::any_of(root, is_program)) {
    return {};
  }
  std::string found;
  int folders = 0;
  for (const auto& folder : root) {
    if (!folder.folder) {
      continue;
    }
    const auto files = disk.list(&folder);
    if (std::ranges::any_of(files, is_program)) {
      ++folders;
      if (const auto program = st_program(files, image); !program.empty()) {
        found = lower(folder.name) + "\\" + program;
      }
    }
  }
  return folders == 1 ? found : std::string{};
}

// TOS starts a disk's boot sector or the programs in its AUTO folder. Any other program waits on the desktop.
std::string st_disk(Bytes data, std::string_view name, const emu::SettingsValues& sync, std::string_view model) {
  constexpr std::size_t kSector = 512;
  constexpr unsigned kBoots = 0x1234;         // the sum of a boot sector's words
  constexpr std::uint64_t kLargest = 4 << 20; // a hard disk has a desktop file of its own
  if (sync.get_string("port0") != "mouse") {
    return {};
  }
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (medium.volumes.empty() || !medium.volumes.front().files || !medium.volumes.front().source ||
        !medium.volumes.front().files->name().starts_with("FAT") || medium.volumes.front().source->size() > kLargest) {
      return {};
    }
    std::array<std::uint8_t, kSector> boot{};
    medium.volumes.front().source->read(0, boot);
    unsigned sum = 0;
    for (std::size_t i = 0; i < boot.size(); i += 2) {
      sum += boot[i] * 256U + boot[i + 1];
    }
    if ((sum & 0xffff) == kBoots) {
      return {};
    }
    const auto& disk = *medium.volumes.front().files;
    const auto files = disk.list();
    std::string program = st_program(files, name);
    if (program.empty()) {
      program = st_program_in_folder(disk, files, name);
    }
    const std::string rom =
        sync.get_string(model.ends_with("ste") ? (model == "megaste" ? "megaste_rom" : "ste_rom") : "rom");
    StDesk desk;
    desk.desktop = rom == "emutos"                ? StDesktop::EmuTos
                   : rom == "100" || rom == "102" ? StDesktop::Tos1
                   : rom.starts_with("2")         ? StDesktop::Tos2
                                                  : StDesktop::Tos14;
    desk.mono = sync.get_string("monitor") != "colour";
    desk.memory_test = desk.desktop == StDesktop::Tos2;
    return st_desktop_script(disk, program, desk);
  } catch (const std::exception&) {
    return {}; // no disk that can be read
  }
}

// A TV-Computer's .cas file holds a program that starts once it is loaded, or one that waits for RUN.
bool tvc_starts_itself(Bytes file) {
  constexpr std::size_t kAutostart = 0x84;
  return file.size() <= kAutostart || file[kAutostart] != 0;
}

// The disk's one program, the one it is named for, or the one whose name begins all the others' (CASTLE, CASTLE1 ...).
std::string tvc_program(const std::vector<media::FileEntry>& files, std::string_view image) {
  if (auto found = program_on(files, image, "cas"); !found.empty()) {
    return found;
  }
  std::vector<std::string> programs;
  for (const auto& file : files) {
    if (!file.folder && lower(file.name).ends_with(".cas")) {
      programs.push_back(file.name.substr(0, file.name.size() - 4));
    }
  }
  const auto shortest = std::ranges::min_element(programs, {}, &std::string::size);
  const bool first_of_all = shortest != programs.end() && std::ranges::all_of(programs, [&](const std::string& other) {
                              return other.starts_with(*shortest);
                            });
  return first_of_all ? *shortest : std::string{};
}

// A TV-Computer's disk: with the HBF card fitted, BASIC's LOAD reads from it. Where the program isn't plain, VT-DOS
// shows what there is; a name typed there loads and runs.
std::string tvc_disk(Bytes data, std::string_view name) {
  constexpr std::string_view kToBasic = "~500 ~300"; // the title waits for a key
  try {
    const auto medium = media::open_medium({data.begin(), data.end()}, std::string(name));
    if (!medium.volumes.empty() && medium.volumes.front().files) {
      const auto& disk = *medium.volumes.front().files;
      const auto files = disk.list();
      if (const std::string program = tvc_program(files, name);
          !program.empty() && program.find('~') == std::string::npos) { // (a ~ can't be typed: it is a script's own)
        const auto file =
            std::ranges::find(files, lower(program + ".cas"), [](const media::FileEntry& f) { return lower(f.name); });
        const bool starts = file == files.end() || tvc_starts_itself(disk.read(*file).bytes);
        return std::string(kToBasic) + "LOAD \"" + program + "\"\n" + (starts ? "" : "~400RUN\n");
      }
    }
  } catch (const std::exception&) {
    // no files to be seen
  }
  return std::string(kToBasic) + "EXT 2\n~150DIR\n";
}

// The bytes on a sound recording of a MULTI 8's tape, as a CMT has them, or none. It is at 600 baud or 1200.
std::vector<std::uint8_t> multi8_recording(Bytes data) {
  for (const int baud : {600, 1200}) {
    auto bytes = recorded_bytes(data, baud);
    constexpr std::array<std::uint8_t, 8> kMark{0xD3, 0xD3, 0xD3, 0xD3, 0xD3, 0xD3, 0xD3, 0xD3};
    if (from_mark(bytes, kMark) || from_mark(bytes, std::array<std::uint8_t, 1>{0x3A})) {
      return bytes;
    }
  }
  return {};
}

// A MULTI 8's CMT: machine code for the monitor, 3A and the address it goes to, high byte first, or BASIC. Where more
// follows the first part, that part is a loader for the rest, and it is started from BASIC with the motor running.
// CLOAD has to be given the file's name.
std::string multi8_tape(Bytes data) {
  constexpr std::size_t kNameAt = 10; // after as many D3s
  constexpr std::size_t kNameSize = 6;
  if (data.size() > kNameAt + kNameSize && data[0] == 0xD3) {
    std::string name;
    for (const std::uint8_t character : data.subspan(kNameAt, kNameSize)) {
      if (character == 0) {
        break;
      }
      name += static_cast<char>(character);
    }
    return "~200CLOAD\"" + name + "\"\n{Play}{Tape}RUN\n";
  }
  if (data.size() < 8 || data[0] != 0x3A) {
    const auto bytes = multi8_recording(data);
    return bytes.empty() ? std::string{} : multi8_tape(bytes);
  }
  constexpr std::string_view kDigits = "0123456789ABCDEF";
  std::string address;
  for (const std::uint8_t byte : data.subspan(1, 2)) {
    address += kDigits[byte >> 4];
    address += kDigits[byte & 0x0F];
  }
  std::size_t end = 4;
  while (end + 1 < data.size() && data[end + 1] != 0) {
    end += std::size_t{data[end + 1]} + 3;
  }
  const bool more = end + 3 + 16 < data.size();
  return "~200MON\n~20R\n{Play}{Tape}" +
         (more ? "{Ctrl+B}~30DEFUSR=&H" + address + ":MOTOR:A=USR(0)\n" : "G" + address + "\n");
}

// A PHC-25's CSAVE file. The machine first asks how many pages the screen has. A program that names page 2 in its
// SCREEN commands, after the mode, stops with an error if it has only one. A file of another kind is not a program but
// one's picture or data.
std::string phc25_file(Bytes data) {
  constexpr std::uint8_t kScreenCommand = 0x9F;
  if (data.size() < devices::kPhcHeaderSize || data[0] != devices::kPhcBasic) {
    return {};
  }
  bool second_page = false;
  bool parameters = false;
  bool after_mode = false;
  for (const std::uint8_t byte : data.subspan(devices::kPhcHeaderSize)) {
    if (byte == kScreenCommand) {
      parameters = true;
      after_mode = false;
      continue;
    }
    parameters = parameters && (byte == ' ' || byte == ',' || (byte >= '0' && byte <= '9'));
    after_mode = parameters && (after_mode || byte == ',');
    second_page = second_page || (after_mode && byte == '2');
  }
  return std::string("~100{") + (second_page ? "2" : "1") + "}\n~100CLOAD\n{Play}{Tape}RUN\n";
}

// ---- the plain cases ----

struct Loading {
  std::string_view core;
  std::string_view models; // the models it is for, between spaces; empty: all
  std::string_view extensions;
  std::string_view script;
};
constexpr std::string_view kTapes = "c10 mtx run tap tzx pzx csw wav cas cdt uef tsx k7 k5 t77 p6 p6t t88 cmt mzf mzt m12 mtw cpf apt";
// Dumps of a disk's tracks, which start as any other image of the disk does.
constexpr std::string_view kDumps = "hfe scp mfi raw ctr hxcstream mfm ipf td0 imd udi fdi";
constexpr std::string_view kSectorImages[] = {"dsk", "img", "imd", "d88", "fdd", "ldf", "fd"};
constexpr Loading kLoading[] = {
    {"zxspectrum", "ZXSpectrum16 ZXSpectrum48", kTapes, "~110J\"\"\n"},
    // the clones' ROMs keep Sinclair's keywords, and take up to four seconds to test their memory
    {"zxspectrum",
     "MicrodigitalTK90X MicrodigitalTK95 InvesSpectrumPlus DidaktikGama DidaktikM DidaktikKompakt Elwro800Junior "
     "HC85 HC90 HC91 HC2000 Byte Leningrad",
     kTapes, "~250J\"\"\n"},
    {"zxspectrum", "Cobra", kTapes, "~60{Key B*10}~600J\"\"\n"}, // (B: BASIC, once its EPROMs are checked)
    // from TR-DOS to BASIC, then NEW: TR-DOS's variables move BASIC's programs up, and loaders in them expect their
    // place
    {"zxspectrum", "Hobbit", kTapes, "~350Y\n~50A\n~250J\"\"\n"},
    // the KAY's menu goes round: up from its first line is the last, the 48K's BASIC
    {"zxspectrum", "Profi", kTapes, "~1300{Caps Shift+7}~10{Caps Shift+7}~10{Caps Shift+7}~10\n~150J\"\"\n"},
    {"zxspectrum", "Kay1024", kTapes, "~150{Caps Shift+7}~10\n~200J\"\"\n"},
    // the Turbos' menus: the 48K's BASIC is the last line
    {"zxspectrum", "AtmTurbo1", kTapes,
     "~250{Down Cursor}~10{Down Cursor}~10{Down Cursor}~10{Down Cursor}~10\n~250J\"\"\n"},
    {"zxspectrum", "AtmTurbo2 AtmTurbo2Plus", kTapes,
     "~250{Down Cursor}~10{Down Cursor}~10{Down Cursor}~10\n~250J\"\"\n"},
    {"zxspectrum", "ZXSpectrum16 ZXSpectrum48", "mdr", "~120R\n"}, // RUN: the Interface 1 loads "run" from Microdrive 1
    {"zxspectrum", "", kTapes, "~160\n"},                          // the menu's first line: Tape Loader
    {"zxspectrum", "ZXSpectrum128Plus3", "dsk ipf hfe scp mfi fdi", "~160\n"},
    {"samcoupe", "", "dsk mgt sad sdf td0 img sbt", "~150{F9}"},
    {"samcoupe", "", kTapes, "~150{F7}"},
    {"amstradcpc", "CPC464 CPC464Spanish CPC472 CPC472Spanish CPC464Plus", kTapes, "~150RUN\"\n~30 "},
    {"amstradcpc", "Aleste520EX", kTapes, "{SHIFT*150}~20|TAPE\nRUN\"\n~30 "}, // SHIFT: Amstrad's BASIC
    {"amstradcpc", "", kTapes, "~150|TAPE\nRUN\"\n~30 "},                      // away from its disk drive
    {"bbcmicro", "", "adf adl adm ads fsd", "~60{Shift+Break+}"},
    {"bbcmicro", "", kTapes, "~100*TAPE\nCHAIN\"\"\n"},
    {"electron", "", "adf adl adm ads fsd", "~60{Shift+Break+}"},
    {"electron", "", kTapes, "~100CHAIN\"\"\n"},
    {"mtx", "", kTapes, "~150LOAD \"\"\n"},
    {"aquariusplus", "", "img", "~200\n"}, // the same prompt; then a card's own "autoexec"
    {"aquariusplus", "", "caq wav csw", "~200\n~60CLOAD\n~30\n"},
    {"microbee", "mbee", "mbp", "~150EDASM\n"}, // its one PAK was the assembler
    {"microbee", "mbeeic", "mbp", "~150PAK0\n"},
    {"microbee", "mbeepc85", "mbp", "~150W"}, // the menu's "PAK 0"
    {"microbee", "mbee mbeeic", "mbn", "~150NET\n"},
    {"microbee", "mbeepc85", "mbn", "~150B~60NET\n"},                  // the menu has only Telcom's later ones
    {"microbee", "mbee mbeeic mbeepc85", "tap wav csw", "~150LOAD\n"}, // it starts what it has loaded
    {"kc85", "", "kcc kcb tap tp2 kcm sss 853 854 855 wav csw", "~400LOAD\n"},
    {"kc85", "", "img dsk edsk td0 imd hfe scp mfi ipf a2r raw",
     "~450JUMP FC\n"}, // the D004, by its place among the modules
    {"nascom", "", "cas tap wav csw", "~150R\n"},
    {"super80", "super80r super80v", "imd dsk td0", "~150{Start Disk}"},
    // Caps Shift at the start is for the card's boot.$c. TR-DOS moves BASIC's programs up, where many a tape's own
    // loader doesn't work: RETURN, then RANDOMIZE USR 0 takes it out.
    {"tsconf", "", "img", "{Left Shift*60}"},
    {"tsconf", "", kTapes, "~200Y\n~50T{Left Shift+Right Shift}L0\n~120J\"\"\n"},
    {"osi", "", "lod wav csw", "~180{Shift Lock}M~30L~5"}, // the monitor's load
    {"specialist", "", "rks rk", "~100R\n"},
    {"megadrive", "", "mmi", "~300{P1 A*10}"},             // the player's screen, with the hand on its Play button
    {"megadrive", "", "iso cue chd", "~700{P1 Start*10}"}, // the BIOS's own screen comes first
    {"neogeocd", "top front", "iso cue chd", "~950{P1 Start*10}"}, // once the player has looked at the disc
    {"cdi", "", "iso cue chd", "~700{P1 Button 1*10}"},            // the pointer is on "Play CD-i" to begin with
    {"zx81", "tk85", kTapes, "~380J\"\"\n"},                       // its ROM looks at 48K of memory first
    {"zx81", "tk85", "p 81 p81", "~380J\"\"\n"},
    {"zx81", "ringo470", kTapes, "~200A\"\"\n"}, // LOAD is on another key
    {"zx81", "ringo470", "p 81 p81", "~200A\"\"\n"},
    {"zx81", "", kTapes, "~200J\"\"\n"},
    {"zx81", "", "p 81 p81", "~200J\"\"\n"},
    {"zx80", "", kTapes, "~150W\n"},
    {"zx80", "", "o p", "~150W\n"},
    {"atom", "", kTapes, "~100*RUN\"\"\n"},
    {"enterprise", "", kTapes, "~500 ~150{F1}"},
    {"enterprise", "", "dsk img com bas zip", "~500 ~250{F1}"},
    // Disk BASIC has two questions, and Philips' CP/M waits to be told to start
    {"p2000t", "P2000M", "dsk img bin imd hfe scp mfi", "~600\n~60\n"},
    {"pet", "", kTapes, "~200{Left Shift+Run Stop}"},
    {"pet", "", "t64", "~200{Left Shift+Run Stop}"},
    {"cbm2", "", "d64 d80 d82", "~600DLOAD\"*\"\n~600RUN\n"},
    {"pet", "", "prg", "~250RUN\n"}, // the core puts it in memory
    {"vtech", "", kTapes, "~120CRUN\n"},
    {"vtech", "", "cvz", "~120CRUN\n"},
    {"ql", "thor8", "dsk img hfe scp mfi hdf", "~1250{F1}"}, // the same choice, after 640K has been tested
    {"ql", "", "mdv mdi dsk img hfe scp mfi", "~500{F1}"},   // the monitor, not the television; it then looks for BOOT
    {"lynx", "96K 128K", "ldf", "~200XROM\n~100EXT DIR\n"},  // its files: which to load is the user's to say
    {"mz", "", kTapes, "~200L\n"},
    {"mc10", "", kTapes, "~100CLOAD\n"},
    {"compucolor", "", "ccvf", "~120\n~90{Auto}"}, // to the RAM question, then the key that runs the disk's MENU
    // the title waits for a controller's key, then CLOAD asks for the tape and waits for Return
    {"apf", "", kTapes, "~60{P1 Enter}~60CLOAD\n~90\n"},
    {"pcengine", "", "mmi", "~300{P1 Run*12}"}, // the player's screen
    {"pcengine", "", "cue iso chd", "~150{P1 Run*12}"},
    {"thomson", "TO8 TO8D TO9 TO9+", "fd sap hfe", "~300B"}, // the menu's BASIC 512, which starts AUTO.BAT
    {"thomson", "TO7 TO7/70", "fd sap hfe", "~200{1}"},
    {"vg5000", "", kTapes, "~200CLOAD\n"},
    {"galaksija", "", "gtp gal wav csw", "~100OLD\n"},
    {"sc3000", "", kTapes, "~150LOAD\n"},
    {"pv2000", "", kTapes, "~200{Key 0}~20\n~180LOAD\n"}, // its menu's BASIC
    // past the title and down to the menu's BASIC, which the Japanese models lack
    {"tutor", "Tutor", kTapes, "~150{Key Space}~90{Key Down}~40\n~300LOAD\n"},
    {"applix", "", kTapes, "~1800tload\n"}, // it tests its memory first
    {"sc3000", "", "bit", "~150LOAD\n"},
    {"bit90", "", kTapes, "~800LOAD\n~60Y{Play}{Tape}RUN\n"}, // after its start-up picture; it asks READY?
    {"pc88", "", kTapes, "~200CLOAD\n"},
    {"fm7", "", kTapes, "~200RUN\"\"\n"},
    {"dragonbeta", "", "dmk vdk hfe dsk imd td0 scp mfi",
     "~900{8}4/12/01 10:00:00\n"}, // OS-9 loads by itself, and asks the time
    // Ctrl held at power-on drops the pretend second drive, whose memory some games load over. Then "Enter date", which
    // a disk without AUTOEXEC asks.
    {"msx", "", "dsk", "{Ctrl*400}~200\n"},
    {"tvc", "", kTapes, "~500 ~100 LOAD\n"},  // the title waits for a key; a space before a command does no harm
    {"sol20", "", "svt wav csw", "~100XE\n"}, // SOLOS runs the tape's motor
    {"primo", "", "ptp pri wav csw", "~150LOAD\n"},
    {"abc80", "", kTapes, "~150RUN CAS:\n"},
    {"abc80", "", "bac", "~200RUN\n"},
    {"abc800", "", kTapes, "~200RUN CAS:\n"},
    {"abc800", "", "bac", "~250RUN\n"},
    {"alphatronic", "", kTapes, "~150CLOAD\n"},
    // the CE-150 tries its pens first; CL and NEW0 answer a new memory's question; RUN is a command of the RUN mode
    {"pc1500", "", kTapes, "~250{Key CL}NEW{Key 0}\nCLOAD\n{Play}{Tape}{Key MODE}RUN\n"},
    {"alphatronic", "", "dsk img td0 imd hfe", "~450\n"}, // Disk BASIC asks "How many files"; CP/M takes an empty line
    {"nabu", "", "chd hdd", "~300{3}~100{Go}"},           // and from the hard disk
    {"nabu", "", "img dsk td0 imd hfe", "~300{2}~100{Go}"}, // the ROM's menu: from the floppy disk, which is in
    {"rm380z", "", "img dsk imd td0 hfe scp mfi", "~100B"},
    {"rx78", "", "wav csw", "~130MON\n~20L\n~20\n"},               // the monitor's load, for the first file on the tape
    {"ibmpc", "pcjr", kTapes, "~1600LOAD \"CAS1:\",R\n"},          // a program in BASIC
    {"ibmpc", "5150", kTapes, "~4600LOAD \"CAS1:\",R\n"},          // after the test of 640K
    {"poisk", "ms1502", kTapes, "~2500B\n~200LOAD \"CAS1:\",R\n"}, // no disk; its BASIC cartridge
    {"poisk", "", kTapes, "~700{F1}"},                             // poisk_tape
    {"x07", "", "cas k7 wav csw", "~200CLOAD\n"},
    {"phc25", "", "wav csw", "~100{1}\n~100CLOAD\n"},    // to "Screen ?" first
    {"mz2500", "", "mzt mtw mzf wav csw", "~300C"},      // the IPL finds no disk and asks: F or C
    {"fp1100", "", "wav csw", "~250RUN \"CAS0:(F)\"\n"}, // a BASIC program at 1200 baud; machine code needs LOADM
    // a program file is in memory soon after BASIC has started
    {"comx35", "", "comx hex", "~230\n~120RUN\n"}, // a key ends the title
    {"comx35", "", "img imd td0 hfe", "~230\n~60DOS CAT\n"},
    {"comx35", "", kTapes, "~230\n~60PLOAD\n"},
    {"pecom", "", "pecom hex", "~150RUN\n"},
    {"pecom", "", kTapes, "~100PLOAD\n"},
    {"tmc600", "", "tmc600 hex", "~110C~120RUN\n"}, // C: a cold start
    {"tmc600", "", kTapes, "~110C~60PLOAD\n"},
    {"osborne", "executive", "cpm dsk img imd td0 hfe d88 scp mfi", "~350\n"}, // after its self-test
    {"osborne", "", "cpm dsk img imd td0 hfe d88 scp mfi", "~200\n"}, // the ROM asks for Return before it reads drive A
    {"xerox820", "820ii", "imd td0 dsk img hfe scp mfi", "~120L\n"},
    {"xerox820", "bigboard", "imd td0 dsk img hfe scp mfi", "~60\n~60B\n"}, // the monitor waits for Return first
    {"xerox820", "", "imd td0 dsk img hfe scp mfi", "~120A\n"},
    {"zorba", "", "imd td0 dsk img hfe scp mfi", "~60\n"}, // the ROM asks for Return before it reads drive A
    // the ROM asks for a key before it reads drive A, after its tests
    {"bondwell", "bw2", "imd cqm td0 dsk img hfe scp mfi", "~200 "},
    {"bondwell", "bw12", "imd cqm td0 dsk img hfe scp mfi", "~450 "},
    {"bondwell", "", "imd cqm td0 dsk img hfe scp mfi", "~1500 "},
    {"cortex", "", "dsk", "~150BOOT\n"},
    {"poly1", "poly1-34 polydev", "dsk", "~600A\n~200\n"}, // any initials and no password
    {"poly1", "", "dsk", "~600A"},
    {"uknc", "", "dsk img", "~250{1}\n"},    // the start menu's disk
    {"uknc", "", "bin rom", "~250{2}\n"},    // and its cartridge
    {"uknc", "", "wav csw", "~250{5}\n~50"}, // and its tape
    // Enter answers the questions about disk drives and files
    {"pasopia", "pasopia7", kTapes, "~300\n~100\n~150CLOAD\n"},
    {"pasopia", "", kTapes, "~300\n~150CLOAD\n"},
    {"vector06", "", "bas cas wav csw", "{Key F1+Key Lock+Key Load}{Key F1*100}~20{Play}{Tape}{Lock+Reset}"},
    {"vector06", "", "fdd", "~100{Lock+Load}~200{Lock+Reset}"}, // the boot ROM reads the disk, then lets it start
    {"kc87", "", "dsk edsk hfe imd img td0", "~150BOOT\n"},
    {"hector", "", "he2 he7 he8 hmd img", "~160{4}"}, // DISQUETTE in the ROM's menu
    // The BASIC that reads a disk's first sector, in the menus of the ones with drives
    {"pc6001", "pc6001mk2sr", "d88 88d dsk img", "~200{6}"},
    {"pc6001", "pc6601sr", "d88 88d dsk img", "~900{F5}"},
    {"pc6001", "pc6601", "d88 88d dsk img", "~400{5}"},
    {"crvision", "laser2001 manager", kTapes, "~150CLOAD\n"},
    {"bk", "bk-0010 bk-0010-01", "bkd img dsk",
     "~250S160000\n"}, // the monitor's "go" to the disk ROM; a BK-0011M goes itself
};

// A Radio-86RK's tape file starts with its program's address, which is where it starts, after the monitor's I has read
// it. A few begin with the tape's sync byte. BASIC's own files are read by BASIC.
std::string radio86rk_tape(Bytes data) {
  if (!data.empty() && data[0] == 0xE6) {
    data = data.subspan(1);
  }
  if (data.size() < 4 || (data[0] == 0xD3 && data[1] == 0xD3)) {
    return {};
  }
  return std::format("~150I\n{{Play}}{{Tape}}G{:02X}{:02X}\n", data[0], data[1]);
}

// A PK-01's tape file: its type says which command reads it.
std::string lviv_tape(Bytes data) {
  constexpr std::string_view kSignature = "LVOV/2.0/";
  constexpr std::string_view kExtension =
      "ras{ir"; // new commands for BASIC, on the tape before a program that wants them
  constexpr std::size_t kType = kSignature.size(), kHeader = kType + 1 + kExtension.size();
  constexpr std::uint8_t kCode = 0xD0, kBasic = 0xD3;
  if (data.size() <= kHeader) {
    return "";
  }
  const auto type = data[kType];
  // the parts of a program follow each other on one tape
  const auto next = std::search(data.begin() + kHeader, data.end(), kSignature.begin(), kSignature.end());
  if (next == data.end()) {
    return type == kCode ? "~400BLOAD\"\",R\n{Play}" : type == kBasic ? "~400CLOAD\"\"\n{Play}{Tape}RUN\n" : "";
  }
  // The leaders and pauses of a recording, and its bytes: 11 bits of 1.24 ms each.
  constexpr double kLeaders = 9.5, kByte = 0.01365;
  const auto seconds = [&](std::ptrdiff_t bytes) {
    return "{Tape@" + std::to_string(std::lround(std::ceil(kLeaders + kByte * static_cast<double>(bytes)))) + "}";
  };
  const auto first = next - data.begin() - static_cast<std::ptrdiff_t>(kHeader);
  if (type == kBasic) {
    return "~400CLOAD\"\"\n{Play}" + seconds(first) + "RUN\n";
  }
  const bool extended = std::ranges::equal(data.subspan(kType + 1, kExtension.size()), kExtension) &&
                        data.end() - next > static_cast<std::ptrdiff_t>(kType) && next[kType] == kBasic;
  // The first part draws its picture, and may want Enter, before it listens for the next: unless it says that the
  // recorder must run on ("НЕ ВЫКЛЮЧАЙТЕ", in the machine's letters).
  constexpr std::string_view kNextPart = "{Stop Tape}~2500{Key Enter}~60{Play}", kRunsOn = "HE ByKl`~AjTE";
  const bool runs_on = std::search(data.begin(), next, kRunsOn.begin(), kRunsOn.end()) != next;
  return type != kCode ? ""
         : extended    ? "~400BLOAD\"\",R\n{Play}" + seconds(first) + "CLOAD\"\"\n{Tape}RUN\n"
         : runs_on     ? "~400BLOAD\"\",R\n{Play}"
                       : "~400BLOAD\"\",R\n{Play}" + seconds(first) + std::string(kNextPart);
}

// A CP/M program put on a made card: the Small Computer Monitor's CPM command loads CP/M from the card, and CP/M runs
// the program by its name at the A> prompt. The made card holds eight letters of the name, in capitals.
std::string rc2014_cpm_program(std::string_view name, std::string_view model) {
  if (model != "pro" && model != "mini") {
    return {};
  }
  std::string base(name);
  if (const auto slash = base.find_last_of("/\\"); slash != std::string::npos) {
    base.erase(0, slash + 1);
  }
  if (const auto dot = base.rfind('.'); dot != std::string::npos) {
    base.erase(dot);
  }
  base = base.substr(0, 8);
  for (char& c : base) {
    if (c >= 'a' && c <= 'z') {
      c = static_cast<char>(c - 'a' + 'A');
    }
  }
  return "~120cpm\n~450" + base + "\n";
}

// An RC2014's BASIC as text: the core puts the text into the terminal's input at the line's own speed once the
// firmware is at its prompt, and the RTS handshake holds it back while BASIC's buffer is full. The script answers the
// boot question and waits long enough for BASIC to take every line, then runs the program.
std::string rc2014_basic(Bytes data, std::string_view model) {
  if (model == "zed") {
    return {}; // RomWBW's machines have CP/M, not Microsoft BASIC
  }
  // The core starts streaming the text 200 frames after it goes in; the script answers the boot question first,
  // waits for the streaming to end, then runs the program.
  const std::uint64_t paste_frames = 80 + data.size() / 6;
  if (model == "pro") {
    // the Small Computer Monitor's "basic", then Return at BASIC's "Memory top ?"
    return "~80basic\n~60\n~" + std::to_string(24 + paste_frames) + "RUN\n";
  }
  // the BASIC of the switchable ROM: Return at "Memory top?"
  return "~80\n~" + std::to_string(132 + paste_frames) + "RUN\n";
}

// A Nascom's .nas is lines of "1000 21 00 08 ...": the program starts at the first one's address.
std::string nascom_snapshot(Bytes data) {
  constexpr unsigned kRom = 0xC000; // what goes higher is BASIC's or an extension's
  std::string address;
  for (const auto c : data.first(std::min<std::size_t>(data.size(), 4))) {
    address += static_cast<char>(c);
  }
  unsigned at = 0;
  const auto end = address.data() + address.size();
  const auto read = std::from_chars(address.data(), end, at, 16);
  return address.size() == 4 && read.ec == std::errc{} && read.ptr == end && at < kRom ? "~150E" + address + "\n" : "";
}

// A NAS-DOS disk, from its ROM: what starts by itself with ]U, or a program of the name the Advanced Video Card's
// demonstration has, or else the list of its files. CP/M's boot ROM needs nothing typed.
std::string nascom_disk(Bytes data) {
  using devices::NasDos;
  if (!devices::is_nas_dos_disk(data, data.size())) {
    return "";
  }
  const auto track = data.first(NasDos::kDirectoryEnd);
  const std::string_view code(reinterpret_cast<const char*>(track.data()), NasDos::kSector);
  // Many disks have the same short program there, which starts one called MENU, if there is one.
  const bool starts = static_cast<std::uint8_t>(code[0]) != 0xFF &&
                      (code.find("No menu program") == std::string_view::npos || devices::nas_dos_has(track, "MENU"));
  return std::string("~150ED000\n~100") + (starts                                  ? "]U\n"
                                           : devices::nas_dos_has(track, "RUN ME") ? "]E:RUN ME\n"
                                                                                   : "]D\n");
}

// An ExelDOS disk, at the DOS's prompt: nothing if its INIT.SYS runs a program; the one program it has, a game in machine
// code by the disk's EXEC or one in BASIC from the cartridge; or else the list of its files. An Exeltel has the cartridge on
// another page, and its DOS doesn't find BASIC by itself, so INIT.SYS can't start a program in BASIC there.
std::string exeldos_disk(Bytes data, std::string_view model) {
  const bool exeltel = model == "Exeltel";
  const auto disk = devices::exeldos_sectors(data);
  if (disk.empty()) {
    return "";
  }
  const auto files = devices::exeldos_files(disk);
  const auto named = [&](std::string_view name, std::string_view extension) {
    return std::ranges::find_if(files,
                                [&](const auto& file) { return file.name == name && file.extension == extension; });
  };
  const std::string prompt = exeltel ? "~1500" : "~900";
  const auto basic = [&](std::string_view name) {
    return prompt + (exeltel ? "ROM 6" : "ROM 4") + "\n~200\nLOAD {SHIFT}{3}100." + std::string(name) +
           ".BAS{SHIFT}{3}\n~900\nRUN\n";
  };
  if (const auto init = named("INIT", "SYS"); init != files.end()) {
    const auto lines = devices::exeldos_read(disk, *init);
    const std::string text(lines.begin(), lines.end());
    if (const auto run = text.find("RUN="); run != std::string::npos) {
      constexpr std::string_view kLoadRun = "RUN=LOADRUN ";
      if (!exeltel || !text.substr(run).starts_with(kLoadRun)) {
        return "";
      }
      const auto name = text.substr(run + kLoadRun.size());
      return basic(name.substr(0, name.find_first_of(std::string_view(". \r\n\0", 5))));
    }
  }
  const auto only = [&](std::string_view extension) {
    const auto is = [&](const auto& file) { return file.extension == extension; };
    return std::ranges::count_if(files, is) == 1 ? std::ranges::find_if(files, is)->name : std::string();
  };
  if (const auto name = only("BIN"); !name.empty() && named("EXEC", "OBJ") != files.end()) {
    return prompt + "EXEC " + name + "\n";
  }
  if (const auto name = only("BAS"); !name.empty()) {
    return basic(name);
  }
  return prompt + "DIR\n";
}

// A Nascom's .cas: machine code, which the monitor's R reads, or a program for the ROM BASIC, behind BASIC's own
// header. The text after the last block is what starts it ("E1000"); without one the first block's address does.
std::string nascom_tape(Bytes data) {
  constexpr std::uint8_t kBasicMark = 0xD3;
  constexpr std::ptrdiff_t kBasicMarks = 3;
  constexpr std::size_t kCommandArea = 16;
  if (data.size() > kCommandArea && std::ranges::count(data.first(kBasicMarks), kBasicMark) == kBasicMarks) {
    return "~150J\n~100\n~60CLOAD\n{Play}{Tape}RUN\n";
  }
  std::string end;
  for (const auto c : data.last(std::min(data.size(), kCommandArea))) {
    end += static_cast<char>(c);
  }
  if (const auto at = end.rfind('E'); at != std::string::npos && end.ends_with('\r')) {
    const auto last = end.find_first_not_of("0123456789ABCDEF", at + 1);
    if (last > at + 1) {
      return "~150R\n{Play}{Tape}" + end.substr(at, last - at) + "\n";
    }
  }
  try {
    return std::format("~150R\n{{Play}}{{Tape}}E{:X}\n", devices::read_nascom_cas(data).front().address);
  } catch (const std::exception&) {
    return {};
  }
}

// A PC-6001 asks how many pages of screen memory to set aside; TOSEC's names have it: "[Mode 1, Page 2]". The mode is
// the BASIC that the later models' menu starts.
std::string pc6001_tape(std::string_view name, bool menu) {
  const auto digit = [&](std::string_view after, char last, std::string otherwise) {
    const auto at = name.find(after);
    const auto digit_at = at + after.size();
    const bool there =
        at != std::string_view::npos && digit_at < name.size() && name[digit_at] >= '1' && name[digit_at] <= last;
    return there ? std::string("{") + name[digit_at] + "}"
                 : otherwise; // as a key: after ~150 a digit would belong to the wait
  };
  return "~150" + (menu ? digit("Mode ", '5', "{1}") + "~150" : "") + digit("Page ", '4', "") +
         "\n~60CLOAD\n{Tape}RUN\n";
}

// A Bally BASIC's :INPUT takes a program's characters off the tape as if they were typed, its last lines included: most
// end with :RETURN and RUN. Where a program file has the first alone, RUN is typed. One BASIC or the other has been put
// in (host/shelf/start_game.cpp).
std::string bally_tape(Bytes data, bool program) {
  std::string script = "~120:INPUT\n~20{Play}";
  std::string text(data.begin(), data.end());
  text.erase(text.find_last_not_of("\r\n ") + 1);
  if (program && text.ends_with(":p")) { // RETURN in BASIC's own code
    script += "{Tape}RUN\n";
  }
  return script;
}

// The Elwro 800 Junior's: a system disk starts CP/J (CTRL gives BASIC's E cursor, where ALT and DOS are its word for it);
// from another, BASIC loads the first program.
// ICE Felix's HC computers: RUN loads BASIC's program "run", if the disk has one. CP/M starts from BASIC, by the
// address that its manual gives: RANDOMIZE USR 14446.
// The CoBra's boot program takes a letter: D starts CP/M from the disk. BASIC's disks, which hold no filing system that is
// known here, need B, and then LOAD "" loads the first program on them.
std::string cobra_disk(Bytes data, std::string_view name) {
  return disk_files(data, name).empty() ? "~60{Key B*10}~600J\"\"\n" : "~60{Key D*10}";
}

std::string hc_disk(Bytes data, std::string_view name) {
  const auto files = disk_files(data, name);
  const DiskFile* first = nullptr;
  for (const auto& file : files) {
    if (file.name == "run") {
      return "~130R\n";
    }
    if (first == nullptr && file.kind.starts_with("basic")) {
      first = &file;
    }
  }
  if (first == nullptr) {
    return "~130T~5{Extend Mode}~8L~8{1}{4}{4}{4}{6}\n";
  }
  std::string typed;
  for (const char c : first->name + (first->extension.empty() ? "" : "." + first->extension)) {
    typed += c >= 'A' && c <= 'Z' ? "{Caps Shift+" + std::string(1, c) + "}" : std::string(1, c);
  }
  return "~130J{Symbol Shift+B}\"d\"{Symbol Shift+O}{1}{Symbol Shift+O}\"" + typed + "\"\n";
}

std::string elwro_disk(Bytes data, std::string_view name) {
  for (const auto& file : disk_files(data, name)) {
    if (file.extension == "prg" && file.name != "cp/j") {
      return "~250J{Symbol Shift+B}\"" + file.name + "\"\n";
    }
    if (file.extension == "com") {
      break;
    }
  }
  return "~250{Control}~10{Symbol Shift+Dos}~10\n";
}

// The commands for a Galaksija tape file with a block at the speed of the Plus's QSAVE, or nothing.
std::string galaksija_fast_script(std::span<const std::uint8_t> d) {
  int size = 0; // of the program, from the header's addresses: the last byte is the program's too
  for (std::size_t at = 0; at + 5 <= d.size();) {
    const int length = d[at + 1] | d[at + 2] << 8;
    const auto block = d.subspan(at + 5, std::min<std::size_t>(static_cast<std::size_t>(length), d.size() - at - 5));
    if (d[at] == 0x01) {
      // QLOAD runs the program itself, but not from a file whose block lacks its last byte (*Tetris*): the checksum is
      // then wrong, although the program is there
      constexpr int kMarkAndChecksum = 3;
      return std::string("~100QLOAD\n{Play}{Tape}") + (length < size + kMarkAndChecksum ? "RUN\n" : "");
    }
    if (block.size() > 5 && block[0] == 0xA5 && block[1] == 0xFF) {
      size = (block[4] | block[5] << 8) - (block[2] | block[3] << 8) + 1;
    }
    at += 5 + static_cast<std::size_t>(length);
  }
  return {};
}

} // namespace

std::string loading_script(const emu::CoreFactory& factory, const emu::SettingsValues& sync, std::string_view name,
                           std::span<const std::uint8_t> data) {
  const auto core = factory.info().id;
  const auto dot = name.rfind('.');
  const auto ext = dot == std::string_view::npos ? std::string{} : lower(name.substr(dot + 1));
  const auto* field = model_field(factory);
  const auto model = field != nullptr ? sync.get_string(field->key) : std::string{};
  const bool tape = one_of(ext, kTapes);
  const bool dump = one_of(ext, kDumps);

  if (core == "apple1") {
    return tape ? apple1_script(name, data, ext == "csw") : apple1_program_script(data);
  }
  if (core == "apple2" && one_of(ext, "wav csw")) {
    return apple2_tape_script(apple2_records(data, ext == "csw"), model == "II");
  }
  if (core == "atarist") {
    return st_disk(data, name, sync, model);
  }
  if (one_of(core, "archimedes riscpc") && (dump || one_of(ext, "adf jfd apd")) &&
      !one_of(sync.get_string("rom"), "120 030 test")) { // Arthur's desktop has no command line
    return risc_os_disk(data, name,
                        core == "riscpc"                                ? RiscOs::RiscPc
                        : one_of(sync.get_string("rom"), "200 201 300") ? RiscOs::Early
                                                                        : RiscOs::Later);
  }
  if (core == "amstradcpc" && one_of(ext, "bas bin") && devices::amsdos_has_header(data)) {
    return "~150RUN\"" + devices::amsdos_name(data) + "\n"; // on a disc that the core makes for it
  }
  if (core == "amstradcpc" && (dump || one_of(ext, "dsk edsk"))) {
    return model == "Aleste520EX" ? aleste_disk(data, name) : amstrad_disk(data, name);
  }
  if (core == "zxspectrum") {
    const auto fitted = sync.get_string("disk_interface");
    const bool own = one_of(model, "Pentagon128 Scorpion256 Kay1024 Profi Hobbit AtmTurbo1 AtmTurbo2 AtmTurbo2Plus");
    const bool plain = one_of(model, "ZXSpectrum16 ZXSpectrum48 ZXSpectrum128 ZXSpectrum128Plus2");
    if (one_of(ext, "trd scl") && (own || (plain && fitted == "Beta128"))) {
      return trdos_disk(data, name, model);
    }
    if (one_of(model, "ZXSpectrum16 ZXSpectrum48") && (dump || one_of(ext, "opd mgt img dsk"))) {
      if (fitted == "Opus") {
        return opus_disk(data, name);
      }
      if (one_of(fitted, "PlusD Disciple PlusDUniDos DiscipleUniDos")) {
        return mgt_disk(data, name);
      }
    }
  }
  if (core == "zxspectrum" && model == "Profi" && one_of(ext, "pro img")) {
    return "~1300\n"; // (its menu's first line: the CP/M on the disk)
  }
  if (core == "zxspectrum" && model == "Elwro800Junior" && (dump || one_of(ext, "dsk img ima udi fdi"))) {
    return elwro_disk(data, name);
  }
  if (core == "zxspectrum" && model == "Cobra" && (dump || one_of(ext, "dsk img ima udi fdi td0"))) {
    return cobra_disk(data, name);
  }
  if (core == "zxspectrum" && one_of(model, "HC85 HC90 HC91 HC2000") && (dump || one_of(ext, "dsk img ima udi fdi"))) {
    return hc_disk(data, name);
  }
  if (core == "zxspectrum" && one_of(model, "DidaktikM DidaktikKompakt") && one_of(ext, "d80 d40")) {
    return "~250R\n"; // MDOS runs the program that the disk names
  }
  if (core == "ti74") {
    return ti74_cartridge(data, model == "ti95");
  }
  if (core == "tandy2000") {
    return pc_disk(data, name, sync, "tandy2000");
  }
  if (one_of(core, "ibmpc mbc55x") && (dump || one_of(ext, "img ima dsk 360 vfd flp imd td0 fdi"))) {
    return pc_disk(data, name, sync, model);
  }
  if (core == "trs80" && one_of(model, "ModelIII Model4 Model4P CP500") && one_of(ext, "dsk dmk jv1 jv3")) {
    return trs80_disk(data, name);
  }
  if (core == "pet" && one_of(ext, "d64 d80 d82")) {
    return model == "superpet" ? superpet_disk(data, name) : commodore_disk(data, name, false);
  }
  if (core == "c128" && one_of(ext, "d64 d71 g64 g71")) {
    return commodore_disk(data, name, true);
  }
  if (core == "c128" && (tape || ext == "t64")) {
    // A tape for the 128 has it in its name; the others are the C64's.
    return name.find("128") != std::string_view::npos ? "~400LOAD\n{Play}{Tape}RUN\n"
                                                      : "~400GO64\n~40Y\n~300{Left Shift+Run Stop}";
  }
  if (core == "dream6800" && one_of(ext, "c8 ch8 bin")) {
    // CHIPOS wants an address and FN 3: its CHIP-8 interpreter's, or the program's own where it is machine code.
    return std::string("~30") + (ext == "bin" ? "{Key 0}{Key 2}{Key 0}{Key 0}" : "C000") + "{Key FN}~6{Key 3}";
  }
  if (core == "abc1600") {
    constexpr std::size_t kLargestFloppy = 2'000'000;
    if (data.size() > kLargestFloppy) { // the hard disk with ABCenix on it, unless the machine starts it by itself
      return sync.get_string("start") == "hard_disk" ? "" : "~400sa(40,0)\n~900sa(40,0)\n~600abcenix\n";
    }
    // the boot ROM is told the floppy drive, the loader the same for its root, and then what to run: Luxor's test
    // program where the disk has it, or ABCenix
    constexpr std::string_view kTestProgram = "systest1600";
    const bool tests =
        std::search(data.begin(), data.end(), kTestProgram.begin(), kTestProgram.end(),
                    [](std::uint8_t byte, char c) { return byte == static_cast<std::uint8_t>(c); }) != data.end();
    return "~400mf(2,0)\n~2600mf(2,0)\n~900" + std::string(tests ? "systest1600" : "abcenix") + "\n";
  }
  if (core == "gamecom") { // the console's menu, whose first press to the right goes to the cartridge
    return "~800{P1 Right*8}~40{P1 A*8}";
  }
  if (core == "pockstat") { // the date, which it asks for whenever its battery was out; the first file; its program
    if (sync.get_string("rom") == "110") { // which doesn't ask
      return "~420{P1 Fire*12}~268{P1 Right*12}~88{P1 Fire*12}";
    }
    return "~420{P1 Fire*12}~268{P1 Up*12}~48{P1 Right*12}~28{P1 Right*12}~28{P1 Right*12}~28{P1 Right*12}"
           "~28{P1 Right*12}~28{P1 Right*12}~28{P1 Right*12}~38{P1 Fire*12}~58{P1 Fire*12}~68{P1 Right*12}"
           "~88{P1 Fire*12}";
  }
  if (core == "vmu") { // the date, which it asks for whenever its batteries were out, and then the second mode, the game
    return "~220{P1 A*12}~40{P1 A*12}~40{P1 A*12}~40{P1 A*12}~40{P1 A*12}~40{P1 Left*12}~40{P1 A*12}"
           "~60{P1 Mode*12}~60{P1 A*12}";
  }
  if (core == "cc40") { // ENTER puts the start's message away; the cartridge's list, and RUN starts its first program
    return "~150\n~60RUN \"DIR\"\n~150{Key RUN}";
  }
  if (core == "poly88") { // the monitor's P and the name in the tape's first record; with no name it only lists
    constexpr std::size_t kNameSize = 8;
    std::string title;
    for (std::size_t at = 0; at + 2 + kNameSize <= data.size(); ++at) {
      if (data[at] == 0xE6 && data[at + 1] == 0x01) {
        title.assign(data.begin() + static_cast<std::ptrdiff_t>(at) + 2,
                     data.begin() + static_cast<std::ptrdiff_t>(at + 2 + kNameSize));
        break;
      }
    }
    while (!title.empty() && title.back() == ' ') {
      title.pop_back();
    }
    return "~60P" + title + "\n";
  }
  if (core == "rc2014") {
    if (ext == "bas") {
      return rc2014_basic(data, model);
    }
    if (ext == "com") {
      return model == "zed" ? std::string("~1") : rc2014_cpm_program(name, model);
    }
    if (one_of(ext, "img cf ide")) {
      // the Pro's and the Mini's CP/M is loaded by the Small Computer Monitor's CPM command; RomWBW boots itself
      const bool scm = model == "pro" || (model == "mini" && sync.get_bool("cpm_upgrade"));
      return scm ? std::string("~120cpm\n") : std::string("~1");
    }
    return std::string{}; // .hex and .rom start themselves in the core
  }
  if (core == "altair680") { // the monitor's J to where the tape begins; BASIC's three questions take a Return each
    return "~120J0000~150\n~60\n~60\n";
  }
  if (core == "swtpc") { // SWTBUG's D or SBUG's U starts a disk; FLEX then asks for the date
    return model == "mp09" ? "~120U" : "~120D";
  }
  if (core == "rainbow") { // the menu that follows the self-test, whose W is the hard disk
    const std::string wait = model == "100a" ? "~950" : model == "190" ? "~1750" : "~1550";
    constexpr std::size_t kFloppiesEnd = 1'000'000;
    const bool hard_disk = one_of(ext, "hdd hdi vhd chd") || (ext == "img" && data.size() > kFloppiesEnd);
    return wait + (hard_disk ? "w" : "a");
  }
  if (core == "mindset") {
    return "~350{Alt+Reset}"; // out of the settings, which come first since nothing remembers them
  }
  if (core == "atom" && (dump || one_of(ext, "dsk ssd"))) {
    return atom_disk(data, name);
  }
  if (core == "svi" && tape) {
    return svi_tape(data);
  }
  // the MEGA65 with its own ROM is a C65; the Open ROMs can't read the built-in drive
  const bool c65 = core == "c65" || (core == "mega65" && sync.get_string("rom") != "open");
  if (c65 && ext == "d81") {
    return c65_disk(data, name);
  }
  if (c65 && one_of(ext, "d64 g64")) {
    return c65_serial_disk(data, name, sync.get_string("drive_unit"));
  }
  if (core == "husky" && model != "HUSKY") {
    return hunter_file(data, name, sync.get_string("rate"));
  }
  if (core == "hp85" && one_of(ext, "lif hpi dsk") && (one_of(model, "hp86b hp87xm") || sync.get_string("hpib") != "none")) {
    return hp_disk(data, name, one_of(model, "hp86b hp87xm"));
  }
  if (core == "advantage") { // after its tests the PROM asks for a system; the other disks have none
    return devices::starts_advantage(data) ? "~600\n" : "";
  }
  if (core == "z80ne") {
    const std::string boot = sync.get_string(model == "z80neg" ? "graphics_boot_rom" : "boot_rom");
    if (tape) {
      // The hex monitor's CTRL-6 loads from recorder A, and CTRL-4 runs from an address. The 16K BASIC has no such
      // command, and the disks' boot EPROMs take the monitor's place.
      if (model == "z80netb" || model == "z80neg" || (model == "z80netf" && boot != "EP382")) {
        return "";
      }
      return "~80{Hex CTRL+Hex 6+}~80{Hex A}{Play}{Tape}~40{Hex 0}~10{Hex 1}~10{Hex 0}~10{Hex 0}~10{Hex CTRL+Hex 4+}";
    }
    if (boot == "EP2390") {
      return "~300{Ctrl+Key Bracket Left}~80 "; // Escape for the bootstrap, then a key once the disk is in
    }
    if (boot == "EP1390") {
      return "~250\n";
    }
    if (boot == "EP390") {
      return "~250B~1002\n"; // the disk's own menu: 2 is BASIC
    }
    return ""; // SONE's EPROM starts the disk itself
  }
  if (core == "psion2") {
    return psion_pack(data, model);
  }
  if (core == "psion3") {
    return psion_disk(model, sync.get_string("rom"));
  }
  if (core == "bbcmicro" && sync.get_string("second_processor") == "TorchZ80" && devices::is_torch_cpn_disc(data)) {
    return torch_disc(data, name);
  }
  if ((core == "bbcmicro" || core == "electron") && (dump || one_of(ext, "ssd dsd img"))) {
    return acorn_disk(data, name);
  }
  if (core == "acornsys" && one_of(ext, "ssd dsk")) {
    return acorn_system_disk(data);
  }
  if (core == "acornsys" && tape) {
    // the System 1's L loads whatever comes; COS and DOS ask for the tape to be played, and wait for a key
    return model == "system1" ? "~60L{Play}" : "~100RUN \"\"\n~30{Play} ";
  }
  if (core == "dragon" && (dump || one_of(ext, "dsk vdk jvc"))) {
    if (model == "DragonPro") {
      return "~100D~60\n"; // the boot ROM's menu: D for a system disk, then Enter once it is in
    }
    return dragon_disk(data, name, !one_of(model, "Dragon32 Dragon64 Dragon200 Dragon200E TanoDragon"));
  }
  if ((core == "dragon" || core == "mc10") && tape) {
    if (coco_program(data) == Program::Code) {
      return "~150CLOADM:EXEC\n{Play}";
    }
    const std::string room = core == "dragon" && coco_needs_pages(data) ? "PCLEAR1\n~30" : "";
    return "~150" + room + "CLOAD\n{Play}{Tape}RUN\n";
  }
  if (one_of(core, "bbcmicro electron") && ext == "uef") {
    return acorn_tape(data, name, core);
  }
  if (core == "aquarius" && (tape || ext == "caq")) {
    return aquarius_tape(data);
  }
  if (core == "poisk" && model != "ms1502" && tape) {
    return poisk_tape(data, ext);
  }
  if (core == "mc1000" && tape) {
    return mc1000_tape(data);
  }
  if (core == "spc1000" && model == "spc-1500" && (tape || one_of(ext, "tap cas spc"))) {
    return "~500R~150RUN\"\"\n{Play}"; // R: BASIC, in the menu it starts with
  }
  if (core == "spc1000" && (tape || one_of(ext, "tap cas spc"))) {
    return spc1000_tape(data);
  }
  if (core == "excalibur64" && tape) { // past the questions for a disk and the memory's size
    return "~150\n~60\n~30CLOAD\n{Play}{Tape}RUN\n";
  }
  if (core == "laser500" && (tape || ext == "bin")) {
    return "~150CLOAD\n{Play}{Tape}RUN\n";
  }
  if (core == "thomson" && tape) {
    const std::string menu = one_of(model, "TO8 TO8D TO9 TO9+") ? "~300C~150" : model.starts_with("TO7") ? "~200{1}~150" : "~200";
    return menu + (thomson_program(data) == Program::Code ? "LOADM\"\",,R\n{Play}" : "RUN\"\n{Play}");
  }
  if (core == "kc87" && one_of(ext, "tap kcc kcb sss com tp2 kcm 853")) {
    return kc87_tape(data, name);
  }
  if (core == "m100" && one_of(ext, "ba do bas txt co")) {
    return m100_file(ext, model, data);
  }
  if (core == "pc1500" && one_of(ext, "bas txt")) {
    return pc1500_listing(data);
  }
  if (core == "hx20") {
    return hx20_file(data, name, ext, model, sync.get_string("country"));
  }
  if (core == "nc100") {
    return nc100_media(data);
  }
  if (core == "px8") { // the ROM's menu lists the capsules' programs, and Return starts the first; a disk is drive D:
    return one_of(ext, "rom bin") ? "~1400\n" : "~1400{Esc}~100D:\n~200DIR\n";
  }
  if (core == "m100" && model.starts_with("PC8201") && one_of(ext, "rom bin bx wav csw")) {
    return m100_file(ext, model, data);
  }
  if (core == "z88" && one_of(ext, "epr 63 bin rom")) {
    return z88_card(data);
  }
  if (core == "lynx" && tape) {
    const auto command = lynx_command(data);
    return "~150" + command + "\n{Play}" + (command.starts_with("LOAD") ? "{Tape}RUN\n" : "");
  }
  if (core == "dai" && (tape || one_of(ext, "dai bas bin tab"))) {
    return dai_command(data);
  }
  if (core == "sorcerer" && (tape || ext == "tape")) {
    // The monitor's "load and go", which it takes in capitals only. A BASIC program has the BASIC cartridge
    // put in for it (host/shelf/start_game.cpp).
    const auto files = devices::sorcerer_tape_files(data);
    return !files.empty() && files.front().basic() ? "~200\n~60CLOAD\n{Play}{Tape}RUN\n" : "~150{Shift+L}{Shift+O}{Shift+G}\n{Play}";
  }
  if (core == "sorcerer" && ext == "dsk") {
    constexpr std::size_t kMicropolisDisk = 332'640;
    return data.size() == kMicropolisDisk ? "~150{Shift+G}{Shift+O} {Shift+B}{Shift+C}00\n" : ""; // to its boot ROM
  }
  if (core == "z1013" && one_of(ext, "rom bin")) {
    return "~150J C000\n"; // a module starts at its first byte; KC-BASIC asks for the end of the memory next
  }
  // these three have their BASIC cartridge put in as well
  if (core == "m5" && tape) {
    return "~200CHAIN\n{Play}"; // loads and runs
  }
  if (core == "m5" && (dump || one_of(ext, "dsk edsk img"))) {
    return m5_disk(data, name, sync.get_string("expansion") == "Brno");
  }
  if (core == "geneve") {
    return ""; // its boot ROM starts the system on the disk
  }
  if (core == "ti99" && model == "TI994" && tape) { // which has capitals only; its SHIFT+C is CLEAR
    return "~200 ~100{1}~120\nOLD CS1\n~90\n~90{Play}\n{Tape}~30\n~60RUN\n";
  }
  if (core == "ti99" && model == "TI994" && (dump || ext == "dsk")) {
    return "~200 ~100{3}"; // its Equation Calculator is the 2
  }
  if (core == "ti99" && tape) { // TI BASIC, which asks for each button on the recorder; CS1 has to be in capitals
    return "~200 ~100{1}~120\nOLD {Shift+C}{Shift+S}1\n~90\n~90{Play}\n{Tape}~30\n~60RUN\n";
  }
  if (core == "ti99" && (dump || ext == "dsk")) {
    return "~200 ~100{2}"; // past the title, and Extended BASIC, which runs the disk's LOAD
  }
  if (core == "ti992" && tape) { // which leaves the recorder to its user
    return "~60 ~40{1}~60 OLD CS1\n~60{Rewind Tape}~30\n~60{Play}\n{Tape}~60\n~60RUN\n";
  }
  if (core == "ti998" && tape) { // Extended BASIC II, whose recorder's motor has been running since the title
    return "~250 ~100{A}~450OLD CS1\n~60{Rewind Tape}~30\n~60{Play}\n{Tape}~60\n~60\n~60RUN\n";
  }
  if (core == "ti998" && (dump || ext == "dsk")) {
    return "~250 ~100{A}"; // Extended BASIC II runs the disk's LOAD
  }
  if (core == "ti998") {
    return "~250 ~100{D}"; // the menu lists a module after the machine's own three
  }
  if (core == "exl100" && model == "EXL100" && tape) {
    return "~200LOAD{SHIFT}{3}1{SHIFT}{3}\n~30{ESC}{Play}{Tape}RUN\n"; // its Shift stays until the next key
  }
  if (core == "vtech" && one_of(ext, "dsk dvz")) {
    return vtech_disk(data);
  }
  if (core == "tvc" && ext == "cas" && !tvc_starts_itself(data)) {
    return "~500 ~100 LOAD\n{Tape}RUN\n";
  }
  if (core == "tvc" && (dump || one_of(ext, "dsk img"))) {
    return tvc_disk(data, name);
  }
  if (core == "einstein" && (dump || ext == "dsk")) {
    return einstein_disk(data, name);
  }
  if (core == "radio86rk" && model == "Partner 01.01") {
    if (dump || ext == "cpm") {
      return "~120E2\n"; // the second module's program, which starts the disk
    }
    if (tape) {
      return "~120I\n{Play}";
    }
    return one_of(ext, "rkp rk gam") ? "~120I\n{Play}{Tape}" + rk_command(data) : std::string{};
  }
  if (core == "radio86rk" && (tape || one_of(ext, "rk rkr rka rku rkp rkm rk8 gam g16 pki"))) {
    return radio86rk_tape(data);
  }
  if (core == "lviv" && (tape || one_of(ext, "lvt lvr lv0 lv1 lv2 lv3 lv4 lv5"))) {
    return lviv_tape(data);
  }
  if (core == "bk" && one_of(ext, "bkd img dsk") && sync.get_string("controller") == "smk512") {
    return ""; // the machine starts from its BIOS, and that starts the disk
  }
  if (core == "nascom" && ext == "cas" && !data.empty()) {
    return nascom_tape(data);
  }
  if (core == "nascom" && ext == "tap") {
    return "~150J\n~100\n~60CLOAD\n{Play}{Tape}RUN\n"; // always a BASIC program
  }
  if (core == "jupace" && tape) {
    return ace_tape_script(ace_tape_files(data));
  }
  if (core == "mtx" && sync.get_string("disk_system") == "FDX" && !tape) {
    constexpr std::size_t kType07 = 160 * 16 * 256;
    if (data.size() == kType07) { // ZMON boots a 80-track disk with the drive and disk type
      return "~2500B007\n";
    }
  }
  if (core == "mtx" && !tape && one_of(sync.get_string("disk_system"), "SDX")) {
    return "~150USER DIR\n"; // BASIC's own disk system: which to load is the user's to say. The others start CP/M
  }
  if (core == "mz" && sync.get_string("floppy") == "MZ-1E05" && (dump || ext == "dsk")) {
    return "~80F\n";
  }
  if (core == "mz" && sync.get_string("floppy") == "MZ-80FD" && (dump || ext == "dsk")) {
    return "~80FD\n~60\n"; // and which drive: the first
  }
  if (core == "cgenie" && !tape) { // it asks how many files; the DOS then lists the disk's
    // its drives start as type C, 40 tracks on one side; D has two sides, K 80 tracks, L both
    std::string drive;
    if (devices::is_cgd(data)) {
      const bool two_sides = data[4] == 2, tracks_80 = data[0] > 45;
      drive = tracks_80 ? (two_sides ? "L" : "K") : two_sides ? "D" : "";
    }
    return "~600{1}~100\n~200" + (drive.empty() ? "" : "CMD\"<0=" + drive + "\"\n~50") + "CMD\"I\"\n";
  }
  if (core == "primo" && one_of(ext, "d64 g64")) { // the ROM with CDOS starts it when BRK is held at a reset
    return sync.get_bool("cdos") ? "~150{Key Brk+Reset}{Key Brk*60}" : "";
  }
  if (core == "exl100" && (dump || one_of(ext, "fd td0"))) {
    return exeldos_disk(data, model);
  }
  if (core == "exl100" && one_of(ext, "cram bkp")) {
    return model == "EXL100" && devices::exelmemoire_wants_basic(data) ? "~200CALL EXEC{SHIFT}{5}32768{SHIFT}{#}\n"
                                                                       : "";
  }
  if (core == "nascom" && one_of(ext, "dsk img")) {
    return nascom_disk(data);
  }
  if (core == "nascom" && ext == "nas") {
    return nascom_snapshot(data);
  }
  if (core == "pc6001" && (tape || ext == "p6")) {
    return pc6001_tape(name, !one_of(model, "pc6001 pc6001a"));
  }
  if (core == "hector" && (tape || one_of(ext, "cin for"))) {
    return one_of(model, "interact hector1") ? "~150{L}{Play}" : "~150{1}{Play}"; // "L TO LOAD TAPE", or a menu
  }
  if (core == "astrocade" && (tape || ext == "prg")) {
    return bally_tape(data, ext == "prg");
  }
  if (core == "cortex" && tape) {
    return "~150LOAD\n~50Y{Play}{Tape}RUN\n"; // it asks whether the recorder is ready
  }
  if (core == "agat") {
    // A machine with both controllers waits for a disk in the 840K drive. A 140K disk is started from the monitor.
    constexpr std::size_t kLongestSmallDisk = 250'000;
    const bool small = one_of(ext, "dsk do po nib woz") && data.size() < kLongestSmallDisk;
    if (!small || sync.get_string("drives") != "both") {
      return {};
    }
    return model == "agat9" ? "~100{Ctrl+Reset}~50C600G\n" : "~100{Ctrl+Reset}~50C300G\n";
  }
  if ((core == "abc80" || core == "abc800") && (dump || one_of(ext, "img dsk td0 imd"))) {
    return abc_disk(data, name, core == "abc80");
  }
  if (core == "korvet" && ext == "kdi") {
    return korvet_disk(data, name);
  }
  if (core == "pk8000" && tape) {
    return pk8000_tape(data);
  }
  if (core == "korvet" && tape) {
    return "~500RUN \"CAS:\"\n{Play}";
  }
  if (core == "msx" && tape) {
    const std::string boot = "{Shift*400}~50"; // held at power-on, it leaves the disk drives' ROM out and its memory free
    switch (msx_program(data)) {
    case Program::Basic: return boot + "CLOAD\n{Play}{Tape}RUN\n";
    case Program::Text: return boot + "RUN\"CAS:\"\n{Play}";
    default: return boot + "BLOAD\"CAS:\",R\n{Play}";
    }
  }
  if (core == "newbrain" && (tape || one_of(ext, "bas dat nbb"))) {
    // the power settles for 9 seconds; the tape stands still while each block is compiled
    const std::string menu = sync.get_bool("expansion") || sync.get_string("disks") != "0" ? "~450\n~150" : "~450";
    return menu + "LOAD\n{Play}{Tape*400}RUN\n";
  }
  if (core == "ut88" && ext == "rom" && model == "micro-80" && sync.get_string("monitor") == "rk") {
    return "~200R7E00,7FFF\nG0\n"; // the ROM disk's menu
  }
  if (core == "ut88" && (tape || one_of(ext, "rku rk8 rk pki gam"))) {
    if (model == "ut-88-board") {
      // the keypad: its command A and an offset of 0000. It looks at a key a third of a second after the one before
      const std::string load = "~60{A*10}~10{0*10}~10{0*10}~10{0*10}~10{0*10}~10{Play}";
      // gamma.pki, a musical scale, has its note routine first and begins at C03E. It asks for the length of a note and
      // of the pause after it, two digits each. 7 runs what is at an address
      constexpr std::array<std::uint8_t, 4> kScale{0xE6, 0xC0, 0x00, 0xC0};
      constexpr std::array<std::uint8_t, 3> kStart{0xF7, 0x0E, 0x8B};
      constexpr std::size_t kAt = 5 + 0x3E;
      if (data.size() > kAt + kStart.size() && std::ranges::equal(data.first(kScale.size()), kScale) &&
          std::ranges::equal(data.subspan(kAt, kStart.size()), kStart)) {
        return load + "{Tape}{7*10}~10{C*10}~10{0*10}~10{3*10}~10{E*10}~20{1*10}~10{0*10}~10{0*10}~10{4*10}";
      }
      return rk_command(data) == "GC000\n" ? load + "{Tape}{6*20}" : load; // 6 runs what is at C000
    }
    if (model == "kristall-2") { // it waits for a signal only shortly, so the tape runs first; and J starts a program
      auto start = rk_command(data);
      start[0] = 'J';
      return tape ? "~60{Play}I\n" : "~60{Play}I\n{Tape}" + start;
    }
    if (sync.get_string("monitor") == "rk") { // it tests all the memory first
      return tape ? "~200I\n{Play}" : "~200I\n{Play}{Tape}" + rk_command(data);
    }
    return tape ? "~60I\n{Play}" : "~60I\n{Play}{Tape}" + rk_command(data);
  }
  if (core == "homelab" && (ext == "htp" || tape)) {
    return homelab_loading(data, name, model == "brailab4", tape);
  }
  if (core == "mpf2" && (ext == "ct2" || tape)) {
    return tape ? "~120LOADT\n{Play}" : mpf2_loading(data);
  }
  if (core == "orao" && one_of(ext, "wav csw")) {
    return "~100BC\n~40\n~20\n~40LOAD\"\"\n{Play}{Tape}RUN\n"; // a program in BASIC, as nearly all are
  }
  if (core == "orao" && ext == "tap") {
    return orao_loading(data, model == "103");
  }
  if (core == "jr100" && one_of(ext, "prg wav csw")) {
    return jr100_loading(data);
  }
  if (core == "jr200" && one_of(ext, "cjr wav csw")) {
    return jr200_loading(data);
  }
  if (core == "basicmaster" && one_of(ext, "bin s wav csw")) {
    return basic_master_loading(data, name.substr(0, dot));
  }
  if (core == "bml3" && one_of(ext, "l3 wav csw")) {
    return bml3_loading(data);
  }
  if (core == "bml3" && one_of(ext, "l3b l3c")) {
    return "~400LOAD\n{Play}{Tape}RUN\n";
  }
  if (core == "newbrain" && sync.get_string("disks") != "0") { // CP/M is the menu's second choice
    return "~450{Key Down}~10{Key Down}~10\n";
  }
  if (core == "ondra") {
    if (!tape && !one_of(ext, "tap bin")) {
      return "";
    }
    const auto rom = sync.get_string("rom");
    if (rom == "plus") { // the menu's second line
      return "~100{Key Down}~20\n{Play}";
    }
    // MIKOS asks for the deck to be set going, and most of its tapes start by themselves
    return rom == "tesla" ? "~100L\n~50\n~20{Play}" : "~100{Play}\n";
  }
  if (core == "a5105" && (tape || ext == "bas")) {
    const std::string start = sync.get_bool("disk_unit") ? "~340" : "~200"; // the unit is looked for first
    return start + "CLOAD\n{Play}{Tape}RUN\n";
  }
  if (core == "heathkit" && ext == "h8d") {
    // XCON-8's "primary boot", or the monitor's "Boot". HDOS finds the terminal's speed from a space, then offers to start;
    // the first ten sectors have its loader and its label.
    constexpr std::size_t kLabelEnd = 2560;
    const std::string_view start(reinterpret_cast<const char*>(data.data()), std::min(data.size(), kLabelEnd));
    const std::string boot = model == "h8" ? "~150{Panel 1}" : "~150B\n";
    return start.find("HDOS") != std::string_view::npos ? boot + "~400 ~100\n" : boot;
  }
  if (core == "heathkit" && (tape || ext == "h8t")) { // the monitor's Load, and its Go to where the tape says
    return model == "h8" ? "~150{Panel 8}{Play}{Tape}{Panel 4}" : "~150L\n{Play}{Tape}G\n";
  }
  if (core == "juku") { // it takes nothing but disks
    return "~100T~20D~20D";
  }
  if (core == "iq151") {
    const auto module = sync.get_string("module");
    const bool basic = module == "basic6" || module == "basicg";
    const bool listing = one_of(ext, "bas txt");
    if (!tape && !listing && !one_of(ext, "hex mon")) { // a disk: the monitor starts CP/M, which asks for the drives' order
      return one_of(sync.get_string("monitor"), "cpm cpm-1988 cpm-1988b") ? "~150GFFF8\n~50{0}" : "";
    }
    if (one_of(ext, "hex mon") || (tape && !basic)) {
      return basic ? "~150BYE\n~20L\n{Play}" : "~150L\n{Play}"; // the monitor starts it by its last record
    }
    return basic ? "~150MLOAD\n{Play}{Tape}RUN\n" : "";
  }
  if (core == "pmd85" && one_of(ext, "ptp pmd 02b")) {
    if (model == "mato") {
      return {};
    }
    // the module's BASIC starts by itself on these; the others are in the monitor
    const bool basic = one_of(model, "pmd85-2 pmd85-2a pmd85-3") && sync.get_bool("basic_module");
    return pmd85_command(data, !basic, model.starts_with("didaktik") ? "~300" : "~150");
  }
  if ((core == "trs80" || core == "cgenie") && tape) {
    const auto found = trs80_program(data);
    // the LNW80 spells its name out, letter by letter, before BASIC is ready, and the CT-80 takes as long
    std::string start = one_of(model, "LNW80 CT80") ? "~150\n~200" : "~150\n~60";
    if (model == "CP500") {
      // Break keeps it from asking for a disk. "BASIC (S ou N)", then "Cass?": 1500 baud ("alta") for a tape in the
      // Model III's format, or 500 ("baixa")
      constexpr std::uint8_t kFastLeader = 0x55;
      const bool fast = !data.empty() && data[0] == kFastLeader;
      start = std::string("~1{Break*150}~150S~90") + (fast ? "A" : "B") + "~60\n~60";
    }
    return start + (found.program == Program::Code ? "SYSTEM\n~20" + found.name + "\n{Play}{Tape}/\n"
                                                   : "CLOAD\n{Play}{Tape}RUN\n");
  }
  if (core == "lisa" && model == "1" && devices::is_twiggy_image(data, data.size())) {
    return "~1600{Key Command+Key 1}"; // the boot ROM's menu, whose first entry is the upper drive
  }
  if (core == "octopus" && sync.get_string("hard_disk") != "none") {
    // with a hard disk its ROM asks which to load from, once it has tested the memory
    const std::string wait = std::format("~{}", 450 + std::stoi(sync.get_string("memory")) / 2);
    constexpr std::size_t kLargestFloppy = 2 * 1024 * 1024;
    const bool hard_disk = one_of(ext, "hdd hdi vhd chd") || data.size() > kLargestFloppy;
    return wait + (hard_disk ? "W" : "F");
  }
  if (core == "m20" && !tape && sync.get_bool("card8086") && devices::is_m20_dos_image(data)) {
    // "Select Alternate CPU (y/n)?": the 8086, whose ROM starts the disk. The memory's test comes first.
    return std::format("~{}y", 100 + 2 * std::stoi(sync.get_string("memory")));
  }
  if (core == "phc25" && ext == "phc") {
    return phc25_file(data);
  }
  if (core == "multi8" && tape) {
    return multi8_tape(data);
  }
  if (const auto board = board_command(core, model, ext, data); !board.empty()) {
    return board;
  }
  const auto takes = [&](const Loading& row) {
    return one_of(ext, row.extensions) ||
           (dump && std::ranges::any_of(kSectorImages, [&](auto image) { return one_of(image, row.extensions); }));
  };
  if (core == "galaksija" && ext == "gtp") {
    if (auto script = galaksija_fast_script(data); !script.empty()) {
      return script;
    }
    constexpr std::array<std::uint8_t, 3> kReadsBitmap{0x2A, 0x6A, 0x2A}; // LD HL,(2A6Ah), which GRAPH sets
    if (model == "Galaksija Plus" && !std::ranges::search(data, kReadsBitmap).empty()) {
      return "~100GRAPH\n~30OLD\n{Play}{Tape}RUN\n"; // *Pac Man Plus* draws without asking for the mode
    }
  }
  for (const auto& row : kLoading) {
    if (row.core == core && (row.models.empty() || one_of(model, row.models)) && takes(row)) {
      std::string script(row.script);
      if (tape || one_of(ext, "cvz p 81 o gtp gal svt ptp pri spc caq tap kcc kcb tp2 kcm sss 853 854 855 lod rks rk")) {
        script += "{Play}";
      }
      if (one_of(core, "galaksija sc3000 pc88 tvc primo vg5000 pasopia phc25 rx78 apf x07")) {
        script += "{Tape}RUN\n";
      }
      if (core == "aquariusplus") {
        script += "{Tape}RUN\n";
      }
      if (tape && one_of(core, "alphatronic comx35 pecom tmc600")) {
        script += "{Tape}RUN\n";
      }
      if (core == "zx81" && !zx81_starts_itself(data)) {
        script += "{Tape}R\n";
      }
      return script;
    }
  }
  return {};
}

} // namespace vitrine::host
