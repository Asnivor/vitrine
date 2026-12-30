// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/gb.c, BootROMs/dmg_boot.asm, BootROMs/cgb_boot.asm
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The chip when the power comes on, how its first program leaves it, and its state.

#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/old_game_palettes.h"
#include "devices/soc/game_boy/registers.h"

#include <algorithm>

namespace vitrine::devices {

using namespace gb;

namespace {

constexpr std::uint16_t kEntry = 0x0100;
constexpr std::uint16_t kLogo = 0x0104;
constexpr std::uint16_t kTitle = 0x0134;
constexpr unsigned kTitleSize = 16;
constexpr std::uint16_t kColorFlag = 0x0143;
constexpr std::uint16_t kNewMaker = 0x0144;
constexpr std::uint16_t kOldMaker = 0x014B;

// Marsaglia's xorshift, from a seed that isn't nought.
class Random {
public:
  explicit Random(std::uint32_t seed) : state_((seed + 1) * 0x9E3779B9U | 1U) {}

  std::uint8_t next() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return low8(state_ >> 11);
  }
  std::uint8_t mostly(bool high, int times) {
    std::uint8_t value = next();
    for (int time = 1; time < times; ++time) {
      value = high ? value | next() : value & next();
    }
    return value;
  }

private:
  std::uint32_t state_;
};

} // namespace

GameBoyChip::GameBoyChip(Model model, GameBoyCartridge& cartridge, StereoSynth& output, Registers registers)
    : model_(model), registers_(registers), cartridge_(&cartridge), output_(&output) {
  shown_.fill(kPanelOff);
  io_[kButtons] = 0xCF;
  io_[kLinkControl] = 0x7E;
  divider_ = 8;
  color_mode_ = objects_by_index_ = is_color();
}

void GameBoyChip::set_boot_rom(std::span<const std::uint8_t> rom) {
  std::copy_n(rom.begin(), std::min(rom.size(), boot_rom_.size()), boot_rom_.begin());
  has_boot_rom_ = !rom.empty();
}

void GameBoyChip::power_on(std::uint32_t seed) {
  GameBoyChip fresh(model_, *cartridge_, *output_, registers_);
  fresh.link_ = link_;
  fresh.partner_ = partner_;
  fresh.steps_ = steps_;
  fresh.boot_rom_ = boot_rom_;
  fresh.has_boot_rom_ = has_boot_rom_;
  fresh.volume_ = volume_;
  fresh.levels_ = levels_;
  fresh.sound_time_ = sound_time_;
  fresh.keys_ = keys_;
  fresh.keys_changed_ = true;
  fresh.picture_done_ = true;
  *this = fresh;
  for (std::size_t channel = 0; channel < kChannels; ++channel) {
    put_level(static_cast<Channel>(channel), 0);
  }
  if (registers_ == Registers::MegaDuck) { // its RAM comes up clear: Commin's 5 in 1 counts on that
    boot_done_ = true;
    return;
  }
  fill_memories(seed);
  if (!has_boot_rom_) {
    skip_boot_rom();
  }
}

// The cells come up at random, each chip's with leanings of its own.
void GameBoyChip::fill_memories(std::uint32_t seed) {
  Random random(seed);
  for (std::size_t at = 0; at < ram().size(); ++at) {
    if (model_ == Model::Super2) {
      ram_[at] = 0x55 ^ random.mostly(false, 3);
    } else {
      const bool leans = model_ == Model::Dmg || model_ == Model::Super;
      ram_[at] = leans ? random.mostly((at & 0x100) == 0, 2) : random.next();
    }
  }
  for (std::size_t at = 0; at < hram_.size(); ++at) {
    hram_[at] = is_color() ? random.next() : random.mostly((at & 1) != 0, 3);
  }
  if (is_color()) {
    for (std::size_t at = 0; at < background_palettes_.size(); ++at) {
      background_palettes_[at] = random.next();
      object_palettes_[at] = random.next();
    }
    return;
  }
  for (std::size_t at = 0; at < oam_.size(); ++at) {
    oam_[at] = random.mostly((at & 2) == 0, 3);
  }
  for (std::size_t at = kWaveRam; at < kWaveRamEnd; ++at) {
    io_[at] = random.mostly((at & 1) == 0, model_ == Model::Pocket ? 2 : 3);
  }
  io_[kDma] = io_[kObp0] = io_[kObp1] = 0xFF;
}

