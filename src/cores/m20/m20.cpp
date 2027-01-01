// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/olivetti/m20.cpp (BSD-3-Clause, copyright-holders Christian Grossler)

// The Olivetti M20 of 1982: a Z8001 at 4 MHz, 128K to 512K of memory, a picture of 512 by 256 dots and two disk drives.
// docs/m20.md has the details.
//
// Time is the processor's clock. The other parts are brought up to it at every port access and every 16 us; a frame
// ends with a field of the picture. The manual is Olivetti's "Hardware Architecture and Function" (4100630 W).

#include "cores/m20/m20.h"

#include "common/hash.h"
#include "cores/m20/card8086.h"
#include "cores/m20/floppy_unit.h"
#include "cores/m20/keyboard.h"
#include "cores/m20/memory_map.h"
#include "cores/m20/printer_port.h"
#include "cores/m20/video.h"
#include "devices/cpu/z8000/z8000_disassembler.h"
#include "devices/cpu/z8000/z8001.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/m20/m20_disks.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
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
using devices::Z8000Acknowledge;
using devices::Z8000Space;
using m20::MemoryMap;

constexpr std::int64_t kClockHz = 4'000'000;
constexpr std::int64_t kSyncInterval = 64;
constexpr std::int64_t kCharacterHz = 750'000; // the 6845's clock
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kKilobyte = 1024;
constexpr std::uint32_t kTrapSegment = 0x7F; // which the board has no memory in, and says so

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "m20", {{"m20", "Olivetti M20"}});
    s.add_enum("memory", "Memory",
               "The motherboard's 128K, and up to three cards of 32K or of 128K. PCOS 4 wants the large cards.", "512",
               {{"128", "128K (no card)"},
                {"160", "160K (one 32K card)"},
                {"192", "192K (two 32K cards)"},
                {"224", "224K (three 32K cards)"},
                {"256", "256K (one 128K card)"},
                {"384", "384K (two 128K cards)"},
                {"512", "512K (three 128K cards)"}});
    s.add_enum("rom", "ROM", "The version of the ROM that tests and starts the machine.", "2.0f",
               {{"1.0", "Version 1.0"}, {"2.0d", "Version 2.0d"}, {"2.0f", "Version 2.0f"}});
    s.add_bool("card8086", "8086 card",
               "The Alternate Processor Board, for MS-DOS and CP/M-86. It needs a ROM of version 2.0.", false);
    s.add_bool("printer", "Printer",
               "A printer on the parallel port and one on the serial port. What they print is kept in a file.", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("phosphor", "Screen", "The colour of the monitor's phosphor.", "White",
               {{"White", "White"}, {"Green", "Green"}, {"Amber", "Amber"}});
    s.add_int("buzzer_volume", "Buzzer", "The volume of the keyboard's buzzer.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The M20 needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::move(*rom);
}

std::string rom_id(const std::string& version) {
  if (version == "1.0") {
    return "m20.rom10";
  }
  return version == "2.0d" ? "m20.rom20d" : "m20.rom20f";
}

template <class... Arguments>
std::string format(const char* pattern, Arguments... arguments) {
  std::array<char, 160> text{};
  std::snprintf(text.data(), text.size(), pattern, arguments...);
  return text.data();
}

class M20 final : public Core,
                  private MemoryDomains,
                  private MediaBay,
                  private OnScreenKeyboard,
                  private DriveLight,
                  private DriveActivity,
                  private DiskInfo,
                  private Debuggable,
                  private Disassembler,
                  private Tracer,
                  private ExecHooks,
                  private Printer {
  using Card = m20::Card8086<M20>;

public:
  explicit M20(const CoreCreateParams& params);
  M20(const M20&) = delete;
  M20& operator=(const M20&) = delete;

  // ---- Core ----
  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override;
  [[nodiscard]] VideoView video() const override { return video_.view(); }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{kCharacterHz, static_cast<std::uint64_t>(video_.field_characters())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void sync_state(StateArchive& archive) override;
  void put_settings(const SettingsValues& settings) override;

  // ---- the Z8001's bus ----
  std::uint16_t read_word(Z8000Space space, std::uint32_t address) {
    const std::uint8_t* at = read_at(space, address);
    return at != nullptr ? static_cast<std::uint16_t>(at[0] << 8 | at[1]) : std::uint16_t{0xFFFF};
  }
  std::uint8_t read_byte(Z8000Space space, std::uint32_t address) {
    const std::uint8_t* at = read_at(space, address);
    return at != nullptr ? *at : std::uint8_t{0xFF};
  }
  void write_word(Z8000Space space, std::uint32_t address, std::uint16_t value) {
    if (std::uint8_t* at = write_at(space, address); at != nullptr) {
      at[0] = static_cast<std::uint8_t>(value >> 8);
      at[1] = static_cast<std::uint8_t>(value);
    }
  }
  void write_byte(Z8000Space space, std::uint32_t address, std::uint8_t value) {
    if (std::uint8_t* at = write_at(space, address); at != nullptr) {
      *at = value;
    }
  }
  std::uint16_t input_word(std::uint16_t port, bool special) {
    return special ? std::uint16_t{0xFFFF} : read_port(static_cast<std::uint16_t>(port & 0xFFFE));
  }
  std::uint8_t input_byte(std::uint16_t port, bool special) {
    const std::uint16_t word = input_word(port, special);
    return static_cast<std::uint8_t>((port & 1) != 0 ? word : word >> 8);
  }
  void output_word(std::uint16_t port, bool special, std::uint16_t value) {
    if (!special) {
      note_port_write(port, static_cast<std::uint8_t>(value));
      write_port(static_cast<std::uint16_t>(port & 0xFFFE), value, true);
    }
  }
  // A byte goes out on both halves of the bus. The devices listen to the low one, which has the odd ports.
  void output_byte(std::uint16_t port, bool special, std::uint8_t value) {
    if (!special) {
      note_port_write(port, value);
      const auto both = static_cast<std::uint16_t>(value * 0x0101);
      write_port(static_cast<std::uint16_t>(port & 0xFFFE), both, (port & 1) != 0);
    }
  }
  std::uint16_t acknowledge(Z8000Acknowledge which);
  void instruction(std::uint32_t address) {
    accesses_ = 0;
    if (hooked_) [[unlikely]] {
      before_instruction(address);
    }
  }

  // ---- the 8086 card's side of the board ----
  std::uint8_t acknowledge_for_card();
  void card_time(int cycles) { cpu_.add_cycles(cycles); }
  void card_stopped() {
    cpu_.set_nmi(true);
    cpu_.set_nmi(false);
  }

private:
  using Blocks = std::array<std::uint8_t*, MemoryMap::kBlocks>;

  // The 8253's channels.
  static constexpr int kSerialClock = 0;
  static constexpr int kKeyboardClock = 1;
  static constexpr int kTick = 2; // the interrupt that goes on for ever
  // The 8259's inputs.
  static constexpr int kDiskRequest = 0;
  static constexpr int kSerialReceived = 3;
  static constexpr int kKeyReceived = 4;
  static constexpr int kSerialSent = 5;
  static constexpr int kPrinterRequest = 6;

  [[nodiscard]] std::int64_t now() const { return cpu_.cycles(); }

  // ---- memory ----
  static std::size_t block_of(std::uint32_t address) { return address / MemoryMap::kBlockSize; }
  static std::size_t offset_in_block(std::uint32_t address) { return address % MemoryMap::kBlockSize; }
  [[nodiscard]] const Blocks& blocks(Z8000Space space) const {
    return space == Z8000Space::Program ? program_blocks_ : data_blocks_;
  }
  [[nodiscard]] const std::uint8_t* read_at(Z8000Space space, std::uint32_t address) {
    if (starting_) [[unlikely]] { // the processor's first reads are from the ROM, wherever it is
      return &rom_[address % kRomSize];
    }
    if (std::uint8_t* block = blocks(space)[block_of(address)]; block != nullptr) {
      wait_for_memory();
      note_memory_access(address, false);
      return block + offset_in_block(address);
    }
    if (block_of(address) == MemoryMap::kRomBlock && offset_in_block(address) < kRomSize) {
      return &rom_[offset_in_block(address)];
    }
    trap_segment(address);
    return nullptr;
  }
  [[nodiscard]] std::uint8_t* write_at(Z8000Space space, std::uint32_t address) {
    if (std::uint8_t* block = blocks(space)[block_of(address)]; block != nullptr) {
      wait_for_memory();
      note_memory_access(address, true);
      return block + offset_in_block(address);
    }
    trap_segment(address);
    return nullptr;
  }
  void trap_segment(std::uint32_t address) {
    if (address >> 16 == kTrapSegment) {
      cpu_.set_segment_trap(true);
    }
  }
  [[nodiscard]] std::uint8_t peek(Z8000Space space, std::uint32_t address) const {
    if (const std::uint8_t* block = blocks(space)[block_of(address)]; block != nullptr) {
      return block[offset_in_block(address)];
    }
    const bool in_rom = block_of(address) == MemoryMap::kRomBlock && offset_in_block(address) < kRomSize;
    return in_rom ? rom_[offset_in_block(address)] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (std::uint8_t* block = data_blocks_[block_of(address)]; block != nullptr) {
      block[offset_in_block(address)] = value;
    }
  }

  // The picture takes the memory for about 350 ns of every character, and an access that comes then has its T3
  // stretched by steps of 62.5 ns until it is over. Where in the character the memory is taken isn't known, nor where in
  // an instruction its accesses fall, which are taken to follow one another: the total is right on average.
  void wait_for_memory() {
    constexpr int kUnitsPerCycle = 12; // of 48 MHz
    constexpr int kUnitsPerAccess = 3 * kUnitsPerCycle;
    constexpr int kUnitsPerCharacter = 64;
    constexpr int kTaken = 17;
    constexpr int kStep = 3;
    const int phase = static_cast<int>((now() * kUnitsPerCycle + accesses_ * kUnitsPerAccess) % kUnitsPerCharacter);
    ++accesses_;
    if (phase >= kTaken) {
      return;
    }
    stretch_ += (kTaken - phase + kStep - 1) / kStep * kStep;
    if (stretch_ >= kUnitsPerCycle) {
      cpu_.add_cycles(stretch_ / kUnitsPerCycle);
      stretch_ %= kUnitsPerCycle;
    }
  }

  // ---- ports: words at even addresses, with the devices on the low half ----
  std::uint16_t read_port(std::uint16_t port);
  void write_port(std::uint16_t port, std::uint16_t value, bool low_half);
  [[nodiscard]] std::uint8_t read_latch() const;

  // ---- time ----
  void catch_up();
  void run_timer(std::int64_t end);
  void run_serial();
  void run_keyboard();
  void run_buzzer();
  void update_interrupts();

  void power_on();
  void reset_machine(bool power_applied);
  void read_controls(const InputFrame& input);

  [[nodiscard]] void* query_service(ServiceId id) override;

  // ---- MemoryDomains ----
  // What the processor sees: 128 segments of 64K, by its data accesses.
  class SystemBusDomain final : public MemoryDomain {
  public:
    explicit SystemBusDomain(M20& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x80'0000; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] int word_size() const override { return 2; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(Z8000Space::Data, static_cast<std::uint32_t>(address % size()));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address % size()), value);
    }

  private:
    M20& machine_;
  };
  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domain_list_; }
  [[nodiscard]] MemoryDomain* main_memory() override { return &ram_domain_; }

  // ---- MediaBay ----
  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override { return disks_.at(slot).names(); }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return disks_.at(slot).current();
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t /*slot*/,
                                                                     std::span<const NamedFile> files) const override {
    return devices::merge_flux_streams(files);
  }
  void load_drive(std::size_t drive);

  // ---- the drives ----
  [[nodiscard]] bool light_on() const override { return drives_[0].motor_on || drives_[1].motor_on; }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(drives_.size()); }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& mechanism = drives_[static_cast<std::size_t>(drive & 1)];
    return {mechanism.current_cylinder(), mechanism.motor_on};
  }
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return drive == 0 ? "disk1" : "disk2"; }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override;

  // ---- the keyboard and the printer ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return m20::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"m20"}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- debugging ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override;
  bool set_register(std::string_view name, std::uint64_t value) override;
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }
  [[nodiscard]] std::string cpu_name() const override { return "Z8001"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override;
  [[nodiscard]] std::string trace_header() const override { return "Z8001: PC, machine code, instruction; registers"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    update_hooked();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    update_hooked();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    update_hooked();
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
  void update_hooked() { hooked_ = trace_sink_ || exec_hook_ || step_hook_; }
  void before_instruction(std::uint32_t address);
  void note_port_write(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, value);
    }
  }
  void note_memory_access(std::uint32_t address, bool write) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(address, write);
    }
  }

  static constexpr std::size_t kPrintedInFrame = 8192;

  ControllerDefinition controller_{"M20 Controller"};
  std::array<std::size_t, m20::kKeys.size()> key_buttons_{};
  std::size_t left_shift_ = 0;
  std::size_t right_shift_ = 0;
  std::size_t control_ = 0;
  std::size_t command_ = 0;
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  Blocks program_blocks_{};
  Blocks data_blocks_{};
  bool old_rom_ = false;

  devices::Z8001<M20> cpu_{*this};
  m20::Video video_;
  m20::Keyboard keyboard_{kClockHz};
  std::array<devices::FloppyDrive, m20::FloppyUnit::kDrives> drives_;
  m20::FloppyUnit floppies_{drives_, kClockHz};
  devices::I8253 timer_;
  devices::I8259 interrupts_;
  devices::I8251 keyboard_serial_;
  devices::I8251 serial_;
  m20::PrinterPort printer_;
  bool serial_printer_ = false;
  std::unique_ptr<Card> card_;
  devices::StereoSynth synth_;
  devices::OneBitBeeper buzzer_{"buzzer"};

  bool starting_ = false; // the reset's first reads
  bool ticked_ = false;   // the flip-flop between the timer and the processor's NVI
  std::uint8_t latch_ = 0;
  std::int64_t next_sync_ = 0;
  std::int64_t frame_start_ = 0;
  std::int64_t characters_ = 0;     // of the 6845's clock, so far
  std::int64_t timer_clocks_ = 0;
  std::int64_t serial_clocks_ = 0;
  std::int64_t keyboard_clocks_ = 0;
  std::int64_t buzzer_time_ = 0; // its edges have been heard up to here
  int accesses_ = 0; // in this instruction
  int stretch_ = 0;  // of a cycle, in units of 48 MHz
  bool reset_held_ = false;
  bool power_held_ = false;
  FrameCounters counters_;

  std::span<const std::int16_t> audio_;
  std::vector<std::uint8_t> printed_;

  std::vector<MediaSlot> media_slots_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, m20::FloppyUnit::kDrives> disks_;
  mutable std::array<const devices::FluxDisk*, m20::FloppyUnit::kDrives> report_disk_{};
  mutable std::array<std::uint64_t, m20::FloppyUnit::kDrives> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, m20::FloppyUnit::kDrives> report_{};

  bool hooked_ = false;
  bool interrupt_taken_ = false;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  SystemBusDomain bus_domain_{*this};
  std::vector<MemoryDomain*> domain_list_;
};

