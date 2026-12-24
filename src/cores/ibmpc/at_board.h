// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/at_keys.h"
#include "cores/ibmpc/cga.h"
#include "cores/ibmpc/disks.h"
#include "cores/ibmpc/firmware.h"
#include "cores/ibmpc/game_port.h"
#include "cores/ibmpc/mda.h"
#include "cores/ibmpc/parallel_port.h"
#include "cores/ibmpc/serial_port.h"
#include "cores/ibmpc/sound_cards.h"
#include "cores/ibmpc/time.h"
#include "devices/cpu/x87/x87.h"
#include "devices/io/i8042/i8042.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/ps2_mouse/ps2_mouse.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/hard_disk/at_fixed_disk/at_fixed_disk.h"
#include "devices/storage/optical/atapi_drive/atapi_drive.h"
#include "devices/video/ega_vga/ega_vga.h"
#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {

enum class AtVideo : std::uint8_t { kCga, kCgaComposite, kMda, kHercules, kEga, kVga, kEt4000 };

struct AtConfig {
  Model model = Model::kAt5170;
  std::int64_t processor_ticks = 4200;
  int memory_waits = 1; // of the board's memory
  std::uint32_t base_bytes = 0x80000;
  std::uint32_t extended_bytes = 0;
  AtVideo video = AtVideo::kEga;
  std::array<Disks::DriveType, Disks::kFloppyDrives> drives{};
  int hard_disks = 1;
  bool ide = false; // or IBM's own adapter
  bool cdrom = false;
  SoundCards::Config sound;
  bool coprocessor = false;
  bool award = false;     // the 486 with Award's BIOS instead of AMI's
  bool mouse = false;     // on the serial port
  bool ps2_mouse = false; // on the keyboard controller's second port
  int joysticks = 0;
  int clock_year = 1987;
};

// The system board and the cards of the PC AT and of those that follow it: 24 bits of address with a gate on the
// twenty-first, two interrupt and two DMA controllers, the keyboard controller, the clock that also keeps the
// settings, and slots of 16 bits.
//
// Time is the master clock's (time.h). The processor's side runs instructions up to next_event(), calls run_events(),
// and gives the time with every access.
class AtBoard final : public emu::SaveRam {
public:
  static constexpr std::uint32_t kAddressSpace = 1U << 24;
  static constexpr int kPageBits = 12;

  AtBoard(const AtConfig& config, RomSet roms, emu::ControllerDefinition& controller);

  // `cold` is a power cycle. The processor alone is reset by the keyboard controller: see take_processor_reset().
  void reset(std::int64_t time, bool cold);
  void set_display(Mda::Phosphor phosphor, bool text_color);
  void update_input(const emu::InputFrame& input);

  // ---- time ----
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void run_events(std::int64_t time);

  // ---- the processor's lines ----
  [[nodiscard]] bool interrupt() const { return pic_.interrupt(); }
  std::uint8_t acknowledge_interrupt();
  bool take_processor_reset();
  bool take_map_change(); // the A20 gate has moved
  // Clocks of the processor that refresh and DMA have taken since this was last called.
  int take_stall();
  [[nodiscard]] devices::X87* coprocessor() { return x87_ ? &*x87_ : nullptr; }
  void coprocessor_error();

  // ---- memory: a page's bytes where they can be had directly, or else nothing ----
  [[nodiscard]] const std::uint8_t* read_page(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t* write_page(std::uint32_t address);
  [[nodiscard]] int memory_waits() const { return config_.memory_waits; }
  std::uint8_t read_memory(std::uint32_t address, std::int64_t time);
  void write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value) { write_memory(address, value, now_); }
  // What the slots add to an access, in the processor's clocks.
  [[nodiscard]] int slot_waits(bool wide) const { return wide ? wide_waits_ : narrow_waits_; }
  // The same of a cycle of the display's memory that starts now.
  [[nodiscard]] int video_waits(std::int64_t time) const;
  [[nodiscard]] bool wide_video() const { return config_.video == AtVideo::kEt4000; }

  std::uint8_t read_port(std::uint16_t port, std::int64_t time);
  void write_port(std::uint16_t port, std::uint8_t value, std::int64_t time);
  // The ports that take 16 bits at once.
  [[nodiscard]] bool wide_port(std::uint16_t port) const {
    return (port == 0x1F0 && config_.hard_disks > 0) || (port == 0x170 && disc_drive_);
  }
  std::uint16_t read_wide_port(std::uint16_t port, std::int64_t time);
  void write_wide_port(std::uint16_t port, std::uint16_t value, std::int64_t time);

  // ---- DMA ----
  std::uint8_t dma_memory_read(int channel, std::uint16_t address);
  void dma_memory_write(int channel, std::uint16_t address, std::uint8_t value);
  std::uint8_t dma_device_read(int channel);
  void dma_device_write(int channel, std::uint8_t value);
  // The second controller's, whose bus is 16 bits wide.
  [[nodiscard]] std::uint32_t wide_dma_address(int channel, std::uint16_t address) const;
  std::uint16_t wide_dma_read(int channel);
  void wide_dma_write(int channel, std::uint16_t value);
  void wide_dma_end(int channel);
  [[nodiscard]] bool is_ultrasound_channel(int channel);
  void dma_device_verify(int channel) { static_cast<void>(dma_device_read(channel)); }
  void dma_end(int channel);

