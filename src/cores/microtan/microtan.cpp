// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders: Juergen Buchmueller, Nigel Barnes
// Derived from: MAME src/mame/tangerine/microtan.cpp, microtan.h, microtan_m.cpp and microtan_v.cpp
//   (the memory map, video RAM and chunky graphics, TANBUG, the BFFx keyboard/NMI/single-step latch and
//   the .m65/.dmp snapshot and Intel/Zillion .hex loaders), and
//   src/mame/tangerine/bus/tanbus/{tanbus,tanex,tanram,bullsnd}.cpp (the Microtan bus, the TANEX board,
//   its RAM, VIAs, ACIA, cassette and ROMs, the TANRAM board and the Bulldog sound board), with
//   src/mame/tangerine/bus/tanbus/keyboard/{keyboard,mt006,mt009}.cpp (the MT006 and MT009 keyboards;
//   BSD-3-Clause, in keyboard.cpp).
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Tangerine Microtan 65 and the Micron (see docs/microtan.md). A 6502 at 750 kHz (6 MHz / 8)
// with 512 bytes of system RAM at &0000, 512 bytes of video RAM at &0200 driving a 32 x 16 character
// display (8 x 16 cells from the character ROM, or 2 x 4 chunky 4 x 4 graphics blocks when the
// chunky bit was set as the cell was written), TANBUG at &F800 and the keyboard/keypad and delayed
// NMI latch at &BFF0-&BFF3. The TANEX board adds 7K of RAM at &0400, two 6522 VIAs, a 6551 ACIA,
// the cassette interface on VIA 0, and Microsoft BASIC, the Toolkit and XBUG at &C000-&F7FF; the
// optional TANRAM board adds 39K at &2000-&BBFF and the Bulldog sound board two AY-3-8910s at
// &BC00-&BC03. The 6 MHz video clock gives a 384 x 312 frame at 6 MHz / 119808 = 50.08 Hz, with the
// 256 x 256 character area in its blank border. Sound also has the 1-bit latch at &BC04 and the
// cassette signal monitored like MAME's speaker.

#include "cores/microtan/microtan.h"

#include "common/hash.h"
#include "cores/microtan/firmware.h"
#include "cores/microtan/keyboard.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using namespace vitrine::cores::microtan;

// ---- the machine's numbers (MAME microtan.cpp) ----
constexpr int kCpuHz = 750'000; // the 6 MHz crystal / 8
constexpr int kMasterHz = 6'000'000;
constexpr int kCyclesPerLine = 48;                    // 384 video dots / 8
constexpr int kLines = 312;                           // 50.08 Hz
constexpr int kFrameCycles = kCyclesPerLine * kLines; // 14976
constexpr int kScreenWidth = 384;
constexpr int kScreenHeight = 312;
constexpr int kActiveWidth = 256;
constexpr int kActiveHeight = 256;
constexpr int kActiveLeft = (kScreenWidth - kActiveWidth) / 2;  // 64
constexpr int kActiveTop = (kScreenHeight - kActiveHeight) / 2; // 28
constexpr int kCharWidth = 8;
constexpr int kCharHeight = 16;
constexpr int kColumns = 32;
constexpr int kRows = 16;
constexpr int kScanHz = 45;
constexpr int kNmiDelay = 8; // MAME cycles_to_attotime(8)
constexpr std::uint16_t kBff0 = 0xBFF0;
constexpr std::uint16_t kVideoRam = 0x0200;
constexpr std::uint16_t kTanbug = 0xF800;
constexpr std::uint16_t kTanexStart = 0x0400;
constexpr std::uint16_t kTanramStart = 0x2000;
constexpr std::uint16_t kTanexRom = 0xC000;
constexpr std::uint16_t kIoStart = 0xBC00;
constexpr std::uint16_t kSoundBase = 0xBC00;
constexpr std::uint16_t kVia0Base = 0xBFC0;
constexpr std::uint16_t kAciaBase = 0xBFD0;
constexpr std::uint16_t kVia1Base = 0xBFE0;
constexpr int kSnapshotSize = 8263; // 8192 RAM + 64 chunky bits + 7 registers