// 40 cylinders, two sides, 300 turns a minute; PCOS uses 35 of the cylinders. The times are those of such drives.
constexpr devices::FloppyDriveProfile kDrive{40, 2, 300, 400, 6, 15};

M20::M20(const CoreCreateParams& params)
    : rom_(required_rom(params, rom_id(params.sync_settings.get_string("rom")), kRomSize)),
      old_rom_(params.sync_settings.get_string("rom") == "1.0"),
      drives_{devices::FloppyDrive(kDrive), devices::FloppyDrive(kDrive)},
      printer_(params.sync_settings.get_bool("printer")), serial_printer_(params.sync_settings.get_bool("printer")) {
  ram_.resize(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("memory"))) * kKilobyte);
  const MemoryMap map(ram_.size());
  const auto place = [this](std::int32_t at) {
    return at == MemoryMap::kNothing ? nullptr : &ram_[static_cast<std::size_t>(at)];
  };
  for (std::size_t block = 0; block < MemoryMap::kBlocks; ++block) {
    program_blocks_[block] = place(map.program(block));
    data_blocks_[block] = place(map.data(block));
  }
  if (params.sync_settings.get_bool("card8086")) {
    card_ = std::make_unique<Card>(*this, required_rom(params, "m20.apb1086", Card::kRomSize), ram_);
  }

  for (std::size_t key = 0; key < m20::kKeys.size(); ++key) {
    key_buttons_[key] = controller_.add_button(m20::kKeys[key].control, "Keyboard");
  }
  left_shift_ = controller_.add_button("Key Left Shift", "Keyboard");
  right_shift_ = controller_.add_button("Key Right Shift", "Keyboard");
  control_ = controller_.add_button("Key Ctrl", "Keyboard");
  command_ = controller_.add_button("Key Command", "Keyboard");
  reset_button_ = controller_.add_button("Reset", "Power");
  power_button_ = controller_.add_button("Power", "Power");

  media_slots_ = {{"disk1", "Drive 0", devices::with_flux_extensions({"img", "imd", "td0", "hfe", "dsk", "scp"})},
                  {"disk2", "Drive 1", devices::with_flux_extensions({"img", "imd", "td0", "hfe", "dsk", "scp"})}};

  ram_domain_.rebind(ram_);
  rom_domain_.rebind(rom_);
  domain_list_ = {&ram_domain_, &rom_domain_, &bus_domain_};
  printed_.reserve(kPrintedInFrame);
  synth_.set_rates(static_cast<double>(kClockHz), kAudioSampleRate);
  put_settings(params.settings);
  power_on();
}

