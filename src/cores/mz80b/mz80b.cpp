// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/sharp/mz2000.cpp (memory overlays, video, keyboard and peripheral wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz80b/mz80b.h"

#include "common/hash.h"
#include "cores/mz/cassette.h"
#include "cores/mz80b/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;

constexpr int kClock = 4'000'000;
constexpr int kDots = 910;
constexpr int kLines = 262;
constexpr int kWidth = 640;
constexpr int kHeight = 200;
constexpr int kBootRam = 0x8000;
constexpr int kText = 0xd000;
constexpr int kGraphics = 0xc000;
constexpr int kMonoGraphics = 0xe000;
constexpr int kPlane = 0x4000;
constexpr int kMonoPlane = 0x2000;
constexpr int kTextSelect = 0x40;
constexpr int kOverlay = 0x80;
constexpr int kColumns80 = 0x20;
constexpr int kSpeaker = 4;
constexpr int kBoot = 2;
constexpr int kBlank = 1;
constexpr int kIplReset = 8;
constexpr int kRecordInhibit = 0x40;
constexpr int kRecordData = 0x80;
constexpr int kStop = 8;
constexpr int kPlay = 4;
constexpr int kForward = 2;
constexpr int kRewind = 1;
constexpr int kReverse = 0x10;
constexpr int kReadData = 0x40;
constexpr int kNoTape = 0x20;
constexpr int kNoRecord = 0x10;
constexpr int kTapeEnd = 8;
constexpr int kBreakRow = 0x13;
constexpr int kBreak = 0x80;
enum Port { kPpi = 0xe0, kPit = 0xe4, kPio = 0xe8, kGate = 0xf0, kBackground = 0xf4, kAttribute, kMask, kBank };

constexpr std::uint32_t kPalette[] = {0xff000000, 0xff0000ff, 0xffff0000, 0xffff00ff,
                                      0xff00ff00, 0xff00ffff, 0xffffff00, 0xffffffff};

devices::CrtMonitor::Profile profile() {
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = tube.buffer_width = kDots;
  tube.field_lines = kLines;
  tube.pixel_hz = kDots * kLines * 60;
  tube.buffer_lines = kLines * 2;
  tube.trim_left = tube.trim_right = (kDots - 768) / 2;
  tube.trim_top = kLines - 240 - 6;
  tube.trim_bottom = kLines - 240 + 6;
  return tube;
}

class Mz80b;

struct Link {
  Mz80b* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xff; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// The B series starts with the lower 32 KiB of RAM at 8000. PC1 releases
// the IPL and restarts the Z80 at zero in that same RAM. One ExecuteOne per
// 4 MHz clock, sampling the LZ90D01 video registers at the start of each line.
class Mz80b final : public Core,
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
  friend class devices::Ppi8255<Mz80b>;

public:
  explicit Mz80b(const CoreCreateParams& params)
      : model_(params.sync_settings.get_string("model")), original_(model_ == "MZ-80B"), colour_(model_ == "MZ-2200"),
        accelerate_(params.sync_settings.get_bool("accelerate")), keyboard_(controller_, !original_),
        deck_(tape_link_, kClock / 3'500'000.0) {
    const auto load = [&](const std::string& part, auto& destination) {
      const auto image = params.firmware ? params.firmware("mz80b." + part) : std::nullopt;
      if (!image || image->size() != destination.size()) {
        throw std::runtime_error(model_ + " needs its " + (part.ends_with("cg") ? "character ROM" : "IPL ROM"));
      }
      std::copy(image->begin(), image->end(), destination.begin());
    };
    load(original_ ? "80b" : colour_ ? "2200" : "2000", rom_);
    load(original_ ? "80bcg" : "2000cg", font_);
    pio_.out_pa = [this](std::uint8_t value) { select_ = value; };
    pio_.in_pa = [this] { return select_; };
    pio_.in_pb = [this] {
      polled_ = true;
      return keyboard_.read(select_);
    };
    bus_.machine_ = this;
    tape_link_.machine_ = this;
    synth_.set_rates(kClock, kAudioSampleRate);
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    reset(true);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {"mz80b"}; }
  Rational refresh_rate() const override { return {60, 1}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override {
    return {monitor_.picture().data(),
            monitor_.width(),
            monitor_.height(),
            monitor_.width(),
            monitor_.width(),
            monitor_.virtual_height(),
            2};
  }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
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
    const auto start = now();
    for (int line = 0; line < kLines; ++line) {
      const int y = line - (kLines - kHeight) / 2;
      vblank_ = y < 0 || y >= kHeight;
      draw_line(line, y, flags.render_video);
      fraction_ += kClock;
      const int cycles = fraction_ / (60 * kLines);
      fraction_ %= 60 * kLines;
      const int left = (cycles - cycles * kWidth / kDots) / 2;
      for (int cycle = 0; cycle < cycles; ++cycle) {
        if (boot_pending_) {
          boot_pending_ = false;
          ipl_ = false;
          cpu_.ResetLine();
        }
        if (reset_delay_ > 0 && --reset_delay_ == 0) {
          reset(false);
        }
        if (reset_held_ || (!vblank_ && cycle >= left && cycle < cycles - left && video_wait())) {
          ++cpu_.TotalExecutedCycles;
        } else {
          cpu_.ExecuteOne();
        }
        // MAME mz80b: 31.25 kHz, one second and twelve hours in cascade.
        if ((now() & 127) == 0 && timer_.clock(0) != 0 && timer_.clock(1) != 0) {
          timer_.clock(2);
        }
        const bool high = (port_c_ & kSpeaker) != 0;
        if (high != speaker_) {
          const int delta = high ? 6000 : -6000;
          synth_.add_delta(static_cast<std::uint32_t>(now() - start - 1), delta, delta);
          speaker_ = high;
        }
      }
    }
    if (deck_.playing()) {
      deck_.ear_bit(now());
      end_ = !deck_.playing();
    }
    monitor_.end_frame();
    const auto cycles = static_cast<std::uint32_t>(now() - start);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, cycles};
  }