enum class Model : int { Mt65, Micron };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The computer: the Microtan 65 with the full motherboard (the TANRAM RAM board and the Bulldog "
               "sound board in their slots), or the Micron mini-motherboard (the MT65 CPU card and the TANEX "
               "only, with TANBUG V1).",
               "mt65", {{"mt65", "Microtan 65"}, {"micron", "Micron"}});
    s.add_enum("tanbug", "TANBUG version",
               "The monitor ROM in the Microtan 65's &F800-&FFFF socket. TANBUG V2.3 is the usual; V3.1 is TANDOS's, "
               "V3B is the MPVDU's and TUGBUG V1.1 the VID8082's. The Micron always uses its own TANBUG V1 (the two "
               "nibble ROMs).",
               "tanbug23",
               {{"tanbug23", "TANBUG V2.3"},
                {"tanbug23p", "TANBUG V2.3 (patched)"},
                {"tanbug31", "TANBUG V3.1 (TANDOS)"},
                {"tanbug3b", "TANBUG V3B (MPVDU)"},
                {"tugbug11", "TUGBUG V1.1 (VID8082)"},
                {"tanbug1", "Micron TANBUG V1"}});
    s.add_bool("tanex", "TANEX board",
               "The Tangerine TANEX expansion board: 7K of RAM at &0400, the two 6522 VIAs, the 6551 serial port, "
               "the cassette interface and Microsoft BASIC, the Toolkit and XBUG at &C000-&F7FF. Off, the machine "
               "is a bare CPU board with only TANBUG.",
               true);
    s.add_enum("tanex_h2", "TANEX H2 ROM",
               "The ROM socket in the TANEX H2 extension board at &C000-&DFFF. Basic preserves the BASIC image "
               "at C000; FORTH and the 2-Pass Assembler are optional H2 firmware.",
               "basic",
               {{"basic", "Microsoft BASIC"}, {"forth", "Microtanic FORTH"}, {"assembler", "2-Pass Assembler"}});
    s.add_enum("tanex_e2", "TANEX E2 ROM",
               "The ROM socket in the TANEX E2 extension board at &E800-&EFFF. Toolkit is the default; the HRG, "
               "Video 80/82 and PGM toolkits require their optional firmware and expansion cards.",
               "toolkit",
               {{"toolkit", "Toolkit"}, {"hrg", "HRG Toolkit (TANHRG)"}, {"vdu", "Video 80/82 Toolkit"},
                {"pgm", "PGM Toolkit"}});
    s.add_enum("ram", "RAM",
               "The TANRAM board: 32K of dynamic and 7K of static RAM at &2000-&BBFF. None leaves the 7K on the "
               "TANEX (when fitted). The Micron has no TANRAM slot.",
               "39K", {{"39K", "39K (TANRAM board)"}, {"None", "None"}});
    s.add_enum("sound", "Sound board",
               "The Bulldog sound generator board's two AY-3-8910s at &BC00-&BC03. None leaves the 1-bit sound latch "
               "(and the cassette monitor). The Micron has no sound-board slot.",
               "AY", {{"AY", "Bulldog sound board (2 x AY-3-8910)"}, {"None", "None"}});
    s.add_enum("keyboard", "Keyboard",
               "The keyboard plugged into the CPU board: the MT009 ASCII keyboard (the monitor EPROM scans its "
               "matrix and latches a 7-bit ASCII code, with a strobe interrupt) or the MT006 hex keypad (four "
               "column lines written to &BFF2 and the key rows read at &BFF3).",
               "mt009", {{"mt009", "MT009 ASCII keyboard"}, {"mt006", "MT006 hex keypad"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the ROM's cassette routine waits for the tape's signal on VIA 0's CB2, wind the tape on to "
               "the next edge at once: the ROM sees the same edges and decodes the same bytes, only the waiting "
               "goes.",
               true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("phosphor", "Monitor",
               "The monochrome monitor's phosphor: white, green or amber (the picture is black and one colour).",
               "White", {{"White", "White"}, {"Green", "Green"}, {"Amber", "Amber"}});
    s.add_int("volume", "Volume", "The sound output's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

std::uint32_t colour_of(const std::string& phosphor) {
  if (phosphor == "Green") {
    return 0xFF33FF33u;
  }
  if (phosphor == "Amber") {
    return 0xFFFFB000u;
  }
  return 0xFFF5F5F5u;
}

std::vector<std::uint8_t> need_firmware(const CoreCreateParams& params, const char* id, std::size_t size,
                                        const char* what) {
  const auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Microtan requires ") + what + " (" + id + ") in the firmware manager.");
  }
  return std::move(*data);
}

bool valid_snapshot_size(std::span<const std::uint8_t> data) {
  if (data.size() == kSnapshotSize) {
    return true;
  }
  if (data.size() < 4 || data.size() >= 66000) {
    return false;
  }
  const std::uint32_t ramend = data[2] | (static_cast<std::uint32_t>(data[3]) << 8);
  const std::uint64_t expected = 4 + (static_cast<std::uint64_t>(ramend) + 1) + 16 + 16 + 16 + 1 + 1 + 16 + 16 + 64 + 7;
  return data.size() == expected;
}

// ---- snapshot and .hex helpers (MAME microtan_m.cpp) ----

bool is_hex_digit(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

// A token that is a Zillion byte: one or two hex digits.
bool parse_byte_token(std::string_view token, std::uint8_t& value) {
  if (token.empty() || token.size() > 2) {
    return false;
  }
  int result = 0;
  for (const char c : token) {
    if (!is_hex_digit(c)) {
      return false;
    }
    result = result * 16 + (std::isdigit(static_cast<unsigned char>(c)) != 0
                                ? c - '0'
                                : (std::tolower(static_cast<unsigned char>(c)) - 'a' + 10));
  }
  value = static_cast<std::uint8_t>(result);
  return true;
}

bool parse_hex_number(std::string_view token, std::uint32_t& value, std::size_t max_digits = 8) {
  if (token.empty() || token.size() > max_digits) {
    return false;
  }
  std::uint32_t result = 0;
  for (const char c : token) {
    if (!is_hex_digit(c)) {
      return false;
    }
    result = result * 16 + (std::isdigit(static_cast<unsigned char>(c)) != 0
                                ? c - '0'
                                : (std::tolower(static_cast<unsigned char>(c)) - 'a' + 10));
  }
  value = result;
  return true;
}

std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
    text.remove_prefix(1);
  }
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  return text;
}

// The Intel HEX reader: standard data records (type 0); a seven-byte record is taken as the CPU
// registers, as MAME's quickload_cb treats it.
void parse_intel_hex(std::array<std::uint8_t, kSnapshotSize>& buffer, std::string_view text) {
  std::size_t start = 0;
  std::uint32_t last_address = 0;
  std::size_t last_size = 0;
  while (start <= text.size()) {
    const auto end = text.find('\n', start);
    const auto line = trim(text.substr(start, end == std::string_view::npos ? text.size() - start : end - start));
    if (!line.empty() && line.front() == ':') {
      std::uint32_t count = 0, address = 0, type = 0;
      if (line.size() >= 11 && parse_hex_number(line.substr(1, 2), count) &&
          parse_hex_number(line.substr(3, 4), address) && parse_hex_number(line.substr(7, 2), type) &&
          line.size() >= 9 + count * 2 + 2) {
        std::array<std::uint8_t, 256> bytes{};
        bool ok = true;
        for (std::uint32_t i = 0; i < count; ++i) {
          std::uint8_t b = 0;
          if (!parse_byte_token(line.substr(9 + i * 2, 2), b)) {
            ok = false;
            break;
          }
          bytes[i] = b;
        }
        if (ok && type == 0) {
          last_address = address;
          last_size = count;
          for (std::uint32_t i = 0; i < count && address + i < buffer.size(); ++i) {
            buffer[address + i] = bytes[i];
          }
        }
      }
    }
    if (end == std::string_view::npos) {
      break;
    }
    start = end + 1;
  }
  if (last_size == 7 && last_address + 7 <= buffer.size() && last_address != 0) {
    for (std::size_t i = 0; i < 7; ++i) {
      buffer[8192 + 64 + i] = buffer[last_address + i];
    }
  }
}

// The Zillion hex format: lines "G<hex>" give the go address; between { } each line begins with an
// address then up to eight hex bytes (a label or mnemonic may follow).
void parse_zillion_hex(std::array<std::uint8_t, kSnapshotSize>& buffer, std::string_view text) {
  bool parsing = false;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto end = text.find('\n', start);
    std::string_view line = text.substr(start, end == std::string_view::npos ? text.size() - start : end - start);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (!parsing) {
      const auto brace = line.find('{');
      if (brace != std::string_view::npos) {
        parsing = true;
        line = line.substr(0, brace);
      }
      const auto t = trim(line);
      if (t.size() >= 2 && t.front() == 'G') {
        std::size_t length = 0;
        std::uint32_t address = 0;
        while (length + 1 < t.size() && is_hex_digit(t[length + 1])) {
          ++length;
        }
        if (length > 0 && length <= 4 && parse_hex_number(t.substr(1, length), address, 4)) {
          if (buffer[8192 + 64] == 0 && buffer[8192 + 64 + 1] == 0) {
            buffer[8192 + 64] = static_cast<std::uint8_t>(address & 0xFF);
            buffer[8192 + 64 + 1] = static_cast<std::uint8_t>((address >> 8) & 0xFF);
          }
        }
      }
    } else {
      const auto close = line.find('}');
      if (close != std::string_view::npos) {
        parsing = false;
        line = line.substr(0, close);
      }
      std::vector<std::string_view> tokens;
      std::size_t pos = 0;
      while (pos < line.size()) {
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) {
          ++pos;
        }
        const std::size_t begin = pos;
        while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') {
          ++pos;
        }
        if (pos > begin) {
          tokens.push_back(line.substr(begin, pos - begin));
        }
      }
      if (tokens.size() >= 2) {
        std::uint32_t address = 0;
        if (parse_hex_number(tokens[0], address, 4)) {
          for (std::size_t i = 1; i < tokens.size(); ++i) {
            std::uint8_t byte = 0;
            if (!parse_byte_token(tokens[i], byte)) {
              break;
            }
            if (address < 8192) {
              buffer[address] = byte;
            }
            ++address;
          }
        }
      }
    }
    if (end == std::string_view::npos) {
      break;
    }
    start = end + 1;
  }
}

