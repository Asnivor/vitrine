// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "cores/n64/cartridge.h"
#include "cores/n64/video.h"
#include "cores/n64/vru.h"
#include "devices/cpu/rsp/rsp_recompiler.h"
#include "devices/cpu/vr4300/vr4300.h"
#include "devices/soc/game_boy/cartridge.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/n64_rdp/drawing.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::n64 {

// Nintendo 64 motherboard. One tick is one VR4300 clock. Devices shorten
// the current CPU run when they acquire an earlier deadline. Physical bus
// addresses and byte lanes follow the N64brew memory map and SysAD notes.
class Machine {
public:
  enum class Pak { None, Memory, Rumble, Transfer, Bio };
  void set_mouse(unsigned port, bool left, bool right, int x, int y);
  void set_heart_rate(unsigned bpm);
  void select_word(unsigned number) { vru_.select(number, cpu_.clocks()); }
  devices::GameBoyCartridge& game_boy(unsigned port) { return game_boy_[port]; }
  void change_game_boy(unsigned port, std::span<const std::uint8_t> image);
  static std::array<std::uint8_t, 32768> blank_pak(unsigned port);
  void set_pak(unsigned port, Pak type);
  std::span<std::uint8_t> pak_memory(unsigned port) { return pak_memory_[port]; }
  void insert_pak(unsigned port, std::span<std::uint8_t> image);
  std::span<std::uint8_t> active_memory(unsigned port) {
    return pak_images_[port].empty() ? pak_memory(port) : pak_images_[port];
  }
  bool has_accessory_image(unsigned port) const {
    return !pak_images_[port].empty() || game_boy_[port].present();
  }
  std::span<std::uint8_t> motors() { return motors_; }
  Machine();
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;
  void power(const Cartridge& cartridge, bool expansion, std::span<const std::uint8_t> firmware = {});
  void power(const Cartridge& cartridge, bool expansion, std::span<const std::uint8_t> firmware, Region region);
  std::span<std::uint8_t> hidden() { return hidden_; }
  // Look at these two after settle_drawing() only.
  std::span<std::uint8_t> tmem() { return renderer_.tmem(); }
  void settle_drawing() const { renderer_.settle(); }
  // Until the lines of the picture so far are in the Video.
  void settle_picture() const { renderer_.settle_look(picture_order_); }
  void drawing_changed() { renderer_.take_over(); } // the host wrote into the texture memory
  void draw_aside(bool aside, unsigned threads = 0) { renderer_.draw_aside(aside, threads); }
  std::uint32_t peek(std::uint32_t address) const { return word(address & ~3u); }
  void poke(std::uint32_t address, std::uint8_t value) { store_byte(address, value); }
  void run(std::uint64_t until);
  // To the end of the picture's field that began at `since`, or as far as `until`. Where it ended, or 0 if it goes on.
  // While there is no picture it ends after the usual time.
  std::uint64_t run_field(std::uint64_t since, std::uint64_t until);
  // Fields in a second, by the picture's registers.
  Rational field_rate() const;
  void connect_video(Video& video) { video_ = &video; }
  void begin_audio(devices::StereoSynth& synth, std::uint64_t start) {
    synth_ = &synth;
    audio_start_ = start;
  }
  void sync_state(emu::StateArchive& archive);
  devices::Vr4300<Machine>& cpu() { return cpu_; }
  void use_recompiler(bool enabled);
  void set_pad(unsigned port, bool connected, std::uint16_t buttons, int x, int y);
  std::span<std::uint8_t> eeprom() { return std::span(eeprom_).first(eeprom_size_); }
  std::span<std::uint8_t> sram() { return std::span(save_data_).first(sram_size_); }
  std::span<std::uint8_t> rtc() { return std::span(rtc_).first(has_rtc_ ? rtc_.size() : 0); }
  // Saturday, 1 January 2000. Both write protects set, oscillator running.
  static constexpr std::array<std::uint8_t, 24> kInitialRtc{
      3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x80, 1, 6, 1, 0, 1};
  std::span<std::uint8_t> flash() { return std::span(save_data_).first(has_flash_ ? save_data_.size() : 0); }
  std::string_view messages() const { return {messages_.data(), message_size_}; }
  void enable_viewer(bool enabled) { viewer_enabled_ = enabled; }

