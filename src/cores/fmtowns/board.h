// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru src/towns/towns.cpp, townsio.cpp, memory/physmem.cpp and memory/memaccess.cpp (the maps)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/fmtowns/cd_drive.h"
#include "cores/fmtowns/disks.h"
#include "cores/fmtowns/firmware.h"
#include "cores/fmtowns/gamepads.h"
#include "cores/fmtowns/keyboard.h"
#include "cores/fmtowns/model.h"
#include "cores/fmtowns/scsi.h"
#include "cores/fmtowns/video.h"
#include "devices/io/i8251/i8251.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/i8259/i8259.h"
#include "devices/io/msm58321/msm58321.h"
#include "devices/io/upd71071/upd71071.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/rf5c68/rf5c68.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ym2612/ym2612.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace vitrine::cores::fmtowns {

// What the board asks of the processor.
class ProcessorHost {
public:
  virtual ~ProcessorHost() = default;
  virtual void set_interrupt(bool level) = 0;
  // The memory behind read_page() and write_page() has moved, or its wait states have changed.
  virtual void refresh_pages() = 0;
  // Someone else has the bus for this long.
  virtual void stall(std::int64_t ticks) = 0;
};

// Everything on the FM Towns' board but the processor: the memory and I/O maps, and the devices with their interrupts and
// DMA. The processor calls advance_to() when the next event is due and before each I/O access, and uses memory as it likes
// in between. Addresses are the 80386DX's; the 80386SX models' 24-bit map is translated to it.
class Board {
public:
  struct Options {
    Model model;
    std::size_t ram_bytes = 0;
    bool compatible = false; // start with the first generation's wait states
    Gamepads::Kind port1 = Gamepads::Kind::Pad;
    Gamepads::Kind port2 = Gamepads::Kind::Pad;
    std::string clock_start;
  };

  Board(const Options& options, RomSet roms, emu::ControllerDefinition& controller);

  void attach(ProcessorHost& processor) { processor_ = &processor; }
  void power_on();
  // The reset button and the reset port.
  void reset();

  // ---- time ----
  [[nodiscard]] std::int64_t now() const { return now_; }
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  void advance_to(std::int64_t time) {
    if (time > now_) {
      now_ = time;
    }
    if (now_ >= next_event_) {
      run_events();
    }
  }
  void begin_frame(const emu::InputFrame& input);
  [[nodiscard]] bool frame_over() const { return frame_over_; }
  // Ends the sound's frame.
  emu::AudioView end_frame();
  bool take_polled();
  bool take_processor_reset();
  void shut_down();