void M20::put_settings(const SettingsValues& settings) {
  constexpr std::uint32_t kWhite = 0xFFE8F0FF;
  constexpr std::uint32_t kGreen = 0xFF40FF60;
  constexpr std::uint32_t kAmber = 0xFFFFB000;
  const auto& phosphor = settings.get_string("phosphor");
  video_.set_phosphor(phosphor == "Green" ? kGreen : phosphor == "Amber" ? kAmber : kWhite);
  buzzer_.set_volume(static_cast<int>(settings.get_int("buzzer_volume")));
}

// ---- running ----

FrameResult M20::run_frame(const InputFrame& input, RunFlags flags) {
  const bool power = input.pressed(power_button_);
  const bool reset = input.pressed(reset_button_);
  if (power && !power_held_) {
    power_on();
  } else if (reset && !reset_held_) {
    reset_machine(false);
  }
  power_held_ = power;
  reset_held_ = reset;
  read_controls(input);
  printed_.clear();

  while (true) {
    if (now() >= next_sync_) {
      catch_up();
      update_interrupts();
      next_sync_ = now() + kSyncInterval;
      if (video_.take_field_end()) {
        break;
      }
    }
    if (card_ != nullptr && card_->running()) {
      card_->step();
    } else {
      cpu_.step();
    }
  }

  const std::int64_t cycles = now() - frame_start_;
  frame_start_ = now();
  audio_ = synth_.end_frame(static_cast<std::uint32_t>(cycles));
  if (!flags.render_audio) {
    audio_ = {};
  }
  ++counters_.frame;
  counters_.is_lag = false; // the keyboard's own processor looks at the keys all the time
  return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
}

