// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/shared/serial_file.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/core.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::cpm {

inline constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

// What the CPU asks of a machine. Machine has fetch, read, write, in, out, acknowledge, peek_bus.
template <class Machine>
struct CpmLink {
  Machine* m;
  std::uint8_t FetchMemory(std::uint16_t address) { return m->fetch(address); }
  std::uint8_t ReadMemory(std::uint16_t address) {
    m->note_ram_access(address, false);
    return m->read(address);
  }
  void WriteMemory(std::uint16_t address, std::uint8_t value) {
    m->note_ram_access(address, true);
    m->write(address, value);
  }
  std::uint8_t ReadHardware(std::uint16_t port) { return m->in(port); }
  void WriteHardware(std::uint16_t port, std::uint8_t value) {
    m->note_port_write(port, value);
    m->out(port, value);
  }
  std::uint8_t FetchDB() { return m->fetch_vector(); }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() { m->nmi_taken(); }
  void IRQACKCallback() { m->interrupt_vector_ = m->acknowledge(); }
};

// What the CP/M machines (Osborne, Kaypro, QX-10) have in common: a Z80, two floppy drives in the media bay, a power
// switch, and the tools' views of them. The machine is Derived, reached without virtual calls from the CPU; what is
// called once a frame or less is virtual.
//
// Derived gives:
//   fetch, read, write, in, out, acknowledge, peek_bus: the bus (see CpmLink)
//   sync(): everything beside the CPU up to now(); it sets next_sync_, and frame_done_ when a picture is finished
//   catch_up_disks(): the floppy controller up to now()
//   and, where it differs, bus_taken, nmi_taken and fetch_vector
template <class Derived>
class CpmMachine : public emu::Core,
                   protected emu::MemoryDomains,
                   protected emu::MediaBay,
                   protected emu::OnScreenKeyboard,
                   protected emu::DriveLight,
                   protected emu::DriveActivity,
                   protected emu::DiskInfo,
                   protected emu::Debuggable,
                   protected emu::Disassembler,
                   protected emu::Tracer,
                   protected emu::ExecHooks,
                   protected emu::Printer {
  friend struct CpmLink<Derived>;

public:
  using Cpu = devices::Z80<CpmLink<Derived>>;

  [[nodiscard]] const emu::ControllerDefinition& controller() const final { return controller_def_; }

  emu::FrameResult run_frame(const emu::InputFrame& input, emu::RunFlags flags) final {
    const bool power = input.pressed(btn_power_);
    const bool reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    }
    if (reset != reset_held_) {
      reset_button(reset);
    }
    power_held_ = power;
    reset_held_ = reset;
    read_controls(input);
    polled_ = false;
    frame_done_ = false;
    printed_.clear();
    while (true) {
      if (cpu_.halted != halted_seen_) {
        halted_seen_ = cpu_.halted;
        next_sync_ = now();
      }
      if (now() >= next_sync_) {
        self().sync();
        if (frame_done_) {
          break;
        }
      }
      if (self().bus_taken()) {
        ++cpu_.TotalExecutedCycles; // another device has the bus: the CPU waits
      } else {
        cpu_.ExecuteOne();
      }
    }
    self().catch_up_disks();
    const auto cycles = cpu_.TotalExecutedCycles;
    before_audio(static_cast<std::uint32_t>(cycles));
    cpu_.TotalExecutedCycles = 0;
    frame_base_ += cycles;
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(cycles));
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  [[nodiscard]] emu::AudioView audio() const final { return {audio_}; }
  [[nodiscard]] emu::FrameCounters counters() const final { return counters_; }
  void reset_counters() final { counters_ = {}; }

  // What a machine may do its own way, by hiding these.
  [[nodiscard]] bool bus_taken() const { return false; } // another device holds the bus
  void nmi_taken() {}                                    // the CPU's dummy fetch as it takes an NMI
  [[nodiscard]] std::uint8_t fetch_vector() { return interrupt_vector_; } // the bus as an interrupt is acknowledged

