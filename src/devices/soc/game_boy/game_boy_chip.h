// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/ (sm83_cpu.c, memory.c, timing.c, display.c, apu.c, joypad.c)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/soc/game_boy/cartridge.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Nintendo's DMG-CPU and its descendants: an SM83 processor, the timers, the picture, the sound and the buttons in one
// chip, with the console's RAM. The parts watch each other within a single period of the clock, so they are one class,
// in a file each: cpu.cpp, bus.cpp, oam_fault.cpp, timing.cpp, video.cpp, sound.cpp and power.cpp.
//
// Time is counted in half periods of the 4.19 MHz clock ("ticks" of 8.39 MHz), as the Color's processor can run at
// twice the speed of the rest.
class GameBoyChip {
public:
  enum class Model : std::uint8_t {
    Dmg,    // DMG-CPU B: the Game Boy
    Pocket, // CPU MGB: the Pocket and the Light
    Color,  // CPU CGB E
    Super,  // SGB-CPU 01: the Super Game Boy
    Super2  // CPU SGB2
  };

  // How the registers lie: the Mega Duck's chip has them in an order of its own (mega_duck.h), and it starts at 0000h
  // without a program of its own.
  enum class Registers : std::uint8_t { Nintendo, MegaDuck };

  static constexpr int kWidth = 160;
  static constexpr int kHeight = 144;
  static constexpr int kTicksPerFrame = 70'224 * 2;
  // A pixel is one of four greys, 0 the lightest, with four or eight added where it is an object's of the first or the
  // second palette. On the Color it is fifteen bits, red the lowest. The panel shows this one while it is off.
  static constexpr std::uint16_t kPanelOff = 0x8000;

  enum Key : std::uint8_t { kRight, kLeft, kUp, kDown, kA, kB, kSelect, kStart };
  static constexpr std::size_t kKeys = 8;

  enum Register : std::uint8_t { kAF, kBC, kDE, kHL, kSP, kPC };
  static constexpr std::size_t kRegisters = 6;

  // What sits at the other end of the link cable: a bit goes out and one comes in for each clock that the chip makes.
  class Link {
  public:
    virtual ~Link() = default;
    virtual bool exchange(bool out) = 0;
  };

  // What the Super Game Boy has in place of the panel and the buttons.
  class Partner {
  public:
    virtual ~Partner() = default;
    virtual void line(std::span<const std::uint16_t, kWidth> pixels) = 0; // one of the picture's lines has ended
    virtual void picture() = 0;                                           // and the last one of all
    // The program chooses groups of buttons (the lines P14 and P15); the four lines that come back.
    virtual unsigned choose_buttons(bool p14, bool p15) = 0;
  };

  // A step of the sound, in cycles of 2 MHz since begin_sound_frame().
  struct SoundStep {
    std::uint32_t time = 0;
    int left = 0;
    int right = 0;
  };

  GameBoyChip(Model model, GameBoyCartridge& cartridge, StereoSynth& output, Registers registers = Registers::Nintendo);

  // The program that runs first, 256 bytes or the Color's 2304. Without one the chip starts as it leaves it.
  void set_boot_rom(std::span<const std::uint8_t> rom);
  void set_link(Link* link) { link_ = link; }
  void set_partner(Partner* partner) { partner_ = partner; }
  // The sound goes here and not into the synthesizer.
  void set_sound_steps(std::vector<SoundStep>* steps) { steps_ = steps; }
  void set_volume(int percent);

  // `seed` makes what the memories hold.
  void power_on(std::uint32_t seed);
  // An instruction, a halted moment or the call of an interrupt; returns the ticks that passed.
  int step();

  void set_keys(unsigned held);          // a bit for each Key
  void set_button_lines(unsigned lines); // the four of them, from a partner; nought is a pressed button
  [[nodiscard]] bool take_polled();
  // The Color's fifteen bits for an older game: four each for the background and both palettes of objects. Without a
  // `combination` the Color chooses by the game's title.
  using OldGameColors = std::array<std::uint16_t, 12>;
  [[nodiscard]] static OldGameColors old_game_colors(unsigned combination);
  [[nodiscard]] OldGameColors old_game_colors() const { return old_game_colors(old_game_choice().combination); }
  [[nodiscard]] bool take_picture(); // whether a picture has been completed since
  [[nodiscard]] const std::array<std::uint16_t, kWidth * kHeight>& picture() const { return shown_; }