// The machine. The 6502's Link calls the machine directly.
class Microtan;

struct Link {
  Microtan* machine_ = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

class Microtan final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private TapeDeckStatus,
                       private DriveLight,
                       private OnScreenKeyboard,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks {
  friend struct Link;

public:
  explicit Microtan(const CoreCreateParams& params)
      : model_(params.sync_settings.get_string("model") == "micron" ? Model::Micron : Model::Mt65),
        tanex_(params.sync_settings.get_bool("tanex")),
        ram_fitted_(model_ == Model::Mt65 && params.sync_settings.get_string("ram") != "None"),
        sound_board_(model_ == Model::Mt65 && params.sync_settings.get_string("sound") == "AY"),
        accelerate_(params.sync_settings.get_bool("accelerate_loaders")),
        keyboard_(params.sync_settings.get_string("keyboard") == "mt006" ? KeyboardKind::Mt006 : KeyboardKind::Mt009),
        link_{this}, cpu_(link_, devices::M6502Variant::Nmos6502) {
    load_firmware(params);
    synth_.set_rates(kCpuHz, kAudioSampleRate);
    ay0_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    ay1_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    ay0_.set_pan(devices::Ay3891x::Pan::Mono);
    ay1_.set_pan(devices::Ay3891x::Pan::Mono);
    ay0_.init_variable(kCpuHz, kCpuHz);
    ay1_.init_variable(kCpuHz, kCpuHz);
    tape_link_.machine_ = this;

    const auto keys = keyboard_.kind() == KeyboardKind::Mt009 ? mt009_matrix_keys() : mt006_matrix_keys();
    for (const auto& key : keys) {
      keys_.push_back(controller_.add_button(std::string("Key ") + key.name, "Keyboard"));
    }
    key_held_.assign(keys.size(), false);
    joystick_buttons_[0] = controller_.add_button("P1 Up", "Joystick");
    joystick_buttons_[1] = controller_.add_button("P1 Down", "Joystick");
    joystick_buttons_[2] = controller_.add_button("P1 Left", "Joystick");
    joystick_buttons_[3] = controller_.add_button("P1 Right", "Joystick");
    joystick_buttons_[4] = controller_.add_button("P1 Fire 1", "Joystick");
    joystick_buttons_[5] = controller_.add_button("P1 Fire 2", "Joystick");
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    put_settings(params.settings);
    reset(true);
  }

  const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    polled_ = false;
    for (line_ = 0; line_ < kLines; ++line_) {
      const auto line_base = static_cast<std::uint32_t>(line_ * kCyclesPerLine);
      for (cycle_ = 0; cycle_ < kCyclesPerLine; ++cycle_) {
        cycle(line_base + static_cast<std::uint32_t>(cycle_));
      }
    }
    if (flags.render_video) {
      render();
    }
    if (sound_board_) {
      ay0_.end_frame(synth_, kFrameCycles);
      ay1_.end_frame(synth_, kFrameCycles);
    }
    audio_ = synth_.end_frame(kFrameCycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, kFrameCycles};
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kScreenWidth, kScreenHeight, kScreenWidth, kScreenWidth, kScreenHeight, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return {kMasterHz, kMasterHz / kCpuHz * kFrameCycles}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& settings) override {
    colour_ = colour_of(settings.get_string("phosphor"));
    volume_ = static_cast<int>(settings.get_int("volume"));
    beeper_.set_volume(volume_ / 2);
    tape_beeper_.set_volume(volume_ / 3);
    ay0_.set_volume(volume_);
    ay1_.set_volume(volume_);
  }