void M20::read_controls(const InputFrame& input) {
  m20::Keyboard::Keys keys{};
  for (std::size_t key = 0; key < keys.size(); ++key) {
    keys[key] = input.pressed(key_buttons_[key]);
  }
  m20::Keyboard::Modifiers modifiers;
  modifiers.shift = input.pressed(left_shift_) || input.pressed(right_shift_);
  modifiers.control = input.pressed(control_);
  modifiers.command = input.pressed(command_);
  keyboard_.set_keys(keys, modifiers, now());
}

void M20::power_on() {
  std::ranges::fill(ram_, std::uint8_t{0});
  catch_up();
  video_.power_on();
  timer_.reset();
  for (int channel = 0; channel < 3; ++channel) {
    timer_.gate(channel, true);
  }
  if (card_ != nullptr) {
    card_->power_on();
  }
  reset_machine(true);
}

void M20::reset_machine(bool power_applied) {
  catch_up();
  video_.reset();
  interrupts_.reset();
  keyboard_serial_.reset();
  serial_.reset();
  serial_.set_data_set_ready(serial_printer_);
  printer_.reset();
  keyboard_.reset();
  floppies_.reset(now());
  latch_ = 0;
  ticked_ = false;
  if (card_ != nullptr) {
    card_->stop();
  }
  cpu_.set_segment_trap(false);
  update_interrupts();
  starting_ = true;
  if (power_applied) {
    cpu_.power_on();
  } else {
    cpu_.reset();
  }
  starting_ = false;
  next_sync_ = now();
}