private:
  std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      video_.fill(0);
      graphics_.fill(0);
    }
    cpu_.ResetLine();
    ppi_.reset();
    pio_.reset();
    timer_.reset();
    timer_.gate(2, true);
    ipl_ = true;
    boot_pending_ = false;
    reset_delay_ = 0;
    port_c_ = 0;
    transport_ = 0xff;
    select_ = 0;
    background_ = mask_ = bank_ = 0;
    attribute_ = 7;
  }

  enum class Window { Work, Text, Graphics };
  Window window(int address) const {
    if ((select_ & kOverlay) == 0) {
      return Window::Work;
    }
    const bool alternate = (select_ & kTextSelect) != 0;
    if (original_) {
      // LZ90D02: PA6 moves both windows down by 32 KiB on the 80B.
      const int page = alternate ? address ^ kBootRam : address;
      if (page >= kMonoGraphics) {
        return Window::Graphics;
      }
      return page >= kText ? Window::Text : Window::Work;
    }
    if (alternate) {
      return (address & 0xf000) == kText ? Window::Text : Window::Work;
    }
    return address >= kGraphics ? Window::Graphics : Window::Work;
  }

  bool video_wait() const {
    // MAME work_ram_r holds WAIT until horizontal blank on either video window.
    const auto request = cpu_.MEMRQ[static_cast<std::size_t>(cpu_.bus_pntr)];
    return request != 0 && request < cpu_.Regs.size() && window(cpu_.Regs[request] << 8) != Window::Work;
  }

  int graphics_address(int address) const {
    const int size = original_ ? kMonoPlane : kPlane;
    return bank_ * size + (address & (size - 1));
  }

  std::uint8_t peek_bus(std::uint16_t address) const {
    switch (window(address)) {
    case Window::Text:
      return video_[address & 0xfff];
    case Window::Graphics:
      return original_ || bank_ != 0 ? graphics_[graphics_address(address)] : 0xff;
    default:
      if (ipl_ && address < kBootRam) {
        return address < rom_.size() ? rom_[address] : 0xff;
      }
      return ram_[ipl_ ? address - kBootRam : address];
    }
  }

  void write(std::uint16_t address, std::uint8_t value) {
    switch (window(address)) {
    case Window::Text:
      video_[address & 0xfff] = value;
      break;
    case Window::Graphics:
      if (original_ || bank_ != 0) {
        graphics_[graphics_address(address)] = value;
      }
      break;
    default:
      if (!ipl_ || address >= kBootRam) {
        ram_[ipl_ ? address - kBootRam : address] = value;
      }
      break;
    }
  }

  void draw_line(int line, int y, bool render) {
    const bool wide = (select_ & kColumns80) != 0;
    const int paper = colour_ ? background_ : 0;
    const bool reverse = (transport_ & kReverse) == 0;
    std::array<std::uint32_t, kDots> dots;
    dots.fill(kPalette[0]);
    if (render && !vblank_) {
      const int planes = original_ ? 2 : 3;
      int glyph = 0;
      std::array<int, 3> bytes{};
      for (int x = 0; x < kWidth; ++x) {
        int pen = paper;
        if ((port_c_ & kBlank) == 0) {
          const int column = wide ? x : x / 2;
          const int bit = original_ ? x / 2 : x;
          if (x % 8 == 0) { // a new cell or byte begins at every eighth or sixteenth dot
            glyph = font_[video_[y / 8 * (wide ? 80 : 40) + column / 8] * 8 + (y & 7)];
            const int offset = y * (original_ ? 40 : 80) + bit / 8;
            for (int plane = 0; plane < planes; ++plane) {
              bytes[plane] = graphics_[(original_ ? plane * kMonoPlane : (plane + 1) * kPlane) + offset];
            }
          }
          const bool text = (glyph & (0x80 >> (column & 7))) != 0;
          int graphics = 0;
          for (int plane = 0; plane < planes; ++plane) {
            graphics |= (bytes[plane] >> (bit & 7) & 1) << plane;
          }
          graphics &= mask_;
          if (graphics != 0) {
            pen = graphics;
          }
          if (text && (graphics == 0 || (attribute_ & 8) == 0)) {
            pen = colour_ ? attribute_ & 7 : 1;
          }
        }
        dots[(kDots - kWidth) / 2 + x] = colour_                     ? kPalette[pen]
                                         : (pen != 0) != reverse ? 0xff66ff88
                                                                 : kPalette[0];
      }
    }
    monitor_.video_line(dots.data(), kDots, kDots - 70, kDots - 8, line < 3, render);
  }

  int ppi_port_a_input() const { return 0xff; }
  int ppi_port_c_pins() const { return 0xff; }
  int ppi_port_b_input() {
    polled_ = true;
    int pins = (keyboard_.read(kBreakRow) & kBreak) | (vblank_ ? 0 : 1);
    if (!record_armed_) {
      pins |= kNoRecord;
    }
    if (!deck_.playing() && !record_armed_) {
      pins |= kNoTape;
    }
    if (deck_.playing() && deck_.ear_bit(now())) {
      pins |= kReadData;
    }
    return pins | (end_ ? kTapeEnd : 0);
  }

  void ppi_port_a_output(int value) {
    // Active on rising edges. The IPL pulses STOP before asking for a tape
    // (2000 at 01F6), then PLAY at 0219. Insertion arms the first play.
    const int rising = value & ~transport_;
    transport_ = value;
    if ((rising & kStop) != 0) {
      deck_.stop(false);
    }
    if ((rising & kRewind) != 0) {
      deck_.rewind();
      end_ = false;
    }
    if ((rising & kForward) != 0) {
      deck_.skip_block(true);
    }
    if ((rising & kPlay) != 0 && (rising & kStop) == 0) {
      // MZ-1Z002 at 0497 clears PC6 and pulses STOP before starting the
      // recording motor. The mechanical RECORD key remains down across STOP.
      if (record_armed_ && (port_c_ & kRecordInhibit) == 0) {
        deck_.record();
      } else if (!record_armed_) {
        deck_.play();
      }
    }
  }

  void ppi_port_c_output(int value, bool lower, bool upper) {
    if (lower) {
      if ((port_c_ & kBoot) == 0 && (value & kBoot) != 0) {
        boot_pending_ = true;
      }
      if ((port_c_ & kIplReset) != (value & kIplReset)) {
        reset_delay_ = (value & kIplReset) == 0 ? kClock / 100 : 0;
      }
    }
    if (upper && deck_.recording()) {
      deck_.record_level((value & kRecordData) != 0, now());
    }
    port_c_ = value;
  }

  std::uint8_t input(int port) {
    if (port >= kPpi && port < kPit) {
      // MZ-2000 IPL 01DD checks the presence of a tape after STOP.
      if (port == kPpi + 1 && ipl_ && armed_ && deck_.loaded()) {
        armed_ = false;
        deck_.play();
      }
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    }
    if (port >= kPit && port < kPio) {
      return timer_.read(port & 3);
    }
    if (port >= kPio && port < kPio + 4) {
      return pio_.read_alt(port & 3);
    }
    return 0xff;
  }

  void output(int port, std::uint8_t value) {
    if (port >= kPpi && port < kPit) {
      ppi_.write(port & 3, value);
    } else if (port >= kPit && port < kPio) {
      timer_.write(port & 3, value);
    } else if (port >= kPio && port < kPio + 4) {
      pio_.write_alt(port & 3, value);
    } else if (port >= kGate && port < kBackground) {
      for (int channel = 0; channel < 2; ++channel) {
        timer_.gate(channel, false);
        timer_.gate(channel, true);
      }
    } else if (port >= kBackground && port <= kBank) {
      if (original_) {
        bank_ = value & 1;
        mask_ = (value >> 1) & 3;
      } else if (port == kBackground) {
        background_ = value & 7;
      } else if (port == kAttribute) {
        attribute_ = value;
      } else if (port == kMask) {
        mask_ = value & 7;
      } else {
        bank_ = value & 3;
      }
    }
  }

  void accelerate_load(std::uint16_t address) {
    // 2000 IPL 00FD calls the mark reader and 0102 reads BC bytes into HL.
    // 80B has the same sequence 41h bytes earlier. Resume at BIT 3,D
    // with carry clear so the IPL still stops the motor and pulses PC1.
    const int mark = original_ ? 0xbc : 0xfd;
    if (!ipl_ || !accelerate_ || address != mark || rom_[mark] != 0xcd || !deck_.playing()) {
      return;
    }
    const auto index = static_cast<std::size_t>(deck_.current_block());
    const auto& blocks = deck_.blocks();
    if (index >= blocks.size() || blocks[index].type != devices::TapeBlockType::PureData) {
      return;
    }
    const auto& data = blocks[index].data;
    if (data.size() != cpu_.reg16(Cpu::C, Cpu::B)) {
      return;
    }
    auto destination = cpu_.reg16(Cpu::L, Cpu::H);
    int checksum = 0;
    for (const auto byte : data) {
      write(destination++, byte);
      checksum += std::popcount(byte);
    }
    write(0xffe0, static_cast<std::uint8_t>(checksum));
    write(0xffe1, static_cast<std::uint8_t>(checksum >> 8));
    end_ = index + 1 == blocks.size();
    if (!end_) {
      deck_.set_current_block(static_cast<int>(index + 1));
    }
    cpu_.Regs[Cpu::F] &= 0xfe;
    cpu_.RegPC = static_cast<std::uint16_t>(mark + 10);
  }
  void sync_state(StateArchive& archive) override {
    archive.section("mz80b", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      archive.sync_array("tape_held", std::span(tape_held_));
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("fraction", fraction_);
      archive.sync_array("graphics", std::span(graphics_));
      archive.sync("speaker", speaker_);
      archive.sync("port_c", port_c_);
      archive.sync("select", select_);
      archive.sync("background", background_);
      archive.sync("mask", mask_);
      archive.sync("bank", bank_);
      archive.sync("attribute", attribute_);
      archive.sync("transport", transport_);
      archive.sync("ipl", ipl_);
      archive.sync("boot_pending", boot_pending_);
      archive.sync("reset_delay", reset_delay_);
      archive.sync("armed", armed_);
      archive.sync("record_armed", record_armed_);
      archive.sync("end", end_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      pio_.sync_state(archive);
      cpu_.sync_state(archive);
      timer_.sync_state(archive);
      ppi_.sync_state(archive);
      synth_.sync_state(archive);
      monitor_.sync_state(archive);
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "mz80b/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
    });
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
    Mz80b* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    armed_ = false;
    record_armed_ = button == 5;
    end_ = false;
    switch (button) {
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
      deck_.stop(false);
      break;
    default:
      break;
    }
  }

  void load_tape() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  static constexpr std::size_t kTapeSlot = 0;
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != kTapeSlot) {
      throw std::out_of_range("No such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, mz::read_cassette(image, true));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t, std::optional<std::size_t> index) override {
    tapes_.set_current(index);
    load_tape();
    record_armed_ = false;
    armed_ = index.has_value();
    end_ = false;
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
  }
  std::vector<std::string> queue(std::size_t) const override { return tapes_.names(); }
  std::optional<std::size_t> current(std::size_t) const override { return tapes_.current(); }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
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
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  bool light_on() const override { return deck_.playing() || deck_.recording(); }
  std::string light_label() const override { return "Tape"; }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[C::A], 8},
            {"F", cpu.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", cpu.Regs[C::I], 8},
            {"R", cpu.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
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
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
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
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  struct Bus final : MemoryDomain {
    Mz80b* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write(static_cast<std::uint16_t>(address), value);
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  std::string model_;
  bool original_, colour_, accelerate_;
  Cpu cpu_{Link{this}};
  devices::Ppi8255<Mz80b> ppi_{*this};
  devices::I8253 timer_;
  devices::Z80Pio pio_;
  devices::StereoSynth synth_;
  devices::CrtMonitor monitor_{profile()};
  ControllerDefinition controller_{"Sharp MZ-80B / MZ-2000"};
  mz80b::Keyboard keyboard_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::array<std::uint8_t, 65536> ram_{}, graphics_{};
  std::array<std::uint8_t, 4096> video_{};
  std::array<std::uint8_t, 2048> rom_{}, font_{};
  int fraction_ = 0, port_c_ = 0, transport_ = 0xff, reset_delay_ = 0;
  int background_ = 0, attribute_ = 7, mask_ = 0, bank_ = 0;
  std::uint8_t select_ = 0;
  bool speaker_ = false, polled_ = false, vblank_ = false;
  bool record_armed_ = false;
  bool ipl_ = true, boot_pending_ = false, armed_ = false, end_ = false;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool reset_held_ = false, power_held_ = false;
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<MediaSlot> slots_{{"tape", "Cassette", {"mzt", "mtw", "mzf", "wav", "csw"}}};
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"VRAM", video_};
  ByteSpanDomain monitor_domain_{"IPL ROM", rom_, false};
  ByteSpanDomain graphics_domain_{"GVRAM", graphics_};
  std::array<MemoryDomain*, 5> domains_{&ram_domain_, &bus_, &video_domain_, &monitor_domain_, &graphics_domain_};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek_bus(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->peek_bus(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->input(port & 0xff); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  machine_->output(port & 0xff, value);
}
void Link::OnExecFetch(std::uint16_t address) {
  if (address == 0xfd || address == 0xbc) {
    machine_->accelerate_load(address);
  }
}

class MzFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Sharp ");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mz80b",
        "MZ-80B",
        "Sharp MZ-80B / MZ-2000",
        "MZ-80B",
        "Vitrine contributors",
        "The Sharp MZ-80B, MZ-2000 and MZ-2200, which load BASIC and games from their cassette deck.",
        "Sharp",
        1981};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "discrete logic", "beeper", "64K", "cassette"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose a computer and its IPL.", "MZ-2000",
                      {{"MZ-80B", "MZ-80B"}, {"MZ-2000", "MZ-2000"}, {"MZ-2200", "MZ-2200"}});
      schema.add_bool("accelerate", "Accelerate cassette loading", "Skip the IPL pulse reader for MZT blocks.", true);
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
        {"mz80b.80b", "MZ-80B IPL", false, {{"d2b8167cc77ad023a807198993cb5e7a94c9e19e", 2048, "MZ-80B IPL"}}},
        {"mz80b.80bcg", "MZ-80B font", false, {{"99b206af5c9845995733d877e9e93e9681b982a8", 2048, "MZ-80B font"}}},
        {"mz80b.2000", "MZ-2000 IPL", false, {{"692814ffc2cf50fa8bf9e30c96ebe4a9ee536a86", 2048, "MZ-2000 IPL"}}},
        {"mz80b.2000cg",
         "MZ-2000 and MZ-2200 font",
         false,
         {{"6adcdab9e4647429dd8deb73146264746b5eccda", 2048, "MZ-2000 and MZ-2200 font"}}},
        {"mz80b.2200", "MZ-2200 IPL", false, {{"6b1f0620945c5492475ea1694bd09a3fcf88549d", 2048, "MZ-2200 IPL"}}},
    };
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Mz80b>(params);
  }
  std::map<std::string, std::string> default_bindings() const override { return mz80b::Keyboard::bindings(); }
};
} // namespace

const emu::CoreFactory& mz80b_factory() {
  static const MzFactory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
