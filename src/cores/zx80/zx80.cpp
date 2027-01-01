// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sinclair ZX80, Vitrine's own. References (read for the behaviour): the ZX80's circuit diagram and the
// ZX80/ZX81 manuals; the ZX80's 4K Integer BASIC ROM and the ZX81's 8K ROM, disassembled (their display loop,
// the interrupt handler at &0038, the keyboard scan and the tape routines). See docs/zx80.md.

#include "cores/zx80/zx80.h"

#include "common/hash.h"
#include "cores/shared/zx_tape_loops.h"
#include "cores/zx80/keyboard.h"
#include "cores/zx80/zx_tape.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <cctype>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// ---- clocks and the television ----
constexpr int kCpuHz = 3'250'000;
constexpr int kLineCycles = 207;        // one 15.625 kHz television line
constexpr int kLinesPal = 312;          // of a television's field
constexpr int kLinesOfRom = 310;        // that the ROMs make for it: 50.65 Hz
constexpr int kLinesNtsc = 262;         // 59.92 Hz
constexpr int kDotsPerCycle = 2;        // 6.5 MHz dot clock
constexpr int kActiveX = 140;           // where the first character of a line lands (dots)
constexpr int kIntPulse = 32;           // the interrupt line's pulse at the start of each line

constexpr std::uint8_t kNop = 0x00;
constexpr std::uint8_t kHalt = 0x76;    // the display file's newline: a HALT, and the end of the line

// The ROM's entry points used by the tape (see docs/zx80.md).
constexpr std::uint16_t kLoadLeader = 0x0207;  // the ZX80's LOAD: wait for the leader
constexpr std::uint16_t kLoadStore = 0x021D;   // the ZX80's LOAD: LD HL,&4000 (the first byte's address)
constexpr std::uint16_t kLoadDone = 0x0283;    // the ZX80's LOAD end: start BASIC on what was loaded
constexpr std::uint16_t kLoad8k = 0x0340;      // the 8K (ZX81) ROM's LOAD

enum class Model : int { Zx80, Zx80_8k };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: a ZX80 with its 4K Integer BASIC ROM, or the same hardware with the ZX81's 8K ROM "
               "fitted (no NMI generator, so the screen is blank while BASIC works).",
               "ZX80", {{"ZX80", "ZX80 (4K Integer BASIC)"}, {"ZX80-8K", "ZX80 with the 8K ROM (ZX81 BASIC)"}});
    s.add_enum("ram", "Memory", "The RAM fitted: the ZX80's own 1K, a 2K internal expansion, or a 16K RAM pack.",
               "1", {{"1", "1K"}, {"2", "2K"}, {"16", "16K"}});
    s.add_enum("hz", "Frame rate", "The television standard: 50 Hz (UK, 310 lines) or 60 Hz (US, 262 lines).", "50",
               {{"50", "50 Hz (PAL)"}, {"60", "60 Hz (NTSC)"}});
    s.add_bool("auto_tape", "Auto-play tape",
               "The tape starts as the ROM's LOAD begins (the ZX80 has no motor control: on the real machine you press "
               "PLAY after typing LOAD).",
               true);
    s.add_bool("flash_load", "Flash loading",
               "The ROM's tape load (LOAD) takes the whole file at once when it starts, without playing it. Off, "
               "the tape plays, as on the machine.",
               false);
    s.add_bool(
        "accelerate", "Accelerate tape loading",
        "The waits between a tape's pulses are cut short; every bit is still read from the signal and the memory "
        "loaded is identical. Off, tapes load in real time.",
        true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Picture", "The ZX80's black and white picture, or the green screen of a monitor.",
               "White", {{"White", "Black on paper white"}, {"Green", "Black on green"}});
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) { return v == "ZX80-8K" ? Model::Zx80_8k : Model::Zx80; }

class Zx80;

struct Link {
  Zx80* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t a);
  void IRQCallback();
  void NMICallback() {}
  void IRQACKCallback() {}
  // A6 is wired to /INT: R appears on the low address lines during each refresh, so the interrupt is
  // asserted while R's bit 6 is clear. The ROM loads R so that it falls at each display line's end.
  void OnInstructionEnd();
};
using Cpu = devices::Z80<Link>;

