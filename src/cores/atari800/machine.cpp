// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari800/machine.h"

#include "emu/types.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::atari800 {

namespace {

// Page kinds for pages with no memory pointer.
constexpr std::uint8_t kOpen = 0, kIo = 1, kCartHook = 2;

// The NTSC and PAL machine clocks: the colour subcarrier halved (3.579545 MHz / 2) and PAL's 4.43361875 MHz / 2.5.
constexpr std::uint32_t kNtscHz = 1789773;
constexpr std::uint32_t kPalHz = 1773447;

// The XL/XE extended memory schemes (the Altirra Hardware Reference Manual's Table 1): the PORTB bits that pick a
// 16K bank, lowest first, and whether ANTIC has its own enable (bit 5).
struct ExtScheme {
  int kb;
  std::array<int, 6> bits;
  int nbits;
  bool antic_separate;
};
constexpr ExtScheme kSchemes[] = {
    {128, {2, 3, 0, 0, 0, 0}, 2, true},       // 130XE
    {320, {2, 3, 5, 6, 0, 0}, 4, false},      // 320K RAMBO
    {576, {2, 3, 6, 7, 1, 0}, 5, true},       // 576K COMPY
    {1088, {2, 3, 5, 6, 7, 1}, 6, false},     // 1088K RAMBO
};

const ExtScheme* scheme_for(int kb) {
  for (const auto& s : kSchemes) {
    if (s.kb == kb) {
      return &s;
    }
  }
  return nullptr;
}

// The Atari wires the PIA's register selects crossed (A0 to RS1, A1 to RS0): $D300 PORTA, $D301 PORTB, $D302 PACTL,
// $D303 PBCTL.
int pia_reg(std::uint16_t address) { return ((address & 1) << 1) | ((address >> 1) & 1); }

}  // namespace

bool is_xl(Model m) { return m != Model::A400 && m != Model::A800; }

const char* model_name(Model m) {
  switch (m) {
    case Model::A400: return "Atari 400";
    case Model::A800: return "Atari 800";
    case Model::A1200XL: return "Atari 1200XL";
    case Model::A600XL: return "Atari 600XL";
    case Model::A800XL: return "Atari 800XL";
    case Model::A65XE: return "Atari 65XE";
    case Model::A130XE: return "Atari 130XE";
    case Model::A800XE: return "Atari 800XE";
    case Model::Xegs: return "Atari XE Game System";
  }
  return "Atari";
}

std::uint8_t Link::read(std::uint16_t address) { return m->read(address); }
void Link::write(std::uint16_t address, std::uint8_t value) { m->write(address, value); }

Machine::Machine(Config config)
    : config_(std::move(config)),
      cpu_(link_, devices::M6502Variant::Nmos6502),
      synth_(4096),
      deck_(*this, static_cast<double>(config_.pal ? kPalHz : kNtscHz) / 3'500'000.0) {
  const bool xl = is_xl(config_.model);
  if (xl ? config_.os.size() != 16384 : config_.os.size() != 10240) {
    throw std::runtime_error(xl ? "The XL/XE OS ROM must be 16K" : "The 400/800 OS ROM must be 10K");
  }
  os_ = config_.os;
  basic_ = config_.basic;
  game_ = config_.game;
  int kb = config_.ram_kb;
  if (!xl) {
    kb = std::clamp(kb, 8, 52);
  } else if (config_.model == Model::A600XL && kb < 64) {
    kb = 16;
  } else if (kb < 64 || (kb > 64 && scheme_for(kb) == nullptr)) {
    kb = 64;
  }
  config_.ram_kb = kb;
  ram_.assign(static_cast<std::size_t>(std::max(kb, 64)) * 1024, 0);
  antic_.set_pal(config_.pal);
  gtia_.set_pal(config_.pal);
  gtia_.set_ctia(config_.ctia);
  synth_.set_rates(cpu_hz(), emu::kAudioSampleRate);
  audio_.reserve(4096);
  sio_.configure(config_.drives, DriveType::A810, cpu_hz());
  power_on();
}

std::uint32_t Machine::cpu_hz() const { return config_.pal ? kPalHz : kNtscHz; }

