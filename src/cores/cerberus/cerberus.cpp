// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: TheByteAttic/CERBERUS2100 @ 56328e71c75e352f5b624a84fc5a25493b8cf233 CPLD_Files/FATSPACER.PLD and the
//   Hardware Manual, and breakintoprogram/cerberus @ fe34f7587e43e49838b209596e61c9dc61e3ba0f cat/ (both MIT)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors; the machine
//   with Vitrine's Z80 and 65C02, its own video, keyboard and media.

// The Byte Attic's CERBERUS 2080 (2021) and CERBERUS 2100 (2023). A Z80 and a W65C02S share 64K of memory and one
// runs at a time, at 4 or 8 MHz, started and stopped by CAT, the ATmega328P that is the BIOS: CAT is written again
// in C++ (cat.cpp). The picture is FAT-SCUNK and FAT-CAVIA's (video.cpp): 640x480 of VGA, 40x30 characters of 8x8
// dots drawn 2x2. Time is the 25.175 MHz pixel clock. See docs/cerberus.md.
//
//   0000-7FFF  low SRAM (32K)           F000-F7FF  character memory, 256 shapes of 8 bytes
//   8000-EFFF  high SRAM (28K)          F800-FFFF  video memory (the screen is F800-FCAF)
//   EFFE-EFFF  xmail of the 2100's expansion slot (ordinary RAM on the 2080)

#include "cores/cerberus/cerberus.h"

#include "cores/cerberus/board.h"
#include "cores/cerberus/programs.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_disassembler.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/sd_card/fat32_card.h"
#include "emu/controller.h"
#include "emu/services.h"
#include "emu/state_archive.h"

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