class Zx80 final : public Core,
                   private MemoryDomains,
                   private MediaBay,
                   private OnScreenKeyboard,
                   private DriveLight,
                   private TapeDeckStatus,
                   private Debuggable,
                   private Disassembler,
                   private Tracer,
                   private ExecHooks {
  friend struct Link;

public:
  explicit Zx80(const CoreCreateParams& params) : cpu_(Link{this}), controller_def_("ZX80") {
    const auto& sync = params.sync_settings;
    model_ = model_of(sync.get_string("model"));
    ram_size_ = sync.get_string("ram") == "16" ? 0x4000 : sync.get_string("ram") == "2" ? 0x800 : 0x400;
    ram_mask_ = ram_size_ - 1;
    ram_.assign(ram_size_, 0x00);
    lines_ = sync.get_string("hz") == "60" ? kLinesNtsc : kLinesPal;
    flash_load_ = sync.get_bool("flash_load");
    accelerate_ = sync.get_bool("accelerate");
    auto_tape_ = sync.get_bool("auto_tape");

    const auto need = [&](const char* id, std::size_t size, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != size) {
        throw std::runtime_error(std::string("The ZX80 needs its ") + what + " (" + id +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    if (model_ == Model::Zx80_8k) {
      rom_ = need("zx80.rom8k", 8192, "8K (ZX81) ROM");
    } else {
      rom_ = need("zx80.rom", 4096, "4K ROM");
    }

    for (const auto& name : zx80::kMatrix) {
      keys_.push_back(controller_def_.add_button(std::string(name), "Keyboard"));
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    media_slots_.push_back({"tape", "Tape", {"o", "p", "wav", "csw", "tzx"}});
    framebuffer_.assign(static_cast<std::size_t>(kFrameWidth) * kMaxLines, kBlack);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine();
    }
    power_held_ = power;
    reset_held_ = reset;
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }
    read_controls(input);
    polled_ = false;

    // While the ROM draws a picture, the ULA's video is white (the paper and the border alike) except where the
    // display file writes ink. Without a picture (LOAD, SAVE, a crash) the television gets no signal: black.
    std::fill(framebuffer_.begin(), framebuffer_.end(), display_shown_ ? paper_ : kBlack);
    int_ticks_ = 0;
    frame_done_ = false;
    last_char_line_ = -1;
    std::int64_t executed = 0;
    while (!frame_done_ && line_ < kMaxLines) {
      if (reset_held_) {
        ++executed;
        cpu_.TotalExecutedCycles = executed;
        advance_ula();
        continue;
      }
      cpu_.ExecuteOne();
      executed = cpu_.TotalExecutedCycles;
      advance_ula();
    }
    frame_lines_ = line_;
    display_shown_ = last_char_line_ >= 0;
    if (display_shown_) {
      paper_top_ = std::clamp(last_char_line_ + 1 - 192, 0, lines_ - 192);
    }
    compose_window();
    line_ = 0;
    line_cycle_ = 0;
    chars_this_line_ = 0;
    cpu_.TotalExecutedCycles -= executed;
    frame_base_ += executed;

    if (flags.render_audio) {
      const auto frames = static_cast<std::size_t>(
          static_cast<double>(executed) * kAudioSampleRate / static_cast<double>(kCpuHz));
      audio_.assign(frames * kAudioChannels, 0);
    } else {
      audio_.clear();
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(executed)};
  }

  [[nodiscard]] VideoView video() const override {
    const int h = window_height();
    return {window_.data(), kWindowWidth, h, kWindowWidth, h * 4 / 3, h};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz),
                    static_cast<std::uint64_t>(kLineCycles * (lines_ == kLinesPal ? kLinesOfRom : lines_))};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    paper_ = s.get_string("palette") == "Green" ? 0xFF1F8A1Fu : 0xFFFFFFFFu;
  }

  void sync_state(StateArchive& ar) override {
    ar.section("zx80", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 2, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("line", line_);
        ar.sync("line_cycle", line_cycle_);
        ar.sync("row", row_);
        if (ar.section_version() >= 2) {
          ar.sync("in_sync", in_sync_);
        }
        ar.sync("chars_this_line", chars_this_line_);
        ar.sync("int_ticks", int_ticks_);
        ar.sync("frame_lines", frame_lines_);
        ar.sync("paper_top", paper_top_);
        ar.sync("display_shown", display_shown_);
        ar.sync("tape_out", tape_out_);
        ar.sync("tape_level", tape_level_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync("polled", polled_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("ram", std::span(ram_));
      });
      ar.section("tape", 2, [&] {
        if (ar.section_version() >= 2) {
          tape_skip_.sync_state(ar);
        }
        tapes_.sync_state(ar, "zx80/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      cpu_.sync_state(ar);
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    if (a < 0x2000) {
      return rom_[a % rom_.size()];
    }
    if (a >= 0x4000) {
      return ram_[a & ram_mask_];
    }
    return 0xFF;  // &2000-&3FFF: nothing drives the bus
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true);
    }
    if (a >= 0x4000) {
      ram_[a & ram_mask_] = v;
    }
  }

  std::uint8_t in(std::uint16_t port) {
    if ((port & 0xFF) != 0xFE) {
      return 0xFF;
    }
    polled_ = true;
    std::uint8_t keys = 0x1F;
    for (std::size_t row = 0; row < 8; ++row) {
      if ((port & (0x100u << row)) == 0) {
        keys = static_cast<std::uint8_t>(keys & matrix_[row]);
      }
    }
    // Bit 6 is a link on the board, there for 60 Hz: the ROM leaves out 48 lines then.
    std::uint8_t v = static_cast<std::uint8_t>(keys | (lines_ == kLinesNtsc ? 0xA0 : 0xE0));
    // The cassette input is bit 7 (the ROM's loader measures it with RLA), idle high; it is wired in only
    // while the tape runs, so the keyboard reads as they are when it does not.
    if (tape_playing()) {
      tape_level_ = deck_.ear_bit(now());
      tape_skip_.seen(tape_level_);
      v = static_cast<std::uint8_t>((v & 0x7Fu) | (tape_level_ ? 0x80u : 0x00u));
    }
    // The keyboard scan's first half-row read (A8 low) is also the frame's sync: the vertical counter restarts
    // there, as the ZX80's does. A TV ignores a sync long before its next field is due (its vertical timebase
    // freewheels), so one counts only after three quarters of a field: LOAD's loop reads the port with any value
    // in A, and the picture just rolls, as on the machine.
    in_sync_ = true;
    row_ = 0;
    if ((port & 0x0100u) == 0 && sync_due()) {
      frame_done_ = true;
    }
    return v;
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    in_sync_ = false;
    if ((port & 0xFF) == 0xFF) {
      // the cassette output: bit 0 (the ROM's SAVE shifts its bits into it)
      const bool level = (v & 1) != 0;
      if (level != tape_out_) {
        tape_out_ = level;
        deck_.record_level(level, now());
      }
    } else if ((port & 0xFF) == 0xFE && sync_due()) {
      // the 8K ROM's vertical sync (OUT to the ULA's sync latch) ends/restarts the frame
      frame_done_ = true;
    }
  }

protected:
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
  static constexpr int kFrameWidth = kLineCycles * kDotsPerCycle;
  static constexpr int kMaxLines = 400;
  static constexpr std::uint32_t kBlack = 0xFF000000u;
  // The television's visible window, as the ZX81 core shows it: 336 dots by 256 lines (224 at 60 Hz), with the
  // 256x192 picture 40 dots from the left and centred vertically. The raster line is only 414 dots long and the
  // picture starts 140 dots in, so the right border runs past the line's end; the border colour fills it.
  static constexpr int kWindowWidth = 336;
  static constexpr int kWindowLeft = kActiveX - 40;

  [[nodiscard]] int window_height() const { return lines_ == kLinesPal ? 256 : 224; }

  void compose_window() {
    const int h = window_height();
    const int top = std::clamp(paper_top_ - (h - 192) / 2, 0, lines_ - h);
    const std::uint32_t border = display_shown_ ? paper_ : kBlack;
    for (int y = 0; y < h; ++y) {
      const auto* src = framebuffer_.data() + static_cast<std::size_t>(top + y) * kFrameWidth;
      auto* dst = window_.data() + static_cast<std::size_t>(y) * kWindowWidth;
      for (int x = 0; x < kWindowWidth; ++x) {
        const int sx = kWindowLeft + x;
        dst[x] = sx < kFrameWidth ? src[sx] : border;
      }
    }
  }

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }
  [[nodiscard]] bool sync_due() const { return line_ >= lines_ * 3 / 4; }

  // ---- the ULA: the line's dots, the character row counter, and the interrupt ----

  void advance_ula() {
    ++line_cycle_;
    if (line_cycle_ >= kLineCycles) {
      line_cycle_ = 0;
      ++line_;
    }
  }

  // A display-file fetch: the ULA supplies a NOP, and turns the byte into pixels.
  std::uint8_t display_fetch(std::uint16_t a) {
    const auto b = read(a);
    if (b == kHalt) {
      chars_this_line_ = 0;  // the line ends here
      return b;
    }
    if ((b & 0x40) == 0) {
      // a character: bits 0-5 its code, bit 7 inverts it
      if (line_ < lines_) {
        last_char_line_ = line_;
      }
      if (chars_this_line_ < 32) {
        const int x = kActiveX + chars_this_line_ * 8;
        const int y = line_;
        if (y >= 0 && y < lines_) {
          const int code = b & 0x3F;
          const int font_addr = ((cpu_.Regs[Cpu::I] & 0xFF) << 8) | (code << 3) | (row_ & 7);
          const std::uint8_t bits =
              font_addr < static_cast<int>(rom_.size()) ? rom_[static_cast<std::size_t>(font_addr)] : 0xFF;
          const bool inv = (b & 0x80) != 0;
          auto* out = framebuffer_.data() + static_cast<std::size_t>(y) * kFrameWidth + static_cast<std::size_t>(x);
          for (int i = 0; i < 8; ++i) {
            const bool ink = (((bits >> (7 - i)) & 1) != 0) != inv;
            out[i] = ink ? kBlack : paper_;
          }
        }
      }
      ++chars_this_line_;
      return kNop;
    }
    return b;
  }

  // ---- power and reset ----

  void power_on() {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0x00});
    frame_lines_ = 0;
    display_shown_ = false;
    paper_top_ = lines_ - 192;
    last_char_line_ = -1;
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    frame_base_ = 0;
    line_ = 0;
    line_cycle_ = 0;
    row_ = 0;
    in_sync_ = false;
    chars_this_line_ = 0;
    int_ticks_ = 0;
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    next_sync_ = now();
  }

  // ---- input ----

  void read_controls(const InputFrame& input) {
    for (std::size_t i = 0; i < keys_.size(); ++i) {
      const auto row = i / 5;
      const auto bit = i % 5;
      if (input.pressed(keys_[i])) {
        matrix_[row] = static_cast<std::uint8_t>(matrix_[row] & ~(1u << bit));
      } else {
        matrix_[row] = static_cast<std::uint8_t>(matrix_[row] | (1u << bit));
      }
    }
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    Zx80* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  [[nodiscard]] bool tape_loaded() const { return deck_.loaded(); }
  [[nodiscard]] bool tape_playing() const { return deck_.playing(); }

  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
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
      deck_.record();
      break;
    default:
      break;
    }
    next_sync_ = now();
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
    next_sync_ = now();
  }

  // The ZX80 has no motor control: the user starts the tape after typing LOAD. With "Auto-play tape" on, the deck
  // starts as the ROM's LOAD begins (the 4K ROM's &0207, the 8K ROM's &0340), unless flash loading will take it.
  void auto_play(std::uint16_t a) {
    const bool rom_load = model_ == Model::Zx80_8k ? a == kLoad8k : a == kLoadLeader;
    if (rom_load && tape_loaded() && !tape_playing() && !flash_load_ && !deck_.recording()) {
      deck_.play();
      next_sync_ = now();
    }
  }

  // The flash load: the ROM's LOAD is about to store the first byte from the tape; the whole file goes in at
  // once, and the ROM carries on as if it had played.
  void on_exec_fetch(std::uint16_t a) {
    if (!flash_load_ || !tape_loaded() || tape_playing()) {
      return;
    }
    if (a != kLoadLeader && a != kLoadStore) {
      return;
    }
    const auto* e = tapes_.current_entry();
    if (e == nullptr || e->value.empty()) {
      return;
    }
    std::vector<std::uint8_t> bytes;
    for (const auto& b : e->value) {
      bytes.insert(bytes.end(), b.data.begin(), b.data.end());
    }
    // The .O/.P file is the bytes the loader would have shifted into &4000 upward; the ROM's LOAD ends by
    // starting BASIC on what was loaded.
    const auto length = std::min(bytes.size(), ram_.size());
    std::copy(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length), ram_.begin());
    cpu_.set_reg16(Cpu::PCl, Cpu::PCh, kLoadDone);
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, static_cast<std::uint16_t>(0x8000 - 4));
    ++flash_loads_;
    next_sync_ = now();
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != 0) {
      throw std::out_of_range("no such slot on this ZX80");
    }
    auto lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto dot = lower.rfind('.');
    const auto ext = dot == std::string::npos ? std::string() : lower.substr(dot + 1);
    std::vector<devices::TapeBlock> blocks;
    try {
      if (ext == "o" || ext == "p") {
        blocks = zx80::rom_tape(image, ext == "p", name);
      } else {
        blocks = devices::read_tape(image);
      }
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot != 0) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot != 0) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot == 0 ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == 0 ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    next_sync_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != 0 || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return 0; }
  [[nodiscard]] bool loaded() const override { return tape_loaded(); }
  [[nodiscard]] bool playing() const override { return tape_playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [k, v] : b.info) {
        if (k == devices::TapeInfo::Title) {
          title = v;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(b.type) : title);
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
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override { return tape_playing(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return zx80::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"zx80"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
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
    auto& c = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    if (name == "A") {
      c.Regs[C::A] = v8;
      return true;
    }
    if (name == "F") {
      c.Regs[C::F] = v8;
      return true;
    }
    if (name == "AF") {
      c.set_reg16(C::F, C::A, v16);
      return true;
    }
    if (name == "BC") {
      c.set_reg16(C::C, C::B, v16);
      return true;
    }
    if (name == "DE") {
      c.set_reg16(C::E, C::D, v16);
      return true;
    }
    if (name == "HL") {
      c.set_reg16(C::L, C::H, v16);
      return true;
    }
    if (name == "IX") {
      c.set_reg16(C::Ixl, C::Ixh, v16);
      return true;
    }
    if (name == "IY") {
      c.set_reg16(C::Iyl, C::Iyh, v16);
      return true;
    }
    if (name == "SP") {
      c.set_reg16(C::SPl, C::SPh, v16);
      return true;
    }
    if (name == "PC") {
      c.set_reg16(C::PCl, C::PCh, v16);
      return true;
    }
    if (name == "I") {
      c.Regs[C::I] = v8;
      return true;
    }
    if (name == "R") {
      c.Regs[C::R] = v8;
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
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
    return [this](std::uint16_t a) { return read(a); };
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    Zx80* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m->read(static_cast<std::uint16_t>(a)); }
    void poke(std::uint64_t a, std::uint8_t v) override { m->write(static_cast<std::uint16_t>(a), v); }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      rom_domain_.rebind(rom_);
      bus_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &rom_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[1]; }

  // ---- the machine ----
  Cpu cpu_;
  Model model_ = Model::Zx80;
  std::size_t ram_size_ = 0x400;
  std::size_t ram_mask_ = 0x3FF;
  std::vector<std::uint8_t> rom_, ram_;
  int lines_ = kLinesPal;
  int line_ = 0, line_cycle_ = 0, int_ticks_ = 0, frame_lines_ = 0;
  int paper_top_ = kLinesPal - 192, last_char_line_ = -1;
  bool frame_done_ = false, display_shown_ = false;
  std::uint8_t row_ = 0; // of the characters: each interrupt acknowledged is a line; the sync holds it at 0
  bool in_sync_ = false; // from any read of the keyboard's port to the next output
  int chars_this_line_ = 0;
  std::uint32_t paper_ = 0xFFFFFFFFu;
  std::int64_t frame_base_ = 0;
  std::int64_t next_sync_ = 0;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  bool flash_load_ = false;
  bool accelerate_ = true;
  Z80TapeSkip tape_skip_{zx_tape_loops::kLoops, kCpuHz / 50};
  bool auto_tape_ = true;
  FrameCounters counters_;

  std::array<std::uint8_t, 8> matrix_{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  bool tape_out_ = false, tape_level_ = true;
  std::uint64_t flash_loads_ = 0;

  std::vector<std::uint32_t> framebuffer_;
  std::array<std::uint32_t, static_cast<std::size_t>(kWindowWidth) * 256> window_{};
  std::vector<std::int16_t> audio_;

  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, static_cast<double>(kCpuHz) / 3'500'000.0};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;

  ControllerDefinition controller_def_;
  std::vector<std::size_t> keys_;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_;
};

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  if ((a & 0x8000) != 0) {
    return m->display_fetch(a);
  }
  return m->read(a);
}
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
std::uint8_t Link::FetchDB() { return 0xFF; }
void Link::IRQCallback() {
  m->int_ticks_ = 0;
  if (!m->in_sync_) {
    m->row_ = static_cast<std::uint8_t>((m->row_ + 1) & 7);
  }
}
// The refresh had R before it counted on. It is the HALT's first repeat, then, that ends a line, 207 cycles after the
// last one's end.
void Link::OnInstructionEnd() { m->cpu_.FlagI = ((m->cpu_.Regs[Cpu::R] - 1) & 0x40) == 0; }
void Link::OnExecFetch(std::uint16_t a) {
  if ((a == kLoadLeader || a == kLoad8k) && m->auto_tape_) [[unlikely]] {
    m->auto_play(a);
  }
  if (m->flash_load_) [[unlikely]] {
    m->on_exec_fetch(a);
  }
  if (m->tape_playing() && m->accelerate_ && !m->deck_.recording()) [[unlikely]] {
    m->tape_skip_.at_instruction(m->cpu_, m->deck_, {.now = m->now()}, a,
                                 [this](std::uint16_t address) { return m->read(address); });
  }
}