void Machine::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  cpu_.power_on();
  antic_.reset_cold();
  antic_.set_pal(config_.pal);
  gtia_.reset();
  pokey_.reset();
  pia_.reset();
  sio_.reset();
  if (cart_) {
    cart_->reset();
  }
  play_down_ = false;
  update_tape();
  nmi_hold_ = 0;
  bus_ = 0xFF;
  update_pia_inputs();
  update_map();
  gtia_.begin_line(0, false, true);
}

void Machine::reset_key() {
  if (is_xl(config_.model)) {
    // the XL/XE's RESET line: the CPU, the PIA (and so the memory map), ANTIC's counters
    cpu_.reset_now();
    pia_.reset();
    antic_.reset_warm();
    gtia_.begin_line(0, false, true);
    if (cart_) {
      cart_->reset();
    }
    update_pia_inputs();
    update_map();
  } else {
    antic_.request_reset_nmi();
  }
}

std::uint8_t Machine::portb() const { return pia_.b_output(); }

void Machine::update_map() {
  const bool xl = is_xl(config_.model);
  const int kb = config_.ram_kb;
  const int ram_pages = xl ? (config_.model == Model::A600XL && kb < 64 ? 0x40 : 0x100) : kb * 4;
  for (int p = 0; p < 256; ++p) {
    const auto i = static_cast<std::size_t>(p);
    if (p < ram_pages && (p < 0xD0 || p >= 0xD8)) {
      read_map_[i] = antic_map_[i] = write_map_[i] = &ram_[i << 8];
    } else {
      read_map_[i] = antic_map_[i] = nullptr;
      write_map_[i] = nullptr;
    }
    page_kind_[i] = kOpen;
  }
  const auto rom = [&](int first, int count, const std::uint8_t* src) {
    for (int p = first; p < first + count; ++p) {
      const auto i = static_cast<std::size_t>(p);
      read_map_[i] = antic_map_[i] = src + static_cast<std::ptrdiff_t>(p - first) * 256;
      write_map_[i] = nullptr;
    }
  };
  const std::uint8_t pb = portb();
  if (!xl) {
    rom(0xD8, 40, os_.data());
  } else {
    // extended memory at $4000-$7FFF (the CPU's and, on some schemes, ANTIC's own enable)
    if (const auto* s = scheme_for(kb)) {
      int bank = 0;
      for (int b = 0; b < s->nbits; ++b) {
        bank |= ((pb >> s->bits[static_cast<std::size_t>(b)]) & 1) << b;
      }
      std::uint8_t* ext = ram_.data() + 0x10000 + static_cast<std::ptrdiff_t>(bank) * 0x4000;
      const bool cpu_on = (pb & 0x10) == 0;
      const bool antic_on = s->antic_separate ? (pb & 0x20) == 0 : cpu_on;
      for (int p = 0x40; p < 0x80; ++p) {
        const auto i = static_cast<std::size_t>(p);
        if (cpu_on) {
          read_map_[i] = write_map_[i] = ext + static_cast<std::ptrdiff_t>(p - 0x40) * 256;
        }
        if (antic_on) {
          antic_map_[i] = ext + static_cast<std::ptrdiff_t>(p - 0x40) * 256;
        }
      }
    }
    if ((pb & 0x01) != 0) {
      rom(0xC0, 16, os_.data());
      rom(0xD8, 40, os_.data() + 0x1800);
      if ((pb & 0x80) == 0) {
        rom(0x50, 8, os_.data() + 0x1000);  // the self-test
      }
    }
    // $A000-$BFFF: the cartridge, then BASIC, then the XEGS's game
    if ((pb & 0x02) == 0 && config_.model != Model::A1200XL && basic_.size() == 8192) {
      rom(0xA0, 32, basic_.data());
    } else if (config_.model == Model::Xegs && (pb & 0x40) == 0 && game_.size() == 8192) {
      rom(0xA0, 32, game_.data());
    }
  }
  // 400/800: BASIC is a cartridge (when nothing else is in the slot)
  if (!xl && config_.basic_on && basic_.size() == 8192 && (!cart_ || cart_->right_slot())) {
    rom(0xA0, 32, basic_.data());
  }
  if (cart_ && (xl || !cart_->right_slot() || config_.model == Model::A800)) {
    for (int p = 0x80; p < 0xC0; ++p) {
      bool open = false;
      const std::uint8_t* src = cart_->page(p, open);
      const auto i = static_cast<std::size_t>(p);
      if (src != nullptr) {
        read_map_[i] = antic_map_[i] = src;
        write_map_[i] = nullptr;
      } else if (open) {
        read_map_[i] = antic_map_[i] = nullptr;
        write_map_[i] = nullptr;
      }
      if (cart_->watches_window() && (p == 0x8F || p == 0x9F)) {
        read_map_[i] = nullptr;
        write_map_[i] = nullptr;
        page_kind_[i] = kCartHook;
      }
    }
  }
  for (int p = 0xD0; p < 0xD8; ++p) {
    const auto i = static_cast<std::size_t>(p);
    read_map_[i] = antic_map_[i] = nullptr;
    write_map_[i] = nullptr;
    page_kind_[i] = kIo;
  }
  // XL/XE: TRIG3 senses the cartridge's RD5
  if (xl) {
    gtia_.set_trigger(3, !(cart_ && cart_->rd5()));
    gtia_.set_trigger(2, config_.model == Model::Xegs && !config_.keyboard);
  }
}

