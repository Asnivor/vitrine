// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zx81/zx81.h"

#include "common/hash.h"
#include "cores/zx81/zx81_disk.h"
#include "cores/zx81/zx81_tape.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/core.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <filesystem>
#include <memory>
#include <utility>

namespace vitrine::cores {
namespace {

using namespace emu;

constexpr int kClock = 3'250'000;
constexpr int kLine = 207;
constexpr int kHsyncStart = 16;
constexpr int kHsyncEnd = 32;
constexpr int kWidth = 336;
constexpr int kMaxHeight = 256;
constexpr int kLeft = 102;
constexpr std::uint8_t kWhite = 0;
constexpr std::uint8_t kBlack = 1;
constexpr int kLarkenLdosBytes = 2048;

// The cassette routines are at the same addresses in the supported Sinclair and Timex ROMs.
constexpr std::uint16_t kLoad = 0x0340, kReadByte = 0x034C, kWaitForBurst = 0x0350;
constexpr std::uint16_t kFoundLeader = 0x035F, kReturnByte = 0x03A1, kRestoreDisplay = 0x0207;

struct Key {
  const char* name;
  const char* main;
  const char* keyword;
  const char* shifted;
};

// Physical keyboard, left to right, with the printing on the membrane.
constexpr Key kKeys[4][10] = {
    {{"1", "1", "", "EDIT"},
     {"2", "2", "", "<="},
     {"3", "3", "", "TO"},
     {"4", "4", "", "STEP"},
     {"5", "5", "", "LEFT"},
     {"6", "6", "", "DOWN"},
     {"7", "7", "", "UP"},
     {"8", "8", "", "RIGHT"},
     {"9", "9", "", "GRAPHICS"},
     {"0", "0", "", "RUBOUT"}},
    {{"Q", "Q", "PLOT", "AT"},
     {"W", "W", "UNPLOT", "AND"},
     {"E", "E", "REM", "LPRINT"},
     {"R", "R", "RUN", ">="},
     {"T", "T", "RAND", "THEN"},
     {"Y", "Y", "RETURN", "<>"},
     {"U", "U", "IF", "$"},
     {"I", "I", "INPUT", "("},
     {"O", "O", "POKE", ")"},
     {"P", "P", "PRINT", "\""}},
    {{"A", "A", "NEW", "STOP"},
     {"S", "S", "SAVE", "LLIST"},
     {"D", "D", "DIM", "SLOW"},
     {"F", "F", "FOR", "FAST"},
     {"G", "G", "GOTO", "LIST"},
     {"H", "H", "GOSUB", "OR"},
     {"J", "J", "LOAD", "-"},
     {"K", "K", "LIST", "+"},
     {"L", "L", "LET", "="},
     {"NewLine", "NEW LINE", "", "FUNCTION"}},
    {{"Shift", "SHIFT", "", ""},
     {"Z", "Z", "COPY", ":"},
     {"X", "X", "CLEAR", ";"},
     {"C", "C", "CONT", "?"},
     {"V", "V", "CLS", "/"},
     {"B", "B", "SCROLL", "*"},
     {"N", "N", "NEXT", "<"},
     {"M", "M", "PAUSE", ">"},
     {"Period", ".", "", ","},
     {"Space", "SPACE", "", "BREAK"}},
};
constexpr int kMatrixRow[4][2] = {{3, 4}, {2, 5}, {1, 6}, {0, 7}};
constexpr TapeDeckStatus::Controls tape_controls() {
  return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Previous Tape Block", "Record Tape"};
}

int default_ram(std::string_view model) { return model == "ts1000" ? 2 : 16; }

const SettingsSchema& zx81_sync_schema() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine and its TV standard.", "zx81",
               {{"zx81", "Sinclair ZX81 (50 Hz)"},
                {"ts1000", "Timex Sinclair 1000 (60 Hz)"},
                {"ts1500", "Timex Sinclair 1500 (60 Hz)"}});
    s.add_enum(
        "ram", "RAM", "Total installed RAM, including expansion packs.", "auto",
        {{"auto", "Model default"}, {"1", "1 KB"}, {"2", "2 KB"}, {"16", "16 KB"}, {"32", "32 KB"}, {"48", "48 KB"}});
    s.add_enum("disk", "Disk interface", "The Larken LDOS disk system.", "none",
               {{"none", "None"}, {"larken", "Larken LDOS"}});
    s.add_bool("flash_load", "Flash load", "Pass program image bytes to the ROM loader without cassette delays.",
               false);
    s.add_bool("accelerate", "Accelerate tape loader", "Shorten the ROM's wait for the next tape burst.", true);
    return s;
  }();
  return schema;
}