class Zx80Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Sinclair ");
    presets.push_back(
        {"zx80-16k",
         "Sinclair ZX80 with a 16K RAM pack",
         "The ZX80 with 16K.",
         {{"model", emu::SettingValue(std::string("ZX80"))}, {"ram", emu::SettingValue(std::string("16"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"zx80",    "", "Sinclair ZX80", "Sinclair ZX80", "Vitrine contributors",
                                "The Sinclair ZX80, with its 4K Integer BASIC ROM or the ZX81's 8K ROM fitted.",
                                "Sinclair", 1980};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.25 MHz", "discrete logic, drawn by the Z80", "", "1K", "cassette"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"zx80.rom",
         "ZX80 4K ROM (Integer BASIC)",
         true,
         {{"b6769a3197c77009e0933e038c15b43cf4c98c7a", 4096, "ZX80 4K ROM", KnownDump::Status::Ideal}}},
        {"zx80.rom8k",
         "ZX81 8K ROM (for the 8K upgrade)",
         false,
         {{"a0ade36540561cc1691bb6f0c42ceae12484a102", 8192, "ZX81 8K ROM", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Zx80>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram", "hz"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "ZX80-8K") {
      return {{"ram", std::string("16")}, {"hz", std::string("50")}};
    }
    return {{"ram", std::string("1")}, {"hz", std::string("50")}};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key NewLine", "Return"},
        {"Key Space", "Space"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Period", "."},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& zx80_factory() {
  static const Zx80Factory factory;
  return factory;
}

} // namespace vitrine::cores