// As the first program leaves things: the logo in the video memory, its second tone died away, and the picture and the
// divider where they are by then.
void GameBoyChip::skip_boot_rom() {
  constexpr std::array<std::uint8_t, 8> kRegisteredMark = {0x3C, 0x42, 0xB9, 0xA5, 0xB9, 0xA5, 0x42, 0x3C};
  constexpr unsigned kLogoSize = 0x30;
  constexpr unsigned kLogoWidth = 12;
  constexpr unsigned kFirstRow = 0x1904;
  constexpr unsigned kMapWidth = 32;

  const auto run_for = [this](unsigned cycles) {
    for (unsigned done = 0; done < cycles; done += 4) {
      advance(4);
    }
  };
  write_register(kNr52, 0x80);
  write_register(kNr11, 0x80);
  write_register(kNr12, 0xF3);
  write_register(kNr50, 0x77);
  write_register(kNr13, 0xC1);
  write_register(kNr14, 0x87); // unheard here, as no side is chosen yet

  if (is_color()) {
    for (std::size_t at = 0; at < 16; ++at) {
      io_[kWaveRam + at] = (at & 1) != 0 ? 0xFF : 0x00;
    }
    ram_bank_ = 1;
    io_[kRamBank] = 0xF8;
  } else {
    // Each nibble of the cartridge's logo is a line of four dots, doubled both ways.
    unsigned to = 0x10;
    for (unsigned at = 0; at < kLogoSize; ++at) {
      const std::uint8_t byte = cartridge_->peek(low16(kLogo + at));
      for (const unsigned nibble : {unsigned{byte} >> 4, byte & 0x0FU}) {
        unsigned wide = 0;
        for (unsigned bit = 0; bit < 4; ++bit) {
          wide |= (nibble >> bit & 1) * (3U << bit * 2);
        }
        vram_[to] = vram_[to + 2] = low8(wide);
        to += 4;
      }
    }
    for (const std::uint8_t line : kRegisteredMark) {
      vram_[to] = line;
      to += 2;
    }
    for (unsigned column = 0; column < kLogoWidth; ++column) {
      vram_[kFirstRow + column] = low8(column + 1);
      vram_[kFirstRow + kMapWidth + column] = low8(column + 1 + kLogoWidth);
    }
    vram_[kFirstRow + kLogoWidth] = low8(2 * kLogoWidth + 1);
  }

  write_register(kBgp, 0xFC);
  write_register(kLcdc, 0x91);
  // Until the tone has died away, which takes 42 pictures, and as far into the next as the program ends.
  constexpr unsigned kPictures = 46;
  const bool compatible = (cartridge_->peek(kColorFlag) & 0x80) == 0;
  const ProgramEnd& end = !is_color() ? kFirstEnd : compatible ? kCompatibleEnd : kColorEnd;
  run_for(kPictures * kFrameCycles + end.picture);
  write_register(kNr51, 0xF3);
  io_[kRequests] = kVblankRequest;

  if (is_color()) {
    const std::uint8_t flag = cartridge_->peek(kColorFlag);
    color_mode_ = (flag & 0x80) != 0;
    io_[kColorMode] = color_mode_ ? flag : std::uint8_t{4};
    background_palettes_.fill(0xFF);
    for (std::size_t at = 1; at < background_palettes_.size(); at += 2) {
      background_palettes_[at] = 0x7F;
    }
    r_ = {0x1180, 0x0000, 0xFF56, 0x000D, 0xFFFE, kEntry};
    if (!color_mode_) {
      objects_by_index_ = false;
      io_[kObjPriority] = 1;
      choose_compatible_palettes();
      io_[kButtons] = 0xFF; // it looked at the cross for the player's choice, and has neither half chosen now
    }
    io_[kBgPaletteIndex] = color_mode_ ? 0xC0 : 0x88;
    io_[kObjPaletteIndex] = color_mode_ ? 0x81 : 0x90;
  } else {
    unsigned sum = 0; // of the header, which leaves its traces in the flags
    for (unsigned at = kTitle; at < 0x014D; ++at) {
      sum += cartridge_->peek(low16(at));
    }
    if (is_super()) {
      r_ = {low16(model_ == Model::Super2 ? 0xFF00U : 0x0100U), 0x0014, 0x0000, 0xC060, 0xFFFE, kEntry};
    } else {
      r_ = {low16((model_ == Model::Pocket ? 0xFF00U : 0x0100U) | (low8(sum) != 0 ? 0xB0U : 0x80U)),
            0x0013,
            0x00D8,
            0x014D,
            0xFFFE,
            kEntry};
    }
  }
  divider_ = end.divider;
  sound_.divider = end.sound_step;
  boot_done_ = true;
}