  // The sound's time starts anew, `ticks` into a frame.
  void begin_sound_frame(int ticks);
  void finish_sound();

  [[nodiscard]] Model model() const { return model_; }
  [[nodiscard]] bool is_color() const { return model_ == Model::Color; }
  [[nodiscard]] bool is_super() const { return model_ == Model::Super || model_ == Model::Super2; }
  [[nodiscard]] bool color_mode() const { return color_mode_; }   // the cartridge knows of the Color
  [[nodiscard]] bool interrupted() const { return interrupted_; } // the last step called an interrupt
  [[nodiscard]] bool waits() const { return halted_ || stopped_; }

  // What the last step's processor read and wrote from 8000h up, for a debugger.
  struct Access {
    std::uint16_t address = 0;
    std::uint8_t value = 0;
    bool write = false;
  };
  [[nodiscard]] std::span<const Access> accesses() const { return std::span(accesses_).first(access_count_); }

  [[nodiscard]] std::uint16_t reg(Register index) const { return r_[index]; }
  void set_reg(Register index, std::uint16_t value) { r_[index] = value; }
  // Without the side effects.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::span<std::uint8_t> ram() { return std::span(ram_).first(is_color() ? kRamSize : 0x2000); }
  [[nodiscard]] std::span<std::uint8_t> video_ram() { return std::span(vram_).first(is_color() ? kVramSize : 0x2000); }
  [[nodiscard]] std::span<std::uint8_t> oam() { return oam_; }
  [[nodiscard]] std::span<std::uint8_t> high_ram() { return hram_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kRamSize = 0x8000;
  static constexpr std::size_t kVramSize = 0x4000;
  static constexpr unsigned kNoRow = 0xFF;
  static constexpr unsigned kDmaIdle = 0xA1;
  static constexpr int kNoLine = -1; // for the comparison with LYC
  // Where the first program ends: periods into a picture, the divider, and the steps of the sound. Measured with the
  // real ones; the Color's takes a little longer with some of Nintendo's own titles.
  struct ProgramEnd {
    unsigned picture;
    std::uint16_t divider;
    std::uint8_t sound_step;
  };
  static constexpr ProgramEnd kFirstEnd = {70164, 0xABCC, 17};
  static constexpr ProgramEnd kColorEnd = {65828, 0x1E9C, 56};
  static constexpr ProgramEnd kCompatibleEnd = {67840, 0x2678, 57}; // the Color's, for a cartridge that doesn't know it

  enum class TimerReload : std::uint8_t { Running, Reloading, Reloaded };

  // ---- the processor (cpu.cpp) ----
  std::uint8_t cycle_read(std::uint16_t address);
  void cycle_write(std::uint16_t address, std::uint8_t value);
  std::uint8_t cycle_write_requests(std::uint8_t value);
  [[nodiscard]] std::uint16_t register_address(std::uint16_t address) const;
  void note_access(std::uint16_t address, std::uint8_t value, bool write) {
    if (address >= 0x8000 && access_count_ < accesses_.size()) {
      accesses_[access_count_++] = {address, value, write};
    }
  }
  void cycle_idle() { pending_ += 4; }
  void cycle_on_bus(std::uint16_t address);
  void flush_cycles();
  std::uint8_t fetch() { return cycle_read(r_[kPC]++); }
  std::uint16_t fetch_word();
  void push(std::uint16_t value);
  std::uint16_t pop();
  void call_interrupt();
  void wake();
  void execute(std::uint8_t opcode);
  void execute_low(std::uint8_t opcode);
  void execute_high(std::uint8_t opcode);
  void execute_prefixed();
  void operate(unsigned operation, std::uint8_t value);
  std::uint8_t rotate(unsigned operation, std::uint8_t value);
  void decimal_adjust();
  std::uint16_t stack_offset();
  std::uint8_t read_operand(unsigned index);
  void write_operand(unsigned index, std::uint8_t value);
  [[nodiscard]] bool condition(std::uint8_t opcode) const;
  [[nodiscard]] std::uint8_t accumulator() const { return static_cast<std::uint8_t>(r_[kAF] >> 8); }
  void set_accumulator(std::uint8_t value) { r_[kAF] = static_cast<std::uint16_t>((r_[kAF] & 0xFF) | value << 8); }
  void set_flags(bool zero, bool subtract, bool half, bool carry);
  void halt();
  void stop();
  void enter_stop();
  void leave_stop();
  [[nodiscard]] unsigned requests() const;

  // ---- memory, registers and their transfers (bus.cpp) ----
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_mapped(std::uint16_t address);
  void write_mapped(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_video(std::uint16_t address);
  std::uint8_t read_oam_area(std::uint16_t address);
  void write_oam_area(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_register(std::uint8_t index);
  void write_register(std::uint8_t index, std::uint8_t value);
  void write_lcdc(std::uint8_t value);
  void write_lyc(std::uint8_t value);
  void write_palette(std::uint8_t index, std::uint8_t value);
  void write_transfer(std::uint8_t index, std::uint8_t value);
  [[nodiscard]] bool dma_active() const { return dma_to_ != kDmaIdle; }
  [[nodiscard]] bool dma_uses(std::uint16_t address) const;
  void hold_bus(std::uint16_t address, std::uint8_t value);
  void run_dma();
  void run_video_dma();
  [[nodiscard]] std::uint8_t* video_byte(std::uint16_t address);
  [[nodiscard]] std::uint8_t* ram_byte(std::uint16_t address);

  // ---- the fault of the first chips when an address is in the OAM while the picture reads it (oam_fault.cpp) ----
  void spoil_oam(std::uint16_t address);
  void spoil_oam_read(std::uint16_t address);
  void spoil_blocked_read(std::uint16_t address);
  [[nodiscard]] std::uint16_t oam_word(unsigned at) const;
  void set_oam_word(unsigned at, std::uint16_t value);
  void copy_oam_row(unsigned from, unsigned to);

  // ---- time, timers, link and buttons (timing.cpp) ----
  void advance(unsigned cycles); // of the processor's clock
  void run_timers(unsigned cycles);
  void tick_timers();
  void set_divider(std::uint16_t value);
  void count_timer();
  void change_timer_control(std::uint8_t value);
  void clock_link();
  void write_link_control(std::uint8_t value);
  void write_buttons(std::uint8_t value);
  void update_buttons();
  void run_buttons(unsigned ticks);

  // ---- the picture (video.cpp) ----
  struct Pixel {
    std::uint8_t color = 0;
    std::uint8_t palette = 0;
    std::uint8_t priority = 0;
    bool behind = false;
  };
  struct Fifo {
    static constexpr unsigned kLength = 8;
    std::array<Pixel, kLength> pixels{};
    std::uint8_t first = 0;
    std::uint8_t size = 0;

    void clear() { first = size = 0; }
    Pixel pop();
    void push_row(std::uint8_t low, std::uint8_t high, std::uint8_t palette, bool behind, bool flip);
    void overlay_row(std::uint8_t low, std::uint8_t high, std::uint8_t palette, bool behind, std::uint8_t priority,
                     bool flip);
  };
  enum Fetch : std::uint8_t { kTile1, kTile2, kLow1, kLow2, kHigh1, kHigh2, kPush };

  void run_video(unsigned ticks);
  void run_video_states(unsigned ticks);
  void update_stat();
  void check_window_line();
  void set_mode(unsigned mode);
  void set_blocked(bool oam_read, bool vram_read, bool oam_write, bool vram_write);
  void turn_panel_off();
  void end_picture(bool complete);
  void tell_partner_of_line();
  void find_object(unsigned index);
  [[nodiscard]] std::uint8_t video_oam_read(unsigned address) const;
  std::uint8_t video_read(std::uint16_t address);
  void sync_dma();
  void render_pixel();
  void fetch_background();
  void fetch_tile_index();
  void set_tile_address(unsigned plane);
  void read_tile_data(unsigned plane);
  std::uint8_t selected_tile_data(bool& use);
  void update_window_fault();
  bool try_window(); // whether it starts
  [[nodiscard]] std::uint8_t fetch_line() const;
  [[nodiscard]] std::uint8_t object_match() const;
  [[nodiscard]] bool object_waits() const;
  [[nodiscard]] std::uint16_t object_address() const;
  [[nodiscard]] bool lcdc(unsigned bit) const;

  // ---- the sound (sound.cpp) ----
  struct EnvelopeClock {
    bool locked = false;
    bool clock = false;
    bool should_lock = false;

    void set(bool value, bool up, std::uint8_t volume);
  };
  struct Square {
    std::uint16_t length = 0;
    std::uint8_t volume = 0;
    std::uint8_t envelope_count = 0;
    std::uint8_t index = 0;
    bool suppressed = false;
    std::uint16_t countdown = 0;
    std::uint16_t period = 0;
    bool length_enabled = false;
    EnvelopeClock envelope;
    std::uint8_t delay = 0;
    bool did_tick = false;
    bool just_reloaded = false;
    bool clock_active = false;
    bool duty_output = false;
  };
  struct Wave {
    bool enabled = false;
    std::uint16_t length = 0;
    std::uint8_t shift = 0;
    std::uint16_t period = 0;
    bool length_enabled = false;
    std::uint16_t countdown = 0;
    std::uint8_t index = 0;
    std::uint8_t byte = 0;
    bool just_read = false;
    bool pulsed = false;
    std::uint8_t faulty_read = 0;
  };
  struct Noise {
    std::uint16_t length = 0;
    std::uint8_t volume = 0;
    std::uint8_t envelope_count = 0;
    std::uint16_t lfsr = 0;
    bool narrow = false;
    std::uint8_t countdown = 0;
    std::uint16_t counter = 0;
    bool length_enabled = false;
    std::uint8_t alignment = 0;
    bool output = false;
    bool did_step = false;
    bool just_reloaded = false;
    std::uint8_t delayed_start = 0;
    EnvelopeClock envelope;
    bool counting = false;
    bool background_counting = false;
    bool stepped_narrow = false;
    bool bit_7_before = false;
    bool started_without_dac = false;
    bool feedback = false;
  };
  struct Sound {
    bool enabled = false;
    std::uint16_t cycles = 0; // of 2 MHz, not run yet
    std::array<std::uint8_t, 4> samples{};
    std::array<bool, 4> active{};
    std::uint8_t divider = 0;
    std::uint8_t half = 0; // the odd cycle of two
    std::uint8_t sweep_countdown = 0;
    std::uint8_t sweep_calculate = 0;
    std::uint8_t sweep_reload = 0;
    std::uint16_t sweep_addend = 0;
    std::uint16_t sweep_shadow = 0;
    bool unshifted_sweep = false;
    bool sweep_done_at_once = false;
    std::uint8_t restart_hold = 0;
    std::uint16_t completed_addend = 0;
    std::array<Square, 2> square{};
    Wave wave;
    Noise noise;
    std::uint8_t skip_event = 0;
    bool envelope_pending = false;
  };
  enum Channel : std::uint8_t { kSquare1, kSquare2, kWave, kNoise };
  static constexpr std::size_t kChannels = 4;

  void run_sound(bool force);
  void run_sweep(unsigned cycles);
  void run_square(std::size_t index, unsigned cycles);
  void run_wave(unsigned cycles);
  void run_noise(unsigned cycles);
  void start_sound();
  std::uint8_t read_sound(std::uint8_t index);
  void write_sound(std::uint8_t index, std::uint8_t value);
  void write_sound_switch(std::uint8_t value);
  void write_sweep(std::uint8_t value);
  void write_square_envelope(std::size_t index, std::uint8_t value);
  void write_square_control(std::size_t index, std::uint8_t value);
  void trigger_square(std::size_t index, std::uint8_t value, std::uint16_t old_period);
  void write_wave_switch(std::uint8_t value);
  void write_wave_control(std::uint8_t value);
  void trigger_wave();
  void write_noise_envelope(std::uint8_t value);
  void write_noise_rate(std::uint8_t value);
  void change_noise_rate(std::uint8_t value);
  void fault_noise_high(std::uint8_t old, std::uint8_t value, bool old_narrow);
  void fault_noise_low(std::uint8_t old, std::uint8_t value);
  void write_noise_control(std::uint8_t value);
  void prepare_noise();
  template <class Unit>
  void change_length(Channel channel, Unit& unit, std::uint8_t value, std::uint16_t full);
  template <class Unit>
  static void start_length(Unit& unit, std::uint16_t full);
  template <class Unit>
  void clock_length(Channel channel, Unit& unit);
  void sound_event();
  void sound_second_event();
  void sound_late_envelopes();
  void clock_envelopes();
  void clock_square_envelope(std::size_t index);
  void clock_noise_envelope();
  template <class Unit>
  void change_envelope(Unit& unit, std::uint8_t value, std::uint8_t old) const;
  void sweep_calculated();
  void trigger_sweep();
  void step_noise(unsigned offset, bool feedback);
  void update_noise(unsigned offset);
  void clock_noise(unsigned offset);
  [[nodiscard]] bool noise_feedback() const;
  [[nodiscard]] std::uint8_t wave_bus_byte() const;
  void update_square(std::size_t index, unsigned offset);
  void update_wave(unsigned offset);
  void update_sample(Channel channel, std::uint8_t value, unsigned offset, bool force = false);
  void put_level(Channel channel, unsigned offset);
  [[nodiscard]] bool dac_enabled(Channel channel) const;
  [[nodiscard]] std::uint8_t square_envelope_register(std::size_t index) const;

  // ---- power (power.cpp) ----
  void fill_memories(std::uint32_t seed);
  void skip_boot_rom();
  void choose_compatible_palettes();
  struct OldGameChoice {
    unsigned combination = 0;
    unsigned title_sum = 0;
  };
  [[nodiscard]] OldGameChoice old_game_choice() const;

  void sync_processor(emu::StateArchive& archive);
  void sync_video(emu::StateArchive& archive);
  void sync_sound(emu::StateArchive& archive);

  Model model_;
  Registers registers_;
  GameBoyCartridge* cartridge_;
  StereoSynth* output_;
  Link* link_ = nullptr;
  Partner* partner_ = nullptr;
  std::vector<SoundStep>* steps_ = nullptr;
  std::array<std::uint8_t, 0x900> boot_rom_{};
  bool has_boot_rom_ = false;

  // the processor
  std::array<std::uint16_t, kRegisters> r_{};
  bool interrupts_ = false;
  bool toggle_interrupts_ = false;
  std::uint8_t interrupt_enable_ = 0;
  bool halted_ = false;
  bool just_halted_ = false;
  bool halt_fault_ = false;
  bool stopped_ = false;
  bool interrupted_ = false;
  unsigned pending_ = 0; // cycles that the last access still has to take
  int elapsed_ = 0;      // ticks in this step
  std::uint16_t address_bus_ = 0;
  std::array<Access, 6> accesses_{};
  std::size_t access_count_ = 0;

  // memory
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kVramSize> vram_{};
  std::array<std::uint8_t, 0xA0> oam_{};
  std::array<std::uint8_t, 0x7F> hram_{};
  std::array<std::uint8_t, 0x80> io_{};
  std::uint8_t ram_bank_ = 1;
  bool vram_bank_ = false;
  bool boot_done_ = false;
  bool color_mode_ = false;
  std::uint8_t cartridge_bus_ = 0xFF; // what the last access left on its lines
  std::uint8_t bus_held_ = 0;         // for how long yet

  // transfers
  std::uint8_t dma_to_ = kDmaIdle;
  std::uint16_t dma_from_ = 0;
  std::uint16_t dma_cycles_ = 0;
  std::int8_t dma_part_ = 0;
  bool dma_restarting_ = false;
  bool dma_conflict_ = false;
  std::uint16_t dma_conflict_address_ = 0;
  bool in_dma_read_ = false;
  bool video_dma_on_ = false;
  bool video_dma_by_line_ = false;
  bool video_dma_running_ = false;
  bool video_dma_on_wake_ = false;
  std::uint8_t video_dma_blocks_ = 0;
  std::uint16_t video_dma_from_ = 0;
  std::uint16_t video_dma_to_ = 0;
  std::uint32_t video_dma_conflict_ = 0;

  // time
  bool double_speed_ = false;
  std::int32_t speed_halt_ = 0;
  std::uint8_t speed_countdown_ = 0;
  std::uint8_t speed_freeze_ = 0;
  std::uint8_t speed_alignment_ = 0;
  std::uint16_t divider_ = 0;
  std::int32_t divider_cycles_ = 0;
  std::uint8_t divider_state_ = 0;
  bool writing_divider_ = false;
  TimerReload timer_reload_ = TimerReload::Running;
  bool link_clock_ = false;
  std::uint8_t link_mask_ = 0x80;
  std::uint8_t link_count_ = 0;
  unsigned keys_ = 0;
  bool keys_changed_ = false;
  std::uint8_t button_delay_ = 0;
  std::uint8_t button_select_ = 0;
  bool polled_ = false;

  // the picture
  std::int32_t video_ticks_ = 0; // left to run
  std::int32_t video_run_ = 0;   // at the start of this run, or when the transfer was last brought up
  std::uint16_t rest_ = 0;
  std::uint8_t video_state_ = 0;
  std::uint32_t since_picture_ = 0;
  std::uint32_t repeat_countdown_ = 0;
  bool panel_just_on_ = false;
  std::uint8_t line_ = 0;
  int compared_line_ = 0;
  std::uint8_t interrupt_mode_ = 0xFF;
  bool stat_line_ = false;
  bool lyc_line_ = false;
  bool oam_read_blocked_ = false;
  bool vram_read_blocked_ = false;
  bool oam_write_blocked_ = false;
  bool vram_write_blocked_ = false;
  bool palettes_blocked_ = false;
  bool video_oam_blocked_ = false;
  bool video_vram_blocked_ = false;
  bool video_palettes_blocked_ = false;
  std::uint16_t line_cycles_ = 0;
  std::uint8_t x_ = 0; // of the pixel, from -16
  std::uint8_t panel_x_ = 0;
  Fifo background_;
  Fifo objects_;
  std::uint8_t fetch_state_ = kTile1;
  std::uint8_t tile_ = 0;
  std::uint8_t tile_attributes_ = 0;
  std::array<std::uint8_t, 2> tile_data_{};
  std::uint8_t tile_line_ = 0;
  std::uint16_t tile_address_ = 0;
  std::uint16_t tile_index_address_ = 0;
  bool tile_low_area_ = false;
  std::uint8_t select_fault_data_ = 0;
  bool select_fault_ = false;
  std::uint8_t cpu_video_bus_ = 0;
  std::uint8_t window_line_ = 0;
  std::uint8_t window_x_ = 0;
  bool window_line_reached_ = false; // WY
  bool window_active_ = false;       // WX
  bool window_starts_ = false;
  bool window_check_due_ = false;
  bool window_just_checked_ = false;
  std::uint8_t window_check_phase_ = 0;
  bool window_fault_ = false;
  bool window_166_ = false;
  bool no_window_pixel_ = false;
  bool extra_pixel_ = false;
  bool wx_just_changed_ = false;
  bool fine_scrolled_ = false;
  bool late_hblank_interrupt_ = false;
  std::array<std::uint8_t, 10> object_index_{};
  std::array<std::uint8_t, 10> object_x_{};
  std::array<std::uint8_t, 10> object_y_{};
  std::uint8_t object_count_ = 0;
  std::uint8_t line_objects_ = 0;
  std::uint8_t search_ = 0;
  std::uint8_t oam_row_ = kNoRow;
  std::array<std::uint8_t, 2> oam_bus_{};
  std::array<std::uint8_t, 2> object_data_{};
  std::uint16_t object_address_ = 0;
  bool object_fetching_ = false;
  bool object_aborted_ = false;
  bool objects_by_index_ = false;
  std::array<std::uint8_t, 0x40> background_palettes_{};
  std::array<std::uint8_t, 0x40> object_palettes_{};
  std::array<std::uint16_t, kWidth * kHeight> drawn_{};
  std::array<std::uint16_t, kWidth * kHeight> shown_{};
  bool picture_done_ = false;

  // the sound
  Sound sound_;
  std::uint32_t sound_time_ = 0; // cycles of 2 MHz since the frame's start
  int volume_ = 0;
  std::array<std::array<int, 2>, kChannels> levels_{};
};

} // namespace vitrine::devices