void Machine::update_pia_inputs() {
  const auto dirs = [&](int port) { return static_cast<std::uint8_t>(~sticks_[static_cast<std::size_t>(port)] & 0x0F); };
  pia_.input_a = static_cast<std::uint8_t>(dirs(0) | (dirs(1) << 4));
  if (!is_xl(config_.model)) {
    pia_.input_b = static_cast<std::uint8_t>(dirs(2) | (dirs(3) << 4));
  } else {
    pia_.input_b = 0xFF;  // (pulled up: the memory controller's lines)
  }
  const int ports = is_xl(config_.model) ? 2 : 4;
  for (int i = 0; i < ports; ++i) {
    gtia_.set_trigger(i, triggers_[static_cast<std::size_t>(i)]);
  }
}

void Machine::set_keys(std::uint64_t keys, bool shift, bool control, bool brk) {
  pokey_.set_keys(keys);
  pokey_.set_shift(shift);
  pokey_.set_control(control);
  pokey_.set_break(brk);
}

void Machine::set_console(std::uint8_t keys) {
  console_ = keys;
  gtia_.set_console(keys);
}

void Machine::set_joystick(int port, std::uint8_t dirs, bool trigger) {
  sticks_[static_cast<std::size_t>(port & 3)] = dirs;
  triggers_[static_cast<std::size_t>(port & 3)] = trigger;
  update_pia_inputs();
}

void Machine::insert_cartridge(Cartridge cart) {
  cart_ = std::move(cart);
  power_on();
}

void Machine::eject_cartridge() {
  cart_.reset();
  power_on();
}

std::uint8_t Machine::antic_read(std::uint16_t address) {
  const auto* p = antic_map_[address >> 8];
  const std::uint8_t v = p != nullptr ? p[address & 0xFF] : (page_kind_[address >> 8] == kIo ? 0xFF : bus_);
  bus_ = v;
  return v;
}

std::uint8_t Machine::read(std::uint16_t address) {
  const auto page = static_cast<std::size_t>(address >> 8);
  std::uint8_t v;
  if (const auto* p = read_map_[page]; p != nullptr) {
    v = p[address & 0xFF];
    if (ram_access_hook && write_map_[page] != nullptr && !cpu_.sync()) {  // (data reads: not opcode fetches)
      ram_access_hook(address, false);
    }
  } else if (page_kind_[page] == kIo) {
    v = io_read(address);
  } else if (page_kind_[page] == kCartHook) {
    bool open = false;
    const std::uint8_t* src = cart_->page(static_cast<int>(page), open);
    v = src != nullptr ? src[address & 0xFF] : bus_;
    if (cart_->window_access(address)) {
      update_map();
    }
  } else {
    v = bus_;
  }
  bus_ = v;
  return v;
}

void Machine::write(std::uint16_t address, std::uint8_t value) {
  bus_ = value;
  const auto page = static_cast<std::size_t>(address >> 8);
  if (auto* p = write_map_[page]; p != nullptr) {
    p[address & 0xFF] = value;
    if (ram_access_hook) {
      ram_access_hook(address, true);
    }
  } else if (page_kind_[page] == kIo) {
    if (io_write_hook) {
      io_write_hook(address, value);
    }
    io_write(address, value);
  } else if (page_kind_[page] == kCartHook) {
    if (cart_->window_access(address)) {
      update_map();
    }
  }
}