GameBoyChip::OldGameChoice GameBoyChip::old_game_choice() const {
  const auto at = [this](unsigned address) { return cartridge_->peek(low16(address)); };
  OldGameChoice choice;
  const std::uint8_t maker = at(kOldMaker);
  if (maker != 1 && (maker != 0x33 || at(kNewMaker) != '0' || at(kNewMaker + 1) != '1')) {
    return choice; // not Nintendo's
  }
  for (unsigned letter = 0; letter < kTitleSize; ++letter) {
    choice.title_sum += at(kTitle + letter);
  }
  for (std::size_t index = 0; index < kTitlePalettes.size(); ++index) {
    if (kTitlePalettes[index].sum == low8(choice.title_sum) &&
        (index < kFirstWithLetter ||
         static_cast<std::uint8_t>(kFourthLetters[index - kFirstWithLetter]) == at(kTitle + 3))) {
      choice.combination = kTitlePalettes[index].combination;
      break;
    }
  }
  return choice;
}

GameBoyChip::OldGameColors GameBoyChip::old_game_colors(unsigned combination) {
  const auto& chosen = kPaletteCombinations[combination];
  OldGameColors colors{};
  for (std::size_t color = 0; color < 4; ++color) {
    colors[color] = kPaletteColors[chosen[2] + color];
    colors[4 + color] = kPaletteColors[chosen[0] + color];
    colors[8 + color] = kPaletteColors[chosen[1] + color];
  }
  return colors;
}

void GameBoyChip::choose_compatible_palettes() {
  const OldGameChoice choice = old_game_choice();
  const OldGameColors colors = old_game_colors(choice.combination);
  const auto put = [](std::array<std::uint8_t, 0x40>& palettes, std::size_t to, std::uint16_t value) {
    palettes[to * 2] = low8(value);
    palettes[to * 2 + 1] = low8(value >> 8U);
  };
  for (std::size_t color = 0; color < 4; ++color) {
    put(background_palettes_, color, colors[color]);
    put(object_palettes_, color, colors[4 + color]);
    put(object_palettes_, 4 + color, colors[8 + color]);
  }
  r_ = {0x1180, static_cast<std::uint16_t>(low8(choice.title_sum) << 8), 0x0008, 0x007C, 0xFFFE, kEntry};
}

// ---- state ----
void GameBoyChip::sync_state(emu::StateArchive& archive) {
  archive.section("game_boy_chip", 1, [&] {
    sync_processor(archive);
    sync_video(archive);
    sync_sound(archive);
  });
}

void GameBoyChip::sync_processor(emu::StateArchive& archive) {
  archive.sync_array("r", std::span(r_));
  archive.sync("interrupts", interrupts_);
  archive.sync("toggle_interrupts", toggle_interrupts_);
  archive.sync("interrupt_enable", interrupt_enable_);
  archive.sync("halted", halted_);
  archive.sync("just_halted", just_halted_);
  archive.sync("halt_fault", halt_fault_);
  archive.sync("stopped", stopped_);
  archive.sync("interrupted", interrupted_);
  archive.sync("pending", pending_);
  archive.sync("address_bus", address_bus_);
  archive.sync_array("ram", ram());
  archive.sync_array("vram", video_ram());
  archive.sync_array("oam", std::span(oam_));
  archive.sync_array("hram", std::span(hram_));
  archive.sync_array("io", std::span(io_));
  archive.sync("ram_bank", ram_bank_);
  archive.sync("vram_bank", vram_bank_);
  archive.sync("boot_done", boot_done_);
  archive.sync("color_mode", color_mode_);
  archive.sync("cartridge_bus", cartridge_bus_);
  archive.sync("bus_held", bus_held_);
  archive.sync("dma_to", dma_to_);
  archive.sync("dma_from", dma_from_);
  archive.sync("dma_cycles", dma_cycles_);
  archive.sync("dma_part", dma_part_);
  archive.sync("dma_restarting", dma_restarting_);
  archive.sync("dma_conflict", dma_conflict_);
  archive.sync("dma_conflict_address", dma_conflict_address_);
  archive.sync("video_dma_on", video_dma_on_);
  archive.sync("video_dma_by_line", video_dma_by_line_);
  archive.sync("video_dma_on_wake", video_dma_on_wake_);
  archive.sync("video_dma_blocks", video_dma_blocks_);
  archive.sync("video_dma_from", video_dma_from_);
  archive.sync("video_dma_to", video_dma_to_);
  archive.sync("double_speed", double_speed_);
  archive.sync("speed_halt", speed_halt_);
  archive.sync("speed_countdown", speed_countdown_);
  archive.sync("speed_freeze", speed_freeze_);
  archive.sync("speed_alignment", speed_alignment_);
  archive.sync("divider", divider_);
  archive.sync("divider_cycles", divider_cycles_);
  archive.sync("divider_state", divider_state_);
  archive.sync("timer_reload", timer_reload_);
  archive.sync("link_clock", link_clock_);
  archive.sync("link_mask", link_mask_);
  archive.sync("link_count", link_count_);
  archive.sync("keys", keys_);
  archive.sync("keys_changed", keys_changed_);
  archive.sync("button_delay", button_delay_);
  archive.sync("button_select", button_select_);
  archive.sync("polled", polled_);
}