protected:
  CpmMachine(std::string controller_name, double cpu_hz, const devices::FloppyDriveProfile& drive)
      : cpu_(CpmLink<Derived>{static_cast<Derived*>(this)}),
        drives_{devices::FloppyDrive(drive), devices::FloppyDrive(drive)}, controller_def_(std::move(controller_name)) {
    synth_.set_rates(cpu_hz, emu::kAudioSampleRate);
    printed_.reserve(kPrintedInFrame);
  }

  [[nodiscard]] Derived& self() { return static_cast<Derived&>(*this); }
  [[nodiscard]] const Derived& self() const { return static_cast<const Derived&>(*this); }

  // ---- the machine's own ----
  virtual void power_on() = 0;
  virtual void reset_button(bool down) = 0;
  virtual void read_controls(const emu::InputFrame& input) = 0;
  virtual void before_audio(std::uint32_t /*cycles*/) {}
  [[nodiscard]] virtual devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                                      const std::string& name) const = 0;
  [[nodiscard]] virtual std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                            const std::string& name) const = 0;
  // Another disk is in a drive, or none.
  virtual void disk_changed(std::size_t /*drive*/) {}
  // The machine's own registers for the debugger, after the CPU's.
  virtual void more_registers(std::vector<emu::RegisterValue>& /*out*/) const {}
  // The machine's memories, main memory first; the system bus is added.
  virtual void list_domains(std::vector<emu::MemoryDomain*>& out) = 0;

  // ---- setting up ----
  void add_power_buttons() {
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
  }
  void add_floppy_slots(int count, std::vector<std::string> extensions) {
    extensions = devices::with_flux_extensions(std::move(extensions));
    floppy_count_ = std::clamp(count, 1, 2);
    media_slots_.push_back({"disk1", "Drive A", extensions});
    if (floppy_count_ == 2) {
      media_slots_.push_back({"disk2", "Drive B", extensions});
    }
  }

  // A computer on the serial port that sends a text file, after the machine's other slots. The machine calls
  // serial_file_.next() from its serial clock, and serial_plugged() tells it of the cable.
  void add_serial_slot() {
    serial_slot_ = media_slots_.size();
    media_slots_.push_back(SerialFile::slot());
  }
  virtual void serial_plugged() {}

  // A printer that takes everything at once: what it prints is the host's.
  void print(std::uint8_t character) {
    if (printed_.size() < kPrintedInFrame) {
      printed_.push_back(character);
    }
  }

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }
  [[nodiscard]] std::uint32_t audio_time() const {
    return static_cast<std::uint32_t>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0));
  }
  void note_ram_access(std::uint16_t address, bool write) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(address, write);
    }
  }
  void note_port_write(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, value);
    }
  }

  // The state every machine has: the counters, the CPU, the timing. The disks go last (sync_disks).
  void sync_common(emu::StateArchive& ar) {
    ar.section("counters", 1, [&] {
      ar.sync("frame", counters_.frame);
      ar.sync("lag_count", counters_.lag_count);
      ar.sync("is_lag", counters_.is_lag);
    });
    ar.section("timing", 1, [&] {
      ar.sync("frame_base", frame_base_);
      ar.sync("next_sync", next_sync_);
      ar.sync("halted_seen", halted_seen_);
      ar.sync("power_held", power_held_);
      ar.sync("reset_held", reset_held_);
      ar.sync("polled", polled_);
      ar.sync("interrupt_vector", interrupt_vector_);
    });
    cpu_.sync_state(ar);
    synth_.sync_state(ar);
  }
  void sync_disks(emu::StateArchive& ar) {
    ar.section("disks", 1, [&] {
      for (std::size_t d = 0; d < 2; ++d) {
        drives_[d].sync_state(ar);
        disks_[d].sync_state(ar, "disk" + std::to_string(d + 1));
        if (ar.is_reading()) {
          load_drive(d);
        }
        for (auto& entry : disks_[d].entries()) {
          entry.value->sync_writes(ar);
        }
      }
    });
  }

  [[nodiscard]] void* query_service(emu::ServiceId id) override {
    using emu::ServiceId;
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<emu::MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<emu::MediaBay*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<emu::OnScreenKeyboard*>(this);
    case ServiceId::DriveLight: return static_cast<emu::DriveLight*>(this);
    case ServiceId::DriveActivity: return static_cast<emu::DriveActivity*>(this);
    case ServiceId::DiskInfo: return static_cast<emu::DiskInfo*>(this);
    case ServiceId::Debuggable: return static_cast<emu::Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<emu::Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<emu::Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<emu::ExecHooks*>(this);
    case ServiceId::Printer: return has_printer_ ? static_cast<emu::Printer*>(this) : nullptr;
    default: return nullptr;
    }
  }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- MediaBay: the floppies ----
  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override { return media_slots_; }
  [[nodiscard]] bool floppy_slot(std::size_t slot) const { return slot < static_cast<std::size_t>(floppy_count_); }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == serial_slot_) {
      const auto index = serial_file_.add(image, std::move(name));
      serial_plugged();
      return index;
    }
    if (!floppy_slot(slot)) {
      throw std::out_of_range("no such slot on this machine");
    }
    std::shared_ptr<devices::FluxDisk> disk;
    try {
      disk = std::make_shared<devices::FluxDisk>(load_floppy(image, name));
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = disks_[slot].add(std::move(name), hash, std::move(disk));
    if (!disks_[slot].current()) {
      select(slot, index);
    }
    return index;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override {
    if (!floppy_slot(slot)) {
      return std::nullopt;
    }
    return devices::merge_flux_streams(files);
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == serial_slot_) {
      serial_file_.select(index);
      serial_plugged();
      return;
    }
    if (!floppy_slot(slot)) {
      return;
    }
    self().catch_up_disks();
    disks_[slot].set_current(index);
    load_drive(slot);
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == serial_slot_) {
      serial_file_.remove(index);
      serial_plugged();
      return;
    }
    if (!floppy_slot(slot)) {
      return;
    }
    if (disks_[slot].current() == index) {
      select(slot, std::nullopt);
    }
    disks_[slot].remove(index);
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == serial_slot_) {
      return serial_file_.names();
    }
    return floppy_slot(slot) ? disks_[slot].names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == serial_slot_) {
      return serial_file_.current();
    }
    return floppy_slot(slot) ? disks_[slot].current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* entry = floppy_slot(slot) ? disks_[slot].current_entry() : nullptr;
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    auto* entry = floppy_slot(slot) ? disks_[slot].current_entry() : nullptr;
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (!floppy_slot(slot) || index >= disks_[slot].size()) {
      return std::nullopt;
    }
    const auto& entry = disks_[slot].entries()[index];
    if (!entry.value->has_writes()) {
      return std::nullopt;
    }
    if (auto captured = devices::written_capture(*entry.value, entry.name)) {
      return captured;
    }
    return write_floppy(*entry.value, entry.name);
  }
  void load_drive(std::size_t d) {
    const auto* entry = disks_[d].current_entry();
    drives_[d].disk = entry != nullptr ? entry->value : nullptr;
    disk_changed(d);
  }

  // ---- DriveLight, DriveActivity and DiskInfo ----
  [[nodiscard]] bool light_on() const override { return drives_[0].motor_on || drives_[1].motor_on; }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  [[nodiscard]] std::vector<emu::DriveActivity::Drive> drives() const override {
    std::vector<emu::DriveActivity::Drive> out;
    for (std::size_t d = 0; d < static_cast<std::size_t>(floppy_count_); ++d) {
      emu::DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drives_[d].motor_on;
      a.disk = drives_[d].disk != nullptr;
      a.steps = drives_[d].steps_taken;
      a.step_ms = std::max(drives_[d].track_to_track_ms(), 1);
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return floppy_count_; }
  [[nodiscard]] emu::DiskInfo::Live disk_live(int drive) const override {
    const auto& d = drives_[static_cast<std::size_t>(drive & 1)];
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return drive == 0 ? "disk1" : "disk2"; }
  [[nodiscard]] std::optional<emu::DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = drives_[d].disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      const auto* entry = disks_[d].current_entry();
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), entry != nullptr ? entry->name : "");
    }
    return report_[d];
  }

  // ---- Debuggable ----
  [[nodiscard]] std::vector<emu::RegisterValue> registers() const override {
    using C = Cpu;
    const auto& c = cpu_;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    std::vector<emu::RegisterValue> out = {{"A", c.Regs[C::A], 8},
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
    more_registers(out);
    return out;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    using C = Cpu;
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu_.set_reg16(pair.lo, pair.hi, static_cast<std::uint16_t>(value));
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
        cpu_.Regs[single.reg] = static_cast<std::uint16_t>(value & 0xFF);
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  // ---- Disassembler, Tracer and ExecHooks ----
  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peeker());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const emu::TraceLine&)> sink) override {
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
        trace_sink_({devices::z80_trace_disassembly(pc, peeker()), devices::z80_trace_registers(cpu_)});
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
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peeker() const {
    return [this](std::uint16_t address) { return self().peek_bus(address); };
  }

  // ---- MemoryDomains ----
  class SystemBusDomain final : public emu::MemoryDomain {
  public:
    explicit SystemBusDomain(CpmMachine& machine) : m_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_.self().peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      m_.self().poke_bus(static_cast<std::uint16_t>(address), value);
    }

  private:
    CpmMachine& m_;
  };
  [[nodiscard]] std::span<emu::MemoryDomain* const> domains() override {
    if (domain_list_.empty()) {
      list_domains(domain_list_);
      domain_list_.push_back(&bus_domain_);
    }
    return domain_list_;
  }
  [[nodiscard]] emu::MemoryDomain* main_memory() override { return domains()[0]; }

  Cpu cpu_;
  devices::StereoSynth synth_;
  std::array<devices::FloppyDrive, 2> drives_;
  std::array<emu::MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::vector<emu::MediaSlot> media_slots_;
  int floppy_count_ = 2;
  std::optional<std::size_t> serial_slot_; // none: the machine has no such slot
  SerialFile serial_file_;
  bool has_printer_ = false;

  std::int64_t frame_base_ = 0;
  std::int64_t next_sync_ = 0;
  bool frame_done_ = false;
  bool halted_seen_ = false;
  bool polled_ = false; // the program looked at the keyboard in this frame
  std::uint8_t interrupt_vector_ = 0xFF;

  emu::ControllerDefinition controller_def_;

private:
  static constexpr std::size_t kPrintedInFrame = 8192;

  emu::FrameCounters counters_;
  std::vector<std::uint8_t> printed_;
  std::span<const std::int16_t> audio_;
  std::size_t btn_reset_ = 0;
  std::size_t btn_power_ = 0;
  bool power_held_ = false;
  bool reset_held_ = false;

  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<emu::DiskInfo::Report>, 2> report_{};

  std::function<void(const emu::TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  SystemBusDomain bus_domain_{*this};
  std::vector<emu::MemoryDomain*> domain_list_;
};

} // namespace vitrine::cores::cpm