  void sync_state(StateArchive& archive) override {
    archive.section("microtan", 2, [&] {
      archive.sync_array("system_ram", std::span(system_ram_));
      archive.sync_array("video_ram", std::span(video_ram_));
      archive.sync_array("chunky_buffer", std::span(chunky_buffer_));
      archive.sync("chunky", chunky_on_);
      archive.sync_array("tanex_ram", std::span(tanex_ram_));
      archive.sync_array("tanram", std::span(tanram_));
      archive.sync("block_register", block_register_);
      archive.sync("kbd_int_flag", kbd_int_flag_);
      archive.sync("nmi_delay", nmi_delay_);
      archive.sync("nmi_line", nmi_line_);
      archive.sync("tape_level", tape_level_);
      archive.sync("tape_out", tape_out_);
      archive.sync("sound_latch", sound_latch_);
      archive.sync("scan_phase", scan_phase_);
      archive.sync("cycles", cycles_);
      archive.sync("interrupt_pending", interrupt_pending_);
      archive.sync("line", line_);
      archive.sync("cycle", cycle_);
      archive.sync("power_held", power_held_);
      archive.sync("reset_held", reset_held_);
      archive.sync("joystick_state", joystick_state_);
      archive.sync_array("tape_held", std::span(tape_held_));
      cpu_.sync_state(archive);
      keyboard_.sync_state(archive);
      via0_.sync_state(archive);
      via1_.sync_state(archive);
      acia_.sync_state(archive);
      ay0_.sync_state(archive);
      ay1_.sync_state(archive);
      beeper_.sync_state(archive);
      tape_beeper_.sync_state(archive);
      synth_.sync_state(archive);
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      snapshots_.sync_state(archive, "microtan/snapshot");
      programs_.sync_state(archive, "microtan/program");
      const auto previous_tape = tapes_.current();
      tapes_.sync_state(archive, "microtan/tape");
      if (archive.is_reading() && previous_tape != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    default:
      return nullptr;
    }
  }

private:
  struct TapeLink final : devices::TapeHost {
    Microtan* machine_ = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(machine_->cycles_); }
  };

  void load_firmware(const CoreCreateParams& params) {
    const auto charset = need_firmware(params, "microtan.charset", 2048, "the character generator ROM");
    for (std::size_t i = 0; i < charset_.size(); ++i) {
      charset_[i] = charset[i % charset.size()];
    }
    // Each chunky-graphics code's eight bits are a 2 x 4 grid of 4 x 4 blocks, the low two bits the
    // top row (bit 0 left, bit 1 right) and each group of four scan rows repeating its row's pattern.
    std::size_t out = 0;
    for (int code = 0; code < 256; ++code) {
      for (int group = 0; group < 4; ++group) {
        std::uint8_t pattern = 0x00;
        switch ((code >> (2 * group)) & 3) {
        case 0:
          pattern = 0x00;
          break;
        case 1:
          pattern = 0xF0;
          break;
        case 2:
          pattern = 0x0F;
          break;
        default:
          pattern = 0xFF;
          break;
        }
        for (int row = 0; row < 4; ++row) {
          chunky_font_[out++] = pattern;
        }
      }
    }
    if (model_ == Model::Micron) {
      const auto low = need_firmware(params, "microtan.micron.tanbug1.g2", 1024, "the Micron's TANBUG V1 low nibbles");
      const auto high =
          need_firmware(params, "microtan.micron.tanbug1.h2", 1024, "the Micron's TANBUG V1 high nibbles");
      for (std::size_t i = 0; i < tanbug_.size(); ++i) {
        const auto j = i % 1024;
        tanbug_[i] = static_cast<std::uint8_t>((low[j] & 0x0F) | ((high[j] & 0x0F) << 4));
      }
    } else {
      const auto version = params.sync_settings.get_string("tanbug");
      if (version == "tanbug23p") {
        const auto first = need_firmware(params, "microtan.tanbug23p.f800", 1024, "TANBUG V2.3 (patched), first half");
        const auto second =
            need_firmware(params, "microtan.tanbug23p.fc00", 1024, "TANBUG V2.3 (patched), second half");
        std::copy(first.begin(), first.end(), tanbug_.begin());
        std::copy(second.begin(), second.end(), tanbug_.begin() + 1024);
      } else {
        const char* id = "microtan.tanbug23";
        const char* what = "TANBUG V2.3";
        if (version == "tanbug31") {
          id = "microtan.tanbug31";
          what = "TANBUG V3.1 (TANDOS)";
        } else if (version == "tanbug3b") {
          id = "microtan.tanbug3b";
          what = "TANBUG V3B (MPVDU)";
        } else if (version == "tugbug11") {
          id = "microtan.tugbug11";
          what = "TUGBUG V1.1 (VID8082)";
        } else if (version == "tanbug1") {
          id = "microtan.tanbug23";
          what = "TANBUG V2.3 (the Micron's TANBUG V1 is only for the Micron model)";
        }
        const auto rom = need_firmware(params, id, 2048, what);
        std::copy(rom.begin(), rom.end(), tanbug_.begin());
      }
    }

    if (tanex_) {
      const auto bash = need_firmware(params, "microtan.tanex.bash", 2048, "the TANEX BASIC (E000-E7FF)");
      const auto xbug = need_firmware(params, "microtan.tanex.xbug", 2048, "the XBUG ROM");
      const auto h2 = params.sync_settings.get_string("tanex_h2");
      if (h2 == "forth") {
        const auto forth_low =
            need_firmware(params, "microtan.tanex.fforth.j2", 4096, "the Microtanic FORTH H2 ROM");
        const auto forth_high =
            need_firmware(params, "microtan.tanex.fforth.h2", 4096, "the Microtanic FORTH H2 second ROM");
        std::copy(forth_low.begin(), forth_low.end(), tanex_rom_.begin());
        std::copy(forth_high.begin(), forth_high.end(), tanex_rom_.begin() + 0x1000);
      } else if (h2 == "assembler") {
        const auto assembler =
            need_firmware(params, "microtan.tanex.assem12", 4096, "the TANEX 2-Pass Assembler H2 ROM");
        std::copy(assembler.begin(), assembler.end(), tanex_rom_.begin());
        std::copy(assembler.begin(), assembler.end(), tanex_rom_.begin() + 0x1000);
      } else {
        const auto basl = need_firmware(params, "microtan.tanex.basl", 4096, "the TANEX BASIC (C000-CFFF)");
        const auto basm = need_firmware(params, "microtan.tanex.basm", 4096, "the TANEX BASIC (D000-DFFF)");
        std::copy(basl.begin(), basl.end(), tanex_rom_.begin());
        std::copy(basm.begin(), basm.end(), tanex_rom_.begin() + 0x1000);
      }
      std::copy(bash.begin(), bash.end(), tanex_rom_.begin() + 0x2000);
      const auto e2 = params.sync_settings.get_string("tanex_e2");
      std::vector<std::uint8_t> toolkit;
      if (e2 == "hrg") {
        toolkit = need_firmware(params, "microtan.tanex.hrgtkt", 2048, "the TANEX HRG Toolkit E2 ROM");
      } else if (e2 == "vdu") {
        toolkit = need_firmware(params, "microtan.tanex.vdutkt", 2048, "the TANEX Video 80/82 Toolkit E2 ROM");
      } else if (e2 == "pgm") {
        toolkit = need_firmware(params, "microtan.tanex.pgmtkt", 2048, "the TANEX PGM Toolkit E2 ROM");
      } else {
        toolkit = need_firmware(params, "microtan.tanex.toolkit", 2048, "the TANEX Toolkit ROM");
      }
      std::copy(toolkit.begin(), toolkit.end(), tanex_rom_.begin() + 0x2800);
      std::copy(xbug.begin(), xbug.end(), tanex_rom_.begin() + 0x3000);
    }
    if (keyboard_.kind() == KeyboardKind::Mt009 && params.firmware) {
      if (const auto rom = params.firmware("microtan.mt009.rom"); rom && rom->size() == 2048) {
        std::copy(rom->begin(), rom->end(), mt009_rom_.begin());
      }
    }
  }

  // ---- reset and input ----

  void reset(bool power) {
    if (power) {
      system_ram_.fill(0);
      video_ram_.fill(0x20); // spaces: a blank screen rather than the character ROM's code 0
      chunky_buffer_.fill(0);
      tanex_ram_.fill(0);
      tanram_.fill(0);
      keyboard_.reset(true);
    } else {
      keyboard_.reset(false);
    }
    chunky_on_ = false;
    via0_.reset();
    via1_.reset();
    acia_.reset();
    block_register_ = 0;
    kbd_int_flag_ = 0;
    nmi_delay_ = 0;
    nmi_line_ = false;
    sound_latch_ = false;
    tape_level_ = true;
    tape_out_ = true;
    scan_phase_ = kCpuHz - kScanHz; // the first 45 Hz scan on the first cycle
    via0_.write(0, 0xFF);
    via1_.write(0, 0xFF);
    via1_.write(15, 0xFF);
    for (devices::Via6522* via : {&via0_, &via1_}) {
      via->a.c1 = via->a.old_c1 = 1;
      via->a.c2 = via->a.old_c2 = 1;
      via->b.c1 = via->b.old_c1 = 1;
      via->b.c2 = via->b.old_c2 = 1;
      via->a.p = 0xFF;
      via->b.p = 0xFF;
    }
    ay0_.reset();
    ay1_.reset();
    synth_.clear();
    beeper_ = devices::OneBitBeeper{"Microtan"};
    beeper_.set_volume(volume_ / 2);
    tape_beeper_ = devices::OneBitBeeper{"Tape"};
    tape_beeper_.set_volume(volume_ / 3);
    interrupt_pending_ = false;
    joystick_state_ = 0xFF;
    tape_held_.fill(false);
    power_held_ = false;
    reset_held_ = false;
    if (power) {
      cpu_.power_on();
    } else {
      cpu_.reset_now();
    }
  }

  void poll_input(const InputFrame& input) {
    const bool power = input.pressed(power_button_);
    if (power && !power_held_) {
      reset(true);
    }
    power_held_ = power;
    const bool restart = input.pressed(reset_button_);
    if (restart && !reset_held_) {
      reset(false);
    }
    reset_held_ = restart;

    const auto keys = keyboard_.kind() == KeyboardKind::Mt009 ? mt009_matrix_keys() : mt006_matrix_keys();
    for (std::size_t i = 0; i < keys.size(); ++i) {
      const bool down = input.pressed(keys_[i]);
      const auto& key = keys[i];
      if (keyboard_.kind() == KeyboardKind::Mt009 && key.row == 3 && key.bit == 7) {
        if (down && !key_held_[i]) {
          keyboard_.set_caps_lock(!keyboard_.caps_lock()); // ALFA LOCK toggles
        }
      } else {
        keyboard_.set_matrix_key(key.row, key.bit, down);
      }
      key_held_[i] = down;
    }

    std::uint8_t joystick = 0xFF;
    const auto press_bit = [&](std::size_t button, std::uint8_t mask) {
      if (input.pressed(button)) {
        joystick = static_cast<std::uint8_t>(joystick & ~mask);
      }
    };
    press_bit(joystick_buttons_[0], 0x20); // Up
    press_bit(joystick_buttons_[1], 0x80); // Down
    press_bit(joystick_buttons_[2], 0x10); // Left
    press_bit(joystick_buttons_[3], 0x40); // Right
    press_bit(joystick_buttons_[4], 0x04); // Fire 1
    press_bit(joystick_buttons_[5], 0x08); // Fire 2
    joystick_state_ = joystick;

    for (std::size_t i = 0; i < tape_buttons_.size(); ++i) {
      const bool down = input.pressed(tape_buttons_[i]);
      if (down && !tape_held_[i]) {
        tape_button(static_cast<int>(i));
      }
      tape_held_[i] = down;
    }
  }

  void tape_button(int button) {
    switch (button) {
    case 0:
      if (deck_.loaded() && !deck_.recording()) {
        deck_.play();
      }
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      break;
    case 3:
      deck_.skip_block(true);
      break;
    case 4:
      deck_.skip_block(false);
      break;
    case 5:
      record_tape();
      break;
    default:
      break;
    }
  }

  void record_tape() {
    if (!tapes_.current()) {
      const auto blank = blank_tape();
      if (blank) {
        const auto index = add(kTapeSlot, blank->image, "blank." + blank->extension);
        select(kTapeSlot, index);
      }
    }
    deck_.record();
  }

  // ---- the bus ----

  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    if (address < kTanexStart) {
      return true;
    }
    if (tanex_ && address >= kTanexStart && address < kTanramStart) {
      return true;
    }
    return ram_fitted_ && address >= kTanramStart && address < kIoStart;
  }