void M20::catch_up() {
  const std::int64_t time = now();
  const std::int64_t characters = time * 3 / 16;
  const std::span<const std::uint8_t, m20::Video::kMemorySize> picture(ram_.data(), m20::Video::kMemorySize);
  for (; characters_ < characters; ++characters_) {
    video_.clock(picture);
  }
  run_timer(time * 4 / 13);
  run_serial();
  run_keyboard();
  run_buzzer();
  floppies_.run_to(time);
}

void M20::run_timer(std::int64_t end) {
  while (timer_clocks_ < end) {
    const int until_tick = std::max(timer_.clocks_to_change(kTick), 1);
    const int clocks = static_cast<int>(std::min<std::int64_t>(end - timer_clocks_, until_tick));
    const bool was_high = timer_.output(kTick);
    static_cast<void>(timer_.clock(kTick, clocks));
    if (!was_high && timer_.output(kTick)) {
      ticked_ = true;
    }
    serial_clocks_ += timer_.clock(kSerialClock, clocks);
    keyboard_clocks_ += timer_.clock(kKeyboardClock, clocks);
    timer_clocks_ += clocks;
  }
}

// A printer on the RS-232 port takes what is sent, and nothing comes back.
void M20::run_serial() {
  serial_.run_to(serial_clocks_);
  if (const int character = serial_.take_sent();
      character >= 0 && serial_printer_ && printed_.size() < kPrintedInFrame) {
    printed_.push_back(static_cast<std::uint8_t>(character));
  }
}

void M20::run_keyboard() {
  keyboard_serial_.run_to(keyboard_clocks_);
  if (const int command = keyboard_serial_.take_sent(); command >= 0) {
    keyboard_.receive(static_cast<std::uint8_t>(command), now());
  }
  if (const auto character = keyboard_.take_character(now())) {
    keyboard_serial_.receive(*character);
  }
}

void M20::run_buzzer() {
  // Its edges since the last time; the level at each is the one just after it.
  std::int64_t edge = keyboard_.next_buzzer_edge(buzzer_time_);
  while (edge <= now()) {
    buzzer_.set_level(synth_, static_cast<std::uint32_t>(std::max<std::int64_t>(edge - frame_start_, 0)),
                      keyboard_.buzzer(edge));
    edge = keyboard_.next_buzzer_edge(edge);
  }
  buzzer_time_ = now();
}

void M20::update_interrupts() {
  interrupts_.set_request(kDiskRequest, floppies_.interrupt());
  interrupts_.set_request(kSerialReceived, serial_.receive_ready());
  interrupts_.set_request(kKeyReceived, keyboard_serial_.receive_ready());
  interrupts_.set_request(kSerialSent, serial_.transmit_ready());
  interrupts_.set_request(kPrinterRequest, printer_.interrupt());
  const bool request = interrupts_.interrupt();
  cpu_.set_vectored(request);
  cpu_.set_non_vectored(ticked_);
  if (card_ != nullptr) {
    card_->set_interrupt(request || ticked_);
  }
}

// The 8259 is set up for an 8086, whose acknowledge has two pulses; the board makes them of the Z8001's one. Its eight
// lines are bits 1 to 8 of the bus, for the addresses in the processor's table of vectors are of four bytes.
std::uint16_t M20::acknowledge(Z8000Acknowledge which) {
  interrupt_taken_ = true;
  std::uint16_t value = 0xFFFF;
  if (which == Z8000Acknowledge::SegmentTrap) {
    cpu_.set_segment_trap(false);
  } else if (which == Z8000Acknowledge::NonVectored) {
    ticked_ = false;
  } else if (which == Z8000Acknowledge::Vectored) {
    static_cast<void>(interrupts_.inta());
    value = static_cast<std::uint16_t>(interrupts_.inta() << 1);
  }
  update_interrupts();
  return value;
}

std::uint8_t M20::acknowledge_for_card() {
  std::uint8_t vector = 0xFF;
  if (ticked_) { // which goes first
    ticked_ = false;
  } else {
    static_cast<void>(interrupts_.inta());
    vector = static_cast<std::uint8_t>(interrupts_.inta() << 1);
  }
  update_interrupts();
  return vector;
}

// ---- ports ----