class Zx81;
struct Link {
  Zx81* machine;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void OnInstructionEnd();
  void IRQCallback();
  void IRQACKCallback();
  void NMICallback();
};

class Zx81 final : public Core,
                   public MemoryDomains,
                   public Debuggable,
                   public Disassembler,
                   public Tracer,
                   public ExecHooks,
                   public MediaBay,
                   public TapeDeckStatus,
                   public OnScreenKeyboard,
                   public DriveLight,
                   public DriveActivity,
                   public DiskInfo {
public:
  using Cpu = devices::Z80<Link>;

  explicit Zx81(const CoreCreateParams& params)
      : cpu_(Link{this}), tape_link_(*this), deck_(tape_link_, kClock / 3'500'000.0), bus_domain_(*this),
        domains_{&bus_domain_, &ram_domain_, &rom_domain_} {
    const auto& sync = params.sync_settings;
    const auto& model = sync.get_string("model");
    ntsc_ = model != "zx81";
    const auto& ram = sync.get_string("ram");
    const int kb = ram == "auto" ? default_ram(model) : std::stoi(ram);
    if ((model == "ts1000" && kb < 2) || (model == "ts1500" && kb < 16)) {
      throw SettingsError("The RAM setting is smaller than the machine's built-in RAM");
    }
    ram_.resize(static_cast<std::size_t>(kb) * 1024);
    larken_ = sync.get_string("disk") == "larken";
    // LDOS calls the later ROMs' FAST/SLOW entry points at &0F23 and &0F2B; the first edition has
    // other code there (see docs/zx81.md).
    const std::string id = model == "ts1500" ? "zx81.ts1500" : larken_ ? "zx81.rom_larken" : "zx81.rom";
    auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != 8192) {
      throw std::runtime_error("Missing 8 KB ZX81 firmware (" + id + ")");
    }
    rom_ = std::move(*rom);
    flash_ = sync.get_bool("flash_load");
    accelerate_ = sync.get_bool("accelerate");
    if (larken_) {
      auto ldos = params.firmware ? params.firmware("zx81.larken") : std::nullopt;
      if (!ldos || ldos->size() != kLarkenLdosBytes) {
        throw std::runtime_error("Missing 2 KB Larken LDOS firmware (zx81.larken)");
      }
      ldos_rom_ = std::move(*ldos);
      larken_ram_.assign(zx81::kLarkenBufferBytes, 0);
    }
    ram_domain_.rebind(ram_);
    rom_domain_.rebind(rom_);
    for (const auto& row : kKeys) {
      for (const auto& key : row) {
        controller_.add_button(std::string("Key ") + key.name, "Keyboard");
      }
    }
    reset_button_ = controller_.add_button("Reset");
    power_button_ = controller_.add_button("Power");
    const auto controls = tape_controls();
    const std::array names{controls.play, controls.stop, controls.rewind, controls.next_block, controls.prev_block,
                           controls.record};
    for (std::size_t i = 0; i < names.size(); ++i) {
      tape_buttons_[i] = controller_.add_button(names[i], "Tape");
    }
    media_slots_.push_back({"tape", "Tape", {"p", "81", "tzx", "wav", "csw"}});
    if (larken_) {
      disk_slots_[0] = media_slots_.size();
      media_slots_.push_back({"disk", "Drive 1", {"lark"}});
      disk_slots_[1] = media_slots_.size();
      media_slots_.push_back({"disk2", "Drive 2", {"lark"}});
    }
    present(false);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  Rational refresh_rate() const override { return {kClock, static_cast<std::uint64_t>(frame_cycles())}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}
  AudioView audio() const override { return {std::span(silence_).first(audio_samples_)}; }
  VideoView video() const override { return {pixels_.data(), kWidth, height(), kWidth, height() * 4 / 3, height()}; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    read_controls(input);
    polled_ = false;
    const auto start = now();
    const auto end = start + frame_cycles();
    while (now() < end) {
      if (++horizontal_ == kLine) {
        horizontal_ = 0;
      } else if (horizontal_ == kHsyncStart) {
        scanline_ = std::min(scanline_ + 1, kMaxHeight + top() + 1);
        if (vsync_) {
          glyph_row_ = 0;
        } else {
          glyph_row_ = (glyph_row_ + 1) & 7;
          cpu_.SetNonMaskableInterrupt(nmi_enabled_);
        }
      } else if (horizontal_ == kHsyncEnd) {
        cpu_.SetNonMaskableInterrupt(false);
      }
      // The ULA holds /WAIT during its NMI pulse unless the CPU is halted.
      cpu_.FlagW = cpu_.NonMaskableInterrupt() && !cpu_.halted;
      cpu_.ExecuteOne();
    }
    if (deck_.playing()) {
      deck_.ear_bit(now());
    }
    const bool locked = now() - last_field_ < frame_cycles() * 2;
    if (flags.render_video) {
      present(locked);
    }
    const auto audio_start = (start % kClock) * kAudioSampleRate;
    const auto audio_end = audio_start + frame_cycles() * std::int64_t{kAudioSampleRate};
    audio_samples_ = flags.render_audio ? static_cast<std::size_t>(2 * (audio_end / kClock - audio_start / kClock)) : 0;
    counters_.is_lag = !polled_;
    counters_.lag_count += !polled_;
    ++counters_.frame;
    return {!polled_, static_cast<std::uint64_t>(frame_cycles())};
  }

  void sync_state(StateArchive& ar) override {
    ar.section("ZX81", 1, [&] {
      cpu_.sync_state(ar);
      ar.sync_array("RAM", std::span(ram_));
      ar.sync_array("Matrix", std::span(matrix_));
      ar.sync("Frame", counters_.frame);
      ar.sync("Lag", counters_.lag_count);
      ar.sync("Lagged", counters_.is_lag);
      ar.sync("Power held", power_held_);
      ar.sync("Reset held", reset_held_);
      ar.sync_array("Tape buttons held", std::span(tape_held_));
      ar.sync("Horizontal", horizontal_);
      ar.sync("Scanline", scanline_);
      ar.sync("Character row", glyph_row_);
      ar.sync("NMI enabled", nmi_enabled_);
      ar.sync("VSYNC", vsync_);
      ar.sync("Sync start", sync_start_);
      ar.sync("Last field", last_field_);
      ar.sync_array("Field", std::span(field_));
      ar.sync_array("Completed field", std::span(completed_));
      ar.sync("Loading", loading_);
      const auto previous = tapes_.current();
      tapes_.sync_state(ar, "ZX81 tape");
      if (ar.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(ar);
      ar.sync("Flash byte", flash_byte_);
      if (larken_) {
        ar.sync_array("Larken RAM", std::span(larken_ram_));
        disk_controller_.sync_state(ar);
        ar.section("Larken media", 1, [&] {
          for (int d = 0; d < 2; ++d) {
            disks_[static_cast<std::size_t>(d)].sync_state(ar, "zx81/disk" + std::to_string(d));
          }
        });
        if (ar.is_reading()) {
          bind_disks();
        }
        for (int d = 0; d < 2; ++d) {
          for (auto& entry : disks_[static_cast<std::size_t>(d)].entries()) {
            if (entry.value) {
              entry.value->sync_state(ar);
            }
          }
        }
      }
      if (ar.is_reading()) {
        present(now() - last_field_ < frame_cycles() * 2);
      }
    });
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return larken_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return larken_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  friend struct Link;
  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }
  [[nodiscard]] int frame_cycles() const { return kLine * (ntsc_ ? 262 : 312); }
  [[nodiscard]] int height() const { return ntsc_ ? 224 : kMaxHeight; }
  [[nodiscard]] int top() const { return ntsc_ ? 16 : 24; }

  [[nodiscard]] int ram_offset(std::uint16_t address) const {
    if (address >= 0x8000 && address < 0xC000 && ram_.size() > 16384) {
      return address - 0x4000;
    }
    if (address >= 0xC000 && ram_.size() == 49152) {
      return address - 0x4000;
    }
    return (address & 0x4000) ? (address & 0x3FFF) % static_cast<int>(ram_.size()) : -1;
  }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const {
    if (larken_ && address >= 0x3000 && address < 0x3800) {
      return larken_ram_[static_cast<std::size_t>(address - 0x3000)];
    }
    if (larken_ && address >= 0x3800 && address < 0x4000) {
      return ldos_rom_[static_cast<std::size_t>(address - 0x3800)];
    }
    const int offset = ram_offset(address);
    return offset < 0 ? rom_[address & 0x1FFF] : ram_[static_cast<std::size_t>(offset)];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (larken_ && address >= 0x3000 && address < 0x3800) {
      larken_ram_[static_cast<std::size_t>(address - 0x3000)] = value;
      return;
    }
    const int offset = ram_offset(address);
    if (offset >= 0) {
      ram_[static_cast<std::size_t>(offset)] = value;
    }
  }
  [[nodiscard]] std::uint8_t opcode(std::uint16_t address) const {
    const auto byte = read(address >= 0xC000 ? address & 0x7FFF : address);
    return (address & 0x8000) && !(byte & 0x40) ? 0 : byte;
  }

  void present(bool locked) {
    for (std::size_t i = 0; i < pixels_.size(); ++i) {
      pixels_[i] = locked && completed_[i] == kBlack ? 0xFF000000 : 0xFFFFFFFF;
    }
  }

  std::uint8_t fetch(std::uint16_t address) {
    const auto byte = read(address >= 0xC000 ? address & 0x7FFF : address);
    if (!(address & 0x8000) || (byte & 0x40)) {
      return byte;
    }
    const int y = scanline_ - top();
    const int x = horizontal_ * 2 - kLeft;
    if (!vsync_ && y >= 0 && y < height() && x > -8 && x < kWidth) {
      // A9-A15 are supplied by the high refresh byte; the ULA supplies A0-A8.
      const auto glyph = (cpu_.Regs[Cpu::I] & 0xFE) * 256 + (byte & 0x3F) * 8 + glyph_row_;
      const auto bits = read(static_cast<std::uint16_t>(glyph)) ^ ((byte & 0x80) ? 0xFF : 0);
      for (int i = std::max(0, -x); i < std::min(8, kWidth - x); ++i) {
        field_[static_cast<std::size_t>(y * kWidth + x + i)] = (bits & (0x80 >> i)) ? kBlack : kWhite;
      }
    }
    return 0;
  }

  std::uint8_t in(std::uint16_t port) {
    if ((port & 1) != 0) {
      return larken_ ? disk_controller_.read(port, now()) : 0xFF;
    }
    if (!nmi_enabled_ && !vsync_) {
      vsync_ = true;
      // The cassette output is the inverse of the sync: SAVE's pulses are the short gaps between its OUT,
      // which ends the sync, and its next IN from port &FE, which starts it again; between bursts the ROM
      // polls the keyboard, which holds the sync on and the output low.
      deck_.record_level(false, now());
      sync_start_ = now();
      glyph_row_ = 0;
    }
    std::uint8_t result = ntsc_ ? 0xBF : 0xFF;
    for (std::size_t row = 0; row < matrix_.size(); ++row) {
      if ((port & (0x100 << row)) == 0) {
        result &= matrix_[row];
        polled_ = true;
      }
    }
    if (!deck_.playing() || !deck_.ear_bit(now())) {
      result &= 0x7F;
    }
    return result;
  }

  void out(std::uint16_t port, std::uint8_t value) {
    if (larken_ && (port & 1) != 0) {
      disk_controller_.write(port, value, now());
    }
    if (vsync_) {
      vsync_ = false;
      deck_.record_level(true, now());
      if (now() - sync_start_ >= 2 * kLine) {
        completed_.swap(field_);
        field_.fill(kWhite);
        scanline_ = 0;
        last_field_ = now();
      }
    }
    if ((port & 2) == 0) {
      nmi_enabled_ = false;
      cpu_.SetNonMaskableInterrupt(false);
    } else if ((port & 1) == 0) {
      nmi_enabled_ = true;
    }
  }

  void read_controls(const InputFrame& input) {
    const bool power = input.pressed(power_button_);
    const bool reset = input.pressed(reset_button_);
    if ((power && !power_held_) || (reset && !reset_held_)) {
      if (power && !power_held_) {
        std::ranges::fill(ram_, std::uint8_t{0});
      }
      cpu_.ResetLine();
      nmi_enabled_ = vsync_ = loading_ = false;
      flash_byte_ = 0;
      last_field_ = -1'000'000;
      horizontal_ = scanline_ = glyph_row_ = 0;
      field_.fill(kWhite);
      completed_.fill(kWhite);
      deck_.stop(false);
      if (larken_) {
        disk_controller_.reset();
        if (power && !power_held_) {
          std::ranges::fill(larken_ram_, std::uint8_t{0});
        }
      }
    }
    power_held_ = power;
    reset_held_ = reset;
    matrix_.fill(0xFF);
    for (int row = 0; row < 4; ++row) {
      for (int col = 0; col < 10; ++col) {
        if (input.pressed(static_cast<std::size_t>(row * 10 + col))) {
          const int bit = col < 5 ? col : 9 - col;
          matrix_[static_cast<std::size_t>(kMatrixRow[row][col / 5])] &= static_cast<std::uint8_t>(~(1 << bit));
        }
      }
    }
    for (std::size_t i = 0; i < tape_buttons_.size(); ++i) {
      const bool down = input.pressed(tape_buttons_[i]);
      if (down && !tape_held_[i]) {
        switch (i) {
        case 0:
          deck_.play();
          break;
        case 1:
          deck_.stop(false);
          break;
        case 2:
          deck_.rewind();
          flash_byte_ = 0;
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
        }
      }
      tape_held_[i] = down;
    }
  }

  void tape_fetch(std::uint16_t address) {
    if (address == kLoad) {
      loading_ = true;
      const auto* entry = tapes_.current_entry();
      if (!(flash_ && entry && entry->value.program)) {
        deck_.play();
      }
    } else if (address == kReadByte) {
      const auto* entry = tapes_.current_entry();
      if (flash_ && entry && entry->value.program && !deck_.playing()) {
        const auto& bytes = entry->value.blocks.front().data;
        if (flash_byte_ < bytes.size()) {
          const auto sp = cpu_.reg16(Cpu::SPl, Cpu::SPh);
          if (read(sp) == 0x4A && read(static_cast<std::uint16_t>(sp + 1)) == 0x03) {
            // The initial wait discards its own return address when the leader ends.
            cpu_.set_reg16(Cpu::PCl, Cpu::PCh, kFoundLeader);
            return;
          }
          // The byte reader returns C with carry set. Its callers handle name matching,
          // the RAM payload length and the post-load BASIC state.
          const auto byte = bytes[flash_byte_++];
          cpu_.Regs[Cpu::C] = byte;
          cpu_.Regs[Cpu::B] = 0;
          const int parity = std::popcount(byte) % 2 == 0 ? 4 : 0;
          cpu_.Regs[Cpu::F] = static_cast<std::uint8_t>((byte & 0xA8) | 1 | (byte == 0 ? 0x40 : 0) | parity);
          cpu_.set_reg16(Cpu::PCl, Cpu::PCh, kReturnByte);
        }
      }
    } else if (address == kRestoreDisplay) {
      loading_ = false;
      deck_.stop(false);
    } else if (accelerate_ && address == kWaitForBurst && deck_.playing() && !cpu_.IFF1() && !nmi_enabled_ &&
               !deck_.ear_bit(now())) {
      // The byte reader ignores the length of the initial silence. Leave the tail of
      // the silence and the burst itself to the ROM's timing and BREAK polling.
      const auto gap = deck_.cycles_to_next_edge(now());
      if (gap > kClock / 10) {
        deck_.advance(now(), gap - kClock / 20);
      }
    }
  }

  struct TapeLink final : devices::TapeHost {
    explicit TapeLink(const Zx81& machine) : machine(machine) {}
    const Zx81& machine;
    std::int64_t total_cycles() const override { return machine.now(); }
  };
  struct Tape {
    bool program = false;
    std::vector<devices::TapeBlock> blocks;
  };
  void load_tape() {
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value.blocks);
    } else {
      deck_.eject();
    }
    flash_byte_ = 0;
  }
  std::span<const MediaSlot> slots() const override { return media_slots_; }
  [[nodiscard]] int drive_of(std::size_t slot) const {
    return slot == disk_slots_[0] ? 0 : slot == disk_slots_[1] ? 1 : -1;
  }
  void bind_disks() {
    for (std::size_t d = 0; d < disks_.size(); ++d) {
      const auto* entry = disks_[d].current_entry();
      disk_controller_.bind_disk(static_cast<int>(d), entry ? entry->value.get() : nullptr);
    }
  }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (const int drive = drive_of(slot); drive >= 0) {
      if (!zx81::is_larken_image(image)) {
        throw std::runtime_error("Unsupported Larken disk image (expected 158,720 bytes: 80 tracks of 1,984)");
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      auto disk = std::make_shared<zx81::LarkenDisk>(std::move(image));
      const auto index = disks_[static_cast<std::size_t>(drive)].add(std::move(name), hash, std::move(disk));
      if (!disks_[static_cast<std::size_t>(drive)].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != 0) {
      throw std::runtime_error("Unknown ZX81 media slot");
    }
    auto ext = std::filesystem::path(name).extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    Tape tape;
    if (ext == ".p" || ext == ".81") {
      tape.program = true;
      tape.blocks.push_back(zx81::program_tape(image));
    } else if (devices::is_tzx(image)) {
      tape.blocks = devices::read_tzx(image);
    } else if (devices::is_wav(image)) {
      tape.blocks = devices::read_wav(image);
    } else if (devices::is_csw(image)) {
      tape.blocks = devices::read_csw(image);
    } else {
      throw std::runtime_error("Unsupported ZX81 tape format");
    }
    const auto index = tapes_.add(std::move(name), fnv1a64(std::as_bytes(std::span(image))), std::move(tape));
    if (!tapes_.current()) {
      select(0, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0) {
      if (index != tapes_.current()) {
        tapes_.set_current(index);
        load_tape();
      }
      return;
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      queue.set_current(index);
      bind_disks();
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == 0) {
      if (tapes_.current() == index) {
        select(0, std::nullopt);
      }
      tapes_.remove(index);
      return;
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
      bind_disks();
    }
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.names();
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].names();
    }
    return {};
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == 0) {
      return tapes_.current();
    }
    if (const int drive = drive_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].current();
    }
    return std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int drive = drive_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto& queue = disks_[static_cast<std::size_t>(drive)];
    const auto* entry = queue.current_entry();
    return entry && entry->value ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int drive = drive_of(slot);
    if (drive < 0) {
      return false;
    }
    auto& queue = disks_[static_cast<std::size_t>(drive)];
    auto* entry = queue.current_entry();
    if (!entry || !entry->value) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == 0) {
      if (tapes_.current() == index && deck_.has_recordings()) {
        return Written{devices::write_csw(deck_.blocks()), "csw"};
      }
      return std::nullopt;
    }
    const int drive = drive_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto& queue = disks_[static_cast<std::size_t>(drive)];
    if (index >= queue.entries().size() || !queue.entries()[index].value ||
        !queue.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    return Written{queue.entries()[index].value->image(), "lark"};
  }
  bool seek(std::size_t slot, std::size_t pos) override {
    if (slot != 0 || pos >= deck_.blocks().size()) {
      return false;
    }
    deck_.stop(false);
    if (static_cast<int>(pos) == deck_.current_block()) {
      if (pos == 0) {
        deck_.rewind();
      }
    } else {
      deck_.set_current_block(static_cast<int>(pos));
    }
    flash_byte_ = 0;
    return true;
  }
  std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && current_block() >= 0 ? std::optional{static_cast<std::size_t>(current_block())} : std::nullopt;
  }
  std::size_t media_slot() const override { return 0; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  int current_block() const override { return deck_.current_block(); }
  double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000; }
  double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000; }
  Controls controls() const override { return tape_controls(); }
  bool tape_recording() const override { return deck_.recording(); }
  std::optional<BlankTape> blank_tape() const override { return BlankTape{devices::write_csw({}), "csw"}; }
  std::vector<std::string> blocks() const override {
    std::vector<std::string> result;
    for (int i = 0; i < static_cast<int>(deck_.blocks().size()); ++i) {
      result.push_back(deck_.block_info(i));
    }
    return result;
  }
  bool light_on() const override { return playing() || (larken_ && disk_controller_.motor_on()); }
  std::string light_label() const override { return larken_ && disk_controller_.motor_on() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (!larken_) {
      return out;
    }
    for (int d = 0; d < 2; ++d) {
      DriveActivity::Drive activity;
      activity.kind = "5.25inch";
      activity.motor = disk_controller_.motor_on(d);
      const auto* entry = disks_[static_cast<std::size_t>(d)].current_entry();
      activity.disk = entry != nullptr && entry->value != nullptr;
      activity.steps = disk_controller_.steps(d);
      activity.bumps = disk_controller_.bumps(d);
      activity.step_ms = 6;
      out.push_back(std::move(activity));
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return larken_ ? 2 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const int d = drive & 1;
    return {disk_controller_.cylinder(d), disk_controller_.motor_on(d)};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!larken_) {
      return std::nullopt;
    }
    const auto d = static_cast<std::size_t>(drive & 1);
    const auto* entry = disks_[d].current_entry();
    if (entry == nullptr || !entry->value) {
      return std::nullopt;
    }
    const auto& disk = *entry->value;
    if (report_disk_[d] != &disk || report_changes_[d] != disk.changes()) {
      report_disk_[d] = &disk;
      report_changes_[d] = disk.changes();
      DiskInfo::Report report;
      report.name = entry->name;
      report.cylinders = zx81::kLarkenCylinders;
      report.sides = 2;
      report.layout = "80 tracks of 1984 bytes";
      report.filesystem = "Larken LDOS";
      const auto directory = zx81::read_larken_directory(disk.image());
      report.free_bytes = directory.free_tracks * 1960;
      for (const auto& file : directory.files) {
        DiskInfo::File out;
        out.name = file.name;
        out.size = file.size;
        out.detail = std::to_string(file.blocks) + (file.blocks == 1 ? " block" : " blocks");
        report.files.push_back(std::move(out));
      }
      for (int track = 0; track < zx81::kLarkenTracks; ++track) {
        DiskInfo::Track t;
        t.cylinder = track / 2;
        t.side = track & 1;
        t.present = true;
        report.tracks.push_back(std::move(t));
      }
      report_[d] = std::move(report);
    }
    return report_[d];
  }

  KeyboardStyle keyboard_style() const override { return {"zx81"}; }
  std::vector<KeyboardRow> keyboard_layout() const override {
    std::vector<KeyboardRow> rows;
    for (const auto& keys : kKeys) {
      KeyboardRow row;
      for (const auto& key : keys) {
        using P = KeyLegend::Place;
        KeyCap cap;
        cap.control = std::string("Key ") + key.name;
        cap.label = key.main;
        cap.sticky = cap.control == "Key Shift";
        cap.legends.push_back({P::Main, key.main});
        if (*key.keyword) {
          cap.legends.push_back({P::Top, key.keyword});
        }
        if (*key.shifted) {
          cap.legends.push_back({P::BottomRight, key.shifted});
        }
        row.keys.push_back(std::move(cap));
      }
      rows.push_back(std::move(row));
    }
    return rows;
  }

  struct Register {
    const char* name;
    std::uint16_t low;
    std::uint16_t high = 0;
    std::uint8_t bits = 16;
  };
  static constexpr Register kRegisters[] = {
      {"AF", Cpu::F, Cpu::A},
      {"BC", Cpu::C, Cpu::B},
      {"DE", Cpu::E, Cpu::D},
      {"HL", Cpu::L, Cpu::H},
      {"IX", Cpu::Ixl, Cpu::Ixh},
      {"IY", Cpu::Iyl, Cpu::Iyh},
      {"PC", Cpu::PCl, Cpu::PCh},
      {"SP", Cpu::SPl, Cpu::SPh},
      {"Shadow AF", Cpu::F_s, Cpu::A_s},
      {"Shadow BC", Cpu::C_s, Cpu::B_s},
      {"Shadow DE", Cpu::E_s, Cpu::D_s},
      {"Shadow HL", Cpu::L_s, Cpu::H_s},
      {"A", Cpu::A, 0, 8},
      {"F", Cpu::F, 0, 8},
      {"I", Cpu::I, 0, 8},
      {"R", Cpu::R, 0, 8},
  };
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> result;
    for (const auto& reg : kRegisters) {
      result.push_back({reg.name, reg.bits == 16 ? cpu_.reg16(reg.low, reg.high) : cpu_.Regs[reg.low], reg.bits});
    }
    result.push_back({"IM", static_cast<std::uint64_t>(cpu_.InterruptMode()), 8});
    result.push_back({"IFF1", cpu_.IFF1(), 1});
    result.push_back({"IFF2", cpu_.IFF2(), 1});
    return result;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    for (const auto& reg : kRegisters) {
      if (reg.name == name) {
        if (reg.bits == 16) {
          cpu_.set_reg16(reg.low, reg.high, static_cast<std::uint16_t>(value));
        } else {
          cpu_.Regs[reg.low] = static_cast<std::uint8_t>(value);
        }
        return true;
      }
    }
    return false;
  }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }
  std::string cpu_name() const override { return "Z80"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto a = static_cast<std::uint16_t>(address);
    auto d = devices::disassemble_z80(a, [this, a](std::uint16_t p) { return p == a ? opcode(p) : read(p); });
    return {std::move(d.text), d.length};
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
    port_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    interrupt_taken_ = false;
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event) {
        interrupt_taken_ = true;
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        const auto peek = [this, pc](std::uint16_t a) { return a == pc ? opcode(a) : read(a); };
        trace_sink_({devices::z80_trace_disassembly(pc, peek), devices::z80_trace_registers(cpu_)});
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
  struct BusDomain final : MemoryDomain {
    explicit BusDomain(Zx81& machine) : machine(machine) {}
    Zx81& machine;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t a) const override { return machine.read(static_cast<std::uint16_t>(a)); }
    void poke(std::uint64_t a, std::uint8_t v) override { machine.poke(static_cast<std::uint16_t>(a), v); }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  Cpu cpu_;
  std::vector<std::uint8_t> rom_, ram_;
  bool larken_ = false;
  std::vector<std::uint8_t> ldos_rom_, larken_ram_;
  zx81::LarkenController disk_controller_;
  std::array<MediaQueue<std::shared_ptr<zx81::LarkenDisk>>, 2> disks_;
  std::array<std::size_t, 2> disk_slots_{~std::size_t{0}, ~std::size_t{0}};
  ControllerDefinition controller_{"ZX81 Keyboard"};
  std::array<std::uint8_t, 8> matrix_{};
  std::size_t reset_button_ = 0, power_button_ = 0;
  std::array<std::size_t, 6> tape_buttons_{};
  std::array<bool, 6> tape_held_{};
  bool ntsc_ = false, polled_ = false, power_held_ = false, reset_held_ = false;
  FrameCounters counters_;
  std::array<std::int16_t, 2 * 960> silence_{};
  std::size_t audio_samples_ = 0;

  int horizontal_ = 0, scanline_ = 0, glyph_row_ = 0;
  bool nmi_enabled_ = false, vsync_ = false;
  std::int64_t sync_start_ = 0, last_field_ = -1'000'000;
  std::array<std::uint8_t, kWidth * kMaxHeight> field_{}, completed_{};
  std::array<std::uint32_t, kWidth * kMaxHeight> pixels_{};

  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<Tape> tapes_;
  std::vector<MediaSlot> media_slots_;
  bool flash_ = false, accelerate_ = true, loading_ = false;
  std::uint32_t flash_byte_ = 0;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  bool interrupt_taken_ = false;
  mutable std::array<const zx81::LarkenDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<DiskInfo::Report, 2> report_;
  BusDomain bus_domain_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  std::array<MemoryDomain*, 3> domains_;
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine->fetch(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine->ram_hook_ && machine->ram_offset(address) >= 0) [[unlikely]] {
    machine->ram_hook_(address, false);
  }
  return machine->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine->ram_hook_ && machine->ram_offset(address) >= 0) [[unlikely]] {
    machine->ram_hook_(address, true);
  }
  machine->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine->port_hook_) [[unlikely]] {
    machine->port_hook_(port, value);
  }
  machine->out(port, value);
}
void Link::OnExecFetch(std::uint16_t address) {
  if (address == kLoad ||
      (machine->loading_ && (address == kReadByte || address == kWaitForBurst || address == kRestoreDisplay)))
      [[unlikely]] {
    machine->tape_fetch(address);
  }
}
void Link::OnInstructionEnd() {
  // R appears on the low address lines during refresh. A6 drives the active-low /INT input.
  machine->cpu_.FlagI = (machine->cpu_.Regs[Zx81::Cpu::R] & 0x40) == 0;
}
void Link::IRQCallback() {}
void Link::IRQACKCallback() {
  // The display routine's interrupt acknowledge restarts the ULA's horizontal counter.
  machine->horizontal_ = 0;
}
void Link::NMICallback() {}