std::uint8_t Machine::peek(std::uint16_t address) const {
  const auto page = static_cast<std::size_t>(address >> 8);
  if (const auto* p = read_map_[page]; p != nullptr) {
    return p[address & 0xFF];
  }
  if (page_kind_[page] == kIo) {
    return io_peek(address);
  }
  if (page_kind_[page] == kCartHook) {
    bool open = false;
    const std::uint8_t* src = cart_->page(static_cast<int>(page), open);
    return src != nullptr ? src[address & 0xFF] : 0xFF;
  }
  return bus_;
}

std::uint8_t Machine::io_peek(std::uint16_t address) const {
  switch (address >> 8) {
    case 0xD0: return gtia_.peek(address & 0x1F);
    case 0xD2: return pokey_.peek(address & 0x0F);
    case 0xD3: return pia_.read(pia_reg(address));
    case 0xD4: return antic_.read(address & 0x0F);
    default: return 0xFF;
  }
}

std::uint8_t Machine::io_read(std::uint16_t address) {
  const int reg = address & 0xFF;
  switch (address >> 8) {
    case 0xD0:
      if ((reg & 0x1F) >= 0x10 && (reg & 0x1F) <= 0x13) {
        input_read = true;
      } else if ((reg & 0x1F) == 0x1F) {
        input_read = true;
      }
      return gtia_.read(reg & 0x1F, antic_.x());
    case 0xD2: {
      const int r = reg & 0x0F;
      if (r <= 0x09 || r == 0x0F) {
        input_read = true;
      }
      return pokey_.read(r);
    }
    case 0xD3:
      if ((reg & 1) == 0) {
        input_read = true;
      }
      return pia_.read_access(pia_reg(address));
    case 0xD4: return antic_.read(reg & 0x0F);
    case 0xD5:
      if (cart_) {
        std::uint8_t v = 0xFF;
        if (cart_->cctl(static_cast<std::uint8_t>(reg), false, 0, v)) {
          update_map();
        }
        return v;
      }
      return bus_;
    default: return bus_;
  }
}

void Machine::io_write(std::uint16_t address, std::uint8_t value) {
  const int reg = address & 0xFF;
  switch (address >> 8) {
    case 0xD0: {
      const bool speaker = gtia_.speaker();
      gtia_.write(reg & 0x1F, value, antic_.x());
      if (gtia_.speaker() != speaker) {
        // the console speaker (the keyboard click), about as loud as a POKEY channel at volume 6
        const int d = gtia_.speaker() ? 2600 : -2600;
        synth_.add_delta(frame_cycle_, d, d);
      }
      break;
    }
    case 0xD2:
      pokey_.write(reg & 0x0F, value, synth_, frame_cycle_);
      if ((reg & 0x0F) == 0x0D) {
        record_tape_byte(value);
      }
      break;
    case 0xD3:
      pia_.write(pia_reg(address), value);
      if (is_xl(config_.model)) {
        update_map();
      }
      break;
    case 0xD4: antic_.write(reg & 0x0F, value, gtia_); break;
    case 0xD5:
      if (cart_) {
        std::uint8_t v = 0;
        if (cart_->cctl(static_cast<std::uint8_t>(reg), true, value, v)) {
          update_map();
        }
      }
      break;
    default: break;
  }
}

void Machine::tape_press_play() {
  play_down_ = true;
  update_tape();
}

void Machine::tape_press_stop() {
  play_down_ = false;
  update_tape();
}

void Machine::tape_start_recording() {
  deck_.stop(false);
  tape_recording_ = true;
  tape_record_byte_count_ = 0;
  tape_record_count_ = 0;
  tape_record_last_cycle_ = cycles_;
  tape_record_baud_ = 600;
}

void Machine::tape_stop_recording() { tape_recording_ = false; }

