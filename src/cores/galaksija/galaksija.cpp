// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Krzysztof Strzecha, Miodrag Milanovic
// Derived from: MAME galaxy.cpp and src/lib/formats/gtp_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Galaksija (1983, Voja Antonić, built by Elektronika inženjering) and the Galaksija Plus (1985,
// Nenad Dunjić): an 8-bit Z80 computer that makes its video with the CPU's own refresh cycles.
//
// There is no video chip. The character generator (2K EPROM) and the shift register are fed by the
// byte the Z80 reads at its refresh address (I:R, with address bit 7 supplied by bit 7 of the output
// latch at &2038-&203F when that bit is clear). A 192 T-state line holds 48 character cells of 8
// pixels each at 6.144 MHz (the CPU's 3.072 MHz clock doubled). The ROM's interrupt routine runs the
// 16 rows of 12 scanlines for text; the Plus's ROM C, or a game's own IM 2 handler, switches the
// latch's bit 1 on and feeds a 256-pixel-wide bitmap one 32-byte line at a time.
//
// The latch bits 2..5 are the character generator's row address in text mode; bit 1 selects the
// bitmap mode; bit 7 joins the video address; bits 2 and 6 feed the cassette output. The keyboard is
// memory-mapped at &2000-&2037 (one contact per address, active low); the latch is at &2038-&203F,
// mirrored through &27FF. See docs/galaksija.md.

#include "cores/galaksija/galaksija.h"

#include "common/hash.h"
#include "cores/galaksija/keyboard.h"
#include "cores/galaksija/tape.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kCpuHz = 3'072'000;
constexpr int kAyHz = kCpuHz / 2;
constexpr int kTapeHz = 3'500'000;
constexpr int kFrameCycles = 61'440;
constexpr int kCellsPerLine = 48;
constexpr int kVisibleWidth = 384;
constexpr int kVisibleHeight = 208;
constexpr int kCellCycles = 4;
constexpr int kCellOffset = 3; // the 32-column field sits in the middle: 8-cell borders either side
constexpr int kTextTopLines = 2;

constexpr std::uint16_t kRomABase = 0x0000;
constexpr std::uint16_t kRomBBase = 0x1000;
constexpr std::uint16_t kIoBase = 0x2000;
constexpr std::uint16_t kRamBase = 0x2800;
constexpr std::uint16_t kPlusRomC = 0xE000;
constexpr std::uint16_t kPlusRomD = 0xF000;
constexpr std::size_t kRomSize = 4096;
constexpr std::size_t kChargenSize = 2048;
constexpr std::size_t kMaxRam = 54 * 1024;
constexpr std::size_t kPlusRam = 0xB800;

constexpr std::uint8_t kLatchGraphics = 0x02;
constexpr int kTapeOutputAmplitude = 900;

constexpr std::size_t kSnapshotV1Size = 8268;
constexpr std::size_t kSnapshotV2Size = 8244;
constexpr std::size_t kSnapshotV1Ram = 0x084C;
constexpr std::size_t kSnapshotV2Ram = 0x0834;
constexpr std::size_t kSnapshotRamSize = 0x1800;

std::string lowercase(std::string text) {
  for (char& c : text) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return text;
}