  // ---- memory, by physical address ----
  [[nodiscard]] const std::uint8_t* read_page(std::uint32_t address);
  [[nodiscard]] std::uint8_t* write_page(std::uint32_t address);
  [[nodiscard]] int wait_states(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t read8(std::uint32_t address) { return read_physical(canonical(address)); }
  void write8(std::uint32_t address, std::uint8_t value) { write_physical(canonical(address), value); }
  // What the processor would read, without the effects of reading it.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value);

  [[nodiscard]] std::uint8_t in8(int port);
  [[nodiscard]] std::uint16_t in16(int port);
  void out8(int port, std::uint8_t value);
  void out16(int port, std::uint16_t value);

  // Both pulses of the processor's acknowledge.
  [[nodiscard]] std::uint8_t acknowledge_interrupt();

  // ---- for the core ----
  [[nodiscard]] const Model& model() const { return options_.model; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> cmos() { return cmos_; }
  [[nodiscard]] RomSet& roms() { return roms_; }
  [[nodiscard]] Video& video() { return video_; }
  [[nodiscard]] const Video& video() const { return video_; }
  [[nodiscard]] Disks& disks() { return disks_; }
  [[nodiscard]] Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] std::span<std::uint8_t> wave_memory() { return pcm_.memory(); }

  // Every port access, for a developer's log.
  std::function<void(int port, int value, bool write)> port_log;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kCmosBytes = 0x2000;

  // An 80386SX's address on the 80386DX's map. DMA addresses may be either.
  [[nodiscard]] std::uint32_t canonical(std::uint32_t address) const {
    return address < 0x600000 || !small_map_ || address >= 0x1000000 ? address : canonical_high(address);
  }
  [[nodiscard]] std::uint32_t canonical_high(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t read_physical(std::uint32_t address);
  void write_physical(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_window(std::uint32_t address);
  void write_window(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] const std::uint8_t* rom_at(std::uint32_t address) const;
  [[nodiscard]] const std::uint8_t* low_memory(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t read_compatible_port(int reg);
  void write_compatible_port(int reg, std::uint8_t value);
  [[nodiscard]] const std::uint8_t* kanji_pattern() const;
  void remap();

  [[nodiscard]] std::uint8_t read_port(int port);
  void write_port(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_sound_port(int port);
  void write_sound_port(int port, std::uint8_t value);
  void write_volume(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_volume(int port) const;
  [[nodiscard]] std::uint8_t read_serial_rom() const;
  void write_serial_rom(std::uint8_t value);

  void run_events();
  void schedule();
  void catch_up_timer();
  void catch_up_sound();
  void update_gains();
  void update_beeper();
  void update_requests();
  void update_interrupt();
  void run_dma();
  void dma_byte(const devices::Upd71071::Transfer& transfer, int offset, std::uint8_t value) {
    write8(transfer.address + static_cast<std::uint32_t>(offset), value);
  }

  Options options_;
  RomSet roms_;
  bool small_map_;
  ProcessorHost* processor_ = nullptr;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kCmosBytes> cmos_{};
  std::array<std::uint8_t, 32> serial_rom_{};

  Keyboard keyboard_;
  Gamepads gamepads_;
  Video video_;
  CdDrive cd_;
  Disks disks_;
  Scsi scsi_;
  devices::I8259 master_{true};
  devices::I8259 slave_{false};
  devices::I8253 timer_;
  devices::I8253 timer2_;
  std::array<devices::Upd71071, 2> dma_;
  devices::Msm58321 clock_;
  devices::I8251 serial_;
  devices::Ym2612 fm_{devices::Ym2612::Part::kYm3438};
  devices::Rf5c68 pcm_;
  devices::OneBitBeeper beeper_{"towns"};
  devices::StereoSynth synth_{8192};

  std::int64_t now_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t frame_start_ = 0;
  std::int64_t sound_start_ = 0; // in the sound clock
  std::int64_t timer_clock_ = 0; // how far the timers have been run
  std::int64_t timer_event_ = 0;
  std::int64_t sound_event_ = 0;
  std::uint32_t field_ = 0;
  bool frame_over_ = false;
  bool polled_ = false;
  bool processor_reset_ = false;
  bool interrupt_level_ = false;

  // The maps.
  bool planes_mapped_ = true;     // the FM-R's video memory at C0000h, not RAM: port 404h
  bool boot_rom_mapped_ = true;   // at F8000h: port 480h
  std::uint8_t nmi_mask_ = 0; // port 28h; nothing here raises an NMI
  bool dictionary_mapped_ = false; // at D0000h
  bool ank_font_mapped_ = false;  // at CA000h: FF99h
  bool text_written_ = false;     // port 5C8h
  std::uint8_t dictionary_bank_ = 0;
  std::uint8_t kanji_high_ = 0;
  std::uint8_t kanji_low_ = 0;
  std::uint8_t kanji_row_ = 0;
  std::uint8_t ram_wait_ = 0;
  std::uint8_t video_wait_ = 0;
  bool video_writes_direct_ = false;

  std::uint8_t reset_reason_ = 0;
  std::uint8_t serial_rom_control_ = 0;
  std::uint8_t serial_rom_bit_ = 0;
  std::uint8_t timer_control_ = 0; // port 60h's masks and sound switch
  bool timer0_out_ = false;        // TM0OUT and TM1OUT, latched
  bool timer1_out_ = false;
  bool buzzer_ = false;            // FF98h
  std::uint8_t clock_control_ = 0;
  std::uint8_t clock_data_ = 0;
  bool vertical_interrupt_ = false;
  std::uint8_t serial_enable_ = 0;
  std::uint8_t card_bank_ = 0;
  std::uint8_t card_attribute_ = 0;

  std::uint8_t mute_ = 3;       // port 4D5h
  std::uint8_t audio_ = 0;      // port 4ECh
  std::uint8_t pcm_mask_ = 0;   // port 4EAh
  std::uint8_t pcm_flags_ = 0;  // port 4EBh
  struct Volume {
    std::uint8_t selected = 0;
    std::array<std::uint8_t, 4> level{};
    std::array<std::uint8_t, 4> control{};
  };
  std::array<Volume, 2> volume_{};
  int cd_left_ = 0; // gains, worked out from the volumes
  int cd_right_ = 0;
};

} // namespace vitrine::cores::fmtowns