void Machine::tape_record_view(std::vector<TapeRecordView>& out) const {
  out.clear();
  out.reserve(tape_record_count_);
  for (std::size_t i = 0; i < tape_record_count_; ++i) {
    const std::size_t start = tape_record_starts_[i];
    const std::size_t end = i + 1 < tape_record_count_ ? tape_record_starts_[i + 1] : tape_record_byte_count_;
    out.push_back({tape_record_gaps_[i], std::span(tape_record_bytes_.data() + start, end - start)});
  }
}

void Machine::record_tape_byte(std::uint8_t value) {
  if (!tape_recording_ || !motor_on()) {
    return;
  }

  const std::uint64_t delta = cycles_ >= tape_record_last_cycle_ ? cycles_ - tape_record_last_cycle_ : 0;
  tape_record_last_cycle_ = cycles_;
  const std::uint64_t gap_ms = delta * 1000ull / static_cast<std::uint64_t>(cpu_hz());
  if (tape_record_count_ == 0) {
    // the first record's leader: from RECORD to the first byte, at most 20 s (the OS's own leader is about that)
    tape_record_starts_[0] = 0;
    tape_record_gaps_[0] = static_cast<std::uint16_t>(std::min<std::uint64_t>(gap_ms, kTapeFirstGapMs));
    tape_record_count_ = 1;
  } else if (gap_ms > 50) {
    if (tape_record_count_ >= kTapeRecordLimit) {
      tape_recording_ = false;
      return;
    }
    tape_record_starts_[tape_record_count_] = static_cast<std::uint32_t>(tape_record_byte_count_);
    tape_record_gaps_[tape_record_count_] = static_cast<std::uint16_t>(std::min<std::uint64_t>(gap_ms, 65535));
    ++tape_record_count_;
  }

  if (tape_record_byte_count_ >= kTapeByteLimit) {
    tape_recording_ = false;
    return;
  }
  tape_record_bytes_[tape_record_byte_count_] = value;
  ++tape_record_byte_count_;
  if (tape_record_byte_count_ >= kTapeByteLimit) {
    tape_recording_ = false;
  }

  // The serial clock: channels 3 and 4 joined (AUDCTL bit 3) with channel 3 on the 1.79 MHz clock (bit 5) count
  // AUDF3/AUDF4 + 7 cycles a half-bit (the OS's 600 baud: &05CC, 1,789,790 / (2 x 1,491) = 600.2). Otherwise 600.
  tape_record_baud_ = 600;
  if ((pokey_.audctl() & 0x28) == 0x28) {
    const std::uint32_t divisor =
        (static_cast<std::uint32_t>(pokey_.audf(2)) | (static_cast<std::uint32_t>(pokey_.audf(3)) << 8)) + 7;
    const std::uint32_t baud = (static_cast<std::uint32_t>(cpu_hz()) + divisor) / (2 * divisor);
    if (baud >= 50 && baud <= 19200) {
      tape_record_baud_ = static_cast<std::uint16_t>(baud);
    }
  }
}

// The tape moves while PLAY is down and the PIA's CA2 holds the motor on (low).
void Machine::update_tape() {
  const bool move = play_down_ && motor_on() && deck_.loaded();
  if (move != tape_moving_) {
    tape_moving_ = move;
    if (move) {
      deck_.play();
    } else {
      deck_.stop(false);
    }
  }
}