namespace vitrine::cerberus {
namespace {

std::vector<std::uint8_t> firmware(const CoreCreateParams& params, const char* id) {
  auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
  return bytes ? std::move(*bytes) : std::vector<std::uint8_t>{};
}

} // namespace

Cerberus::Cerberus(const CoreCreateParams& params)
    : model_(params.sync_settings.get_string("model") == "2080" ? Model::k2080 : Model::k2100),
      chardefs_bytes_(firmware(params, kChardefs)), banner_bytes_(firmware(params, kBanner)),
      basicz80_bytes_(firmware(params, kBasicZ80)), basic65_bytes_(firmware(params, kBasic65)),
      capitan_bytes_(firmware(params, kCapitan)), help_bytes_(firmware(params, kHelp)),
      firmware_{chardefs_bytes_, banner_bytes_, basicz80_bytes_, basic65_bytes_, capitan_bytes_, help_bytes_},
      media_(firmware_), keys_(controller_), cat_(*this, model_ == Model::k2100 ? Cat::Model::k2100
                                                                                : Cat::Model::k2080) {
  reset_button_ = controller_.add_button("Reset", "Power");
  power_button_ = controller_.add_button("Power", "Power");
  synth_.set_rates(kMasterClock, kAudioSampleRate);
  buzzer_out_.set_volume(50);
  power_on();
}

// ---- emu::Core ------------------------------------------------------------------------------------

FrameResult Cerberus::run_frame(const InputFrame& input, RunFlags flags) {
  const bool power = input.pressed(power_button_);
  const bool reset = input.pressed(reset_button_);
  if (power && !power_held_) {
    power_on();
  } else if (reset && !reset_held_) {
    reset_line();
  }
  power_held_ = power;
  reset_held_ = reset;
  read_input(input);
  card_ = media_.image(); // it changes only between frames
  while (frame_cycle_ < kFrameTicks) {
    pass_quiet();
    tick();
  }
  plan_start();
  run_script();
  const auto samples = synth_.end_frame(static_cast<std::uint32_t>(kFrameTicks));
  audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
  frame_cycle_ = 0;
  ++counters_.frame;
  counters_.is_lag = false; // the PS/2 keyboard is read all the time
  return {false, static_cast<std::uint64_t>(kFrameTicks)};
}

VideoView Cerberus::video() const {
  return {video_.pixels(), video_.width(), video_.height(), video_.width(), video_.width(), video_.height()};
}

// ---- power, reset and the processors --------------------------------------------------------------

void Cerberus::power_on() {
  ram_.fill(0); // the fixed pattern of a cold machine
  cpu_cycles_ = 0;
  cpu_go_ = false;
  cpu_ever_started_ = false;
  cpu_accumulator_ = 0;
  cpu_stall_ = 0;
  nmi_release_ = 0;
  interrupt_pending_ = false;
  z80_.Reset();
  z80_.SetNonMaskableInterrupt(false);
  cpu65_.power_on();
  cpu65_.set_nmi(false);
  video_.restart_frame();
  frame_cycle_ = 0;
  keys_.release_all();
  synth_.clear();
  buzzer_ = Buzzer{};
  buzzer_out_.set_level(synth_, 0, false);
  script_length_ = 0;
  script_index_ = 0;
  started_hash_ = 0;
  last_entry_ = nullptr;
  cat_.power_on();
  cat_.set_card(media_.image());
}

void Cerberus::reset_line() {
  // The Reset button restarts CAT and both processors; the memory and the card stay as they were.
  cpu_stop_both();
  video_.restart_frame();
  frame_cycle_ = 0;
  keys_.release_all();
  buzzer_ = Buzzer{};
  script_length_ = 0;
  script_index_ = 0;
  started_hash_ = 0;
  cat_.reset_line();
  cat_.set_card(media_.image());
}

void Cerberus::read_input(const InputFrame& input) {
  std::array<std::uint8_t, 16> codes{};
  const std::size_t count = keys_.update(input, codes);
  for (std::size_t i = 0; i < count; ++i) {
    cat_.key(codes[i]);
  }
}

// The clocks before the next one in which a part does something, all but the last of the frame, in one go.
void Cerberus::pass_quiet() {
  if (buzzer_.sounding() || card_ != cat_.card()) {
    return;
  }
  const int step = cat_.fast() ? kCpuNumeratorFast : kCpuNumeratorSlow;
  int clocks = std::min({kFrameTicks - 1 - frame_cycle_, video_.quiet(), cat_.quiet()});
  if (cpu_go_) {
    clocks = std::min(clocks,
                      cpu_stall_ > 0 ? static_cast<int>(cpu_stall_) : (kCpuDenominator - 1 - cpu_accumulator_) / step);
  }
  if (clocks <= 0) {
    return;
  }
  clock_ += clocks;
  frame_cycle_ += clocks;
  video_.pass(clocks);
  cat_.pass(clocks);
  if (cpu_go_) {
    if (cpu_stall_ > 0) {
      cpu_stall_ -= static_cast<std::uint32_t>(clocks);
    } else {
      cpu_accumulator_ += clocks * step;
    }
  }
}

void Cerberus::tick() {
  ++clock_;
  ++frame_cycle_;
  video_.tick();
  if (buzzer_.tick()) {
    const auto at = static_cast<std::uint32_t>(std::clamp(frame_cycle_ - 1, 0, kFrameTicks - 1));
    buzzer_out_.set_level(synth_, at, buzzer_.level());
  }
  if (cpu_go_) {
    if (cpu_stall_ > 0) {
      --cpu_stall_;
    } else {
      cpu_accumulator_ += cat_.fast() ? kCpuNumeratorFast : kCpuNumeratorSlow;
      while (cpu_accumulator_ >= kCpuDenominator) {
        cpu_accumulator_ -= kCpuDenominator;
        cpu_cycle();
      }
    }
  }
  cat_.tick();
  if (card_ != cat_.card()) {
    cat_.set_card(card_);
  }
}

void Cerberus::cpu_cycle() {
  if (cat_.z80()) {
    z80_.ExecuteOne();
  } else {
    if (nmi_release_ > 0) {
      --nmi_release_;
      if (nmi_release_ == 0) {
        cpu65_.set_nmi(false);
      }
    }
    if (watching_) {
      const bool fetch = cpu65_.sync() && !cpu65_.rdy_pin(); // rdy_pin() high: held
      const std::uint16_t pc = cpu65_.address();
      cpu65_.decode();
      if (fetch) {
        if (cpu65_.interrupting()) {
          interrupt_pending_ = true;
        } else {
          instruction(pc, interrupt_pending_);
          interrupt_pending_ = false;
        }
      }
      cpu65_.access();
    } else {
      cpu65_.tick();
    }
  }
  ++cpu_cycles_;
}

void Cerberus::cpu_arm_run() {
  cpu_go_ = false;
  cpu_accumulator_ = 0;
  cpu_stall_ = 0;
}

void Cerberus::cpu_start() {
  // CPURST has just been released: the selected processor begins at its reset vector.
  if (cat_.z80()) {
    z80_.Reset();
  } else {
    cpu65_.power_on();
  }
  cpu_accumulator_ = 0;
  cpu_stall_ = 0;
  nmi_release_ = 0;
  interrupt_pending_ = false;
  cpu_go_ = true;
  cpu_ever_started_ = true;
}

void Cerberus::cpu_stop() {
  cpu_go_ = false;
  if (cat_.z80()) {
    z80_.Reset();
  } else {
    cpu65_.power_on();
  }
  cpu_stall_ = 0;
  nmi_release_ = 0;
  interrupt_pending_ = false;
}

void Cerberus::cpu_stop_both() {
  cpu_go_ = false;
  z80_.Reset();
  z80_.SetNonMaskableInterrupt(false);
  cpu65_.power_on();
  cpu65_.set_nmi(false);
  cpu_stall_ = 0;
  cpu_accumulator_ = 0;
  nmi_release_ = 0;
  interrupt_pending_ = false;
}

void Cerberus::nmi_pulse() {
  if (cat_.z80()) {
    z80_.SetNonMaskableInterrupt(true);
    z80_.SetNonMaskableInterrupt(false);
  } else {
    cpu65_.set_nmi(true);
    nmi_release_ = kNmi6502Cycles;
  }
}

std::uint32_t Cerberus::contention(std::uint16_t address) const {
  // FATSPACER holds a write to the dual-ported memories while the video port reads the same address there. Only
  // the 2100's three CPLDs say so; the 2080's earlier board is not modelled this way.
  if (model_ != Model::k2100 || address < Video::kCharacterMemory) {
    return 0;
  }
  if (!video_.reading(address)) {
    return 0;
  }
  return static_cast<std::uint32_t>(video_.cell_remaining());
}

// ---- the processors' buses ------------------------------------------------------------------------

std::uint8_t Cerberus::cpu_read(std::uint16_t address, bool fetch) {
  if (ram_access_ && !fetch) {
    ram_access_(address, false);
  }
  return ram_[address];
}

void Cerberus::cpu_write(std::uint16_t address, std::uint8_t value) {
  if (ram_access_) {
    ram_access_(address, true);
  }
  ram_[address] = value;
  if (const std::uint32_t extra = contention(address); extra > 0) {
    cpu_stall_ = extra;
  }
}

void Cerberus::z80_fetch(std::uint16_t pc) { instruction(pc, false); }

void Cerberus::z80_hardware_out(std::uint16_t port, std::uint8_t value) {
  if (port_write_) {
    port_write_(port, value);
  }
}

void Cerberus::instruction(std::uint16_t pc, bool interrupt) {
  if (!watching_) {
    return;
  }
  if (trace_) {
    char line[32];
    std::snprintf(line, sizeof line, "%s $%04X", cat_.z80() ? "Z80" : "65C02", pc);
    std::string regs;
    if (cat_.z80()) {
      regs = devices::z80_trace_registers(z80_);
    } else {
      char values[64];
      std::snprintf(values, sizeof values, "A:%02X X:%02X Y:%02X S:%02X P:%02X", cpu65_.A, cpu65_.X, cpu65_.Y,
                    cpu65_.S, cpu65_.P);
      regs = values;
    }
    trace_({std::string(line) + "  " + disassemble(pc).text, std::move(regs)});
  }
  if (exec_) {
    exec_(pc);
  }
  if (step_) {
    const std::uint64_t sp = cat_.z80() ? z80_.reg16(Z80::SPl, Z80::SPh) : 0x100u + cpu65_.S;
    step_({pc, sp, interrupt});
  }
}

// ---- debugger services ------------------------------------------------------------------------------

std::vector<RegisterValue> Cerberus::registers() const {
  if (cat_.z80()) {
    const auto pair = [this](std::uint16_t low, std::uint16_t high) -> std::uint64_t { return z80_.reg16(low, high); };
    return {{"A", z80_.Regs[Z80::A], 8},
            {"F", z80_.Regs[Z80::F], 8},
            {"AF", pair(Z80::F, Z80::A), 16},
            {"BC", pair(Z80::C, Z80::B), 16},
            {"DE", pair(Z80::E, Z80::D), 16},
            {"HL", pair(Z80::L, Z80::H), 16},
            {"IX", pair(Z80::Ixl, Z80::Ixh), 16},
            {"IY", pair(Z80::Iyl, Z80::Iyh), 16},
            {"SP", pair(Z80::SPl, Z80::SPh), 16},
            {"PC", pair(Z80::PCl, Z80::PCh), 16},
            {"I", z80_.Regs[Z80::I], 8},
            {"R", z80_.Regs[Z80::R], 8},
            {"Shadow AF", pair(Z80::F_s, Z80::A_s), 16},
            {"Shadow BC", pair(Z80::C_s, Z80::B_s), 16},
            {"Shadow DE", pair(Z80::E_s, Z80::D_s), 16},
            {"Shadow HL", pair(Z80::L_s, Z80::H_s), 16},
            {"IM", static_cast<std::uint64_t>(z80_.InterruptMode()), 8},
            {"IFF1", z80_.IFF1() ? 1u : 0u, 1},
            {"IFF2", z80_.IFF2() ? 1u : 0u, 1}};
  }
  return {{"A", cpu65_.A, 8}, {"X", cpu65_.X, 8}, {"Y", cpu65_.Y, 8},
          {"S", cpu65_.S, 8}, {"P", cpu65_.P, 8}, {"PC", cpu65_.PC, 16}};
}

bool Cerberus::set_register(std::string_view name, std::uint64_t value) {
  if (cat_.z80()) {
    struct Pair {
      std::string_view name;
      std::uint16_t low, high;
    };
    static constexpr Pair kPairs[] = {{"AF", Z80::F, Z80::A},     {"BC", Z80::C, Z80::B},
                                      {"DE", Z80::E, Z80::D},     {"HL", Z80::L, Z80::H},
                                      {"IX", Z80::Ixl, Z80::Ixh}, {"IY", Z80::Iyl, Z80::Iyh},
                                      {"SP", Z80::SPl, Z80::SPh}, {"PC", Z80::PCl, Z80::PCh}};
    for (const Pair& pair : kPairs) {
      if (name == pair.name) {
        z80_.set_reg16(pair.low, pair.high, static_cast<std::uint16_t>(value));
        return true;
      }
    }
    const auto byte = static_cast<std::uint8_t>(value & 0xFF);
    if (name == "A") {
      z80_.Regs[Z80::A] = byte;
      return true;
    }
    if (name == "F") {
      z80_.Regs[Z80::F] = byte;
      return true;
    }
    return false;
  }
  const auto byte = static_cast<std::uint8_t>(value & 0xFF);
  if (name == "A") {
    cpu65_.A = byte;
  } else if (name == "X") {
    cpu65_.X = byte;
  } else if (name == "Y") {
    cpu65_.Y = byte;
  } else if (name == "S") {
    cpu65_.S = byte;
  } else if (name == "P") {
    cpu65_.P = byte;
  } else if (name == "PC") {
    cpu65_.jump(static_cast<std::uint16_t>(value & 0xFFFF), ram_[value & 0xFFFF]);
  } else {
    return false;
  }
  return true;
}

Disassembly Cerberus::disassemble(std::uint64_t address) const {
  const auto peek = [this](std::uint16_t a) { return ram_[a]; };
  const auto at = static_cast<std::uint16_t>(address & 0xFFFF);
  if (cat_.z80()) {
    auto result = devices::disassemble_z80(at, peek);
    return {std::move(result.text), result.length};
  }
  auto result = devices::disassemble_m6502(at, peek, devices::M6502Variant::Wdc65C02);
  return {std::move(result.text), result.length};
}

void* Cerberus::query_service(ServiceId id) {
  switch (id) {
  case ServiceId::MemoryDomains:
    return static_cast<MemoryDomains*>(this);
  case ServiceId::OnScreenKeyboard:
    return static_cast<OnScreenKeyboard*>(&keys_);
  case ServiceId::MediaBay:
    return static_cast<MediaBay*>(&media_);
  case ServiceId::Debuggable:
    return cpu_ever_started_ ? static_cast<Debuggable*>(this) : nullptr;
  case ServiceId::Disassembler:
    return cpu_ever_started_ ? static_cast<Disassembler*>(this) : nullptr;
  case ServiceId::Tracer:
    return cpu_ever_started_ ? static_cast<Tracer*>(this) : nullptr;
  case ServiceId::ExecHooks:
    return cpu_ever_started_ ? static_cast<ExecHooks*>(this) : nullptr;
  default:
    return nullptr;
  }
}

// ---- the buses of the processors ----------------------------------------------------------------------

std::uint8_t Z80Bus::FetchMemory(std::uint16_t address) { return machine.cpu_read(address, true); }
std::uint8_t Z80Bus::ReadMemory(std::uint16_t address) { return machine.cpu_read(address, false); }
void Z80Bus::WriteMemory(std::uint16_t address, std::uint8_t value) { machine.cpu_write(address, value); }
std::uint8_t Z80Bus::ReadHardware(std::uint16_t /*port*/) { return 0xFF; }
void Z80Bus::WriteHardware(std::uint16_t port, std::uint8_t value) { machine.z80_hardware_out(port, value); }
void Z80Bus::OnExecFetch(std::uint16_t pc) { machine.z80_fetch(pc); }

std::uint8_t Cpu65Bus::read(std::uint16_t address) {
  return machine.cpu_read(address, machine.cpu65_fetching());
}
void Cpu65Bus::write(std::uint16_t address, std::uint8_t value) { machine.cpu_write(address, value); }

void Cerberus::sync_state(StateArchive& archive) {
  archive.section("cerberus", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("clock", clock_);
    archive.sync("frame_cycle", frame_cycle_);
    archive.sync("frame", counters_.frame);
    archive.sync("lag_count", counters_.lag_count);
    archive.sync("is_lag", counters_.is_lag);
    archive.sync("reset_held", reset_held_);
    archive.sync("power_held", power_held_);
    archive.sync("cpu_cycles", cpu_cycles_);
    archive.sync("cpu_go", cpu_go_);
    archive.sync("cpu_ever_started", cpu_ever_started_);
    archive.sync("cpu_accumulator", cpu_accumulator_);
    archive.sync("cpu_stall", cpu_stall_);
    archive.sync("nmi_release", nmi_release_);
    archive.sync("interrupt_pending", interrupt_pending_);
    archive.sync("script_length", script_length_);
    archive.sync("script_index", script_index_);
    archive.sync("script_next", script_next_);
    archive.sync("started_hash", started_hash_);
    for (ScriptItem& item : script_) {
      archive.sync("item_kind", item.kind);
      archive.sync("item_value", item.value);
    }
    synth_.sync_state(archive);
    buzzer_.sync_state(archive);
    buzzer_out_.sync_state(archive);
    video_.sync_state(archive);
    keys_.sync_state(archive);
    z80_.sync_state(archive);
    cpu65_.sync_state(archive);
    media_.sync_state(archive);
    cat_.sync_state(archive);
  });
  if (archive.is_reading()) {
    cat_.forget_card();
    last_entry_ = nullptr;
  }
}