// The system latch: bits 0 to 2 read as written. The jumpers: bit 3 asks the ROM to run its tests only, and bits 5 to 7
// are what PCOS's guide calls the memory configuration (sset): without colour, 5 with no memory card, 6 with cards of
// 128K and 7 with cards of 32K. The ROM stops at blocks that this says should be there and aren't.
std::uint8_t M20::read_latch() const {
  constexpr std::uint8_t kLatched = 0x07;
  constexpr std::uint8_t kTests = 0x08;
  constexpr std::uint8_t kNoLargeCards = 0x20;
  constexpr std::uint8_t kCards = 0x40;
  std::uint8_t value = 0xFF & ~kLatched;
  if (!old_rom_) { // whose meaning is the other way round
    value &= static_cast<std::uint8_t>(~kTests);
  }
  if (ram_.size() >= 256 * kKilobyte) {
    value &= static_cast<std::uint8_t>(~kNoLargeCards);
  }
  if (ram_.size() == 128 * kKilobyte) {
    value &= static_cast<std::uint8_t>(~kCards);
  }
  return static_cast<std::uint8_t>(value | (latch_ & kLatched));
}

std::uint16_t M20::read_port(std::uint16_t port) {
  catch_up();
  constexpr unsigned kOpenHalf = 0xFF00;
  const int reg = port >> 1 & 3;
  unsigned value = 0xFF;
  switch (port & 0xFFF8) {
  case 0x000: value = floppies_.read(reg, now()); break;
  case 0x020: value = reg == 0 ? read_latch() : 0xFFU; break;
  case 0x060: value = reg == 1 ? video_.read_register() : 0xFFU; break;
  case 0x080: value = printer_.read(reg); break;
  case 0x0A0:
    if (reg < 2) {
      value = reg == 0 ? keyboard_serial_.read_data() : keyboard_serial_.status();
    }
    break;
  case 0x0C0:
    if (reg < 2) {
      value = reg == 0 ? serial_.read_data() : serial_.status();
    }
    break;
  case 0x120: value = timer_.read(reg); break;
  case 0x140:
    if (reg < 2) {
      update_interrupts();
      const std::uint16_t shifted = static_cast<std::uint16_t>(interrupts_.read(reg) << 1);
      update_interrupts();
      return shifted;
    }
    break;
  default: break;
  }
  update_interrupts();
  return static_cast<std::uint16_t>(kOpenHalf | value);
}

void M20::write_port(std::uint16_t port, std::uint16_t word, bool low_half) {
  catch_up();
  constexpr std::uint16_t kCardPorts = 0x4000; // this much below where the card itself has them
  if (port == Card::kStartPort - kCardPorts) {
    if (card_ != nullptr) {
      card_->start();
    }
    return;
  }
  if (port == Card::kStopPort - kCardPorts) {
    if (card_ != nullptr) {
      card_stopped(); // it answers at once, by which the ROM knows that it is there
    }
    return;
  }
  if (!low_half) {
    return;
  }
  const auto value = static_cast<std::uint8_t>(word);
  const int reg = port >> 1 & 3;
  switch (port & 0xFFF8) {
  case 0x000: floppies_.write(reg, value, now()); break;
  case 0x020:
    if (reg == 0) {
      latch_ = value;
      floppies_.write_latch(value, now());
    }
    break;
  case 0x060:
    if (reg == 0) {
      video_.select_register(value);
    } else if (reg == 1) {
      video_.write_register(value);
    }
    break;
  case 0x080:
    if (const auto character = printer_.write(reg, value); character && printed_.size() < kPrintedInFrame) {
      printed_.push_back(*character);
    }
    break;
  case 0x0A0:
    if (reg == 0) {
      keyboard_serial_.write_data(value);
    } else if (reg == 1) {
      keyboard_serial_.write_control(value);
    }
    break;
  case 0x0C0:
    if (reg == 0) {
      serial_.write_data(value);
    } else if (reg == 1) {
      serial_.write_control(value);
    }
    break;
  case 0x120: timer_.write(reg, value); break;
  case 0x140:
    if (reg < 2) {
      interrupts_.write(reg, static_cast<std::uint8_t>(word >> 1));
    }
    break;
  default: break;
  }
  update_interrupts();
}

// ---- the state ----

void M20::sync_state(StateArchive& archive) {
  archive.section("m20", 1, [&] {
    archive.sync("frame", counters_.frame);
    archive.sync("lag_count", counters_.lag_count);
    archive.sync("is_lag", counters_.is_lag);
    archive.sync_array("ram", std::span(ram_));
    archive.sync("ticked", ticked_);
    archive.sync("latch", latch_);
    archive.sync("next_sync", next_sync_);
    archive.sync("frame_start", frame_start_);
    archive.sync("characters", characters_);
    archive.sync("timer_clocks", timer_clocks_);
    archive.sync("serial_clocks", serial_clocks_);
    archive.sync("keyboard_clocks", keyboard_clocks_);
    archive.sync("buzzer_time", buzzer_time_);
    archive.sync("accesses", accesses_);
    archive.sync("stretch", stretch_);
    archive.sync("reset_held", reset_held_);
    archive.sync("power_held", power_held_);
    cpu_.sync_state(archive);
    if (card_ != nullptr) {
      card_->sync_state(archive);
    }
    video_.sync_state(archive);
    keyboard_.sync_state(archive);
    timer_.sync_state(archive);
    interrupts_.sync_state(archive);
    keyboard_serial_.sync_state(archive);
    serial_.sync_state(archive);
    printer_.sync_state(archive);
    buzzer_.sync_state(archive);
    synth_.sync_state(archive);
    for (std::size_t drive = 0; drive < drives_.size(); ++drive) {
      disks_[drive].sync_state(archive, "disk" + std::to_string(drive + 1));
      if (archive.is_reading()) {
        load_drive(drive);
      }
      for (auto& entry : disks_[drive].entries()) {
        entry.value->sync_writes(archive);
      }
      drives_[drive].sync_state(archive);
    }
    floppies_.sync_state(archive); // last: it finds its place on the disk again
  });
}

