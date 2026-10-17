// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Technical information from "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System
// (CC BY-NC-ND): facts only, cited by section (ACCC n.n). Hardware behaviour recorded by Arnold (Kevin
// Thacker; read for its findings, not ported) and his test programs, run on a 6128 Plus.

#include "cores/amstradcpc/machine.h"

#include <algorithm>

namespace vitrine::cores::cpc {

namespace {

// The unlock sequence's fixed part (ACCC 5.2: RQ00, 0, then these fourteen, STATE 205 to unlock and any
// other to lock, then ACQ - one more byte, any value - when unlocking).
constexpr std::array<std::uint8_t, 14> kUnlockSequence = {0xFF, 0x77, 0xB3, 0x51, 0xA8, 0xD4, 0x62,
                                                          0x39, 0x9C, 0x46, 0x2B, 0x15, 0x8A, 0xCD};

constexpr int kSpriteDataBase = 0x4000;  // 16 sprites of 16x16, a nibble a byte
constexpr int kSpriteAttrBase = 0x6000;  // 8 bytes a sprite: X (2), Y (2), magnification
constexpr int kPaletteBase = 0x6400;     // 32 entries of two bytes
constexpr int kPaletteEntries = 32;
constexpr int kPriAddress = 0x6800;
constexpr int kSpltAddress = 0x6801;
constexpr int kSsaAddress = 0x6802;      // high byte, then low at &6803
constexpr int kSscrAddress = 0x6804;
constexpr int kIvrAddress = 0x6805;
constexpr int kAnalogueBase = 0x6808;
constexpr int kDmaBase = 0x6C00;
constexpr int kDcsrAddress = 0x6C0F;
// Gate Array clocks between the CPU writing a sprite attribute and the pixels drawn with it (fitted to
// Roudoudou's sprites cartridge: the pieces left behind are about 2 and 10 pixels wide at x1 and x2).
constexpr int kSpriteWriteDelay = 10;

// What the analogue channels read with nothing plugged in (Arnold, confirmed on a 464 Plus and GX4000).
constexpr std::array<std::uint8_t, 8> kAnalogueIdle = {0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x00, 0x3F, 0x00};

// The ASIC's 12-bit equivalents of the 32 CPC hardware colours (R, G, B nibbles): the three CPC levels
// become 0, 6 and 15 (Arnold's asictest reads them back after ink writes on a 6128 Plus).
constexpr std::array<std::array<int, 3>, 32> kCpcColourToRgb12 = {{
    {6, 6, 6},   {6, 6, 6},   {0, 15, 6},  {15, 15, 6}, {0, 0, 6},   {15, 0, 6},  {0, 6, 6},   {15, 6, 6},
    {15, 0, 6},  {15, 15, 6}, {15, 15, 0}, {15, 15, 15}, {15, 0, 0},  {15, 0, 15}, {15, 6, 0},  {15, 6, 15},
    {0, 0, 6},   {0, 15, 6},  {0, 15, 0},  {0, 15, 15}, {0, 0, 0},   {0, 0, 15},  {0, 6, 0},   {0, 6, 15},
    {6, 0, 6},   {6, 15, 6},  {6, 15, 0},  {6, 15, 15}, {6, 0, 0},   {6, 0, 15},  {6, 6, 0},   {6, 6, 15},
}};

} // namespace

// X is 10 bits and Y 9, both wrapping; the magnification byte has X in bits 3-2 and Y in 1-0, each 1, 2
// or 4 times, and a sprite shows only when both are non-zero.
void Asic::decode_sprite(int i, const std::uint8_t* a) {
  const auto s = static_cast<std::size_t>(i);
  spr_x_[s] = (a[0] | (a[1] << 8)) & 0x3FF;
  spr_y_[s] = (a[2] | (a[3] << 8)) & 0x1FF;
  const int mag = a[4];
  const int xm = (mag >> 2) & 3, ym = mag & 3;
  if (xm != 0 && ym != 0) {
    spr_x_shift_[s] = xm - 1;
    spr_y_shift_[s] = ym - 1;
    spr_enabled_ |= 1 << i;
  } else {
    spr_enabled_ &= ~(1 << i);
  }
}

void Asic::decode_all_sprites() {
  pending_count_ = 0;
  for (int i = 0; i < kSpriteCount; ++i) {
    decode_sprite(i, page_.data() + (kSpriteAttrBase - kPageBase) + i * 8);
  }
}

// Brings the decoded sprites up to date for the pixel drawn at Gate Array clock `tick`. The clock
// restarts every frame, so a change queued near the end of one whose clock has gone back is applied.
void Asic::apply_sprite_changes(int tick) {
  int kept = 0;
  for (int n = 0; n < pending_count_; ++n) {
    const int due = pending_tick_[static_cast<std::size_t>(n)];
    if (due <= tick || due - tick > kSpriteWriteDelay) {
      decode_sprite(pending_sprite_[static_cast<std::size_t>(n)], pending_attr_.data() + n * 5);
      continue;
    }
    if (kept != n) {
      pending_tick_[static_cast<std::size_t>(kept)] = due;
      pending_sprite_[static_cast<std::size_t>(kept)] = pending_sprite_[static_cast<std::size_t>(n)];
      std::copy_n(pending_attr_.data() + n * 5, 5, pending_attr_.data() + kept * 5);
    }
    ++kept;
  }
  pending_count_ = kept;
}

void Asic::queue_sprite(int i) {
  if (pending_count_ == kPendingMax) {
    apply_sprite_changes(0x7FFFFFFF);
  }
  const int n = pending_count_++;
  pending_tick_[static_cast<std::size_t>(n)] = m_.ga.ga_clock_counter + kSpriteWriteDelay;
  pending_sprite_[static_cast<std::size_t>(n)] = i;
  std::copy_n(page_.data() + (kSpriteAttrBase - kPageBase) + i * 8, 5, pending_attr_.data() + n * 5);
}

// The sprite colour (1-15) at a sprite-grid position, or 0. `x` counts 16 a CRTC character from C0 = 0;
// `line` is C4 and C9 packed as PRI packs them. Sprite 0 has the highest priority; colour 0 is clear.
int Asic::sprite_pixel(int x, int line) const {
  int enabled = spr_enabled_;
  for (std::size_t i = 0; enabled != 0; ++i, enabled >>= 1) {
    if ((enabled & 1) == 0) {
      continue;
    }
    const int dy = (line - spr_y_[i]) & 0x1FF;
    if (dy >= (16 << spr_y_shift_[i])) {
      continue;
    }
    const int dx = (x - spr_x_[i]) & 0x3FF;
    if (dx >= (16 << spr_x_shift_[i])) {
      continue;
    }
    const int c = page_[static_cast<std::size_t>((kSpriteDataBase - kPageBase) + (static_cast<int>(i) << 8) +
                                                 ((dy >> spr_y_shift_[i]) << 4) + (dx >> spr_x_shift_[i]))] &
                  0x0F;
    if (c != 0) {
      return c;
    }
  }
  return 0;
}

// The vertical soft scroll lives in the CRTC, which owns the raster address it offsets.
void Asic::apply_soft_scroll() { m_.crtc.set_soft_scroll_rows((page_[kSscrAddress - kPageBase] >> 4) & 0x07); }

// ---- DMA sound: three channels, each a little program in base RAM that writes the PSG. Once a line,
// from the start of HSYNC, every enabled channel fetches one 16-bit instruction, then each executes
// (Arnold's DMA_PHASE_* machine, read for its findings). ----

void Asic::write_dma(int addr, std::uint8_t value) {
  if (addr == kDcsrAddress) {
    // a 1 written to an interrupt bit clears it; bits 0-2 are the channel enables
    dma_interrupts_ &= ~(value & 0x70);
    dma_enables_ = value & 0x07;
    m_.ga.refresh_interrupt();
    return;
  }
  const int channel = (addr - kDmaBase) >> 2;
  if (channel > 2) {
    return;
  }
  const auto c = static_cast<std::size_t>(channel);
  switch ((addr - kDmaBase) & 3) {
  case 0: dma_addr_[c] = (dma_addr_[c] & 0xFF00) | (value & 0xFE); break;
  case 1: dma_addr_[c] = (dma_addr_[c] & 0x00FF) | (value << 8); break;
  case 2:
    dma_prescale_[c] = value;
    dma_prescale_count_[c] = 0;
    break;
  default: break;
  }
}

void Asic::on_hsync_start() {
  if (dma_enables_ == 0) {
    return;
  }
  const int executing = dma_enables_;
  for (std::size_t i = 0; i < 3; ++i) {
    if ((dma_enables_ & ~dma_paused_ & (1 << i)) == 0) {
      continue;
    }
    const int a = dma_addr_[i] & 0xFFFE;
    dma_instruction_[i] = m_.fetch_screen_memory(static_cast<std::uint16_t>(a)) |
                          (m_.fetch_screen_memory(static_cast<std::uint16_t>(a + 1)) << 8);
    dma_addr_[i] = (a + 2) & 0xFFFF;
  }
  for (std::size_t i = 0; i < 3; ++i) {
    if ((executing & (1 << i)) == 0) {
      continue;
    }
    if ((dma_paused_ & (1 << i)) == 0) {
      execute(static_cast<int>(i));
    }
    // a paused channel counts its pause down here, PPR + 1 lines a unit
    if ((dma_paused_ & (1 << i)) != 0) {
      if (dma_prescale_count_[i] != 0) {
        --dma_prescale_count_[i];
      } else if (--dma_pause_count_[i] == 0) {
        dma_paused_ &= ~(1 << i);
      } else {
        dma_prescale_count_[i] = dma_prescale_[i];
      }
    }
  }
}

void Asic::execute(int channel) {
  const auto i = static_cast<std::size_t>(channel);
  const int instruction = dma_instruction_[i];
  const int opcode = (instruction >> 12) & 0x07;
  if (opcode == 0) {
    m_.dma_write((instruction >> 8) & 0x0F, instruction & 0xFF);  // LOAD R,D
    return;
  }
  if ((opcode & 1) != 0) {
    // PAUSE n: 0 is a NOP; otherwise n units of PPR + 1 lines
    const int n = instruction & 0x0FFF;
    if (n != 0) {
      dma_pause_count_[i] = n;
      dma_prescale_count_[i] = dma_prescale_[i];
      dma_paused_ |= 1 << channel;
    }
  }
  if ((opcode & 2) != 0) {
    // REPEAT n: the next instruction starts the loop
    dma_repeat_count_[i] = instruction & 0x0FFF;
    if (dma_repeat_count_[i] != 0) {
      --dma_repeat_count_[i];
    }
    dma_loop_start_[i] = dma_addr_[i] & 0xFFFE;
  }
  if ((opcode & 4) != 0) {
    // NOP, LOOP (bit 0), INT (bit 4), STOP (bit 5), in any combination
    if ((instruction & 0x0001) != 0 && dma_repeat_count_[i] != 0) {
      --dma_repeat_count_[i];
      dma_addr_[i] = dma_loop_start_[i];
    }
    if ((instruction & 0x0010) != 0) {
      dma_interrupts_ |= 1 << (6 - channel);
      m_.ga.refresh_interrupt();
    }
    if ((instruction & 0x0020) != 0) {
      dma_enables_ &= ~(1 << channel);
    }
  }
}

// The IM 2 vector for the interrupt being acknowledged, taken before anything is cleared: the raster
// interrupt gives 6; DMA channel 2 gives 0, channel 1 gives 2, channel 0 gives 4; IVR the top five bits.
void Asic::latch_interrupt_vector(bool raster) {
  int low = 0;
  if ((dma_interrupts_ & 0x40) != 0) {
    low = 4;
  }
  if ((dma_interrupts_ & 0x20) != 0) {
    low = 2;
  }
  if ((dma_interrupts_ & 0x10) != 0) {
    low = 0;
  }
  if (raster) {
    low = 6;
  }
  latched_vector_ = static_cast<std::uint8_t>((page_[kIvrAddress - kPageBase] & 0xF8) | low);
}

// A DMA interrupt acknowledged: unless IVR bit 0 is set, the highest-priority request clears itself.
void Asic::acknowledge_dma() {
  raster_acknowledged_ = 0;
  if ((page_[kIvrAddress - kPageBase] & 1) != 0) {
    return;
  }
  if ((dma_interrupts_ & 0x10) != 0) {
    dma_interrupts_ &= ~0x10;
  } else if ((dma_interrupts_ & 0x20) != 0) {
    dma_interrupts_ &= ~0x20;
  } else {
    dma_interrupts_ &= ~0x40;
  }
}

// A SPLT write reaches the split comparison a microsecond after the CPU makes it (Kevin Thacker's
// splittrig tests: every hardware range came out one microsecond early without the delay).
void Asic::catch_up_splt() {
  if (!splt_pending_ || m_.cpu.TotalExecutedCycles < splt_due_) {
    return;
  }
  splt_pending_ = false;
  splt_ = splt_written_;
}

// The address the next line starts from if this is the split line, or -1. SPLT compares C4 in bits 7-3
// (five bits of C4 only, so it wraps on a tall screen; confirmed on hardware) and C9 in bits 2-0.
int Asic::split_address_for(int c4, int c9) {
  catch_up_splt();
  if (splt_ == 0 || (((c4 & 0x1F) << 3) | (c9 & 0x07)) != splt_) {
    return -1;
  }
  return ((page_[kSsaAddress - kPageBase] << 8) | page_[kSsaAddress + 1 - kPageBase]) & 0x3FFF;
}

// Every write to the CRTC's register-select port. The mechanism syncs on a non-zero value followed by a
// zero, then matches the table; the byte after it may be anything (MAME's model, and ACCC 5.2 read with
// "RQ00, 0" as the sync pair). Dick Tracy counts a register down to 0 first and Switchblade sends a
// second zero after RQ00; both unlock this way.
void Asic::on_register_select_write(std::uint8_t value) {
  if (awaiting_acq_) {
    awaiting_acq_ = false;
    unlocked = true;
    ever_unlocked = true;
    seq_pos_ = 0;
    previous_write_ = value;
    return;
  }
  if (value == 0 && previous_write_ != 0) {
    seq_pos_ = 0;
    previous_write_ = value;
    return;
  }
  previous_write_ = value;
  if (value == kUnlockSequence[static_cast<std::size_t>(seq_pos_)]) {
    if (++seq_pos_ == static_cast<int>(kUnlockSequence.size())) {
      seq_pos_ = 0;
      awaiting_acq_ = true;
    }
    return;
  }
  // the table matched up to STATE, and STATE was not 205: the lock (no ACQ). A register page already
  // mapped stays mapped, though RMR2 can no longer move it.
  if (seq_pos_ == static_cast<int>(kUnlockSequence.size()) - 1) {
    unlocked = false;
  }
  seq_pos_ = 0;
}

// RMR2 (&A0-&BF with the ASIC unlocked): bits 4-3 both set map the register page in; otherwise they place
// the lower ROM at &0000, &4000 or &8000, and bits 2-0 choose its cartridge bank.
void Asic::on_rmr2_written(std::uint8_t value) {
  page_mapped = unlocked && (value & 0x18) == 0x18;
  lower_rom_bank = value & 0x07;
  const int position = (value >> 3) & 3;
  lower_rom_slot = position == 3 ? 0 : position;
  m_.refresh_paged_roms();
}

std::uint8_t Asic::read_page(std::uint16_t addr) {
  if (addr >= kDmaBase && addr <= kDcsrAddress) {
    return dcsr();  // every byte of &6C00-&6C0F reads DCSR
  }
  if (addr >= kAnalogueBase && addr < kAnalogueBase + 8) {
    return kAnalogueIdle[static_cast<std::size_t>(addr - kAnalogueBase)];
  }
  const bool sprite_data = addr < kSpriteDataBase + kSpriteCount * 256;
  const bool sprite_attr = addr >= kSpriteAttrBase && addr < kSpriteAttrBase + kSpriteCount * 8;
  const bool palette = addr >= kPaletteBase && addr < kPaletteBase + kPaletteEntries * 2;
  if (!(sprite_data || sprite_attr || palette)) {
    // nothing drives the bus there: the last byte the CPU read (Arnold's asicfloat, on a Plus)
    return m_.last_bus_read;
  }
  // a sprite's Y high byte reads back as its one bit, sign-extended (Arnold's asictest)
  if (sprite_attr && ((addr - kSpriteAttrBase) & 7) == 3) {
    return (page_[static_cast<std::size_t>(addr - kPageBase)] & 0x01) != 0 ? 0xFF : 0x00;
  }
  return page_[static_cast<std::size_t>(addr - kPageBase)];
}

void Asic::write_page(std::uint16_t addr, std::uint8_t value) {
  const auto offset = static_cast<std::size_t>(addr - kPageBase);
  // sprite pixels and the odd palette byte (green) are four bits wide (Caprice32, against testplus.cpr)
  if (addr < kSpriteDataBase + kSpriteCount * 256 ||
      (addr >= kPaletteBase && addr < kPaletteBase + kPaletteEntries * 2 && (addr & 1) != 0)) {
    value &= 0x0F;
  }
  page_[offset] = value;
  if (addr >= kPaletteBase && addr < kPaletteBase + kPaletteEntries * 2) {
    update_palette_entry((addr - kPaletteBase) / 2);
  } else if (addr == kSscrAddress) {
    apply_soft_scroll();
  } else if (addr == kSpltAddress) {
    catch_up_splt();  // one already due has reached the comparison by now
    splt_written_ = value;
    splt_pending_ = true;
    splt_due_ = m_.cpu.TotalExecutedCycles + 4;
  } else if (addr == kPriAddress) {
    m_.ga.refresh_interrupt();  // PRI on or off changes which request drives INT
  } else if (addr >= kSpriteAttrBase && addr < kSpriteAttrBase + kSpriteCount * 8) {
    queue_sprite((addr - kSpriteAttrBase) / 8);  // the page reads back at once; the picture a few pixels later
  } else if (addr >= kDmaBase && addr <= kDcsrAddress) {
    write_dma(addr, value);
  }
}

void Asic::write_cpc_ink(int pen, int hardware_colour) {
  const auto& c = kCpcColourToRgb12[static_cast<std::size_t>(hardware_colour & 0x1F)];
  const auto offset = static_cast<std::size_t>(kPaletteBase - kPageBase + pen * 2);
  page_[offset] = static_cast<std::uint8_t>((c[0] << 4) | c[2]);
  page_[offset + 1] = static_cast<std::uint8_t>(c[1]);
  update_palette_entry(pen);
}

// One palette entry (even byte: red high nibble, blue low; odd byte: green low) widened to 8 bits a
// channel by 17 (15 becomes 255), handed to the Gate Array, which owns what the renderer reads.
void Asic::update_palette_entry(int entry) {
  const auto offset = static_cast<std::size_t>(kPaletteBase - kPageBase + entry * 2);
  const std::uint32_t r = (page_[offset] >> 4) & 0x0F, b = page_[offset] & 0x0F, g = page_[offset + 1] & 0x0F;
  m_.ga.set_plus_pen_colour(entry, 0xFF000000u | (r * 17 << 16) | (g * 17 << 8) | (b * 17));
}

// A reset relocks the ASIC (a Plus runs the sequence on every boot).
void Asic::reset() {
  unlocked = false;
  page_mapped = false;
  awaiting_acq_ = false;
  seq_pos_ = 0;
  previous_write_ = 0;
  lower_rom_bank = 0;
  lower_rom_slot = 0;
  page_.fill(0);
  splt_ = splt_written_ = 0;
  splt_pending_ = false;
  decode_all_sprites();
  apply_soft_scroll();
  dma_addr_ = dma_prescale_ = dma_prescale_count_ = dma_pause_count_ = dma_repeat_count_ = dma_loop_start_ =
      dma_instruction_ = {};
  dma_enables_ = dma_paused_ = dma_interrupts_ = raster_acknowledged_ = 0;
  latched_vector_ = 0x06;
}

void Asic::sync_state(emu::StateArchive& ar) {
  ar.section("Asic", 1, [&] {
    ar.sync_array("page", std::span(page_));
    ar.sync("splt", splt_);
    ar.sync("splt_written", splt_written_);
    ar.sync("splt_pending", splt_pending_);
    ar.sync("splt_due", splt_due_);
    ar.sync("seq_pos", seq_pos_);
    ar.sync("previous_write", previous_write_);
    ar.sync("awaiting_acq", awaiting_acq_);
    ar.sync("unlocked", unlocked);
    ar.sync("page_mapped", page_mapped);
    ar.sync("lower_rom_bank", lower_rom_bank);
    ar.sync("lower_rom_slot", lower_rom_slot);
    ar.sync_array("dma_addr", std::span(dma_addr_));
    ar.sync_array("dma_prescale", std::span(dma_prescale_));
    ar.sync_array("dma_prescale_count", std::span(dma_prescale_count_));
    ar.sync_array("dma_pause_count", std::span(dma_pause_count_));
    ar.sync_array("dma_repeat_count", std::span(dma_repeat_count_));
    ar.sync_array("dma_loop_start", std::span(dma_loop_start_));
    ar.sync_array("dma_instruction", std::span(dma_instruction_));
    ar.sync("dma_enables", dma_enables_);
    ar.sync("dma_paused", dma_paused_);
    ar.sync("dma_interrupts", dma_interrupts_);
    ar.sync("raster_acknowledged", raster_acknowledged_);
    ar.sync("latched_vector", latched_vector_);
    // the decoded sprites run a few pixels behind the page while writes wait, so they are kept with them
    ar.sync_array("spr_x", std::span(spr_x_));
    ar.sync_array("spr_y", std::span(spr_y_));
    ar.sync_array("spr_x_shift", std::span(spr_x_shift_));
    ar.sync_array("spr_y_shift", std::span(spr_y_shift_));
    ar.sync("spr_enabled", spr_enabled_);
    ar.sync("pending_count", pending_count_);
    ar.sync_array("pending_tick", std::span(pending_tick_));
    ar.sync_array("pending_sprite", std::span(pending_sprite_));
    ar.sync_array("pending_attr", std::span(pending_attr_));
  });
  if (ar.is_reading()) {
    apply_soft_scroll();
  }
}

} // namespace vitrine::cores::cpc