  bool read_line(std::uint32_t address, std::span<std::uint32_t> words);
  bool peek_line(std::uint32_t address, std::span<std::uint32_t> words) const;
  void write_line(std::uint32_t address, std::span<const std::uint32_t> words);
  std::uint64_t read(std::uint32_t address, int size);
  void write(std::uint32_t address, int size, std::uint64_t value);

private:
  enum Address : std::uint32_t {
    kRamConfig = 0x03f00000,
    kSpMemory = 0x04000000,
    kSp = 0x04040000,
    kSpPc = 0x04080000,
    kDp = 0x04100000,
    kMi = 0x04300000,
    kVi = 0x04400000,
    kAi = 0x04500000,
    kPi = 0x04600000,
    kRi = 0x04700000,
    kSi = 0x04800000,
    kDisk = 0x05000000,
    kIpl = 0x06000000,
    kSave = 0x08000000,
    kCart = 0x10000000,
    kViewer = 0x13ff0000,
    kPif = 0x1fc00000,
    kPifRam = kPif + 0x7c0,
  };
  enum Event {
    PiDone,
    SiDone,
    SpDone,
    ViLine,
    PiWrite,
    AiSample,
    EepromDone,
    FlashDone,
    RtcTick,
    EventCount,
    // The two processors of the RCP. They run behind the CPU and are brought up to a moment when something looks at
    // them.
    RspIssue = EventCount,
    DpFetch,
    SlotCount
  };
  void write_ai(unsigned index, std::uint32_t value);
  std::uint32_t read_ai(unsigned index) const;
  void schedule_sample(std::uint64_t now);
  void sample(std::uint64_t now);
  void run(std::uint64_t until, bool to_field);
  // A field of most games: 263 lines of 3,094 clocks of the picture's, or in Europe 313 of 3,178.
  std::uint64_t usual_field() const { return video_hz_ == kPalHz ? 1877990 : 1567043; }
  // Everything but the CPU, up to and with this moment.
  void advance(std::uint64_t until);
  // Before the CPU touches what the RCP's processors can change.
  void catch_up();
  void run_rsp(std::uint64_t until);
  void run_dp(std::uint64_t until);
  bool rcp_runs() const { return deadlines_[RspIssue] != kNever || deadlines_[DpFetch] != kNever; }
  static constexpr unsigned kNoTarget = 16;
  friend class devices::rsp::Processor;
  template <class Bus>
  friend class devices::rsp::Recompiler;
  std::uint32_t rsp_read(unsigned index);
  void rsp_write(unsigned index, std::uint32_t value);
  void rsp_break();
  enum Interrupt { Sp = 1, Si = 2, Ai = 4, Vi = 8, Pi = 16, Dp = 32 };
  void schedule(Event event, std::uint64_t deadline);
  void interrupt(Interrupt source, bool high);
  void start_pi_block(std::uint64_t now);
  void finish_pi_block(std::uint64_t now);
  void finish_pi_write();
  std::uint32_t pi_word_clocks(std::uint32_t address) const;
  unsigned sram_offset(std::uint32_t address) const;
  void flash_command(std::uint32_t value);
  void begin_flash_read(unsigned start);
  std::uint8_t flash_byte(unsigned start, unsigned index) const;
  std::uint32_t flash_word(unsigned start, unsigned index) const;
  void finish_flash();
  void tick_rtc();
  unsigned rtc_command(std::span<const std::uint8_t> request, std::span<std::uint8_t> reply);
  void finish_si();
  void start_sp(std::uint64_t now);
  void transfer_sp(std::uint64_t now);
  void schedule_line(std::uint64_t now);
  void next_line(std::uint64_t now);
  void pif_command();
  void configure_joybus();
  void poll_joybus();
  void map_ram();
  void configure_ram(std::uint32_t address, std::uint32_t value);
  std::uint32_t ram_register(std::uint32_t address) const;
  std::uint32_t word(std::uint32_t address) const;
  void store(std::uint32_t address, std::uint32_t value);
  void store_byte(std::uint32_t address, std::uint8_t value);

  void copy_sp(unsigned count);