class Zx81Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back(
        {"zx81-1k",
         "Sinclair ZX81 (1K)",
         "The ZX81 as sold, with its own 1K.",
         {{"model", emu::SettingValue(std::string("zx81"))}, {"ram", emu::SettingValue(std::string("1"))}}});
    presets.push_back(
        {"zx81-larken",
         "Sinclair ZX81 with Larken LDOS",
         "The ZX81 with the Larken disk interface.",
         {{"model", emu::SettingValue(std::string("zx81"))}, {"disk", emu::SettingValue(std::string("larken"))}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo info{"zx81",
                               "ZX81",
                               "Sinclair ZX81",
                               "Sinclair ZX81",
                               "Vitrine contributors",
                               "Sinclair's ZX81 and the Timex Sinclair 1000 and 1500.",
                               "Sinclair / Timex", 1981};
    return info;
  }
  const SettingsSchema& sync_schema() const override { return zx81_sync_schema(); }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema schema;
    return schema;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::array requirements{
        FirmwareRequirement{
            "zx81.rom",
            "Sinclair ZX81 / Timex Sinclair 1000 BASIC ROM",
            true,
            {{"a0ade36540561cc1691bb6f0c42ceae12484a102", 8192, "ZX81 first edition (zx81.rom)"},
             {"7b143ee964e9ada89d1f9e88f0bd48d919184cfc", 8192, "ZX81 second edition (zx81a.rom)", Status::Acceptable},
             {"c6d8e06cb936989f6e1cc7a56d1f092da854a515", 8192, "ZX81 third edition (zx81b.rom)", Status::Acceptable}}},
        FirmwareRequirement{"zx81.ts1500",
                            "Timex Sinclair 1500 BASIC ROM (required for TS1500)",
                            false,
                            {{"3eb437359221b4406d236085ec66fa02278e7495", 8192, "TS1500 (ts1500_d2364c_649.u2)"}}},
        FirmwareRequirement{"zx81.rom_larken",
                            "Later Sinclair ZX81 BASIC ROM (second or third edition; required for the Larken disk)",
                            false,
                            {{"7b143ee964e9ada89d1f9e88f0bd48d919184cfc", 8192, "ZX81 second edition (zx81a.rom)"},
                             {"c6d8e06cb936989f6e1cc7a56d1f092da854a515", 8192, "ZX81 third edition (zx81b.rom)"}}},
        FirmwareRequirement{"zx81.larken",
                            "Larken LDOS 2 KB EPROM (required for the Larken disk system)",
                            false,
                            {{"94320d9a265730a74de8f360d2cb66a4c851c45d", 2048, "Larken LDOS (larken81.rom)"}}},
    };
    return requirements;
  }
  std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"ram", std::to_string(default_ram(model))}};
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Zx81>(params); }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (const auto& row : kKeys) {
      for (const auto& key : row) {
        const std::string name = key.name;
        if (name.size() == 1) {
          bindings["Key " + name] = name;
        }
      }
    }
    bindings["Key Shift"] = "Left Shift, Right Shift";
    bindings["Key NewLine"] = "Return, Keypad Enter";
    bindings["Key Period"] = ".";
    bindings["Key Space"] = "Space";
    return bindings;
  }
};

} // namespace

const emu::CoreFactory& zx81_factory() {
  static const Zx81Factory factory;
  return factory;
}

} // namespace vitrine::cores