void Machine::run_cycle() {
  const bool halted = antic_.step(*this, gtia_);
  // ANTIC's NMI reaches the CPU's pin a cycle after the cycle it is raised in (Acid800's DLI timing)
  if (nmi_delay_ && --nmi_delay_ == 0) {
    cpu_.set_nmi(true);
    nmi_hold_ = 1;
  }
  if (antic_.take_nmi()) {
    nmi_delay_ = 1;
  }
  // (POKEY's IRQ reaches the CPU a cycle after IRQST shows it: Acid800's IRQ timing, IRQST to the IRQ's first
  // cycle 2-3 cycles)
  cpu_.set_irq(pokey_irq_ || pia_.irq_a() || pia_.irq_b());
  pokey_irq_ = pokey_.irq();
  if (!halted && antic_.wsync_releasing()) {
    // the held read happens on the first cycle from 105 that ANTIC leaves the CPU; the CPU goes on after it
    if (rdy_armed_) {
      cpu_.set_rdy(false);
      antic_.wsync_done();
      rdy_armed_ = false;
    } else {
      rdy_armed_ = true;
    }
  }
  if (!halted) {
    if (step_hook) {
      const bool starting = cpu_.sync() && !cpu_.rdy_pin();
      const std::uint16_t fetched = cpu_.address();
      cpu_.decode();
      if (starting) {
        if (cpu_.interrupting()) {
          hook_interrupt_ = true;
        } else {
          step_hook(fetched, hook_interrupt_);
          hook_interrupt_ = false;
        }
      }
      cpu_.access();
    } else {
      cpu_.tick();
    }
    if (nmi_hold_ > 0 && --nmi_hold_ == 0) {
      cpu_.set_nmi(false);
    }
  }
  if (antic_.wsync_assert_tick()) {
    cpu_.set_rdy(true);
  }
  pokey_.tick(synth_, frame_cycle_);
  std::uint8_t sent = 0;
  const bool did_send = pokey_.take_sent_byte(sent);
  sio_.tick(cycles_, !pia_.cb2(), did_send, sent);
  if (motor_on() != tape_moving_ && (play_down_ || tape_moving_)) {
    update_tape();
  }
  // the recorder's demodulated data and the devices' answers share SIO DATA IN (either can pull it low)
  const bool tape_level = !tape_moving_ || deck_.ear_bit(static_cast<std::int64_t>(cycles_));
  pokey_.set_serial_in(sio_.data_in() && tape_level);
  antic_.advance(gtia_);
  ++cycles_;
  ++frame_cycle_;
}

void Machine::execute_frame() {
  input_read = false;
  frame_cycle_ = 0;
  const std::uint64_t start = cycles_;
  for (;;) {
    run_cycle();
    if (antic_.take_frame_end()) {
      break;
    }
    if (frame_cycle_ > 200000) {
      break;  // (never: a frame is 29868 or 35568 cycles)
    }
  }
  last_frame_cycles_ = static_cast<std::int64_t>(cycles_ - start);
  const auto out = synth_.end_frame(frame_cycle_);
  audio_.assign(out.begin(), out.end());
}

void Machine::sync_state(emu::StateArchive& ar) {
  ar.section("Atari800Machine", 2, [&] {
    cpu_.sync_state(ar);
    antic_.sync_state(ar);
    gtia_.sync_state(ar);
    pokey_.sync_state(ar);
    pia_.sync_state(ar);
    synth_.sync_state(ar);
    sio_.sync_state(ar);
    deck_.sync_state(ar);
    if (ar.section_version() >= 2) {
      ar.sync("tape_recording", tape_recording_);
      ar.sync("tape_record_count", tape_record_count_);
      ar.sync("tape_record_byte_count", tape_record_byte_count_);
      ar.sync("tape_record_last_cycle", tape_record_last_cycle_);
      ar.sync("tape_record_baud", tape_record_baud_);
      ar.sync_array("tape_record_starts", std::span(tape_record_starts_));
      ar.sync_array("tape_record_gaps", std::span(tape_record_gaps_));
      ar.sync_array("tape_record_bytes", std::span(tape_record_bytes_));
      if (ar.is_reading()) {
        tape_record_byte_count_ = std::min(tape_record_byte_count_, kTapeByteLimit);
        tape_record_count_ = std::min(tape_record_count_, kTapeRecordLimit);
      }
    }
    ar.sync("play_down", play_down_);
    ar.sync("tape_moving", tape_moving_);
    ar.sync_vector("ram", ram_);
    ar.sync("bus", bus_);
    ar.sync("nmi_hold", nmi_hold_);
    ar.sync("rdy_armed", rdy_armed_);
    ar.sync("nmi_delay", nmi_delay_);
    ar.sync("pokey_irq", pokey_irq_);
    ar.sync("console", console_);
    ar.sync_array("sticks", std::span(sticks_));
    for (auto& t : triggers_) {
      ar.sync("trigger", t);
    }
    ar.sync("cycles", cycles_);
    bool has_cart = cart_.has_value();
    ar.sync("has_cart", has_cart);
    if (has_cart && cart_) {
      cart_->sync_state(ar);
    }
    if (ar.is_reading()) {
      update_map();
    }
  });
}

}  // namespace vitrine::cores::atari800