  static constexpr std::uint64_t kNever = UINT64_MAX;
  static constexpr std::uint64_t kAhead = 256; // how far the CPU may run ahead of the RCP's processors
  static constexpr std::uint32_t kChipSize = 2 * 1024 * 1024;
  devices::Vr4300<Machine> cpu_;
  std::array<std::uint64_t, SlotCount> deadlines_{};
  std::uint64_t sync_at_ = kNever; // when the RCP's processors are brought up to the CPU at the latest
  bool field_open_ = false;        // run_field() has begun one
  std::uint64_t field_from_ = 0;   // no field ends before
  std::uint64_t field_last_ = 0;   // and none goes on after
  std::uint64_t field_end_ = 0;    // where it ended, or 0
  std::uint64_t now_ = 0;          // for whoever has the bus: the CPU, a processor of the RCP or an event
  std::uint64_t rsp_start_ = 0;    // the RCP's clock at which the RSP's present run began
  std::uint32_t rsp_control_ = 0;  // what the RSP wrote to a control register, and where: its run ends there
  unsigned rsp_target_ = kNoTarget;
  std::vector<std::uint8_t> ram_, hidden_;
  std::array<std::uint8_t*, 32> pages_{};
  std::array<std::array<std::uint32_t, 16>, 4> chips_{};
  bool configuring_ = false;
  std::span<const std::uint8_t> rom_;
  devices::rsp::Processor rsp_;
  devices::rsp::Recompiler<Machine> rsp_recompiler_{rsp_, *this};
  bool recompile_ = true;
  std::array<std::uint8_t, 2048> pif_{};
  std::array<std::uint8_t, 5> joybus_offsets_{};
  std::array<std::uint32_t, 4> pads_{};
  std::array<bool, 4> connected_{};
  std::array<bool, 4> mouse_{};
  std::uint64_t beat_period_ = 93750000;
  Vru vru_{};
  bool has_vru_ = false;
  std::array<Pak, 4> paks_{};
  struct Transfer {
    bool enabled = false, powered = false;
    std::uint8_t bank = 3, reset = 0;
    std::uint64_t last = 0, fraction = 0;
  };
  std::array<Transfer, 4> transfers_{};
  std::array<devices::GameBoyCartridge, 4> game_boy_{};
  void clock_transfer(unsigned port);
  void transfer_block(unsigned port, unsigned address, std::span<const std::uint8_t> data,
                      std::span<std::uint8_t> reply);
  std::array<std::vector<std::uint8_t>, 4> pak_memory_{};
  std::array<std::span<std::uint8_t>, 4> pak_images_{};
  std::array<std::uint8_t, 4> motors_{}, unlocked_{}, pak_error_{};
  unsigned pak_command(unsigned port, std::span<const std::uint8_t> request, std::span<std::uint8_t> reply);
  std::array<std::uint8_t, 2048> eeprom_{};
  unsigned eeprom_size_ = 0;
  std::array<std::uint8_t, 128 * 1024> save_data_{};
  unsigned sram_size_ = 0;
  bool has_flash_ = false;
  bool word_flash_ = false;
  std::uint32_t pi_burst_ = 0;
  bool has_rtc_ = false;
  std::array<std::uint8_t, 24> rtc_ = kInitialRtc;
  std::array<std::uint8_t, 128> flash_buffer_{};
  std::uint8_t flash_mode_ = 0xf0, flash_first_mode_ = 0xf0, flash_status_ = 0x80;
  std::uint16_t flash_page_ = 0;
  bool flash_chip_erase_ = false;
  std::array<std::uint8_t, 8> eeprom_latch_{};
  std::uint8_t eeprom_block_ = 0;
  bool locked_ = false;
  enum class BootPhase { LockRom, Acquire, Compare, Running };
  BootPhase phase_ = BootPhase::LockRom;
  std::uint64_t cic_checksum_ = 0, cpu_checksum_ = 0;
  bool cic_6105_ = false;
  devices::n64_rdp::Processor dp_;
  devices::n64_rdp::Drawing renderer_;
  std::uint64_t picture_order_ =
      0; // the renderer's number for the last line of the picture; the host's, not in the state
  std::array<std::uint32_t, 8> sp_{}, ri_{}, si_{};
  std::array<std::uint32_t, 3> sp_pending_{};
  bool pending_to_ram_ = false;
  std::uint32_t sp_row_length_ = 0;
  std::array<std::uint32_t, 4> mi_{};
  std::array<std::uint32_t, 16> pi_{}, vi_{};
  struct Audio {
    std::uint32_t address = 0, length = 0;
    std::uint32_t next_address = 0, next_length = 0;
    std::uint32_t rate = 0, bits = 0;
    std::uint64_t remainder = 0;
    std::int32_t left = 0, right = 0;
    bool enabled = false, carry = false;
  } ai_;
  devices::StereoSynth* synth_ = nullptr;
  std::uint64_t audio_start_ = 0;
  static constexpr std::uint32_t kPalHz = 49656530;
  std::uint32_t video_hz_ = 48681818;
  Video* video_ = nullptr;
  std::uint64_t video_remainder_ = 0;
  std::uint32_t pi_remaining_ = 0, pi_count_ = 0;
  std::uint32_t pi_address_ = 0, pi_latch_ = 0;
  bool pi_first_ = false, pi_to_ram_ = false, si_to_ram_ = false, sp_to_ram_ = false;

  // Development port. Only test boards decode it, so a 64 MiB cartridge
  // keeps the last 64 KiB of its address space on a retail console.
  bool viewer_enabled_ = false;
  std::array<std::uint8_t, 0x220> viewer_{};
  std::vector<char> messages_;
  std::uint32_t message_size_ = 0;
};

} // namespace vitrine::cores::n64