void GameBoyChip::sync_video(emu::StateArchive& archive) {
  const auto sync_fifo = [&archive](Fifo& fifo) {
    for (Pixel& pixel : fifo.pixels) {
      archive.sync("color", pixel.color);
      archive.sync("palette", pixel.palette);
      archive.sync("priority", pixel.priority);
      archive.sync("behind", pixel.behind);
    }
    archive.sync("first", fifo.first);
    archive.sync("size", fifo.size);
    fifo.first %= Fifo::kLength;
  };
  archive.sync("video_ticks", video_ticks_);
  archive.sync("video_state", video_state_);
  archive.sync("since_picture", since_picture_);
  archive.sync("repeat_countdown", repeat_countdown_);
  archive.sync("panel_just_on", panel_just_on_);
  archive.sync("line", line_);
  archive.sync("compared_line", compared_line_);
  archive.sync("interrupt_mode", interrupt_mode_);
  archive.sync("stat_line", stat_line_);
  archive.sync("lyc_line", lyc_line_);
  archive.sync("oam_read_blocked", oam_read_blocked_);
  archive.sync("vram_read_blocked", vram_read_blocked_);
  archive.sync("oam_write_blocked", oam_write_blocked_);
  archive.sync("vram_write_blocked", vram_write_blocked_);
  archive.sync("palettes_blocked", palettes_blocked_);
  archive.sync("video_oam_blocked", video_oam_blocked_);
  archive.sync("video_vram_blocked", video_vram_blocked_);
  archive.sync("video_palettes_blocked", video_palettes_blocked_);
  archive.sync("line_cycles", line_cycles_);
  archive.sync("x", x_);
  archive.sync("panel_x", panel_x_);
  sync_fifo(background_);
  sync_fifo(objects_);
  archive.sync("fetch_state", fetch_state_);
  archive.sync("tile", tile_);
  archive.sync("tile_attributes", tile_attributes_);
  archive.sync_array("tile_data", std::span(tile_data_));
  archive.sync("tile_line", tile_line_);
  archive.sync("tile_address", tile_address_);
  archive.sync("tile_index_address", tile_index_address_);
  archive.sync("tile_low_area", tile_low_area_);
  archive.sync("select_fault_data", select_fault_data_);
  archive.sync("cpu_video_bus", cpu_video_bus_);
  archive.sync("window_line", window_line_);
  archive.sync("window_x", window_x_);
  archive.sync("window_line_reached", window_line_reached_);
  archive.sync("window_active", window_active_);
  archive.sync("window_starts", window_starts_);
  archive.sync("window_check_due", window_check_due_);
  archive.sync("window_just_checked", window_just_checked_);
  archive.sync("window_check_phase", window_check_phase_);
  archive.sync("window_fault", window_fault_);
  archive.sync("window_166", window_166_);
  archive.sync("no_window_pixel", no_window_pixel_);
  archive.sync("extra_pixel", extra_pixel_);
  archive.sync("fine_scrolled", fine_scrolled_);
  archive.sync("late_hblank_interrupt", late_hblank_interrupt_);
  archive.sync_array("object_index", std::span(object_index_));
  archive.sync_array("object_x", std::span(object_x_));
  archive.sync_array("object_y", std::span(object_y_));
  archive.sync("object_count", object_count_);
  archive.sync("line_objects", line_objects_);
  archive.sync("search", search_);
  archive.sync("oam_row", oam_row_);
  archive.sync_array("oam_bus", std::span(oam_bus_));
  archive.sync_array("object_data", std::span(object_data_));
  archive.sync("object_address", object_address_);
  archive.sync("object_fetching", object_fetching_);
  archive.sync("object_aborted", object_aborted_);
  archive.sync("objects_by_index", objects_by_index_);
  archive.sync_array("background_palettes", std::span(background_palettes_));
  archive.sync_array("object_palettes", std::span(object_palettes_));
  archive.sync_array("drawn", std::span(drawn_));
  archive.sync_array("shown", std::span(shown_));
  archive.sync("picture_done", picture_done_);
}