// ---- starting a program put on a card --------------------------------------------------------------

void Cerberus::append_text_script(std::string_view text) {
  for (const char c : text) {
    if (script_length_ < static_cast<int>(script_.size())) {
      script_[static_cast<std::size_t>(script_length_++)] = {ScriptItem::Kind::kChar, static_cast<std::uint16_t>(c)};
    }
  }
}

void Cerberus::append_delay(int ms) {
  if (script_length_ < static_cast<int>(script_.size())) {
    script_[static_cast<std::size_t>(script_length_++)] = {ScriptItem::Kind::kDelayMs,
                                                           static_cast<std::uint16_t>(ms)};
  }
}

void Cerberus::append_wait_rest() {
  if (script_length_ < static_cast<int>(script_.size())) {
    script_[static_cast<std::size_t>(script_length_++)] = {ScriptItem::Kind::kWaitRest, 0};
  }
}

void Cerberus::plan_start() {
  // A card made from one program is started as the user of the real machine would: the BIOS's square brackets
  // are typed at it. Card images are left at the prompt.
  const auto* entry = media_.current_entry();
  if (entry == nullptr || entry->hash == started_hash_) {
    return;
  }
  const ProgramStart& start = entry->value.start;
  if (start.kind == ProgramStart::Kind::kNone || !cat_.at_rest()) {
    return;
  }
  started_hash_ = entry->hash;
  script_length_ = 0;
  script_index_ = 0;
  script_next_ = clock_;
  const std::string& name = start.name;
  switch (start.kind) {
  case ProgramStart::Kind::kMachineZ80:
  case ProgramStart::Kind::kMachine6502:
    append_text_script(start.kind == ProgramStart::Kind::kMachineZ80 ? "z80\r" : "6502\r");
    append_wait_rest();
    append_text_script("load " + name + " 0205\r");
    append_wait_rest();
    append_text_script("run\r");
    break;
  case ProgramStart::Kind::kBbc:
    // CAT loads and starts BBC BASIC; then the listing is chained.
    append_text_script("basicz80\r");
    append_wait_rest();
    append_delay(800);
    append_text_script("CHAIN \"" + name + "\"\r");
    break;
  case ProgramStart::Kind::kPrg:
    // CAT loads and starts the 6502 BASIC; LOAD takes the program into memory and RUN starts it.
    append_text_script("basic6502\r");
    append_wait_rest();
    append_delay(1200);
    append_text_script("LOAD \"" + name + "\"\r");
    append_delay(300);
    append_text_script("RUN\r");
    break;
  default:
    break;
  }
}