bool ends_with(const std::string& text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

class Galaksija;

struct Link {
  Galaksija* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Galaksija final : public Core,
                        private MemoryDomains,
                        private MediaBay,
                        private OnScreenKeyboard,
                        private DriveLight,
                        private TapeDeckStatus,
                        private SoundChipLog,
                        private Debuggable,
                        private Disassembler,
                        private Tracer,
                        private ExecHooks {
  friend struct Link;

public:
  explicit Galaksija(const CoreCreateParams& params)
      : plus_(params.sync_settings.get_string("model") == "Galaksija Plus"),
        cpu_(Link{this}),
        controller_("Galaksija"),
        keyboard_(controller_),
        deck_(tape_host_, static_cast<double>(kCpuHz) / kTapeHz) {
    const auto& sync = params.sync_settings;
    const auto load = [&](const std::string& id, std::size_t size) {
      const auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error("The Galaksija needs its firmware (" + id + "): see the firmware manager.");
      }
      return *data;
    };

    const bool rom_b = sync.get_bool("rom_b");
    if (plus_ && !rom_b) {
      throw std::runtime_error("The Galaksija Plus needs ROM B (4K at &1000)");
    }
    std::string rom_a = sync.get_string("rom_a");
    if (!rom_b && !plus_) {
      rom_a = "v28";
    }
    if (rom_a == "v29c" && !plus_) {
      throw std::runtime_error("ROM A v29c boots the Galaksija Plus's ROM C: choose Galaksija Plus or another ROM A");
    }
    const std::string rom_a_id = rom_a == "v29"    ? "galaksija.rom_a_v29"
                                 : rom_a == "v29c" ? "galaksija.rom_a_v29c"
                                 : rom_a == "v28p" ? "galaksija.rom_a_v28p"
                                                    : "galaksija.rom_a_v28";
    const auto a = load(rom_a_id, kRomSize);
    std::copy(a.begin(), a.end(), rom_a_.begin());
    if (rom_b) {
      const auto b = load("galaksija.rom_b", kRomSize);
      std::copy(b.begin(), b.end(), rom_b_.begin());
    } else {
      rom_b_.fill(0xFF);
    }
    if (plus_) {
      const auto c = load("galaksija.rom_c", kRomSize);
      std::copy(c.begin(), c.end(), rom_c_.begin());
    }
    const std::string chargen = sync.get_string("chargen") == "Eling" ? "galaksija.chr_eling" : "galaksija.chr_mipro";
    const auto font = load(chargen, kChargenSize);
    std::copy(font.begin(), font.end(), chargen_.begin());

    if (plus_) {
      ram_size_ = kPlusRam;
    } else {
      ram_size_ = static_cast<std::size_t>(std::stoi(sync.get_string("ram"))) * 1024;
    }
    ram_domain_.rebind(std::span<std::uint8_t>(ram_.data(), ram_size_));
    accelerate_ = sync.get_bool("accelerate");

    tape_buttons_.push_back(controller_.add_button("Play Tape", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Stop Tape", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Rewind Tape", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Next Tape Block", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Prev Tape Block", "Tape"));
    tape_buttons_.push_back(controller_.add_button("Record Tape", "Tape"));
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");

    slots_.push_back({"tape", "Cassette", {"gtp", "wav", "csw"}, true});
    snapshot_slot_ = slots_.size();
    slots_.push_back({"snapshot", "Snapshot", {"gal"}, false});

    tape_host_.machine_ = this;
    bus_.machine_ = this;
    if (plus_) {
      ay_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
      ay_.init_variable(kAyHz, kCpuHz);
      ay_.set_pan(devices::Ay3891x::Pan::Mono);
    }
    synth_.set_rates(kCpuHz, kAudioSampleRate);
    reset(true);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    chip_log_.clear();
    std::fill(framebuffer_.begin(), framebuffer_.end(), 0xFF000000u);
    const bool power = input.pressed(power_button_);
    const bool restart = input.pressed(reset_button_);
    if ((power && !power_held_) || (restart && !reset_held_)) {
      reset(power);
    }
    power_held_ = power;
    reset_held_ = restart;
    keyboard_.sample(input);
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && !tape_held_[index]) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    polled_ = false;

    irq_line_ = true;
    cpu_.FlagI = true;
    for (frame_cycle_ = 0; frame_cycle_ < kFrameCycles; ++frame_cycle_) {
      if (reset_held_) {
        ++cpu_.TotalExecutedCycles;
      } else {
        cpu_.ExecuteOne();
      }
      tick_video();
    }
    if (plus_) {
      ay_.end_frame(synth_, kFrameCycles);
    }
    audio_ = synth_.end_frame(kFrameCycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    logged_cycles_ = kFrameCycles;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, kFrameCycles};
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleWidth, kVisibleHeight, kVisibleWidth, kVisibleWidth, 288, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return {50, 1}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("galaksija", 2, [&] {
      archive.sync_array("ram", std::span(ram_.data(), ram_size_));
      archive.sync_array("rom_b", std::span(rom_b_));
      // (five transport buttons before version 2, which added Record Tape)
      archive.sync_array("tape_held",
                         archive.section_version() >= 2 ? std::span(tape_held_) : std::span(tape_held_).first(5));
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("latch", latch_);
      archive.sync("tape_out", tape_out_);
      archive.sync("video_cell", video_cell_);
      archive.sync("video_phase", video_phase_);
      archive.sync("video_active", video_active_);
      archive.sync("video_first", video_first_);
      archive.sync("irq_line", irq_line_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync("stream_active", stream_active_);
      archive.sync("stream_block", stream_block_);
      archive.sync("stream_pos", stream_pos_);
      archive.sync_vector("stream", stream_);
      cpu_.sync_state(archive);
      if (plus_) {
        ay_.sync_state(archive);
      }
      synth_.sync_state(archive);
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "galaksija/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
      snapshots_.sync_state(archive, "galaksija/snapshot");
    });
  }

private:
  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  [[nodiscard]] bool is_ram(std::uint16_t address) const {
    if (address < kRamBase) {
      return false;
    }
    if (plus_) {
      return address < kPlusRomC;
    }
    return static_cast<std::size_t>(address - kRamBase) < ram_size_;
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (address < kRomBBase) {
      return rom_a_[address - kRomABase];
    }
    if (address < kIoBase) {
      return rom_b_[address - kRomBBase];
    }
    if (address < kRamBase) {
      const int offset = address & 0x3F;
      if (offset == 0) {
        if (deck_.playing()) {
          const bool level = deck_.ear_bit(now());
          return level ? 0xFF : 0xFE;
        }
        return 0xFF;
      }
      if (offset <= 0x37) {
        polled_ = true;
        return keyboard_.pressed(offset) ? 0xFE : 0xFF;
      }
      return 0xFF;
    }
    if (is_ram(address)) {
      return ram_[static_cast<std::size_t>(address - kRamBase)];
    }
    if (plus_ && address >= kPlusRomC && address < kPlusRomD) {
      return rom_c_[address - kPlusRomC];
    }
    return 0xFF;
  }

  [[nodiscard]] std::uint8_t peek_memory(std::uint16_t address) const {
    if (address < kRomBBase) {
      return rom_a_[address - kRomABase];
    }
    if (address < kIoBase) {
      return rom_b_[address - kRomBBase];
    }
    if (address < kRamBase) {
      return 0xFF;
    }
    if (plus_ && address >= kPlusRomC && address < kPlusRomD) {
      return rom_c_[address - kPlusRomC];
    }
    if (!is_ram(address)) {
      return 0xFF;
    }
    return ram_[static_cast<std::size_t>(address - kRamBase)];
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address < kIoBase) {
      return;
    }
    if (address < kRamBase) {
      const int offset = address & 0x3F;
      if (offset >= 0x38) {
        latch_write(value);
      }
      return;
    }
    if (is_ram(address)) {
      ram_[static_cast<std::size_t>(address - kRamBase)] = value;
    }
  }

  void latch_write(std::uint8_t value) {
    latch_ = value;
    const int output = ((((value >> 6) ^ (value >> 2)) & 1) != 0) ? 0 : ((value & 0x40) != 0 ? -1 : 1);
    if (output != tape_out_) {
      const int delta = (output - tape_out_) * kTapeOutputAmplitude;
      if (frame_cycle_ >= 0 && delta != 0) {
        synth_.add_delta(static_cast<std::uint32_t>(frame_cycle_), delta, delta);
      }
      tape_out_ = output;
      // The output rests at 0 (bits 2 and 6 differ) and each pulse swings away from it; on tape that is a high rest
      // and a low pulse, as the GTP reader writes the signal and the ROM's loader reads it.
      deck_.record_level(tape_out_ == 0, now());
    }
  }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      latch_ = 0;
      tape_out_ = 1;
      video_first_ = 0;
      stream_active_ = false;
      stream_.clear();
      stream_pos_ = 0;
      stream_block_ = -1;
    }
    cpu_.ResetLine();
    cpu_.FlagI = false;
    irq_line_ = false;
    video_active_ = false;
    video_cell_ = 0;
    video_phase_ = 0;
    if (plus_) {
      ay_.reset();
    }
  }

  void start_video() {
    video_active_ = true;
    video_cell_ = 0;
    video_phase_ = 0;
  }

  void tick_video() {
    if (!video_active_) {
      return;
    }
    if (++video_phase_ < kCellCycles) {
      return;
    }
    video_phase_ = 0;
    const int cell = video_cell_++ - kCellOffset;
    if (cell < 0) {
      return;
    }
    const int line = cell / kCellsPerLine;
    const int column = cell % kCellsPerLine;
    const int y = line - kTextTopLines;
    if (y < 0 || y >= kVisibleHeight) {
      return;
    }
    const std::uint8_t r = static_cast<std::uint8_t>(cpu_.Regs[Cpu::R]);
    const std::uint8_t i = static_cast<std::uint8_t>(cpu_.Regs[Cpu::I]);
    const std::uint16_t address =
        static_cast<std::uint16_t>((static_cast<std::uint16_t>(i) << 8) | r | ((~latch_) & 0x80));
    std::uint8_t code = 0;
    if ((latch_ & kLatchGraphics) == 0) {
      if (video_first_ == 0 && (r & 0x1F) == 0) {
        code = 0x00;
        video_first_ = 1;
      } else {
        std::uint8_t character = static_cast<std::uint8_t>(peek_memory(address) & 0xBF);
        character = static_cast<std::uint8_t>(character + ((character & 0x80) >> 1));
        const int row = (latch_ >> 2) & 0x0F;
        code = static_cast<std::uint8_t>(chargen_[((character & 0x7F) + (row << 7)) & 0x7FF] ^ 0xFF);
        video_first_ = 0;
      }
    } else {
      // Graphics: the refresh byte is eight pixels of the bitmap. The Plus's ISR sets R for
      // each 32-byte row, so there is no duplicate character cell to skip here.
      code = static_cast<std::uint8_t>(peek_memory(address) ^ 0xFF);
    }
    std::uint32_t* row = framebuffer_.data() + static_cast<std::ptrdiff_t>(y) * kVisibleWidth + column * 8;
    for (int bit = 0; bit < 8; ++bit) {
      row[bit] = ((code >> bit) & 1) != 0 ? 0xFFFFFFFFu : 0xFF000000u;
    }
  }

  void irq_acknowledge() {
    irq_line_ = false;
    cpu_.FlagI = false;
    start_video();
  }

  [[nodiscard]] static bool is_gtp_block(const devices::TapeBlock& block) {
    for (const auto& [kind, value] : block.info) {
      if (kind == devices::TapeInfo::Title && value == "GTP data") {
        return true;
      }
    }
    return false;
  }

  bool accelerate_byte_reader() {
    if (!accelerate_ || !deck_.playing()) {
      return false;
    }
    const int block_index = deck_.current_block();
    const auto& blocks = deck_.blocks();
    if (block_index < 0 || block_index >= static_cast<int>(blocks.size())) {
      return false;
    }
    const auto& block = blocks[static_cast<std::size_t>(block_index)];
    if (block.type != devices::TapeBlockType::PureData || block.data.empty() || !is_gtp_block(block)) {
      return false;
    }
    if (!stream_active_ || stream_block_ != block_index) {
      stream_.assign(100, 0x00);
      stream_.insert(stream_.end(), block.data.begin(), block.data.end());
      stream_pos_ = 0;
      stream_block_ = block_index;
      stream_active_ = true;
    }
    if (stream_pos_ >= stream_.size()) {
      return false;
    }
    const std::uint8_t value = stream_[stream_pos_++];
    cpu_.Regs[Cpu::C] = value;
    const std::uint16_t sp = cpu_.reg16(Cpu::SPl, Cpu::SPh);
    const std::uint16_t lo = peek_memory(sp);
    const std::uint16_t hi = peek_memory(static_cast<std::uint16_t>(sp + 1));
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, static_cast<std::uint16_t>(sp + 2));
    cpu_.RegPC = static_cast<std::uint16_t>(lo | (hi << 8));
    // The byte reader returns through &0E93: ADD A,B; LD B,A; RST 10 (compare HL with DE). The
    // loader relies on A, B and that compare's flags (its loop's end test), so finish the same way.
    const std::uint8_t sum = static_cast<std::uint8_t>(value + cpu_.Regs[Cpu::B]);
    cpu_.Regs[Cpu::B] = sum;
    const std::uint16_t hl = cpu_.reg16(Cpu::L, Cpu::H);
    const std::uint16_t de = cpu_.reg16(Cpu::E, Cpu::D);
    const auto compare = [&](std::uint8_t left, std::uint8_t right) {
      const int difference = static_cast<int>(left) - static_cast<int>(right);
      const std::uint8_t result = static_cast<std::uint8_t>(difference);
      int bits = 0;
      for (int bit = 0; bit < 8; ++bit) {
        bits += (result >> bit) & 1;
      }
      std::uint8_t flags = static_cast<std::uint8_t>((result & 0x80) | (result == 0 ? 0x40 : 0) |
                                                     ((left ^ right ^ result) & 0x10) |
                                                     ((bits & 1) == 0 ? 0x04 : 0) | 0x02 |
                                                     (difference < 0 ? 0x01 : 0));
      flags |= static_cast<std::uint8_t>(result & 0x28);
      cpu_.Regs[Cpu::F] = flags;
    };
    const std::uint8_t h = static_cast<std::uint8_t>(hl >> 8);
    const std::uint8_t d = static_cast<std::uint8_t>(de >> 8);
    if (h != d) {
      cpu_.Regs[Cpu::A] = h;
      compare(h, d);
    } else {
      const std::uint8_t l = static_cast<std::uint8_t>(hl & 0xFF);
      const std::uint8_t e = static_cast<std::uint8_t>(de & 0xFF);
      cpu_.Regs[Cpu::A] = l;
      compare(l, e);
    }
    if (stream_pos_ >= stream_.size()) {
      const std::int64_t elapsed = deck_.elapsed_tstates();
      const std::int64_t end = deck_.block_start_tstates(block_index + 1);
      const std::int64_t remaining = std::max<std::int64_t>(0, end - elapsed);
      const auto cycles = static_cast<std::int64_t>(remaining * (static_cast<double>(kCpuHz) / kTapeHz));
      deck_.advance(now(), cycles);
      stream_active_ = false;
      stream_.clear();
      stream_pos_ = 0;
      stream_block_ = -1;
    }
    return true;
  }

  void on_exec_fetch(std::uint16_t address) {
    if (address == 0x0EDD) {
      accelerate_byte_reader();
    }
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::SoundChipLog:
      return plus_ ? static_cast<SoundChipLog*>(this) : nullptr;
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

  struct TapeLink final : devices::TapeHost {
    Galaksija* machine_ = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override {
      return machine_ != nullptr ? machine_->now() : 0;
    }
  };

  void tape_button(int button) {
    switch (button) {
    case 0:
      if (!deck_.loaded() || deck_.playing()) {
        deck_.play();
        break;
      }
      if (!deck_.blocks().empty() && deck_.current_block() >= 0 &&
          deck_.current_block() < static_cast<int>(deck_.blocks().size())) {
        const auto& block = deck_.blocks()[static_cast<std::size_t>(deck_.current_block())];
        deck_.set_ear_level(!block.levels.empty() ? block.levels[0] != 0 : block.initial_level);
      }
      deck_.play();
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      stream_active_ = false;
      break;
    case 3:
      deck_.skip_block(true);
      stream_active_ = false;
      break;
    case 4:
      deck_.skip_block(false);
      stream_active_ = false;
      break;
    case 5:
      deck_.record();
      break;
    default:
      break;
    }
  }

  void load_tape() {
    deck_.eject();
    stream_active_ = false;
    stream_.clear();
    stream_pos_ = 0;
    stream_block_ = -1;
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  static constexpr std::size_t kTapeSlot = 0;
  [[nodiscard]] std::span<const MediaSlot> slots() const override { return slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot >= slots_.size()) {
      throw std::out_of_range("No such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (slot == snapshot_slot_) {
      validate_snapshot(image);
      const auto index = snapshots_.add(std::move(name), hash, std::move(image));
      select(slot, index);
      return index;
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      const std::string lower = lowercase(name);
      if (ends_with(lower, ".gtp") || galaksija::looks_like_gtp(image)) {
        blocks = galaksija::read_gtp(image);
      } else if (devices::is_wav(image)) {
        blocks = devices::read_wav(image);
      } else if (devices::is_csw(image)) {
        blocks = devices::read_csw(image);
      } else {
        blocks = galaksija::read_gtp(image);
      }
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == snapshot_slot_) {
      snapshots_.set_current(index);
      if (const auto* entry = snapshots_.current_entry()) {
        apply_snapshot(entry->value);
      }
      return;
    }
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot == snapshot_slot_) {
      if (snapshots_.current() == index) {
        select(slot, std::nullopt);
      }
      snapshots_.remove(index);
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
    }
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == snapshot_slot_) {
      return snapshots_.names();
    }
    return tapes_.names();
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == snapshot_slot_) {
      return snapshots_.current();
    }
    return tapes_.current();
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    stream_active_ = false;
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == kTapeSlot && tapes_.current() == index && deck_.has_recordings()) {
      return Written{devices::write_csw(deck_.blocks()), "csw"};
    }
    return std::nullopt;
  }

  static void validate_snapshot(std::span<const std::uint8_t> image) {
    if (image.size() != kSnapshotV1Size && image.size() != kSnapshotV2Size) {
      throw std::runtime_error("Not a Galaksija .gal snapshot (must be 8268 or 8244 bytes)");
    }
  }

  void apply_snapshot(std::span<const std::uint8_t> image) {
    validate_snapshot(image);
    const bool v1 = image.size() == kSnapshotV1Size;
    cpu_.ResetLine();
    cpu_.DiscardResetSequence();
    const auto u16 = [&](std::size_t at) -> std::uint16_t {
      return static_cast<std::uint16_t>(image[at] | (static_cast<std::uint16_t>(image[at + 1]) << 8));
    };
    std::uint16_t af = 0, bc = 0, de = 0, hl = 0, ix = 0, iy = 0, pc = 0, sp = 0;
    std::uint16_t af2 = 0, bc2 = 0, de2 = 0, hl2 = 0;
    std::uint8_t iff1 = 0, iff2 = 0, im = 0, iff_i = 0, iff_r = 0;
    std::size_t ram_at = kSnapshotV2Ram;
    if (v1) {
      af = u16(0x00);
      bc = u16(0x04);
      de = u16(0x08);
      hl = u16(0x0C);
      ix = u16(0x10);
      iy = u16(0x14);
      pc = u16(0x18);
      sp = u16(0x1C);
      af2 = u16(0x20);
      bc2 = u16(0x24);
      de2 = u16(0x28);
      hl2 = u16(0x2C);
      iff1 = image[0x30];
      iff2 = image[0x34];
      im = image[0x3C];
      iff_i = image[0x40];
      iff_r = static_cast<std::uint8_t>((image[0x44] & 0x7F) | (image[0x48] & 0x80));
      ram_at = kSnapshotV1Ram;
    } else {
      af = u16(0x00);
      bc = u16(0x02);
      de = u16(0x04);
      hl = u16(0x06);
      ix = u16(0x08);
      iy = u16(0x0A);
      pc = u16(0x0C);
      sp = u16(0x0E);
      af2 = u16(0x10);
      bc2 = u16(0x12);
      de2 = u16(0x14);
      hl2 = u16(0x16);
      iff1 = image[0x18] & 0x01;
      iff2 = 0;
      im = static_cast<std::uint8_t>((image[0x18] >> 1) & 0x03);
      iff_i = image[0x19];
      iff_r = image[0x1A];
      ram_at = kSnapshotV2Ram;
    }
    cpu_.set_reg16(Cpu::F, Cpu::A, af);
    cpu_.set_reg16(Cpu::C, Cpu::B, bc);
    cpu_.set_reg16(Cpu::E, Cpu::D, de);
    cpu_.set_reg16(Cpu::L, Cpu::H, hl);
    cpu_.set_reg16(Cpu::Ixl, Cpu::Ixh, ix);
    cpu_.set_reg16(Cpu::Iyl, Cpu::Iyh, iy);
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, pc);
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, sp);
    cpu_.set_reg16(Cpu::F_s, Cpu::A_s, af2);
    cpu_.set_reg16(Cpu::C_s, Cpu::B_s, bc2);
    cpu_.set_reg16(Cpu::E_s, Cpu::D_s, de2);
    cpu_.set_reg16(Cpu::L_s, Cpu::H_s, hl2);
    cpu_.SetIFF1(iff1 != 0);
    cpu_.SetIFF2(iff2 != 0);
    cpu_.SetInterruptMode(im <= 2 ? im : 0);
    cpu_.Regs[Cpu::I] = iff_i;
    cpu_.Regs[Cpu::R] = iff_r;
    const std::size_t count = std::min<std::size_t>(ram_size_, kSnapshotRamSize);
    if (ram_at + count > image.size()) {
      throw std::runtime_error("Truncated .gal snapshot");
    }
    std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(ram_at), count, ram_.begin());
    irq_line_ = false;
    cpu_.FlagI = false;
    video_first_ = 0;
    video_active_ = false;
    stream_active_ = false;
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"galaksija"}; }

  bool light_on() const override { return deck_.playing() || deck_.recording(); }
  std::string light_label() const override { return "Tape"; }
  std::size_t media_slot() const override { return kTapeSlot; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  int current_block() const override { return deck_.current_block(); }
  std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title) {
          title = value;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
    }
    return out;
  }
  double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / kTapeHz;
  }
  double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / kTapeHz;
  }
  Controls controls() const override {
    return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  bool tape_recording() const override { return deck_.recording(); }
  std::optional<BlankTape> blank_tape() const override { return BlankTape{devices::write_csw({}), "csw"}; }

  std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip chip;
    chip.kind = SoundChipLog::Kind::Ay;
    chip.clock = kAyHz;
    chip.ay_type = 0x00;
    return {chip};
  }
  std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    chip_logging_ = on;
    chip_log_.clear();
    if (on) {
      chip_log_.reserve(1 << 16);
    }
  }
  std::span<const SoundChipLog::Write> chip_writes() const override { return chip_log_; }
  std::uint32_t logged_frame_cycles() const override { return logged_cycles_; }
  std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Ay || !plus_) {
      return {};
    }
    std::vector<std::uint8_t> out;
    for (const int value : ay_.registers()) {
      out.push_back(static_cast<std::uint8_t>(value));
    }
    return out;
  }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},
            {"F", c.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", c.Regs[C::I], 8},
            {"R", c.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint8_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t reg;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.reg] = v8;
        return true;
      }
    }
    return false;
  }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }
  std::string cpu_name() const override { return "Z80"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
  }
  std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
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
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t address) { return peek_memory(address); };
  }

  struct Bus final : MemoryDomain {
    Galaksija* machine_ = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 65536; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_memory(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write_memory(static_cast<std::uint16_t>(address), value);
    }
  };

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  bool plus_ = false;
  Cpu cpu_;
  ControllerDefinition controller_;
  galaksija::Keyboard keyboard_;
  TapeLink tape_host_;
  devices::TapeDeck deck_;
  devices::StereoSynth synth_;
  devices::Ay3891x ay_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;

  std::array<std::uint8_t, kRomSize> rom_a_{};
  std::array<std::uint8_t, kRomSize> rom_b_{};
  std::array<std::uint8_t, kRomSize> rom_c_{};
  std::array<std::uint8_t, kChargenSize> chargen_{};
  std::array<std::uint8_t, kMaxRam> ram_{};
  std::size_t ram_size_ = 6 * 1024;
  std::array<std::uint32_t, kVisibleWidth * kVisibleHeight> framebuffer_{};

  std::uint8_t latch_ = 0;
  int tape_out_ = 1;
  bool video_active_ = false;
  int video_cell_ = 0;
  int video_phase_ = 0;
  int video_first_ = 0;
  bool irq_line_ = false;
  bool reset_held_ = false;
  bool power_held_ = false;
  bool polled_ = false;
  int frame_cycle_ = 0;
  bool accelerate_ = true;

  std::vector<MediaSlot> slots_;
  std::size_t snapshot_slot_ = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> snapshots_;

  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;

  bool stream_active_ = false;
  int stream_block_ = -1;
  std::size_t stream_pos_ = 0;
  std::vector<std::uint8_t> stream_;

  bool chip_logging_ = false;
  std::vector<SoundChipLog::Write> chip_log_;
  std::uint32_t logged_cycles_ = 0;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_a_domain_{"ROM A", std::span(rom_a_), false};
  ByteSpanDomain rom_b_domain_{"ROM B", std::span(rom_b_), false};
  ByteSpanDomain rom_c_domain_{"ROM C", std::span(rom_c_), false};
  ByteSpanDomain chargen_domain_{"Character ROM", std::span(chargen_), false};
  std::array<MemoryDomain*, 6> domains_{&ram_domain_,     &bus_,           &rom_a_domain_,
                                        &rom_b_domain_,   &rom_c_domain_,  &chargen_domain_};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read_memory(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_ && machine_->is_ram(address)) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_ && machine_->is_ram(address)) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t) { return 0xFF; }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  if (!machine_->plus_) {
    return;
  }
  if ((port & 0x01) == 0) {
    machine_->ay_.select_register(value & 0x0F);
  } else {
    machine_->ay_.update(machine_->synth_, machine_->frame_cycle_);
    const int reg = machine_->ay_.selected_register();
    if (machine_->chip_logging_ && machine_->chip_log_.size() < machine_->chip_log_.capacity()) {
      machine_->chip_log_.push_back({static_cast<std::uint32_t>(machine_->frame_cycle_),
                                     SoundChipLog::Kind::Ay, static_cast<std::uint8_t>(reg), value});
    }
    machine_->ay_.write(value);
  }
}
void Link::OnExecFetch(std::uint16_t address) { machine_->on_exec_fetch(address); }
void Link::IRQACKCallback() { machine_->irq_acknowledge(); }

class GalaksijaFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"galaksija",
                                "",
                                "Galaksija",
                                "Galaksija",
                                "Vitrine contributors",
                                "The Galaksija and Galaksija Plus, Voja Antonić's Z80 home computers with software-made "
                                "video, cassette and (on the Plus) AY sound and high-resolution graphics.",
                                "Elektronika inženjering", 1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.07 MHz", "discrete logic, drawn by the Z80", "", "6K", "cassette"},
        {"Galaksija Plus", "", "", "General Instrument AY-3-8910", "48K", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine. The Galaksija (1983) or the Galaksija Plus (1985).", "Galaksija",
                      {{"Galaksija", "Galaksija"}, {"Galaksija Plus", "Galaksija Plus"}});
      schema.add_enum("rom_a", "ROM A", "The 4K BASIC/monitor ROM at &0000-&0FFF.", "v29",
                      {{"v29", "ROM A v29"}, {"v28p", "ROM A v28 (patched to boot ROM B)"}, {"v28", "ROM A v28"},
                       {"v29c", "ROM A v29c (Galaksija Plus, boots ROM C)"}});
      schema.add_bool("rom_b", "ROM B",
                      "The 4K ROM B at &1000-&1FFF. Off: a ROM A v28 machine without ROM B (MAME's \"v28 only\").",
                      true);
      schema.add_enum("chargen", "Character ROM", "The 2K character generator: Mipro's or Eling's.", "Mipro",
                      {{"Mipro", "Mipro"}, {"Eling", "Eling"}});
      schema.add_enum("ram", "RAM", "The RAM fitted on a Galaksija, in K (the Plus has 46K at &2800-&DFFF).", "6",
                      {{"2", "2K"}, {"6", "6K"}, {"22", "22K"}, {"38", "38K"}, {"54", "54K"}});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The ROM's load routine takes GTP data straight from the tape block instead of waiting for the "
                      "signal's timing loops; the memory loaded is identical. Off, it loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware{
        {"galaksija.rom_a_v29", "Galaksija ROM A v29 (4K)", false,
         {{"aea7a4c0c7ffe1f212f7b9faecfd728862ac6904", 4096, "Galaksija ROM A v29"}}},
        {"galaksija.rom_a_v29c", "Galaksija Plus ROM A v29c (4K)", false,
         {{"fdddae2b08d0dc81eb6191a92e60ac411d8150e9", 4096, "Galaksija Plus ROM A v29c"}}},
        {"galaksija.rom_a_v28", "Galaksija ROM A v28 (4K)", false,
         {{"ffc6bf2ec09eabdad76604a63f5dd697c30c4358", 4096, "Galaksija ROM A v28"}}},
        {"galaksija.rom_a_v28p", "Galaksija ROM A v28 patched (4K)", false,
         {{"dfc92163654a756b70f5a446daf49d7534f4c739", 4096, "Galaksija ROM A v28 (patched for ROM B)"}}},
        {"galaksija.rom_b", "Galaksija ROM B v5 (4K)", false,
         {{"5d5ab4313a2d0effe7572bb129193b64cab002c1", 4096, "Galaksija ROM B v5"}}},
        {"galaksija.rom_c", "Galaksija Plus ROM C (4K)", false,
         {{"b507b9026844eeb757547679907394aa42055eee", 4096, "Galaksija Plus ROM C"}}},
        {"galaksija.chr_mipro", "Galaksija character ROM (Mipro, 2K)", false,
         {{"cc73b0386b84383b4841e58a1c328cb67b0121d8", 2048, "Mipro character ROM"}}},
        {"galaksija.chr_eling", "Galaksija character ROM (Eling, 2K)", false,
         {{"19429a61dc5e55ddec3242a8f695e06dd7961f88", 2048, "Eling character ROM"}}},
    };
    return kFirmware;
  }
  std::vector<std::string> per_model_sync_keys() const override { return {"rom_a", "rom_b", "ram", "chargen"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "Galaksija Plus") {
      return {{"rom_a", std::string("v29c")}, {"rom_b", true}, {"ram", std::string("6")},
              {"chargen", std::string("Mipro")}};
    }
    return {{"rom_a", std::string("v29")}, {"rom_b", true}, {"ram", std::string("6")},
            {"chargen", std::string("Mipro")}};
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Galaksija>(params);
  }
  std::map<std::string, std::string> default_bindings() const override { return galaksija::Keyboard::bindings(); }
};

} // namespace

const emu::CoreFactory& galaksija_factory() {
  static const GalaksijaFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