  void videoram_write(int offset, std::uint8_t value) {
    const auto chunky = static_cast<std::uint8_t>(chunky_on_ ? 1 : 0);
    if (video_ram_[static_cast<std::size_t>(offset)] != value ||
        chunky_buffer_[static_cast<std::size_t>(offset)] != chunky) {
      video_ram_[static_cast<std::size_t>(offset)] = value;
      chunky_buffer_[static_cast<std::size_t>(offset)] = chunky;
    }
  }

  std::uint8_t bffx_read(int offset) {
    std::uint8_t value = 0xFF;
    switch (offset & 3) {
    case 0:
      chunky_on_ = true; // reading &BFF0 enables chunky graphics for later video RAM writes
      break;
    case 3:
      polled_ = true;
      value = static_cast<std::uint8_t>(keyboard_.read() | (kbd_int_flag_ != 0 ? 0x80 : 0));
      break;
    default:
      break;
    }
    return value;
  }

  void bffx_write(int offset, std::uint8_t value) {
    switch (offset & 3) {
    case 0:
      kbd_int_flag_ = 0; // reset the keyboard interrupt flag
      break;
    case 1:
      nmi_delay_ = kNmiDelay; // start the delayed NMI (single step)
      break;
    case 2:
      keyboard_.write(value);
      if (keyboard_.kind() == KeyboardKind::Mt006) {
        kbd_int_flag_ = ((value & 0x10) != 0) ? 1 : 0; // the keypad's strobe is bit 4
      }
      break;
    case 3:
      chunky_on_ = false; // disable chunky graphics
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (address < kTanexStart) {
      return address < kVideoRam ? system_ram_[address] : video_ram_[address - kVideoRam];
    }
    if (address >= kTanbug) {
      return tanbug_[address - kTanbug];
    }
    if (address >= kBff0 && address < 0xC000) {
      return bffx_read(address & 3);
    }
    std::uint8_t data = 0xFF;
    if (ram_fitted_ && ((block_register_ >> 4) & 7) == 0 && address >= kTanramStart && address < kIoStart) {
      data = static_cast<std::uint8_t>(data & tanram_[address - kTanramStart]);
    }
    if (tanex_) {
      if (address >= kTanexStart && address < kTanramStart) {
        data = static_cast<std::uint8_t>(data & tanex_ram_[address - kTanexStart]);
      }
      switch (address & 0xFFF0) {
      case kVia0Base:
        polled_ = true; // reading port A polls the joystick
        data = static_cast<std::uint8_t>(data & via0_.read(address & 0x0F));
        break;
      case kAciaBase:
        data = static_cast<std::uint8_t>(data & acia_.read(address & 3));
        break;
      case kVia1Base:
        data = static_cast<std::uint8_t>(data & via1_.read(address & 0x0F));
        break;
      default:
        break;
      }
      if (address >= kTanexRom && address < kTanbug) {
        data = static_cast<std::uint8_t>(data & tanex_rom_[address & 0x3FFF]);
      }
    }
    if (sound_board_) {
      if (address == kSoundBase + 1) {
        data = static_cast<std::uint8_t>(data & ay0_.read());
      } else if (address == kSoundBase + 3) {
        data = static_cast<std::uint8_t>(data & ay1_.read());
      }
    }
    return data;
  }

  [[nodiscard]] std::uint8_t read_peek(std::uint16_t address) const {
    if (address < kTanexStart) {
      return address < kVideoRam ? system_ram_[address] : video_ram_[address - kVideoRam];
    }
    if (address >= kTanbug) {
      return tanbug_[address - kTanbug];
    }
    if (address >= kBff0 && address < 0xC000) {
      if ((address & 3) == 3) {
        return static_cast<std::uint8_t>(keyboard_.read() | (kbd_int_flag_ != 0 ? 0x80 : 0));
      }
      return 0xFF;
    }
    std::uint8_t data = 0xFF;
    if (ram_fitted_ && ((block_register_ >> 4) & 7) == 0 && address >= kTanramStart && address < kIoStart) {
      data = static_cast<std::uint8_t>(data & tanram_[address - kTanramStart]);
    }
    if (tanex_) {
      if (address >= kTanexStart && address < kTanramStart) {
        data = static_cast<std::uint8_t>(data & tanex_ram_[address - kTanexStart]);
      }
      switch (address & 0xFFF0) {
      case kVia0Base:
        data = static_cast<std::uint8_t>(data & via0_.peek(address & 0x0F));
        break;
      case kAciaBase:
        data = static_cast<std::uint8_t>(data & acia_.peek(address & 3));
        break;
      case kVia1Base:
        data = static_cast<std::uint8_t>(data & via1_.peek(address & 0x0F));
        break;
      default:
        break;
      }
      if (address >= kTanexRom && address < kTanbug) {
        data = static_cast<std::uint8_t>(data & tanex_rom_[address & 0x3FFF]);
      }
    }
    if (sound_board_) {
      if (address == kSoundBase + 1) {
        data = static_cast<std::uint8_t>(data & ay0_.read());
      } else if (address == kSoundBase + 3) {
        data = static_cast<std::uint8_t>(data & ay1_.read());
      }
    }
    return data;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kIoStart && address < 0xC000 && port_write_hook_) {
      port_write_hook_(address, value);
    }
    if (address < kTanexStart) {
      if (address < kVideoRam) {
        system_ram_[address] = value;
      } else {
        videoram_write(address - kVideoRam, value);
      }
      return;
    }
    if (address >= kBff0 && address < 0xC000) {
      bffx_write(address & 3, value);
      return;
    }
    if (address == 0xFFFF) {
      block_register_ = value; // the Microtan bus's memory management control
      return;
    }
    if (address >= kTanbug) {
      return;
    }
    if (tanex_) {
      if (address >= kTanexStart && address < kTanramStart) {
        tanex_ram_[address - kTanexStart] = value;
      }
      switch (address & 0xFFF0) {
      case kVia0Base:
        via0_.write(address & 0x0F, value);
        break;
      case kAciaBase:
        acia_.write(address & 3, value);
        break;
      case kVia1Base:
        via1_.write(address & 0x0F, value);
        break;
      default:
        break;
      }
    }
    if (ram_fitted_ && ((block_register_ & 7) == 0) && address >= kTanramStart && address < kIoStart) {
      tanram_[address - kTanramStart] = value;
    }
    if (sound_board_) {
      const auto frame_cycle = static_cast<std::uint32_t>(line_ * kCyclesPerLine + cycle_);
      switch (address) {
      case kSoundBase + 0:
        ay0_.select_register(static_cast<std::uint8_t>(value & 15));
        break;
      case kSoundBase + 1:
        ay0_.update(synth_, static_cast<int>(frame_cycle));
        ay0_.write(value);
        break;
      case kSoundBase + 2:
        ay1_.select_register(static_cast<std::uint8_t>(value & 15));
        break;
      case kSoundBase + 3:
        ay1_.update(synth_, static_cast<int>(frame_cycle));
        ay1_.write(value);
        break;
      default:
        break;
      }
    }
    if (address == kSoundBase + 4) {
      sound_latch_ = (value & 1) != 0;
    }
  }