  // ---- the frame ----
  void begin_frame();
  void end_frame(std::int64_t time);
  [[nodiscard]] bool polled() const { return polled_; }
  [[nodiscard]] std::uint32_t fields() const;
  [[nodiscard]] emu::VideoView video() const;
  [[nodiscard]] Rational refresh_rate() const;
  [[nodiscard]] std::span<const std::int16_t> samples() const { return samples_; }

  [[nodiscard]] std::string save_ram_name() const override { return "PC-CMOS"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override;
  void load_save_ram(std::span<const std::uint8_t> data) override;

  [[nodiscard]] AtKeys& keys() { return keys_; }
  [[nodiscard]] Disks& disks() { return disks_; }
  [[nodiscard]] ParallelPort& printer() { return parallel_; }
  [[nodiscard]] SoundCards& sound_cards() { return cards_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_memory();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kHighCmos = 64; // what the clones' clock has beyond the MC146818's

  [[nodiscard]] std::uint32_t gated(std::uint32_t address) const;
  [[nodiscard]] std::size_t ram_place(std::uint32_t address) const;
  [[nodiscard]] bool is_rom(std::uint32_t address) const;
  [[nodiscard]] bool monochrome() const {
    return config_.video == AtVideo::kMda || config_.video == AtVideo::kHercules;
  }
  [[nodiscard]] int known_type(devices::DiskShape shape) const;
  void write_configuration();
  void put_cmos(std::size_t index, int value);
  void attach_fixed_disks();
  void run_timer();
  [[nodiscard]] int quiet_timer_clocks() const;
  void run_video();
  void run_slow_chips();
  void run_disks();
  void run_fixed_disk();
  void run_dma();
  void run_disc_drive();
  void mix_disc(std::int64_t time);
  void run_sound_cards();
  void update_requests();
  void update_speaker();
  void schedule();
  [[nodiscard]] bool decoded(int port) const;
  [[nodiscard]] bool has_system_port() const {
    return config_.model == Model::kAt386 || config_.model == Model::kAt486;
  }
  void update_a20();
  [[nodiscard]] std::uint8_t read_board_port(int port);
  void write_board_port(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_video_port(int port);
  void write_video_port(int port, std::uint8_t value);

  AtConfig config_;
  std::vector<std::uint8_t> ram_; // the first megabyte's, then the extended memory
  std::vector<std::uint8_t> rom_; // C0000h to FFFFFh
  std::array<bool, 64> rom_pages_{};
  int narrow_waits_ = 0, wide_waits_ = 0;

  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t timer_time_ = 0;  // of its next clock
  std::int64_t timer_event_ = 0; // of the next one that can change an output
  std::int64_t video_event_ = 0;
  std::int64_t slow_time_ = 0; // the clock's and the keyboard controller's, which count microseconds
  int stall_ = 0;

  AtKeys keys_;
  GamePort game_port_;
  Disks disks_;
  devices::AtFixedDisk fixed_disk_;
  std::optional<devices::AtapiDrive> disc_drive_;
  std::optional<Cga> color_;
  std::optional<Mda> monochrome_;
  std::optional<devices::EgaVga> graphics_;
  devices::I8042 controller_;
  struct Pointer {
    devices::Ps2Mouse mouse;
    std::size_t left = 0;
    std::size_t right = 0;
    std::size_t axis_x = 0;
    std::size_t axis_y = 0;
  };
  std::optional<Pointer> pointer_;
  devices::Mc146818 clock_;
  std::array<std::uint8_t, kHighCmos> high_cmos_{};
  devices::I8237A<> dma_;
  devices::I8237A<std::uint16_t> wide_dma_;
  devices::I8253 timer_{devices::I8253::Part::k8254};
  devices::I8259 pic_;
  devices::I8259 slave_pic_{false};
  SerialPort serial_{devices::Ins8250::Model::k16450};
  ParallelPort parallel_{0xE0};
  std::optional<devices::X87> x87_;

  std::array<std::uint8_t, 16> pages_{}; // of the DMA channels, and a port that shows the self-test's progress
  std::uint8_t port_b_ = 0;
  std::uint8_t cmos_address_ = 0;
  bool refresh_ = false; // changes with every refresh
  bool a20_ = true;
  std::uint8_t system_port_ = 0;
  std::uint8_t chip_set_index_ = 0;
  std::uint8_t chip_set_a20_ = 0;
  bool reset_requested_ = false;
  bool map_changed_ = false;
  bool coprocessor_failed_ = false;
  bool polled_ = false;

  std::int64_t timer_ticks_ = 0; // since the frame began, for the sound
  std::int64_t sound_start_ = 0;
  bool speaker_ = false;
  devices::StereoSynth synth_{8192};
  SoundCards cards_;
  // The disc's own sound: the next of the pairs that the drive has read, and what the synth has been given.
  std::uint32_t disc_frame_ = 0;
  int disc_sample_ = 0;
  int disc_left_ = 0, disc_right_ = 0;
  std::span<const std::int16_t> samples_;
};

} // namespace vitrine::cores::ibmpc