// ---- the disks ----

std::size_t M20::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  auto& disks = disks_.at(slot);
  std::shared_ptr<devices::FluxDisk> disk;
  try {
    disk = std::make_shared<devices::FluxDisk>(devices::load_m20_disk(image));
  } catch (const devices::DiskFormatError& error) {
    throw std::runtime_error(error.what());
  }
  const auto hash = fnv1a64(std::as_bytes(std::span(image)));
  const std::size_t index = disks.add(std::move(name), hash, std::move(disk));
  if (!disks.current()) {
    select(slot, index);
  }
  return index;
}

void M20::select(std::size_t slot, std::optional<std::size_t> index) {
  floppies_.run_to(now());
  disks_.at(slot).set_current(index);
  load_drive(slot);
}

void M20::remove(std::size_t slot, std::size_t index) {
  if (disks_.at(slot).current() == index) {
    select(slot, std::nullopt);
  }
  disks_[slot].remove(index);
}

std::optional<bool> M20::write_protected(std::size_t slot) const {
  const auto* entry = disks_.at(slot).current_entry();
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool M20::set_write_protected(std::size_t slot, bool on) {
  auto* entry = disks_.at(slot).current_entry();
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

std::optional<MediaBay::Written> M20::written(std::size_t slot, std::size_t index) const {
  const auto& disks = disks_.at(slot);
  if (index >= disks.size() || !disks.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  const auto& entry = disks.entries()[index];
  if (auto captured = devices::written_capture(*entry.value, entry.name)) {
    return captured;
  }
  return devices::write_m20_disk(*entry.value, entry.name);
}

void M20::load_drive(std::size_t drive) {
  const auto* entry = disks_[drive].current_entry();
  drives_[drive].disk = entry != nullptr ? entry->value : nullptr;
}

std::vector<DriveActivity::Drive> M20::drives() const {
  std::vector<DriveActivity::Drive> out;
  for (const auto& mechanism : drives_) {
    DriveActivity::Drive drive;
    drive.kind = "5.25inch";
    drive.motor = mechanism.motor_on;
    drive.disk = mechanism.disk != nullptr;
    drive.steps = mechanism.steps_taken;
    drive.step_ms = mechanism.track_to_track_ms();
    out.push_back(drive);
  }
  return out;
}

std::optional<DiskInfo::Report> M20::disk_report(int drive) const {
  const auto index = static_cast<std::size_t>(drive & 1);
  const devices::FluxDisk* disk = drives_[index].disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  if (disk != report_disk_[index] || disk->changes() != report_changes_[index]) {
    report_disk_[index] = disk;
    report_changes_[index] = disk->changes();
    const auto* entry = disks_[index].current_entry();
    report_[index] = devices::disk_info_report(devices::analyse_disk(*disk), entry != nullptr ? entry->name : "");
  }
  return report_[index];
}

// ---- services and debugging ----

void* M20::query_service(ServiceId id) {
  switch (id) {
  case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
  case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
  case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
  case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
  case ServiceId::DriveActivity: return static_cast<DriveActivity*>(this);
  case ServiceId::DiskInfo: return static_cast<DiskInfo*>(this);
  case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
  case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
  case ServiceId::Tracer: return static_cast<Tracer*>(this);
  case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
  case ServiceId::Printer: return static_cast<Printer*>(this);
  default: return nullptr;
  }
}

std::vector<RegisterValue> M20::registers() const {
  std::vector<RegisterValue> out;
  for (unsigned index = 0; index < 16; ++index) {
    out.push_back({"R" + std::to_string(index), cpu_.word_register(index), 16});
  }
  out.push_back({"PC", cpu_.program_counter(), 23});
  out.push_back({"SP", cpu_.stack_pointer(), 23});
  out.push_back({"FCW", cpu_.fcw(), 16});
  out.push_back({"NSPSEG", cpu_.other_stack_segment(), 16});
  out.push_back({"NSPOFF", cpu_.other_stack_offset(), 16});
  out.push_back({"PSAPSEG", cpu_.program_status_segment(), 16});
  out.push_back({"PSAPOFF", cpu_.program_status_offset(), 16});
  if (card_ != nullptr) {
    out.push_back({"8086 running", card_->running() ? 1U : 0U, 1});
    out.push_back({"8086 PC", card_->program_counter(), 20});
  }
  return out;
}

bool M20::set_register(std::string_view name, std::uint64_t value) {
  if (name == "PC") {
    cpu_.set_program_counter(static_cast<std::uint32_t>(value));
    return true;
  }
  if (name == "FCW") {
    cpu_.set_fcw(static_cast<std::uint16_t>(value));
    return true;
  }
  for (unsigned index = 0; index < 16; ++index) {
    if (name == "R" + std::to_string(index)) {
      cpu_.set_word_register(index, static_cast<std::uint16_t>(value));
      return true;
    }
  }
  return false;
}

emu::Disassembly M20::disassemble(std::uint64_t address) const {
  const auto read = [this](std::uint32_t at) {
    return static_cast<std::uint16_t>(peek(Z8000Space::Program, at) << 8 | peek(Z8000Space::Program, at + 1));
  };
  constexpr std::uint32_t kAddressMask = 0x7F'FFFE;
  auto text = devices::disassemble_z8000(static_cast<std::uint32_t>(address) & kAddressMask, cpu_.segmented(), read);
  return {std::move(text.text), text.length};
}

void M20::before_instruction(std::uint32_t address) {
  if (trace_sink_) {
    if (interrupt_taken_) {
      trace_sink_({"====INTERRUPT====", {}});
    }
    const auto instruction = disassemble(address);
    std::string code;
    for (int at = 0; at < instruction.length; at += 2) {
      const auto offset = static_cast<std::uint32_t>(at);
      code += format("%02X%02X ", peek(Z8000Space::Program, address + offset),
                     peek(Z8000Space::Program, address + offset + 1));
    }
    std::string values = format("FCW:%04X", cpu_.fcw());
    for (unsigned index = 0; index < 16; ++index) {
      values += format(" R%u:%04X", index, cpu_.word_register(index));
    }
    trace_sink_({format("%02X:%04X  %-20s", address >> 16, address & 0xFFFF, code.c_str()) + instruction.text,
                 std::move(values)});
  }
  if (exec_hook_) {
    exec_hook_(address);
  }
  if (step_hook_) {
    step_hook_({address, cpu_.stack_pointer(), interrupt_taken_});
  }
  interrupt_taken_ = false;
}

// ---- the factory ----

class M20Factory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"m20",
                                "M20",
                                "Olivetti M20",
                                "Olivetti M20",
                                "Vitrine contributors",
                                "Olivetti's first personal computer, one of the few with a Z8000: its own system, "
                                "PCOS, with BASIC, and graphics in every program.",
                                "Olivetti",
                                1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"m20", "Zilog Z8001, 4 MHz", "Motorola 6845, 512 by 256", "Buzzer", "128K to 512K",
         "Two 5.25-inch disk drives (WD FD1797)"},
    };
    return kParts;
  }
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto text = [](const char* value) { return SettingValue(std::string(value)); };
    return {{"m20", "Olivetti M20", "The M20 with 512K.", {{"model", text("m20")}}},
            {"m20-160", "Olivetti M20 (160K)", "The M20 with one 32K card, as many were sold.",
             {{"model", text("m20")}, {"memory", text("160")}}},
            {"m20-8086", "Olivetti M20 with the 8086 card", "The M20 with 512K and the card for MS-DOS and CP/M-86.",
             {{"model", text("m20")}, {"card8086", SettingValue(true)}, {"rom", text("2.0d")}}},
            {"m20-rom1", "Olivetti M20 (ROM 1.0)",
             "An early M20, for the first disks of PCOS, which call this ROM's own code.",
             {{"model", text("m20")}, {"memory", text("160")}, {"rom", text("1.0")}}}};
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"m20.rom20f",
         "M20 ROM, version 2.0f",
         true,
         {{"149d8513867081d31c73c2965dabb36d5f308041", kRomSize, "m20-20f.bin", Status::Ideal}}},
        {"m20.rom20d",
         "M20 ROM, version 2.0d",
         false,
         {{"c7cb9d9900b7b5014fcf1ceb2e45a66a91c564d0", kRomSize, "m20-20d.bin", Status::Ideal}}},
        {"m20.rom10",
         "M20 ROM, version 1.0",
         false,
         {{"d51025e087a94c55529d7ee8fd18ff4c46d93230", kRomSize, "m20.bin", Status::Ideal}}},
        {"m20.apb1086",
         "8086 card (APB 1086) ROM, version 2.0",
         false,
         {{"2bb424afd874cc6562e9642780eaac2391308053", 0x4000, "apb-1086-2.0.bin", Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<M20>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{
        {"Key Reset", "Escape"},
        {"Key Command", "Left Alt"},
        {"Key Ctrl", "Left Ctrl"},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Return", "Return"},
        {"Key S1", "Home"},
        {"Key S2", "End"},
        {"Key Space", "Space"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key At", "["},
        {"Key Left Bracket", "]"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Right Bracket", "\\"},
        {"Key Backslash", "`"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Pad 8", "Keypad 8, Up"},
        {"Key Pad 4", "Keypad 4, Left"},
        {"Key Pad 6", "Keypad 6, Right"},
        {"Key Pad 2", "Keypad 2, Down"},
        {"Key Pad 00", "Insert"},
        {"Key Pad Period", "Keypad ."},
        {"Key Pad Plus", "Keypad +"},
        {"Key Pad Minus", "Keypad -"},
        {"Key Pad Multiply", "Keypad *"},
        {"Key Pad Divide", "Keypad /"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
      bindings.try_emplace(std::string("Key Pad ") + c, std::string("Keypad ") + c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
    }
    return bindings;
  }
};

} // namespace

const CoreFactory& m20_factory() {
  static const M20Factory factory;
  return factory;
}

} // namespace vitrine::cores