  // ---- the cycle ----

  void drive_via_pins() {
    if (!tanex_) {
      return;
    }
    const std::uint8_t pa_out = static_cast<std::uint8_t>(via0_.a.or_ | ~via0_.a.ddr);
    via0_.a.p = static_cast<std::uint8_t>(pa_out & joystick_state_);
    via0_.b.p = static_cast<std::uint8_t>(via0_.b.or_ | ~via0_.b.ddr);
    via0_.b.c2 = tape_level_ ? 1 : 0;
    via1_.a.p = static_cast<std::uint8_t>(via1_.a.or_ | ~via1_.a.ddr);
    via1_.b.p = static_cast<std::uint8_t>(via1_.b.or_ | ~via1_.b.ddr);
  }

  [[nodiscard]] bool irq_pending() const { return kbd_int_flag_ != 0 || (tanex_ && (via0_.irq() || via1_.irq())); }

  void cycle(std::uint32_t frame_cycle) {
    scan_phase_ += kScanHz;
    if (scan_phase_ >= kCpuHz) {
      scan_phase_ -= kCpuHz;
      if (keyboard_.scan()) {
        kbd_int_flag_ = 1;
      }
    }
    if (tanex_ && deck_.playing()) {
      tape_level_ = deck_.ear_bit(static_cast<std::int64_t>(cycles_));
    }
    if (nmi_delay_ > 0) {
      if (--nmi_delay_ == 0) {
        nmi_line_ = true;
      }
    } else {
      nmi_line_ = false;
    }
    cpu_.set_nmi(nmi_line_);

    drive_via_pins();
    if (tanex_) {
      static_cast<void>(via0_.phi2_leading());
      static_cast<void>(via1_.phi2_leading());
    }
    cpu_.set_irq(irq_pending());

    const bool starting = cpu_.sync();
    const auto fetch_address = cpu_.address();
    if (starting && accelerate_ && tanex_ && deck_.playing() && !deck_.recording()) {
      accelerate_tape(fetch_address);
    }
    cpu_.decode();
    if (starting) {
      if (cpu_.interrupting()) {
        interrupt_pending_ = true;
      } else {
        if (trace_sink_ && interrupt_pending_) {
          trace_sink_({"====IRQ====", {}});
        }
        if (trace_sink_ || exec_hook_ || step_hook_) {
          hook_instruction(fetch_address);
        }
        interrupt_pending_ = false;
      }
    }
    cpu_.access();

    drive_via_pins();
    if (tanex_) {
      static_cast<void>(via0_.phi2_trailing());
      static_cast<void>(via1_.phi2_trailing());
      // VIA 0 PB7 is the cassette's write signal (through T1's PB7 output in XBUG's tape
      // routines, or the port bit).
      const bool out = via0_.pb7();
      if (out != tape_out_) {
        tape_out_ = out;
        if (deck_.recording()) {
          deck_.record_level(out, static_cast<std::int64_t>(cycles_));
        }
      }
    }
    cpu_.set_irq(irq_pending());

    beeper_.set_level(synth_, frame_cycle, sound_latch_);
    bool tape_level = false;
    if (deck_.recording()) {
      tape_level = tape_out_;
    } else if (deck_.playing()) {
      tape_level = tape_level_;
    }
    tape_beeper_.set_level(synth_, frame_cycle, tape_level);

    ++cycles_;
  }

  void hook_instruction(std::uint16_t address) {
    if (trace_sink_) {
      char regs[96];
      std::snprintf(regs, sizeof regs, "A:%02X X:%02X Y:%02X S:%02X P:%02X Cy:%llu", cpu_.A, cpu_.X, cpu_.Y, cpu_.S,
                    cpu_.P, static_cast<unsigned long long>(cycles_));
      char at[8];
      std::snprintf(at, sizeof at, "$%04X", address);
      trace_sink_({std::string(at) + "  " + disassemble(address).text, regs});
    }
    if (exec_hook_) {
      exec_hook_(address);
    }
    if (step_hook_) {
      step_hook_({address, 0x100u + cpu_.S, interrupt_pending_});
    }
  }

  // ---- cassette loader acceleration ----
  // XBUG's tape input (F53D, used by BASIC's LOAD and the Toolkit) waits for each CB2 edge in
  // the loop at F541-F546, then reads VIA 0's T2 high byte to measure the pulse. While the CPU
  // sits there, wind the tape on to just before the next edge: VIA 0 is clocked through the
  // skipped cycles on a copy (T2 counts down exactly as it would), and only whole cycles with
  // the tape line unchanged are skipped, so the ROM measures the same pulse and decodes the same
  // byte. The frame's CPU cycles stay exact; the load simply takes fewer of them.
  void accelerate_tape(std::uint16_t address) {
    if (address != 0xF541) {
      return;
    }
    const auto now = static_cast<std::int64_t>(cycles_);
    const auto edge = deck_.cycles_to_next_edge(now);
    if (edge <= 2) {
      return;
    }
    const auto skip = edge - 1;
    const bool line = deck_.ear_bit(now);
    devices::Via6522 v0 = via0_;
    for (std::int64_t k = 0; k < skip; ++k) {
      v0.b.c2 = line ? 1 : 0;
      static_cast<void>(v0.phi2_leading());
      v0.b.c2 = line ? 1 : 0;
      static_cast<void>(v0.phi2_trailing());
    }
    via0_ = v0;
    deck_.advance(now, skip);
  }

  // ---- picture ----

  void render() {
    constexpr std::uint32_t kBorder = 0xFF000000u;
    std::fill(framebuffer_.begin(), framebuffer_.end(), kBorder);
    for (int row = 0; row < kRows; ++row) {
      const int top = kActiveTop + row * kCharHeight;
      for (int col = 0; col < kColumns; ++col) {
        const int index = row * kColumns + col;
        const std::uint8_t code = video_ram_[static_cast<std::size_t>(index)];
        const bool chunky = chunky_buffer_[static_cast<std::size_t>(index)] != 0;
        const std::uint8_t* glyph = (chunky ? chunky_font_.data() : charset_.data()) + code * kCharHeight;
        const int left = kActiveLeft + col * kCharWidth;
        for (int gy = 0; gy < kCharHeight; ++gy) {
          const std::uint8_t bits = glyph[gy];
          if (bits == 0) {
            continue;
          }
          auto* line = framebuffer_.data() + static_cast<std::size_t>(top + gy) * kScreenWidth + left;
          for (int gx = 0; gx < kCharWidth; ++gx) {
            if ((bits & (0x80 >> gx)) != 0) {
              line[gx] = colour_;
            }
          }
        }
      }
    }
  }

  // ---- snapshots and .hex quickloads ----

  void set_cpu_registers(const std::uint8_t* regs) {
    const auto pc = static_cast<std::uint16_t>(regs[0] | (regs[1] << 8));
    cpu_.P = regs[2];
    cpu_.A = regs[3];
    cpu_.X = regs[4];
    cpu_.Y = regs[5];
    cpu_.S = regs[6];
    cpu_.jump(pc, read_peek(pc));
  }

  void apply_snapshot_buffer(const std::uint8_t* data) {
    for (int i = 0; i < 0x2000; ++i) {
      write(static_cast<std::uint16_t>(i), data[i]);
    }
    for (int i = 0; i < 512; ++i) {
      chunky_buffer_[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((data[8192 + i / 8] >> (i & 7)) & 1);
    }
    set_cpu_registers(data + 8256);
  }

  void apply_m65_snapshot(std::span<const std::uint8_t> data) {
    const std::uint32_t ramend = data[2] | (static_cast<std::uint32_t>(data[3]) << 8);
    std::size_t base = 4;
    for (std::uint32_t i = 0; i <= ramend && i < 0x10000; ++i) {
      write(static_cast<std::uint16_t>(i), data[base + i]);
    }
    base += static_cast<std::size_t>(ramend) + 1;
    for (int i = 0; i < 16; ++i) {
      write(static_cast<std::uint16_t>(kVia0Base + i), data[base + static_cast<std::size_t>(i)]);
    }
    base += 16;
    for (int i = 0; i < 16; ++i) {
      write(static_cast<std::uint16_t>(kVia1Base + i), data[base + static_cast<std::size_t>(i)]);
    }
    base += 16;
    for (int i = 0; i < 4; ++i) {
      bffx_write(i, data[base + static_cast<std::size_t>(i)]);
    }
    base += 16;
    write(kSoundBase + 4, data[base++]);
    chunky_on_ = data[base++] != 0;
    for (int i = 0; i < 16; ++i) {
      write(kSoundBase + 0, static_cast<std::uint8_t>(i));
      write(kSoundBase + 1, data[base + static_cast<std::size_t>(i)]);
    }
    base += 16;
    for (int i = 0; i < 16; ++i) {
      write(kSoundBase + 2, static_cast<std::uint8_t>(i));
      write(kSoundBase + 3, data[base + static_cast<std::size_t>(i)]);
    }
    base += 16;
    for (int i = 0; i < 512; ++i) {
      chunky_buffer_[static_cast<std::size_t>(i)] =
          static_cast<std::uint8_t>((data[base + static_cast<std::size_t>(i / 8)] >> (i & 7)) & 1);
    }
    base += 64;
    const std::uint8_t regs[7] = {data[base + 0], data[base + 1], data[base + 2], data[base + 3],
                                  data[base + 4], data[base + 5], data[base + 6]};
    set_cpu_registers(regs);
  }

  void apply_hex_program(std::span<const std::uint8_t> image) {
    std::array<std::uint8_t, kSnapshotSize> buffer{};
    const auto text = std::string_view(reinterpret_cast<const char*>(image.data()), image.size());
    if (!text.empty() && text.front() == ':') {
      parse_intel_hex(buffer, text);
    } else {
      parse_zillion_hex(buffer, text);
    }
    apply_snapshot_buffer(buffer.data());
  }

  void apply_snapshot_image(std::span<const std::uint8_t> image) {
    if (image.size() == kSnapshotSize) {
      apply_snapshot_buffer(image.data());
    } else {
      apply_m65_snapshot(image);
    }
  }

  // ---- the tape ----

  void load_tape() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  // ---- OnScreenKeyboard ----

  std::vector<KeyboardRow> keyboard_layout() const override {
    return keyboard_.kind() == KeyboardKind::Mt009 ? mt009_keyboard_rows() : mt006_keyboard_rows();
  }
  KeyboardStyle keyboard_style() const override { return {"microtan"}; }

  // ---- TapeDeckStatus and DriveLight ----

  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < deck_.blocks().size(); ++i) {
      out.push_back(deck_.block_info(static_cast<int>(i)));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }
  [[nodiscard]] bool light_on() const override { return deck_.playing() || deck_.recording(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == kSnapshotSlot) {
      if (!valid_snapshot_size(image)) {
        throw std::runtime_error(name + " is not a Microtan snapshot (.m65 or .dmp).");
      }
      const auto index = snapshots_.add(std::move(name), hash, std::move(image));
      if (!snapshots_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == kProgramSlot) {
      if (image.empty()) {
        throw std::runtime_error(name + " is not a Microtan .hex program.");
      }
      const auto index = programs_.add(std::move(name), hash, std::move(image));
      if (!programs_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == kTapeSlot) {
      std::vector<devices::TapeBlock> blocks;
      try {
        blocks = devices::read_tape(image);
      } catch (const devices::TapeFormatError& error) {
        throw std::runtime_error(error.what());
      }
      const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(slot, index);
      }
      return index;
    }
    throw std::out_of_range("no such media slot");
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kSnapshotSlot) {
      if (snapshots_.current() == index) {
        return;
      }
      snapshots_.set_current(index);
      if (const auto* entry = snapshots_.current_entry()) {
        apply_snapshot_image(entry->value);
      }
      return;
    }
    if (slot == kProgramSlot) {
      if (programs_.current() == index) {
        return;
      }
      programs_.set_current(index);
      if (const auto* entry = programs_.current_entry()) {
        apply_hex_program(entry->value);
      }
      return;
    }
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    throw std::out_of_range("no such media slot");
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kSnapshotSlot) {
      if (snapshots_.current() == index) {
        snapshots_.set_current(std::nullopt);
      }
      snapshots_.remove(index);
      return;
    }
    if (slot == kProgramSlot) {
      if (programs_.current() == index) {
        programs_.set_current(std::nullopt);
      }
      programs_.remove(index);
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      return;
    }
    throw std::out_of_range("no such media slot");
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == kSnapshotSlot) {
      return snapshots_.names();
    }
    if (slot == kProgramSlot) {
      return programs_.names();
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }

  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == kSnapshotSlot) {
      return snapshots_.current();
    }
    if (slot == kProgramSlot) {
      return programs_.current();
    }
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }

  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(std::max(deck_.current_block(), 0)))
               : std::nullopt;
  }

  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    return {{"A", cpu_.A, 8}, {"X", cpu_.X, 8}, {"Y", cpu_.Y, 8},
            {"S", cpu_.S, 8}, {"P", cpu_.P, 8}, {"PC", cpu_.PC, 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto v8 = static_cast<std::uint8_t>(value);
    if (name == "A") {
      cpu_.A = v8;
    } else if (name == "X") {
      cpu_.X = v8;
    } else if (name == "Y") {
      cpu_.Y = v8;
    } else if (name == "S") {
      cpu_.S = v8;
    } else if (name == "P") {
      cpu_.P = v8;
    } else if (name == "PC") {
      const auto pc = static_cast<std::uint16_t>(value);
      cpu_.jump(pc, read_peek(pc));
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cycles_; }
  [[nodiscard]] std::string cpu_name() const override { return "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    const auto decoded = devices::disassemble_m6502(
        static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return read_peek(a); },
        devices::M6502Variant::Nmos6502);
    return {decoded.text, decoded.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6502: PC, opcode, registers (A, X, Y, S, P), cycles";
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_sink_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_hook_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }

  // ---- MemoryDomains ----

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Microtan& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.read_peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.write(static_cast<std::uint16_t>(address), value);
    }

  private:
    Microtan& machine_;
  };

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &bus_domain_; }

  // ---- data ----

  static constexpr std::size_t kSnapshotSlot = 0;
  static constexpr std::size_t kProgramSlot = 1;
  static constexpr std::size_t kTapeSlot = 2;

  Model model_;
  bool tanex_;
  bool ram_fitted_;
  bool sound_board_;
  bool accelerate_;
  Keyboard keyboard_;
  Link link_;
  Cpu cpu_;
  ControllerDefinition controller_{"Tangerine Microtan 65"};
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;

  std::array<std::uint8_t, 0x800> tanbug_{};
  std::array<std::uint8_t, 0x1000> charset_{};
  std::array<std::uint8_t, 0x1000> chunky_font_{};
  std::array<std::uint8_t, 0x3800> tanex_rom_{};
  std::array<std::uint8_t, 0x800> mt009_rom_{};

  std::array<std::uint8_t, 0x200> system_ram_{};
  std::array<std::uint8_t, 0x200> video_ram_{};
  std::array<std::uint8_t, 0x200> chunky_buffer_{};
  std::array<std::uint8_t, 0x1C00> tanex_ram_{};
  std::array<std::uint8_t, 0x9C00> tanram_{};

  devices::Via6522 via0_;
  devices::Via6522 via1_;
  devices::Mos6551 acia_;
  devices::Ay3891x ay0_;
  devices::Ay3891x ay1_;
  devices::OneBitBeeper beeper_{"Microtan"};
  devices::OneBitBeeper tape_beeper_{"Tape"};
  devices::StereoSynth synth_;
  TapeLink tape_link_;
  devices::TapeDeck deck_{tape_link_, static_cast<double>(kCpuHz) / 3'500'000.0};
  MediaQueue<std::vector<std::uint8_t>> snapshots_;
  MediaQueue<std::vector<std::uint8_t>> programs_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<MediaSlot> slots_{{"snapshot", "Snapshot", {"m65", "dmp"}, false},
                                {"program", "Program", {"hex"}, false},
                                {"tape", "Cassette", {"wav", "csw"}, true}};

  std::uint8_t block_register_ = 0;
  int kbd_int_flag_ = 0;
  int nmi_delay_ = 0;
  bool nmi_line_ = false;
  bool chunky_on_ = false;
  bool tape_level_ = true;
  bool tape_out_ = true;
  bool sound_latch_ = false;
  int scan_phase_ = 0;
  std::uint64_t cycles_ = 0;
  int line_ = 0, cycle_ = 0;
  bool polled_ = false;
  std::uint8_t joystick_state_ = 0xFF;
  bool power_held_ = false;
  bool reset_held_ = false;
  bool interrupt_pending_ = false;
  std::uint32_t colour_ = 0xFFF5F5F5u;
  int volume_ = 75;

  std::vector<std::size_t> keys_;
  std::vector<bool> key_held_;
  std::array<std::size_t, 6> joystick_buttons_{};
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  std::size_t reset_button_ = 0, power_button_ = 0;

  std::array<std::uint32_t, kScreenWidth * kScreenHeight> framebuffer_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;

  BusDomain bus_domain_{*this};
  ByteSpanDomain system_domain_{"System RAM", system_ram_};
  ByteSpanDomain video_domain_{"Video RAM", video_ram_};
  ByteSpanDomain chunky_domain_{"Chunky flags", chunky_buffer_};
  ByteSpanDomain tanex_domain_{"TANEX RAM", tanex_ram_};
  ByteSpanDomain tanram_domain_{"TANRAM", tanram_};
  ByteSpanDomain tanbug_domain_{"TANBUG ROM", tanbug_, false};
  ByteSpanDomain charset_domain_{"Character ROM", charset_, false};
  ByteSpanDomain tanex_rom_domain_{"TANEX ROM", tanex_rom_, false};
  std::array<MemoryDomain*, 9> domains_{&bus_domain_,    &system_domain_,  &video_domain_,
                                        &chunky_domain_, &tanex_domain_,   &tanram_domain_,
                                        &tanbug_domain_, &charset_domain_, &tanex_rom_domain_};
};

std::uint8_t Link::read(std::uint16_t address) {
  if (!machine_->cpu_.sync() && machine_->ram_access_hook_ && machine_->is_ram(address)) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read(address);
}

void Link::write(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_ && machine_->is_ram(address)) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write(address, value);
}

class MicrotanFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Tangerine ");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"microtan",
                                "",
                                "Tangerine Microtan 65",
                                "Microtan 65",
                                "Vitrine contributors",
                                "Tangerine Microtan 65 and Micron 6502 computers, with the TANEX board, TANBUG, "
                                "chunky graphics, the MT009 keyboard or MT006 hex keypad, cassettes and snapshots.",
                                "Tangerine", 1979};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502, 0.75 MHz", "discrete logic", "General Instrument AY-3-8910", "1K to 48K", "cassette"},
        {"micron", "", "", "", "", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  std::span<const FirmwareRequirement> firmware() const override { return microtan::firmware_requirements(); }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Microtan>(params);
  }
  std::vector<std::string> per_model_sync_keys() const override { return {"tanbug"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "micron") {
      return {{"tanbug", std::string("tanbug1")}};
    }
    return {{"tanbug", std::string("tanbug23")}};
  }
  std::map<std::string, std::string> default_bindings() const override { return microtan::default_bindings(); }
};

} // namespace

const emu::CoreFactory& microtan_factory() {
  static const MicrotanFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