void GameBoyChip::sync_sound(emu::StateArchive& archive) {
  const auto sync_envelope = [&archive](auto& unit) {
    archive.sync("volume", unit.volume);
    archive.sync("envelope_count", unit.envelope_count);
    archive.sync("locked", unit.envelope.locked);
    archive.sync("clock", unit.envelope.clock);
    archive.sync("should_lock", unit.envelope.should_lock);
  };
  archive.sync("sound_enabled", sound_.enabled);
  archive.sync("sound_cycles", sound_.cycles);
  archive.sync_array("samples", std::span(sound_.samples));
  for (bool& active : sound_.active) {
    archive.sync("active", active);
  }
  archive.sync("sound_divider", sound_.divider);
  archive.sync("half", sound_.half);
  archive.sync("sweep_countdown", sound_.sweep_countdown);
  archive.sync("sweep_calculate", sound_.sweep_calculate);
  archive.sync("sweep_reload", sound_.sweep_reload);
  archive.sync("sweep_addend", sound_.sweep_addend);
  archive.sync("sweep_shadow", sound_.sweep_shadow);
  archive.sync("unshifted_sweep", sound_.unshifted_sweep);
  archive.sync("sweep_done_at_once", sound_.sweep_done_at_once);
  archive.sync("restart_hold", sound_.restart_hold);
  archive.sync("completed_addend", sound_.completed_addend);
  for (Square& square : sound_.square) {
    sync_envelope(square);
    archive.sync("length", square.length);
    archive.sync("index", square.index);
    archive.sync("suppressed", square.suppressed);
    archive.sync("countdown", square.countdown);
    archive.sync("period", square.period);
    archive.sync("length_enabled", square.length_enabled);
    archive.sync("delay", square.delay);
    archive.sync("did_tick", square.did_tick);
    archive.sync("just_reloaded", square.just_reloaded);
    archive.sync("clock_active", square.clock_active);
    archive.sync("duty_output", square.duty_output);
  }
  Wave& wave = sound_.wave;
  archive.sync("wave_enabled", wave.enabled);
  archive.sync("wave_length", wave.length);
  archive.sync("wave_shift", wave.shift);
  archive.sync("wave_period", wave.period);
  archive.sync("wave_length_enabled", wave.length_enabled);
  archive.sync("wave_countdown", wave.countdown);
  archive.sync("wave_index", wave.index);
  archive.sync("wave_byte", wave.byte);
  archive.sync("wave_just_read", wave.just_read);
  archive.sync("wave_pulsed", wave.pulsed);
  archive.sync("wave_faulty_read", wave.faulty_read);
  Noise& noise = sound_.noise;
  sync_envelope(noise);
  archive.sync("noise_length", noise.length);
  archive.sync("noise_lfsr", noise.lfsr);
  archive.sync("noise_narrow", noise.narrow);
  archive.sync("noise_countdown", noise.countdown);
  archive.sync("noise_counter", noise.counter);
  archive.sync("noise_length_enabled", noise.length_enabled);
  archive.sync("noise_alignment", noise.alignment);
  archive.sync("noise_output", noise.output);
  archive.sync("noise_did_step", noise.did_step);
  archive.sync("noise_just_reloaded", noise.just_reloaded);
  archive.sync("noise_delayed_start", noise.delayed_start);
  archive.sync("noise_counting", noise.counting);
  archive.sync("noise_background_counting", noise.background_counting);
  archive.sync("noise_stepped_narrow", noise.stepped_narrow);
  archive.sync("noise_bit_7_before", noise.bit_7_before);
  archive.sync("noise_started_without_dac", noise.started_without_dac);
  archive.sync("noise_feedback", noise.feedback);
  archive.sync("skip_event", sound_.skip_event);
  archive.sync("envelope_pending", sound_.envelope_pending);
  archive.sync("sound_time", sound_time_);
  for (std::array<int, 2>& level : levels_) {
    archive.sync_array("level", std::span(level));
  }
}

} // namespace vitrine::devices