void Cerberus::run_script() {
  while (script_index_ < script_length_) {
    const ScriptItem& item = script_[static_cast<std::size_t>(script_index_)];
    switch (item.kind) {
    case ScriptItem::Kind::kChar:
      if (clock_ < script_next_ || !cat_.at_rest()) {
        return;
      }
      cat_.key(static_cast<std::uint8_t>(item.value));
      ++script_index_;
      script_next_ = clock_ + static_cast<std::int64_t>(kTypedGapMs) * 25175;
      return;
    case ScriptItem::Kind::kWaitRest:
      if (!cat_.at_rest()) {
        return;
      }
      ++script_index_;
      break;
    case ScriptItem::Kind::kDelayMs:
      ++script_index_;
      script_next_ = clock_ + static_cast<std::int64_t>(item.value) * 25175;
      return;
    }
  }
}


} // namespace vitrine::cerberus

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// ---- the factory ------------------------------------------------------------------------------------

class CerberusFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"cerberus",
                                "",
                                "CERBERUS",
                                "CERBERUS",
                                "Vitrine contributors",
                                "The Byte Attic's open-hardware 8-bit computers: a Z80 and a 65C02 in one 64K machine, "
                                "of which CAT, the BIOS on an ATmega328P, runs one at a time, with a 640x480 text and "
                                "graphics display, colour graphic characters and a buzzer.",
                                "The Byte Attic",
                                2021};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80 and WDC W65C02S, 4 or 8 MHz, one at a time",
         "FAT-SCUNK and FAT-CAVIA CPLDs: 640x480 VGA, 40x30 characters of 8x8 dots, 8 colours", "Buzzer (Timer2 tone)",
         "64 KB", "SD card"},
        {"2080", "", "The earlier board: one character and video RAM, 640x480 VGA, 40x30 characters, 8 colours", "", "",
         "SD card, no expansion slot"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The CERBERUS 2100 has an expansion slot with its xmail addresses and interrupts; the 2080 "
                      "is the earlier board without them.",
                      "2100", {{"2100", "CERBERUS 2100"}, {"2080", "CERBERUS 2080"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {cerberus::kChardefs,
         "Character definitions for CAT's screen (chardefs.bin)",
         true,
         {{"5e0080b2c721277d654be1028f9f82e7fa10fd1d", 2048, "chardefs.bin"}}},
        {cerberus::kBanner,
         "CAT's start-up picture (cerbicon.img)",
         true,
         {{"7bcc1457af3fd1aa53cc37d076bf5c1ae8a13c39", 874, "cerbicon.img"}}},
        {cerberus::kBasicZ80,
         "BBC BASIC for the Z80 (basicz80.bin): CAT's basicz80 and CHAIN of a .bbc program",
         false,
         {{"0e440877b1e87e8b4312ea5e96b0818f1b61a98c", 16891, "basicz80.bin"}}},
        {cerberus::kBasic65,
         "The 6502 BASIC (basic65.bin): CAT's basic6502 and the .prg programs",
         false,
         {{"edf10c4bf6d0ca72783cb91d0cbf21e437db629b", 11670, "basic65.bin"}}},
        {cerberus::kCapitan,
         "The character set the 6502 BASIC loads (capitan.fnt)",
         false,
         {{"51554f99f8a712b7c17099a1b4074e3d328927c6", 2048, "capitan.fnt"}}},
        {cerberus::kHelp,
         "The BIOS command list that help prints (help.txt)",
         false,
         {{"e01254a26d007dc3f7e571c61a054f4a8f33f774", 586, "help.txt"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return cerberus::Keys::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<cerberus::Cerberus>(params);
  }
};

} // namespace

const emu::CoreFactory& cerberus_factory() {
  static const CerberusFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores

