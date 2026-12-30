// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2018 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) @ 939e65233b
//               src/ted_main.cpp, src/ted_read.cpp, src/ted_write.cpp,
//   src/ted_snd.cpp, src/ted_init.cpp and src/render.cpp, GPL-2.0-or-later (see ted7360.h).
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The TED's cycle (included by ted7360.h).

#pragma once

namespace vitrine::devices {

namespace ted7360_detail {

// The sound's output stage: two samples' sum (0-150) to the level, as measured (plus4emu's table).
inline constexpr std::int16_t kSoundDistortion[301] = {
    0,     66,    135,   205,   276,   347,   419,   491,   563,   635,   708,   781,   854,   927,   1000,
    1073,  1146,  1219,  1293,  1366,  1440,  1513,  1587,  1660,  1734,  1808,  1882,  1955,  2029,  2103,
    2177,  2251,  2325,  2399,  2473,  2547,  2621,  2695,  2770,  2844,  2918,  2992,  3067,  3141,  3215,
    3290,  3364,  3438,  3513,  3587,  3662,  3737,  3811,  3886,  3961,  4035,  4110,  4185,  4260,  4334,
    4409,  4484,  4559,  4634,  4709,  4784,  4860,  4935,  5010,  5085,  5160,  5236,  5311,  5387,  5462,
    5537,  5613,  5689,  5764,  5840,  5916,  5991,  6067,  6143,  6219,  6295,  6371,  6447,  6523,  6599,
    6675,  6752,  6828,  6904,  6981,  7057,  7134,  7210,  7287,  7364,  7440,  7517,  7594,  7671,  7748,
    7825,  7902,  7979,  8056,  8134,  8211,  8288,  8366,  8443,  8521,  8599,  8676,  8754,  8832,  8910,
    8988,  9066,  9144,  9222,  9300,  9379,  9457,  9536,  9614,  9693,  9771,  9850,  9929,  10008, 10087,
    10166, 10245, 10324, 10403, 10482, 10562, 10641, 10721, 10801, 10880, 10960, 11040, 11120, 11200, 11280,
    11360, 11440, 11521, 11601, 11682, 11762, 11843, 11924, 12005, 12085, 12166, 12248, 12329, 12410, 12491,
    12573, 12654, 12736, 12818, 12900, 12981, 13063, 13146, 13228, 13310, 13392, 13475, 13557, 13640, 13723,
    13805, 13888, 13971, 14055, 14138, 14221, 14304, 14388, 14472, 14555, 14639, 14723, 14807, 14891, 14975,
    15060, 15144, 15228, 15313, 15398, 15483, 15568, 15653, 15738, 15823, 15908, 15994, 16079, 16165, 16251,
    16337, 16423, 16509, 16595, 16681, 16768, 16854, 16941, 17028, 17115, 17202, 17289, 17376, 17464, 17551,
    17639, 17726, 17814, 17902, 17990, 18078, 18167, 18255, 18344, 18432, 18521, 18610, 18699, 18788, 18877,
    18967, 19056, 19146, 19236, 19326, 19416, 19506, 19596, 19687, 19777, 19868, 19959, 20049, 20141, 20232,
    20323, 20414, 20506, 20598, 20690, 20782, 20874, 20966, 21058, 21151, 21244, 21336, 21429, 21522, 21615,
    21709, 21802, 21896, 21990, 22084, 22178, 22272, 22366, 22461, 22555, 22650, 22745, 22840, 22935, 23030,
    23126, 23222, 23317, 23413, 23509, 23606, 23702, 23798, 23895, 23992, 24089, 24186, 24283, 24381, 24478,
    24576};

// The registers as the chip powers up (plus4emu's).
inline constexpr std::uint8_t kRegisterInit[32] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1B, 0x08, 0xFF, 0x04, 0xA0,
                                                   0x00, 0xFF, 0xFF, 0x00, 0x00, 0x7C, 0x00, 0xC4, 0x01, 0x07, 0x80,
                                                   0x80, 0x80, 0x80, 0x80, 0xFF, 0xE8, 0xFE, 0xE0, 0xC8, 0x80};

} // namespace ted7360_detail

template <class Bus>
void Ted7360<Bus>::init_registers() {
  cycle_count = 0;
  videoColumn = 100;
  rom_selected_ = true;
  for (int i = 0; i < 32; ++i) {
    tedRegisters[static_cast<std::size_t>(i)] = ted7360_detail::kRegisterInit[i];
  }
  render_mode_ = Render::CharStd;
  current_render_ = Render::Border;
  videoLine = 224;
  characterLine = 0;
  characterPosition = savedCharacterPosition = characterPositionReload = 0;
  characterColumn = 0;
  dmaPosition = dmaPositionReload = 0x03FF;
  dmaBaseAddr = bitmap_base_addr = charset_base_addr = 0;
  cursor_position = 0x03FF;
  ted_disabled = false;
  flashState = 0;
  renderWindow = incrementingCharacterLine = false;
  bitmapAddressDisableFlags = 0x03;
  displayWindow = displayActive = false;
  videoOutputFlags = 0x30;
  vsyncFlags = 0;
  timer1_run = timer2_run = timer3_run = true;
  timer1_state = timer1_reload_value = timer2_state = timer3_state = 0;
  soundChannel1Cnt = soundChannel1Reload = 0x03FF;
  soundChannel2Cnt = soundChannel2Reload = 0x03FF;
  prvSoundChannel1Overflow = prvSoundChannel2Overflow = false;
  soundChannel1Decay = soundChannel2Decay = kSoundDecayCycles;
  soundChannel1State = soundChannel2State = 1;
  soundChannel2NoiseState = 0xFF;
  prvCycleCount = 0;
  soundFlags = soundVolume = soundOutput = prvSoundOutput = 0;
  attr_buf.fill(0);
  attr_buf_tmp.fill(0);
  char_buf.fill(0);
  videoShiftRegisterEnabled = false;
  videoMode = 0;
  characterMask = 0x7F;
  colorRegisters.fill(0x80);
  shiftRegisterCharacter = currentCharacter = nextCharacter = {};
  horizontalScroll = 0;
  verticalScroll = 3;
  dmaEnabled = false;
  savedVideoLineDelay1 = 223;
  singleClockModeFlags = 0;
  externalFetchSingleClockFlag = true;
  dmaFlags = 0;
  dmaActive = incrementingDMAPosition = incrementingCharacterPosition = false;
  cpuHaltedFlag = false;
  cpu_running_ = true;
  singleClockCycleLength = 20;
  delayedEvents0 = delayedEvents1 = 0;
  savedVideoLine = 224;
  videoInterruptLine = 0;
  prvVideoInterruptState = false;
  prvCharacterLine = 0;
  data_bus = 0xFF;
  dramRefreshAddrL = 0;
  keyboard_select = 0xFFFF;
  beam_x_ = beam_y_ = 0;
  vsync_seen_ = frame_done_ = false;
  bus_.ted_irq(false);
}

// ---- the cycle ----

template <class Bus>
void Ted7360<Bus>::clock() {
  characterPosition = 0x03FF;
  if (incrementingCharacterPosition) {
    savedCharacterPosition = (savedCharacterPosition + 1) & 0x03FF;
    characterPosition = savedCharacterPosition;
  }
  if (!ted_disabled) {
    even_half();
  } else {
    freeze_half(false);
  }
  // the horizontal position (reads are a cycle late)
  tedRegisters[0x1E] = videoColumn;
  videoColumn |= 0x01;

  if (delayedEvents1 != 0) {
    const std::uint32_t d = delayedEvents1;
    delayedEvents1 = 0;
    process_delayed_events(d);
  }
  if (!ted_disabled) {
    odd_half();
  } else {
    freeze_half(true);
  }
  // the sound generators every fourth single cycle (221 kHz)
  if (cycle_count == 0) {
    calculate_sound_output();
    cycle_count = 4;
  }
  --cycle_count;
  tedRegisters[0x1E] = videoColumn;
  if (!ted_disabled) {
    videoColumn = static_cast<std::uint8_t>(videoColumn != 113 ? videoColumn + 1 : 0);
  }
  videoColumn &= 0x7E;
}

template <class Bus>
void Ted7360<Bus>::freeze_half(bool odd) {
  beam_column();  // (the television runs on, its line free)
  if (!odd) {
    stop_dma(delayedEvents0);
    dmaActive = false;
    cpuHaltedFlag = false;
    cpu_running_ = true;
    if (delayedEvents0 != 0) {
      const std::uint32_t d = delayedEvents0;
      delayedEvents0 = 0;
      process_delayed_events(d);
    }
    bus_.ted_half(false);
    bus_.cpu_cycle(false);
    if (incrementingDMAPosition) {
      dmaPosition = (dmaPosition + 1) & 0x03FF;
    }
    render_blank(horizontalScroll);
  } else {
    bus_.ted_half(true);
    if (singleClockModeFlags == 0) {
      bus_.cpu_cycle(false);
    } else {
      idle_memory_read();
    }
    render_blank(static_cast<int>(horizontalScroll) - 4);
  }
  // (blanked, the chip stopped)
  const int x = beam_x_ - 1;
  if (x >= 0 && x < kFlagsStride) {
    auto& f = flags_[static_cast<std::size_t>(beam_y_) * kFlagsStride + static_cast<std::size_t>(x)];
    f = static_cast<std::uint8_t>((f & 0x01) | 0x30);
  }
}

template <class Bus>
void Ted7360<Bus>::even_half() {
  std::uint32_t delayedEvents = delayedEvents0;
  delayedEvents0 = 0;
  switch (videoColumn) {
    case 0:  // start of the display (40 columns)
      if (displayWindow && (tedRegisters[0x07] & 0x08) != 0) {
        displayActive = true;
        select_render_function();
      }
      break;
    case 2:  // start of the display (38 columns)
      if (displayWindow && (tedRegisters[0x07] & 0x08) == 0) {
        displayActive = true;
        select_render_function();
      }
      break;
    case 38:  // equalisation pulse 1 starts
      if (vsyncFlags != 0) {
        videoOutputFlags = static_cast<std::uint8_t>((videoOutputFlags | 0x80) ^ (vsyncFlags & 0x80));
        select_render_function();
      }
      break;
    case 72:
      if (incrementingDMAPosition) {
        delayedEvents0 |= kStopIncrementingDmaPosition;
      }
      if (renderWindow) {
        if (characterLine == 6) {
          delayedEvents0 |= kLatchDmaPosition;
        }
        if (prvCharacterLine == 6 && (bitmapAddressDisableFlags & 0x02) == 0) {
          delayedEvents0 |= kLatchCharacterPosition;
        }
      }
      break;
    case 74:  // the DRAM refresh starts
      delayedEvents0 |= kDramRefreshOn;
      externalFetchSingleClockFlag = false;
      dmaFlags = dmaFlags & 0x03;
      incrementingCharacterPosition = false;
      break;
    case 76:
      bitmapAddressDisableFlags = bitmapAddressDisableFlags | 0x01;
      stop_dma(delayedEvents);  // the DMA ends
      stop_dma(delayedEvents0);
      dmaActive = false;
      cpuHaltedFlag = false;
      cpu_running_ = true;
      break;
    case 78:  // end of the display (38 columns)
      if ((tedRegisters[0x07] & 0x08) == 0) {
        displayActive = false;
        select_render_function();
      }
      videoShiftRegisterEnabled = false;
      break;
    case 80:  // end of the display (40 columns)
      if ((tedRegisters[0x07] & 0x08) != 0) {
        displayActive = false;
        select_render_function();
      }
      break;
    case 84:  // the DRAM refresh ends
      delayedEvents0 |= kDramRefreshOff;
      break;
    case 88:  // horizontal blanking
      videoOutputFlags |= 0x20;
      current_render_ = Render::Blank;
      break;
    case 90:  // horizontal sync
      if (vsyncFlags == 0) {
        videoOutputFlags |= 0x80;
        current_render_ = Render::Blank;
      }
      break;
    case 96:  // the line number increments
      delayedEvents0 |= kIncrementVideoLine;
      break;
    case 98:  // end of the screen
      if (savedVideoLineDelay1 == ((videoOutputFlags & 0x01) != 0 ? 261 : 311)) {
        videoLine = 0x01FF;
        characterPosition = 0;
        savedCharacterPosition = 0;
        characterPositionReload = 0;
        delayedEvents1 |= kUpdateCharPosReloadRegisters;
        dramRefreshAddrL = 0;
      }
      if (incrementingCharacterLine) {
        delayedEvents0 |= kIncrementVerticalSub;
      }
      if (vsyncFlags == 0) {  // the horizontal sync ends
        videoOutputFlags &= 0x7D;
        select_render_function();
      }
      if ((videoOutputFlags & 0x10) == 0) {  // the burst starts
        videoOutputFlags |= 0x08;
      }
      break;
    case 100:  // the external fetch's single clock starts
      externalFetchSingleClockFlag = true;
      if (renderWindow) {
        delayedEvents0 |= kSingleClockModeOn;
      }
      if (vsyncFlags != 0) {  // equalisation pulse 2 ends
        videoOutputFlags = static_cast<std::uint8_t>((videoOutputFlags & 0x7F) | (vsyncFlags & 0x80));
        select_render_function();
      }
      break;
    case 102:  // DMA enabled, or started
      dmaFlags = dmaFlags | 0x80;
      characterColumn = characterColumn == 40 ? 0x3C : characterColumn;
      if (dmaEnabled && (savedVideoLineDelay1 & 7) == static_cast<int>(verticalScroll)) {
        // a new DMA at character line 7
        stop_dma(delayedEvents0);
        dmaActive = true;
        start_dma(delayedEvents);
        dmaFlags = dmaFlags | 0x01;
        dmaBaseAddr = dmaBaseAddr & 0xF800;
      } else if ((dmaFlags & 0x02) != 0) {
        // the attributes read in the line before: the characters now
        stop_dma(delayedEvents0);
        dmaActive = true;
        start_dma(delayedEvents);
        dmaBaseAddr = dmaBaseAddr | 0x0400;
      }
      break;
    case 104:  // the burst ends
      videoOutputFlags &= 0xF5;
      break;
    case 106:  // the horizontal blanking ends
      videoOutputFlags &= 0xDD;
      select_render_function();
      break;
    case 108:  // the DMA position, and the character position
      if (renderWindow) {
        if (incrementingDMAPosition) {
          dmaPositionReload = dmaPositionReload & dmaPosition;
        }
        dmaPosition = dmaPositionReload;
        incrementingDMAPosition = true;
      }
      delayedEvents0 |= kReloadCharacterPosition;
      break;
    case 110:  // the DMA and/or bitmap fetches start
      bitmapAddressDisableFlags = bitmapAddressDisableFlags & 0x02;
      if (bitmapAddressDisableFlags == 0) {
        incrementingCharacterPosition = true;
      }
      break;
    case 112:
      if (renderWindow || displayWindow || displayActive) {
        videoShiftRegisterEnabled = true;
      }
      break;
    default: break;
  }
  if (delayedEvents != 0) {
    process_delayed_events(delayedEvents);
  }
  if (videoColumn == 90) {
    // the television's line starts with the horizontal sync (on every line, the vertical sync's too)
    beam_x_ = kLineHalves + 64;
  }
  beam_column();
  bus_.ted_half(false);
  if (cpu_running_) {
    bus_.cpu_cycle(false);
  } else {
    // the DMA's fetches in the even halves, once the CPU is halted (before that it runs with RDY low)
    if (cpuHaltedFlag) {
      data_bus = bus_.ted_fetch(static_cast<std::uint16_t>(dmaBaseAddr | dmaPosition), TedFetch::Dma);
    } else {
      bus_.cpu_cycle(true);
    }
    if (characterColumn < 40) {
      if ((dmaFlags & 0x01) != 0) {
        attr_buf_tmp[static_cast<std::size_t>(characterColumn)] = data_bus;
      }
      if ((dmaFlags & 0x02) != 0) {
        char_buf[static_cast<std::size_t>(characterColumn)] = data_bus;
      }
    }
  }
  if (incrementingDMAPosition) {
    dmaPosition = (dmaPosition + 1) & 0x03FF;
  }
  render(current_render_, horizontalScroll);
  // the timer interrupts
  if (timer1_run) {
    if (timer1_state == 0) {
      tedRegisters[0x09] |= 0x08;
      update_interrupt_flag();
      timer1_state = timer1_reload_value;
    }
    timer1_state = (timer1_state - 1) & 0xFFFF;  // (timer 1 counts in the even halves, at 886 kHz)
  }
  if (timer2_state == 0 && timer2_run) {
    tedRegisters[0x09] |= 0x10;
    update_interrupt_flag();
  }
  if (timer3_state == 0 && timer3_run) {
    tedRegisters[0x09] |= 0x40;
    update_interrupt_flag();
  }
}

template <class Bus>
void Ted7360<Bus>::odd_half() {
  switch (videoColumn) {
    case 43:  // equalisation pulse 1 ends
      if (vsyncFlags != 0) {
        videoOutputFlags = static_cast<std::uint8_t>((videoOutputFlags & 0x7F) | (vsyncFlags & 0x80));
        select_render_function();
      }
      break;
    case 87:  // the flash counter
      if (videoLine == 205) {
        delayedEvents1 |= kIncrementFlashCounter;
      }
      break;
    case 95:  // equalisation pulse 2 starts
      if (vsyncFlags != 0) {
        videoOutputFlags = static_cast<std::uint8_t>((videoOutputFlags | 0x80) ^ (vsyncFlags & 0x80));
        select_render_function();
      }
      break;
    default: break;
  }
  beam_column();
  bus_.ted_half(true);
  if (singleClockModeFlags == 0) {
    bus_.cpu_cycle(false);  // (single clock mode is always on during a DMA)
  } else if (bitmapAddressDisableFlags == 0) {
    bitmap_fetch();  // the bitmap fetches in the odd halves
  } else {
    idle_memory_read();
  }
  render(current_render_, static_cast<int>(horizontalScroll) - 4);
  // the shift register
  currentCharacter.bitmap = 0;
  if (videoShiftRegisterEnabled) {
    currentCharacter = nextCharacter;
  }
  if (characterColumn != 40) {
    const auto c = static_cast<std::size_t>(characterColumn);
    nextCharacter.attr = attr_buf[c];
    attr_buf[c] = attr_buf_tmp[c];
    nextCharacter.chr = char_buf[c];
    if (++characterColumn >= 64) {
      characterColumn = renderWindow ? 0 : 40;
    }
  } else {
    nextCharacter.attr = 0;
    nextCharacter.chr = 0;
  }
  nextCharacter.bitmap = data_bus;
  nextCharacter.flags = static_cast<std::uint8_t>((characterPosition == cursor_position ? 0xFF : 0x0F) ^ videoMode);
  // timers 2 and 3 count in the odd halves (886 kHz)
  timer2_state = (timer2_state - (timer2_run ? 1 : 0)) & 0xFFFF;
  timer3_state = (timer3_state - (timer3_run ? 1 : 0)) & 0xFFFF;
}

template <class Bus>
void Ted7360<Bus>::bitmap_fetch() {
  auto addr = static_cast<std::uint16_t>(characterLine);
  const auto c = static_cast<std::size_t>(characterColumn);
  if ((tedRegisters[0x06] & 0x80) == 0) {
    if ((tedRegisters[0x06] & 0x20) == 0) {  // character modes
      addr = static_cast<std::uint16_t>(addr | charset_base_addr | ((char_buf[c] & characterMask) << 3));
    } else {  // bitmap modes
      addr = static_cast<std::uint16_t>(addr | bitmap_base_addr | (characterPosition << 3));
    }
  } else if ((tedRegisters[0x06] & 0x20) == 0) {  // the IC test bit, character modes
    addr = static_cast<std::uint16_t>(addr | (attr_buf_tmp[c] << 3) | 0xF800);
  } else {  // the IC test bit, bitmap modes
    addr = static_cast<std::uint16_t>(addr | bitmap_base_addr | ((characterPosition & (attr_buf_tmp[c] | 0xFF00)) << 3));
  }
  data_bus = bus_.ted_fetch(addr, (tedRegisters[0x12] & 0x04) != 0 ? TedFetch::BitmapRom : TedFetch::BitmapRam);
}

template <class Bus>
void Ted7360<Bus>::process_delayed_events(std::uint32_t n) {
  if ((n & kDramRefreshOn) != 0) {
    // the DRAM refresh on; the external fetch's single clock off
    singleClockModeFlags = static_cast<std::uint8_t>((singleClockModeFlags & 0x02) | 0x80);
  }
  if ((n & kDramRefreshOff) != 0) {
    singleClockModeFlags &= 0x03;
  }
  if ((n & kIncrementVideoLine) != 0) {
    dmaFlags = dmaFlags & 0x80;
    // the attributes read in this line: the characters in the next
    if ((savedVideoLineDelay1 & 7) == static_cast<int>(verticalScroll) && dmaEnabled) {
      dmaFlags = dmaFlags | 0x02;
    } else if (dmaActive) {
      delayedEvents0 |= kStopDmaDelay1;
    }
    videoOutputFlags &= 0xF9;
    videoOutputFlags |= static_cast<std::uint8_t>(((savedVideoLine & static_cast<int>(~videoOutputFlags)) & 1) << 2);
    savedVideoLine = (videoLine + 1) & 0x01FF;
    renderWindow = renderWindow || dmaEnabled;
    if (savedVideoLine >= 226 && savedVideoLine <= 269) {
      check_vertical_events();
    } else if (savedVideoLine <= 8) {
      if ((tedRegisters[0x06] & 0x10) != 0) {
        if (savedVideoLine == 0) {
          delayedEvents0 |= kInitializeDisplay;
        }
        if (savedVideoLine == 8 - ((tedRegisters[0x06] & 0x08) >> 1)) {
          displayWindow = true;
        }
      }
    } else if (savedVideoLine >= 200 && savedVideoLine <= 204) {
      if (savedVideoLine == 200 + ((tedRegisters[0x06] & 0x08) >> 1)) {
        displayWindow = false;
      }
      if (savedVideoLine == 204) {
        renderWindow = false;
        incrementingCharacterLine = incrementingCharacterLine && dmaEnabled;
      }
    }
    videoLine = savedVideoLine;
    prvCharacterLine = static_cast<std::uint8_t>(characterLine);
    delayedEvents1 |= kUpdateVideoLineRegisters;
    delayedEvents0 |= kIncrementVideoLineCycle2;
  }
  if ((n & kUpdateVideoLineRegisters) != 0) {
    // the line registers (their reads a cycle late), and the raster interrupt
    check_dma_position_reset();
    tedRegisters[0x1D] = static_cast<std::uint8_t>(videoLine & 0xFF);
    tedRegisters[0x1C] = static_cast<std::uint8_t>((videoLine & 0x0100) >> 8);
    check_video_interrupt();
  }
  if ((n & kStopIncrementingDmaPosition) != 0) {
    incrementingDMAPosition = false;
    if (videoLine == 205) {
      dmaPositionReload = 0x03FF;
    }
  }
  if ((n & kLatchDmaPosition) != 0) {
    dmaPositionReload = dmaPosition;
  }
  if ((n & kLatchCharacterPosition) != 0) {
    characterPositionReload = (characterPosition + 1) & 0x03FF;
    delayedEvents1 |= kUpdateCharPosReloadRegisters;
  }
  if ((n & kInitializeDisplay) != 0) {
    // line 0 with $FF06 bit 4 set
    dmaEnabled = true;
    if (!renderWindow) {
      renderWindow = true;
      delayedEvents1 |= kResetVerticalSub;
      if (externalFetchSingleClockFlag) {
        delayedEvents0 |= kSingleClockModeOn;
      }
    }
  }
  if ((n & kIncrementVideoLineCycle2) != 0) {
    savedVideoLineDelay1 = savedVideoLine;
    if (savedVideoLine == 203) {
      dmaEnabled = false;
    }
    if (savedVideoLine == 204) {  // the end of the display
      bitmapAddressDisableFlags = bitmapAddressDisableFlags | 0x02;
      singleClockModeFlags &= 0x82;
    } else if (renderWindow) {
      if (((savedVideoLineDelay1 ^ static_cast<int>(tedRegisters[0x06])) & 7) == 0 && dmaEnabled) {
        incrementingCharacterLine = true;
      }
      if ((dmaFlags & 0x02) != 0) {
        bitmapAddressDisableFlags = bitmapAddressDisableFlags & 0x01;
      }
    }
    if (videoColumn != 100) {  // the horizontal counter was changed: check the DMA
      n |= kSetVerticalScroll;
    }
  }
  if ((n & kIncrementVerticalSub) != 0) {
    characterLine = (characterLine + 1) & 7;
    delayedEvents1 |= kUpdateVerticalSubRegister;
  }
  if ((n & kUpdateVerticalSubRegister) != 0) {
    tedRegisters[0x1F] = static_cast<std::uint8_t>((tedRegisters[0x1F] & 0xF8) | characterLine);
  }
  for (int i = 0; i < 5; ++i) {
    if ((n & set_color_register(i)) != 0) {
      colorRegisters[static_cast<std::size_t>(i)] = tedRegisters[static_cast<std::size_t>(0x15 + i)];
    }
  }
  if ((n & kReloadCharacterPosition) != 0) {
    savedCharacterPosition = characterPositionReload;
    characterPosition = savedCharacterPosition;
  }
  if ((n & kSingleClockModeOn) != 0) {
    singleClockModeFlags |= 0x01;  // the internal single clock flag
  }
  if ((n & 0x00040000U) != 0) {  // DMA cycle 1
    singleClockModeFlags |= static_cast<std::uint8_t>(renderWindow ? 1 : 0);
    dma_cycle(delayedEvents0, 2);
  }
  if ((n & 0x00080000U) != 0) {  // DMA cycle 2: the CPU is stopped (RDY low)
    cpu_running_ = false;
    singleClockModeFlags |= 0x01;  // (plus4emu: single clock assumed during a DMA)
    dma_cycle(delayedEvents0, 3);
  }
  if ((n & 0x00100000U) != 0) {  // DMA cycle 3
    dma_cycle(delayedEvents0, 4);
  }
  if ((n & 0x00200000U) != 0) {  // DMA cycle 4
    dma_cycle(delayedEvents0, 5);
  }
  if ((n & 0x00400000U) != 0) {  // DMA cycle 5: the CPU is halted, the TED has the bus
    cpuHaltedFlag = true;
  }
  if ((n & kStopDmaDelay1) != 0) {  // a DMA already started, aborted (a write to $FF06)
    stop_dma(delayedEvents0);
    dmaActive = false;
    cpuHaltedFlag = false;
    cpu_running_ = true;
  }
  if ((n & kTimer2Start) != 0) {
    timer2_run = true;
  }
  if ((n & kSetVerticalScroll) != 0) {
    verticalScroll = tedRegisters[0x06] & 0x07;
    if (renderWindow) {
      // a DMA to request?
      if ((savedVideoLineDelay1 & 7) == static_cast<int>(verticalScroll)) {
        if (dmaEnabled) {
          incrementingCharacterLine = true;
          if (videoColumn == 98) {
            delayedEvents0 |= kIncrementVerticalSub;
          }
          if ((dmaFlags & 0x80) != 0) {
            if (!dmaActive) {
              dmaActive = true;
              singleClockModeFlags |= 0x01;
              dma_cycle(delayedEvents0, 2);
            }
            dmaFlags = dmaFlags | 0x01;
            dmaBaseAddr = dmaBaseAddr & 0xF800;
          }
        }
      } else {
        dmaFlags = dmaFlags & 0x82;
        if ((dmaFlags & 0x03) == 0) {  // a DMA under way aborted
          if (dmaActive) {
            delayedEvents0 |= kStopDmaDelay1;
          }
        } else {  // or on with the characters
          dmaBaseAddr = dmaBaseAddr | 0x0400;
        }
      }
    }
  }
  if ((n & kSetHorizontalScroll) != 0) {
    horizontalScroll = tedRegisters[0x07] & 0x07;
  }
  if ((n & kSelectRenderer) != 0) {
    switch (videoMode & 0x07) {
      case 0x00: render_mode_ = Render::CharStd; break;
      case 0x01: render_mode_ = Render::CharMcm; break;
      case 0x02: render_mode_ = Render::BmmHires; break;
      case 0x03: render_mode_ = Render::BmmMulticolor; break;
      case 0x04: render_mode_ = Render::CharEcm; break;
      default: render_mode_ = Render::Blank; break;  // the invalid modes draw black
    }
    select_render_function();
  }
  if ((n & kSetForceSingleClockFlag) != 0) {  // $FF13 bit 1
    singleClockModeFlags = static_cast<std::uint8_t>((singleClockModeFlags & 0x81) | (tedRegisters[0x13] & 0x02));
  }
  if ((n & kUpdateCharPosReloadRegisters) != 0) {
    tedRegisters[0x1A] = static_cast<std::uint8_t>(characterPositionReload >> 8);
    tedRegisters[0x1B] = static_cast<std::uint8_t>(characterPositionReload & 0xFF);
  }
  if ((n & kResetVerticalSub) != 0) {
    characterLine = 7;
    prvCharacterLine = 7;
    delayedEvents0 |= kUpdateVerticalSubRegister;
  }
  if ((n & kIncrementFlashCounter) != 0) {
    tedRegisters[0x1F] = static_cast<std::uint8_t>((tedRegisters[0x1F] & 0x7F) + 0x08);
    if ((tedRegisters[0x1F] & 0x80) != 0) {
      flashState = flashState == 0 ? 0xFF : 0x00;
    }
  }
}

template <class Bus>
void Ted7360<Bus>::check_vertical_events() {
  bool update = false;
  const bool ntsc = (videoOutputFlags & 0x01) != 0;
  const int line = ntsc ? savedVideoLine + 25 : savedVideoLine;  // (NTSC's events come 25 lines earlier)
  switch (line) {
    case 251:  // vertical blanking; equalisation
      videoOutputFlags = static_cast<std::uint8_t>((videoOutputFlags & 0xF7) | 0x10);
      vsyncFlags |= 0x40;
      update = true;
      break;
    case 254:  // the vertical sync starts
      videoOutputFlags |= 0x40;
      vsyncFlags |= 0x80;
      vsync_seen_ = true;
      break;
    case 257:  // the vertical sync ends
      videoOutputFlags &= 0xBD;
      vsyncFlags &= 0x40;
      break;
    case 260:  // equalisation ends
      videoOutputFlags &= 0x7D;
      vsyncFlags &= 0x80;
      update = true;
      break;
    case 269:  // vertical blanking ends
      videoOutputFlags &= 0xED;
      if (videoColumn == 98) {
        videoOutputFlags |= 0x08;
      }
      update = true;
      break;
    default: break;
  }
  if (update) {
    select_render_function();
  }
}

template <class Bus>
void Ted7360<Bus>::update_video_mode() {
  switch (videoMode) {
    case 0x00:
    case 0x01:
      charset_base_addr = (tedRegisters[0x13] & 0xFC) << 8;
      characterMask = 0x7F;
      break;
    case 0x04:
    case 0x05:
    case 0x0C:
    case 0x0D:
      charset_base_addr = (tedRegisters[0x13] & 0xF8) << 8;
      characterMask = 0x3F;
      break;
    case 0x08:
    case 0x09:
      charset_base_addr = (tedRegisters[0x13] & 0xF8) << 8;
      characterMask = 0xFF;
      break;
    default:  // the bitmap modes
      charset_base_addr = 0;
      characterMask = 0;
      break;
  }
}

// ---- the sound ----

template <class Bus>
void Ted7360<Bus>::calculate_sound_output() {
  if ((tedRegisters[0x11] & 0x80) != 0) {
    // the DAC mode
    soundChannel1Cnt = soundChannel1Reload;
    soundChannel2Cnt = soundChannel2Reload;
    soundChannel1State = 1;
    soundChannel2State = 1;
    // 1 bits shifted in at the single clock rate
    soundChannel2NoiseState =
        static_cast<std::uint8_t>((soundChannel2NoiseState << (prvCycleCount + 1)) | (0xFF >> (7 - prvCycleCount)));
    prvCycleCount = 3;
    if (soundChannel1Cnt == 1) {
      if (soundChannel1Decay > 0U && soundChannel1Decay <= kSoundDecayCycles) {
        --soundChannel1Decay;
        soundChannel1State = 0;
      }
      prvSoundChannel1Overflow = true;
    } else {
      soundChannel1Decay = kSoundDecayCycles;
      prvSoundChannel1Overflow = false;
    }
    if (soundChannel2Cnt == 1) {
      if (soundChannel2Decay > 0U && soundChannel2Decay <= kSoundDecayCycles) {
        --soundChannel2Decay;
        soundChannel2State = 0;
      }
      prvSoundChannel2Overflow = true;
    } else {
      soundChannel2Decay = kSoundDecayCycles;
      prvSoundChannel2Overflow = false;
    }
  } else {
    // channel 1
    --soundChannel1Cnt;
    const bool overflow1 = soundChannel1Cnt == 0;
    if (overflow1) {
      soundChannel1Cnt = soundChannel1Reload;
      if (!prvSoundChannel1Overflow) {
        soundChannel1Decay = kSoundDecayCycles;
        soundChannel1State = static_cast<std::uint8_t>(~soundChannel1State & 1);
        update_sound_output();
      }
    }
    prvSoundChannel1Overflow = overflow1;
    if (--soundChannel1Decay == 0) {
      soundChannel1State = 1;
      update_sound_output();
    }
    // channel 2
    --soundChannel2Cnt;
    const bool overflow2 = soundChannel2Cnt == 0;
    if (overflow2) {
      soundChannel2Cnt = soundChannel2Reload;
      if (!prvSoundChannel2Overflow) {
        soundChannel2Decay = kSoundDecayCycles;
        soundChannel2State = static_cast<std::uint8_t>(~soundChannel2State & 1);
        // channel 2's noise: an 8-bit polynomial counter (10110010)
        auto t = static_cast<std::uint8_t>(soundChannel2NoiseState & 0xB2);
        t = static_cast<std::uint8_t>(t ^ (t >> 1));
        t = static_cast<std::uint8_t>(t ^ (t >> 2));
        t = static_cast<std::uint8_t>(t ^ (t >> 4));
        soundChannel2NoiseState = static_cast<std::uint8_t>((soundChannel2NoiseState << 1) | (t & 1));
        update_sound_output();
      }
    }
    prvSoundChannel2Overflow = overflow2;
    if (--soundChannel2Decay == 0) {
      soundChannel2State = 1;
      update_sound_output();
    }
  }
  const std::int16_t level =
      ted7360_detail::kSoundDistortion[static_cast<std::size_t>(prvSoundOutput) + static_cast<std::size_t>(soundOutput)];
  prvSoundOutput = soundOutput;
  bus_.ted_sound(level);
}

// ---- the registers ----

template <class Bus>
std::uint8_t Ted7360<Bus>::peek(int reg) const {
  reg &= 0x1F;
  switch (reg) {
    case 0x00: return static_cast<std::uint8_t>(timer1_state & 0xFF);
    case 0x01: return static_cast<std::uint8_t>(timer1_state >> 8);
    case 0x02: return static_cast<std::uint8_t>(timer2_state & 0xFF);
    case 0x03: return static_cast<std::uint8_t>(timer2_state >> 8);
    case 0x04: return static_cast<std::uint8_t>(timer3_state & 0xFF);
    case 0x05: return static_cast<std::uint8_t>(timer3_state >> 8);
    case 0x09: {
      // bit 2 (the light pen's interrupt) always reads 1
      auto v = static_cast<std::uint8_t>((tedRegisters[0x09] & 0x7F) | 0x25);
      if ((v & tedRegisters[0x0A] & 0x5E) != 0) {
        v |= 0x80;
      }
      return v;
    }
    case 0x0A: return static_cast<std::uint8_t>(tedRegisters[0x0A] | 0xA0);
    case 0x0C: return static_cast<std::uint8_t>(tedRegisters[0x0C] | 0xFC);
    case 0x10: return static_cast<std::uint8_t>((tedRegisters[0x10] | 0x7C) & 0x7F);
    case 0x12: return static_cast<std::uint8_t>(tedRegisters[0x12] | 0xC0);
    case 0x13: return static_cast<std::uint8_t>((tedRegisters[0x13] & 0xFE) | (rom_selected_ ? 1 : 0));
    case 0x14: return static_cast<std::uint8_t>(tedRegisters[0x14] | 0x07);
    // (a counter changed in this cycle reads as the AND of its old and new values)
    case 0x1A: return static_cast<std::uint8_t>((tedRegisters[0x1A] & (characterPositionReload >> 8)) | 0xFC);
    case 0x1B: return static_cast<std::uint8_t>(tedRegisters[0x1B] & (characterPositionReload & 0xFF));
    case 0x1C: return static_cast<std::uint8_t>(tedRegisters[0x1C] | 0xFE);
    case 0x1E: return static_cast<std::uint8_t>(tedRegisters[0x1E] << 1);
    case 0x1F: return static_cast<std::uint8_t>((tedRegisters[0x1F] | 0x80) & (characterLine | 0xF8));
    default: return tedRegisters[static_cast<std::size_t>(reg)];
  }
}

template <class Bus>
std::uint8_t Ted7360<Bus>::read(int reg) {
  data_bus = peek(reg);
  return data_bus;
}

template <class Bus>
void Ted7360<Bus>::write(int reg, std::uint8_t value) {
  reg &= 0x1F;
  data_bus = value;
  const bool odd = (videoColumn & 0x01) != 0;
  switch (reg) {
    case 0x00:
      timer1_run = false;
      timer1_state = (timer1_state & 0xFF00) | value;
      timer1_reload_value = (timer1_reload_value & 0xFF00) | value;
      break;
    case 0x01:
      timer1_run = true;
      timer1_state = (timer1_state & 0x00FF) | (value << 8);
      timer1_reload_value = (timer1_reload_value & 0x00FF) | (value << 8);
      break;
    case 0x02:
      timer2_run = false;
      delayedEvents0 &= ~kTimer2Start;
      timer2_state = (timer2_state & 0xFF00) | value;
      break;
    case 0x03:
      if (!timer2_run) {
        if (!odd) {
          timer2_run = true;
        } else {
          delayedEvents0 |= kTimer2Start;
        }
      }
      timer2_state = (timer2_state & 0x00FF) | (value << 8);
      break;
    case 0x04:
      timer3_run = false;
      timer3_state = (timer3_state & 0xFF00) | value;
      break;
    case 0x05:
      timer3_run = true;
      timer3_state = (timer3_state & 0x00FF) | (value << 8);
      break;
    case 0x06: {
      const auto changed = static_cast<std::uint8_t>(value ^ tedRegisters[0x06]);
      tedRegisters[0x06] = value;
      videoMode = static_cast<std::uint8_t>((videoMode & 0x09) | ((value >> 4) & 0x06));
      if ((changed & 0x07) != 0) {
        delayedEvents0 |= kSetVerticalScroll;  // (a cycle later)
      }
      if ((changed & 0x18) != 0) {
        // the display enabled, or the number of rows changed
        switch (savedVideoLine) {
          case 0:
            if ((value & 0x10) != 0) {
              delayedEvents0 |= kInitializeDisplay | kSetVerticalScroll;
            }
            break;
          case 4:
            if ((value & 0x18) == 0x18) {
              displayWindow = true;
            }
            break;
          case 8:
            if ((value & 0x18) == 0x10) {
              displayWindow = true;
            }
            break;
          case 200:
            if ((value & 0x08) == 0) {
              displayWindow = false;
            }
            break;
          case 204:
            if ((value & 0x08) != 0) {
              displayWindow = false;
            }
            break;
          default: break;
        }
      }
      if ((changed & 0x60) != 0) {
        update_video_mode();
        (odd ? delayedEvents0 : delayedEvents1) |= kSelectRenderer;  // (a cycle later)
      }
      break;
    }
    case 0x07: {
      const auto changed = static_cast<std::uint8_t>(value ^ tedRegisters[0x07]);
      tedRegisters[0x07] = value;
      ted_disabled = (value & 0x20) != 0;
      videoMode = static_cast<std::uint8_t>((videoMode & 0x06) | ((value >> 4) & 0x09));
      if ((changed & 0x07) != 0) {
        (odd ? delayedEvents1 : delayedEvents0) |= kSetHorizontalScroll;  // (a character later)
      }
      if ((changed & 0x60) != 0) {
        if ((changed & 0x20) != 0 && ted_disabled && !odd) {
          delayedEvents0 |= kDramRefreshOn;
          videoOutputFlags |= 0x20;
          current_render_ = Render::Blank;
        }
        if ((changed & 0x40) != 0) {
          if ((value & 0x40) != 0) {
            videoOutputFlags |= 0x01;
            singleClockCycleLength = 16;
          } else {
            videoOutputFlags &= 0xFC;
            singleClockCycleLength = 20;
          }
          if (savedVideoLine >= 226 && savedVideoLine <= 269) {
            check_vertical_events();
          }
        }
      }
      if ((changed & 0x90) != 0) {
        update_video_mode();
        (odd ? delayedEvents0 : delayedEvents1) |= kSelectRenderer;
      }
      break;
    }
    case 0x08: {
      // the keyboard latch: the rows selected by $FD30's latch and by this value's bits (the joysticks)
      int mask = keyboard_select & ((value << 8) | 0xFF);
      std::uint8_t keys = 0xFF;
      for (int i = 0; i < 11; ++i, mask >>= 1) {
        if ((mask & 1) == 0) {
          keys &= keyboard[static_cast<std::size_t>(i)];
        }
      }
      tedRegisters[0x08] = keys;
      keyboard_latched = true;
      break;
    }
    case 0x09:
      // (bit 2, the light pen's interrupt, always set)
      tedRegisters[0x09] = static_cast<std::uint8_t>((tedRegisters[0x09] & (value ^ 0xFF)) | 0x04);
      update_interrupt_flag();
      break;
    case 0x0A:
      tedRegisters[0x0A] = value;
      update_interrupt_flag();
      videoInterruptLine = (videoInterruptLine & 0x00FF) | ((value & 0x01) << 8);
      check_video_interrupt();
      break;
    case 0x0B:
      tedRegisters[0x0B] = value;
      videoInterruptLine = (videoInterruptLine & 0x0100) | value;
      check_video_interrupt();
      break;
    case 0x0C:
      tedRegisters[0x0C] = value;
      cursor_position = (cursor_position & 0x00FF) | ((value & 0x03) << 8);
      break;
    case 0x0D:
      tedRegisters[0x0D] = value;
      cursor_position = (cursor_position & 0x0300) | value;
      break;
    case 0x0E: {
      tedRegisters[0x0E] = value;
      const int t = value | ((tedRegisters[0x12] & 0x03) << 8);
      soundChannel1Reload = static_cast<std::uint16_t>((((t + 1) ^ 0x03FF) & 0x03FF) + 1);
      break;
    }
    case 0x0F: {
      tedRegisters[0x0F] = value;
      const int t = value | ((tedRegisters[0x10] & 0x03) << 8);
      soundChannel2Reload = static_cast<std::uint16_t>((((t + 1) ^ 0x03FF) & 0x03FF) + 1);
      break;
    }
    case 0x10: {
      tedRegisters[0x10] = value;
      const int t = tedRegisters[0x0F] | ((value & 0x03) << 8);
      soundChannel2Reload = static_cast<std::uint16_t>((((t + 1) ^ 0x03FF) & 0x03FF) + 1);
      break;
    }
    case 0x11:
      soundFlags = static_cast<std::uint8_t>((value >> 1) & 0x78);
      soundVolume = kSoundVolumeTable[value & 0x0F];
      if (((value ^ tedRegisters[0x11]) & 0x80) != 0) {
        if ((value & 0x80) != 0) {
          soundChannel1State = 1;
          soundChannel2State = 1;
          prvCycleCount = cycle_count;
        } else {
          const auto bits = static_cast<std::uint8_t>((prvCycleCount - cycle_count) & 3);
          if (bits > 0) {
            // 1 bits shifted in at the single clock rate
            soundChannel2NoiseState =
                static_cast<std::uint8_t>((soundChannel2NoiseState << bits) | (0xFF >> (8 - bits)));
          }
        }
      }
      tedRegisters[0x11] = value;
      update_sound_output();
      break;
    case 0x12: {
      tedRegisters[0x12] = value;
      bitmap_base_addr = (value & 0x38) << 10;
      const int t = tedRegisters[0x0E] | ((value & 0x03) << 8);
      soundChannel1Reload = static_cast<std::uint16_t>((((t + 1) ^ 0x03FF) & 0x03FF) + 1);
      break;
    }
    case 0x13:
      if (((value ^ tedRegisters[0x13]) & 0x02) != 0) {
        delayedEvents0 |= kSetForceSingleClockFlag;
      }
      tedRegisters[0x13] = value;
      update_video_mode();
      break;
    case 0x14:
      tedRegisters[0x14] = value;
      dmaBaseAddr = (dmaBaseAddr & 0x0400) | ((value & 0xF8) << 8);
      break;
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19: {
      tedRegisters[static_cast<std::size_t>(reg)] = static_cast<std::uint8_t>(value | 0x80);
      const int c = reg - 0x15;
      colorRegisters[static_cast<std::size_t>(c)] = 0xFF;  // (the first pixel after a write)
      (odd ? delayedEvents0 : delayedEvents1) |= set_color_register(c);
      break;
    }
    case 0x1A:
      tedRegisters[0x1A] = value;
      characterPositionReload = ((value & 0x03) << 8) | tedRegisters[0x1B];
      break;
    case 0x1B:
      tedRegisters[0x1B] = value;
      characterPositionReload = ((tedRegisters[0x1A] & 0x03) << 8) | value;
      break;
    case 0x1C:
      tedRegisters[0x1C] = value;
      videoLine = tedRegisters[0x1D] | ((value & 0x01) << 8);
      check_dma_position_reset();
      check_video_interrupt();
      break;
    case 0x1D:
      tedRegisters[0x1D] = value;
      videoLine = value | ((tedRegisters[0x1C] & 0x01) << 8);
      check_dma_position_reset();
      check_video_interrupt();
      break;
    case 0x1E: {
      // (written inverted)
      const auto column = static_cast<std::uint8_t>(((value ^ 0xFF) & 0xFC) >> 1);
      videoColumn = static_cast<std::uint8_t>((videoColumn & 0x01) | column);
      tedRegisters[0x1E] = videoColumn;
      break;
    }
    case 0x1F:
      if (((tedRegisters[0x1F] ^ value) & 0x78) != 0 && (tedRegisters[0x1F] & 0x78) == 0x78) {
        // the flash state turns over when the counter leaves 15
        flashState = flashState == 0 ? 0xFF : 0x00;
      }
      tedRegisters[0x1F] = value;
      characterLine = value & 0x07;
      break;
    default: tedRegisters[static_cast<std::size_t>(reg)] = value; break;
  }
}

// ---- drawing ----

template <class Bus>
void Ted7360<Bus>::beam_column() {
  // The television's beam: a line from the horizontal sync (or after a line and a half with none), a frame
  // from the line after the vertical sync began (or after kFrameRows lines with none).
  if (beam_x_ >= kLineHalves + 16) {
    beam_x_ = 0;
    ++beam_y_;
    if (vsync_seen_ || beam_y_ >= kFrameRows) {
      vsync_seen_ = false;
      last_rows_ = beam_y_;
      beam_y_ = 0;
      frame_done_ = true;
    }
  }
}

template <class Bus>
void Ted7360<Bus>::emit4(std::uint8_t flags, std::uint8_t a, std::uint8_t b, std::uint8_t c, std::uint8_t d) {
  const int x = beam_x_++;
  const auto row = static_cast<std::size_t>(beam_y_);
  if (x < kFlagsStride) {
    flags_[row * kFlagsStride + static_cast<std::size_t>(x)] = flags;
  }
  if (x < kLineHalves) {
    std::uint8_t* p = frame_.data() + row * kFrameWidth + static_cast<std::size_t>(x) * 4;
    p[0] = a;
    p[1] = b;
    p[2] = c;
    p[3] = d;
  }
}

template <class Bus>
void Ted7360<Bus>::render(Render r, int n) {
  switch (r) {
    case Render::CharStd: render_char_std(n); break;
    case Render::CharMcm: render_char_mcm(n); break;
    case Render::BmmHires: render_bmm_hires(n); break;
    case Render::BmmMulticolor: render_bmm_multicolor(n); break;
    case Render::CharEcm: render_char_ecm(n); break;
    case Render::Blank: render_blank(n); break;
    case Render::Border: render_border(n); break;
  }
}

template <class Bus>
void Ted7360<Bus>::render_bmm_hires(int n) {
  std::uint8_t px[4];
  const auto colours = [](const Character& ch, std::uint8_t& c0, std::uint8_t& c1) {
    c0 = static_cast<std::uint8_t>((ch.attr & 0x70) | (ch.chr & 0x0F));
    c1 = static_cast<std::uint8_t>(((ch.attr & 0x07) << 4) | ((ch.chr & 0xF0) >> 4));
  };
  std::uint8_t c0, c1;
  if (n == 0) {
    shiftRegisterCharacter = currentCharacter;
    const std::uint8_t b = shiftRegisterCharacter.bitmap;
    shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 4);
    colours(shiftRegisterCharacter, c0, c1);
    for (int i = 0; i < 4; ++i) {
      px[i] = (b & (0x80 >> i)) != 0 ? c1 : c0;
    }
  } else {
    std::uint8_t b = shiftRegisterCharacter.bitmap;
    colours(shiftRegisterCharacter, c0, c1);
    if (n >= 1 && n <= 3) {
      int i = 0;
      for (; i < n; ++i) {
        px[i] = (b & (0x80 >> i)) != 0 ? c1 : c0;
      }
      shiftRegisterCharacter = currentCharacter;
      b = shiftRegisterCharacter.bitmap;
      shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << (4 - n));
      colours(shiftRegisterCharacter, c0, c1);
      for (int j = 0; i < 4; ++i, ++j) {
        px[i] = (b & (0x80 >> j)) != 0 ? c1 : c0;
      }
    } else {
      for (int i = 0; i < 4; ++i) {
        px[i] = (b & (0x80 >> i)) != 0 ? c1 : c0;
      }
      shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(shiftRegisterCharacter.bitmap << 4);
    }
  }
  emit4(static_cast<std::uint8_t>(videoOutputFlags | 0x02), px[0], px[1], px[2], px[3]);
}

template <class Bus>
void Ted7360<Bus>::render_bmm_multicolor(int n) {
  std::uint8_t bufp[5];
  std::uint8_t c_[4];
  c_[0] = colorRegisters[0];
  c_[3] = colorRegisters[1];
  const auto mid = [&](const Character& ch) {
    c_[1] = static_cast<std::uint8_t>(((ch.attr & 0x07) << 4) | ((ch.chr & 0xF0) >> 4));
    c_[2] = static_cast<std::uint8_t>((ch.attr & 0x70) | (ch.chr & 0x0F));
  };
  if (n == 0) {
    shiftRegisterCharacter = currentCharacter;
    const std::uint8_t b = shiftRegisterCharacter.bitmap;
    shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 4);
    mid(shiftRegisterCharacter);
    bufp[1] = c_[(b >> 6) & 3];
    c_[0] = tedRegisters[0x15];
    c_[3] = tedRegisters[0x16];
    bufp[2] = c_[(b >> 6) & 3];
    bufp[4] = bufp[3] = c_[(b >> 4) & 3];
  } else {
    std::uint8_t b = shiftRegisterCharacter.bitmap;
    mid(shiftRegisterCharacter);
    switch (n) {
      case 1:
        bufp[1] = c_[(b >> 6) & 3];
        shiftRegisterCharacter = currentCharacter;
        b = shiftRegisterCharacter.bitmap;
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 2);
        c_[0] = tedRegisters[0x15];
        mid(shiftRegisterCharacter);
        c_[3] = tedRegisters[0x16];
        bufp[3] = bufp[2] = c_[(b >> 6) & 3];
        bufp[4] = c_[(b >> 4) & 3];
        break;
      case 2:
        bufp[1] = c_[(b >> 6) & 3];
        c_[0] = tedRegisters[0x15];
        c_[3] = tedRegisters[0x16];
        bufp[2] = c_[(b >> 6) & 3];
        shiftRegisterCharacter = currentCharacter;
        b = shiftRegisterCharacter.bitmap;
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 2);
        mid(shiftRegisterCharacter);
        bufp[4] = bufp[3] = c_[(b >> 6) & 3];
        break;
      case 3:
        bufp[1] = c_[(b >> 6) & 3];
        c_[0] = tedRegisters[0x15];
        c_[3] = tedRegisters[0x16];
        bufp[3] = bufp[2] = c_[(b >> 4) & 3];
        shiftRegisterCharacter = currentCharacter;
        b = shiftRegisterCharacter.bitmap;
        mid(shiftRegisterCharacter);
        bufp[4] = c_[(b >> 6) & 3];
        break;
      default:
        bufp[1] = c_[(b >> 6) & 3];
        c_[0] = tedRegisters[0x15];
        c_[3] = tedRegisters[0x16];
        if ((n & 1) == 0) {
          bufp[2] = c_[(b >> 6) & 3];
          bufp[4] = bufp[3] = c_[(b >> 4) & 3];
        } else {
          bufp[3] = bufp[2] = c_[(b >> 4) & 3];
          bufp[4] = c_[(b >> 2) & 3];
        }
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(shiftRegisterCharacter.bitmap << 4);
        break;
    }
  }
  emit4(static_cast<std::uint8_t>(videoOutputFlags | 0x02), bufp[1], bufp[2], bufp[3], bufp[4]);
}

template <class Bus>
void Ted7360<Bus>::render_char_std(int n) {
  std::uint8_t bufp[5];
  std::uint8_t c0 = colorRegisters[0];
  // a character's bitmap as drawn: the cursor and reverse (flags), the flash (attribute bit 7)
  const auto load = [&](std::uint8_t& a, std::uint8_t& b, int shift) {
    shiftRegisterCharacter = currentCharacter;
    a = shiftRegisterCharacter.attr;
    b = shiftRegisterCharacter.bitmap;
    const std::uint8_t f = shiftRegisterCharacter.flags;
    if ((a & 0x80) != 0) {
      b = static_cast<std::uint8_t>(b & ((f & 0xF0) | (f >> 4) | flashState));
    }
    shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << shift);
    if (((shiftRegisterCharacter.chr & (f << 4)) & 0x80) != 0) {
      b = static_cast<std::uint8_t>(b ^ 0xFF);
    }
    b = static_cast<std::uint8_t>(b ^ (f & flashState));
  };
  if (n == 0) {
    std::uint8_t a, b;
    load(a, b, 4);
    bufp[1] = (b & 0x80) != 0 ? a : c0;
    c0 = tedRegisters[0x15];
    bufp[2] = (b & 0x40) != 0 ? a : c0;
    bufp[3] = (b & 0x20) != 0 ? a : c0;
    bufp[4] = (b & 0x10) != 0 ? a : c0;
  } else {
    std::uint8_t a = shiftRegisterCharacter.attr;
    std::uint8_t b = shiftRegisterCharacter.bitmap;
    const std::uint8_t f = shiftRegisterCharacter.flags;
    if (((shiftRegisterCharacter.chr & (f << 4)) & 0x80) != 0) {
      b = static_cast<std::uint8_t>(b ^ 0xFF);
    }
    b = static_cast<std::uint8_t>(b ^ (f & flashState));
    switch (n) {
      case 1:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        load(a, b, 3);
        c0 = tedRegisters[0x15];
        bufp[2] = (b & 0x80) != 0 ? a : c0;
        bufp[3] = (b & 0x40) != 0 ? a : c0;
        bufp[4] = (b & 0x20) != 0 ? a : c0;
        break;
      case 2:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        c0 = tedRegisters[0x15];
        bufp[2] = (b & 0x40) != 0 ? a : c0;
        load(a, b, 2);
        bufp[3] = (b & 0x80) != 0 ? a : c0;
        bufp[4] = (b & 0x40) != 0 ? a : c0;
        break;
      case 3:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        c0 = tedRegisters[0x15];
        bufp[2] = (b & 0x40) != 0 ? a : c0;
        bufp[3] = (b & 0x20) != 0 ? a : c0;
        load(a, b, 1);
        bufp[4] = (b & 0x80) != 0 ? a : c0;
        break;
      default:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        c0 = tedRegisters[0x15];
        bufp[2] = (b & 0x40) != 0 ? a : c0;
        bufp[3] = (b & 0x20) != 0 ? a : c0;
        bufp[4] = (b & 0x10) != 0 ? a : c0;
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(shiftRegisterCharacter.bitmap << 4);
        break;
    }
  }
  emit4(static_cast<std::uint8_t>(videoOutputFlags | 0x02), bufp[1], bufp[2], bufp[3], bufp[4]);
}

template <class Bus>
void Ted7360<Bus>::render_char_ecm(int n) {
  std::uint8_t bufp[5];
  const auto load = [&](std::uint8_t& a, std::uint8_t& b, std::uint8_t& c0, int shift) {
    shiftRegisterCharacter = currentCharacter;
    a = shiftRegisterCharacter.attr;
    b = shiftRegisterCharacter.bitmap;
    shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << shift);
    c0 = tedRegisters[static_cast<std::size_t>((shiftRegisterCharacter.chr >> 6) + 0x15)];
  };
  if (n == 0) {
    shiftRegisterCharacter = currentCharacter;
    const std::uint8_t a = shiftRegisterCharacter.attr;
    const std::uint8_t b = shiftRegisterCharacter.bitmap;
    shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 4);
    const auto c = static_cast<std::uint8_t>(shiftRegisterCharacter.chr >> 6);
    std::uint8_t c0 = colorRegisters[c];
    bufp[1] = (b & 0x80) != 0 ? a : c0;
    c0 = tedRegisters[static_cast<std::size_t>(c + 0x15)];
    bufp[2] = (b & 0x40) != 0 ? a : c0;
    bufp[3] = (b & 0x20) != 0 ? a : c0;
    bufp[4] = (b & 0x10) != 0 ? a : c0;
  } else {
    std::uint8_t a = shiftRegisterCharacter.attr;
    std::uint8_t b = shiftRegisterCharacter.bitmap;
    const auto c = static_cast<std::uint8_t>(shiftRegisterCharacter.chr >> 6);
    std::uint8_t c0 = colorRegisters[c];
    const std::size_t reg = c + 0x15u;
    switch (n) {
      case 1:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        load(a, b, c0, 3);
        bufp[2] = (b & 0x80) != 0 ? a : c0;
        bufp[3] = (b & 0x40) != 0 ? a : c0;
        bufp[4] = (b & 0x20) != 0 ? a : c0;
        break;
      case 2:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        c0 = tedRegisters[reg];
        bufp[2] = (b & 0x40) != 0 ? a : c0;
        load(a, b, c0, 2);
        bufp[3] = (b & 0x80) != 0 ? a : c0;
        bufp[4] = (b & 0x40) != 0 ? a : c0;
        break;
      case 3:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        c0 = tedRegisters[reg];
        bufp[2] = (b & 0x40) != 0 ? a : c0;
        bufp[3] = (b & 0x20) != 0 ? a : c0;
        load(a, b, c0, 1);
        bufp[4] = (b & 0x80) != 0 ? a : c0;
        break;
      default:
        bufp[1] = (b & 0x80) != 0 ? a : c0;
        c0 = tedRegisters[reg];
        bufp[2] = (b & 0x40) != 0 ? a : c0;
        bufp[3] = (b & 0x20) != 0 ? a : c0;
        bufp[4] = (b & 0x10) != 0 ? a : c0;
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(shiftRegisterCharacter.bitmap << 4);
        break;
    }
  }
  emit4(static_cast<std::uint8_t>(videoOutputFlags | 0x02), bufp[1], bufp[2], bufp[3], bufp[4]);
}

template <class Bus>
void Ted7360<Bus>::render_char_mcm(int n) {
  std::uint8_t bufp[5];
  std::uint8_t c_[4];
  c_[0] = colorRegisters[0];
  c_[1] = colorRegisters[1];
  c_[2] = colorRegisters[2];
  const auto regs = [&] {
    c_[0] = tedRegisters[0x15];
    c_[1] = tedRegisters[0x16];
    c_[2] = tedRegisters[0x17];
  };
  if (n == 0) {
    shiftRegisterCharacter = currentCharacter;
    const std::uint8_t a = shiftRegisterCharacter.attr;
    const std::uint8_t b = shiftRegisterCharacter.bitmap;
    shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 4);
    if ((a & 0x08) != 0) {
      c_[3] = a & 0x77;
      const int t = (b >> 6) & 3;
      bufp[1] = c_[t];
      regs();
      bufp[2] = c_[t];
      bufp[4] = bufp[3] = c_[(b >> 4) & 3];
    } else {
      bufp[1] = (b & 0x80) != 0 ? a : c_[0];
      c_[0] = tedRegisters[0x15];
      bufp[2] = (b & 0x40) != 0 ? a : c_[0];
      bufp[3] = (b & 0x20) != 0 ? a : c_[0];
      bufp[4] = (b & 0x10) != 0 ? a : c_[0];
    }
  } else {
    std::uint8_t a = shiftRegisterCharacter.attr;
    std::uint8_t b = shiftRegisterCharacter.bitmap;
    c_[3] = a & 0x77;
    switch (n) {
      case 1:
        if ((a & 0x08) != 0) {
          bufp[1] = c_[(b >> 6) & 3];
        } else {
          bufp[1] = (b & 0x80) != 0 ? a : c_[0];
        }
        shiftRegisterCharacter = currentCharacter;
        a = shiftRegisterCharacter.attr;
        b = shiftRegisterCharacter.bitmap;
        if ((a & 0x08) != 0) {
          shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 2);
          regs();
          c_[3] = a & 0x77;
          bufp[3] = bufp[2] = c_[(b >> 6) & 3];
          bufp[4] = c_[(b >> 4) & 3];
        } else {
          shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 3);
          c_[0] = tedRegisters[0x15];
          bufp[2] = (b & 0x80) != 0 ? a : c_[0];
          bufp[3] = (b & 0x40) != 0 ? a : c_[0];
          bufp[4] = (b & 0x20) != 0 ? a : c_[0];
        }
        break;
      case 2:
        if ((a & 0x08) != 0) {
          const int t = (b >> 6) & 3;
          bufp[1] = c_[t];
          regs();
          bufp[2] = c_[t];
        } else {
          bufp[1] = (b & 0x80) != 0 ? a : c_[0];
          regs();
          bufp[2] = (b & 0x40) != 0 ? a : c_[0];
        }
        shiftRegisterCharacter = currentCharacter;
        a = shiftRegisterCharacter.attr;
        b = shiftRegisterCharacter.bitmap;
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 2);
        if ((a & 0x08) != 0) {
          c_[3] = a & 0x77;
          bufp[4] = bufp[3] = c_[(b >> 6) & 3];
        } else {
          bufp[3] = (b & 0x80) != 0 ? a : c_[0];
          bufp[4] = (b & 0x40) != 0 ? a : c_[0];
        }
        break;
      case 3:
        if ((a & 0x08) != 0) {
          bufp[1] = c_[(b >> 6) & 3];
          regs();
          bufp[3] = bufp[2] = c_[(b >> 4) & 3];
        } else {
          bufp[1] = (b & 0x80) != 0 ? a : c_[0];
          regs();
          bufp[2] = (b & 0x40) != 0 ? a : c_[0];
          bufp[3] = (b & 0x20) != 0 ? a : c_[0];
        }
        shiftRegisterCharacter = currentCharacter;
        a = shiftRegisterCharacter.attr;
        b = shiftRegisterCharacter.bitmap;
        if ((a & 0x08) != 0) {
          c_[3] = a & 0x77;
          bufp[4] = c_[(b >> 6) & 3];
        } else {
          shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << 1);
          bufp[4] = (b & 0x80) != 0 ? a : c_[0];
        }
        break;
      default:
        if ((a & 0x08) != 0) {
          const int t = (b >> 6) & 3;
          bufp[1] = c_[t];
          regs();
          if ((n & 1) == 0) {
            bufp[2] = c_[t];
            bufp[4] = bufp[3] = c_[(b >> 4) & 3];
          } else {
            bufp[3] = bufp[2] = c_[(b >> 4) & 3];
            bufp[4] = c_[(b >> 2) & 3];
          }
        } else {
          bufp[1] = (b & 0x80) != 0 ? a : c_[0];
          c_[0] = tedRegisters[0x15];
          bufp[2] = (b & 0x40) != 0 ? a : c_[0];
          bufp[3] = (b & 0x20) != 0 ? a : c_[0];
          bufp[4] = (b & 0x10) != 0 ? a : c_[0];
        }
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(shiftRegisterCharacter.bitmap << 4);
        break;
    }
  }
  emit4(static_cast<std::uint8_t>(videoOutputFlags | 0x02), bufp[1], bufp[2], bufp[3], bufp[4]);
}

template <class Bus>
void Ted7360<Bus>::shift_blank(int n) {
  if (static_cast<unsigned>(n) < 4U) {
    shiftRegisterCharacter = currentCharacter;
    const std::uint8_t b = shiftRegisterCharacter.bitmap;
    if (b != 0) {
      if ((videoMode & 0x01) == 0 || ((videoMode & 0x03) == 0x01 && (shiftRegisterCharacter.attr & 0x08) == 0)) {
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << (4 - n));
      } else {
        shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(b << ((4 - n) & 6));
      }
    }
  } else {
    shiftRegisterCharacter.bitmap = static_cast<std::uint8_t>(shiftRegisterCharacter.bitmap << 4);
  }
}

template <class Bus>
void Ted7360<Bus>::render_blank(int n) {
  emit1(videoOutputFlags, 0x00);
  shift_blank(n);
}

template <class Bus>
void Ted7360<Bus>::render_border(int n) {
  shift_blank(n);
  const std::uint8_t first = colorRegisters[4];
  const std::uint8_t border = tedRegisters[0x19];
  if (first != border) {
    emit4(static_cast<std::uint8_t>(videoOutputFlags | 0x02), first, border, border, border);
  } else {
    emit1(videoOutputFlags, first);
  }
}

// ---- states ----

template <class Bus>
void Ted7360<Bus>::sync_state(emu::StateArchive& ar) {
  ar.section("Ted7360", 1, [&] {
    ar.sync_array("regs", std::span(tedRegisters));
    ar.sync("rom_selected", rom_selected_);
    ar.sync("cycle_count", cycle_count);
    ar.sync("column", videoColumn);
    ar.sync("line", videoLine);
    ar.sync("char_line", characterLine);
    ar.sync("char_pos", characterPosition);
    ar.sync("saved_char_pos", savedCharacterPosition);
    ar.sync("char_pos_reload", characterPositionReload);
    ar.sync("char_column", characterColumn);
    ar.sync("dma_pos", dmaPosition);
    ar.sync("dma_pos_reload", dmaPositionReload);
    ar.sync("dma_base", dmaBaseAddr);
    ar.sync("bitmap_base", bitmap_base_addr);
    ar.sync("charset_base", charset_base_addr);
    ar.sync("cursor", cursor_position);
    ar.sync("disabled", ted_disabled);
    ar.sync("flash", flashState);
    ar.sync("render_window", renderWindow);
    ar.sync("inc_char_line", incrementingCharacterLine);
    ar.sync("bitmap_disable", bitmapAddressDisableFlags);
    ar.sync("display_window", displayWindow);
    ar.sync("display_active", displayActive);
    ar.sync("output_flags", videoOutputFlags);
    ar.sync("vsync_flags", vsyncFlags);
    ar.sync("t1_run", timer1_run);
    ar.sync("t2_run", timer2_run);
    ar.sync("t3_run", timer3_run);
    ar.sync("t1", timer1_state);
    ar.sync("t1_reload", timer1_reload_value);
    ar.sync("t2", timer2_state);
    ar.sync("t3", timer3_state);
    ar.sync("s1_cnt", soundChannel1Cnt);
    ar.sync("s1_reload", soundChannel1Reload);
    ar.sync("s2_cnt", soundChannel2Cnt);
    ar.sync("s2_reload", soundChannel2Reload);
    ar.sync("s1_ovf", prvSoundChannel1Overflow);
    ar.sync("s2_ovf", prvSoundChannel2Overflow);
    ar.sync("s1_decay", soundChannel1Decay);
    ar.sync("s2_decay", soundChannel2Decay);
    ar.sync("s1_state", soundChannel1State);
    ar.sync("s2_state", soundChannel2State);
    ar.sync("noise", soundChannel2NoiseState);
    ar.sync("prv_cycle_count", prvCycleCount);
    ar.sync("sound_flags", soundFlags);
    ar.sync("sound_volume", soundVolume);
    ar.sync("sound_out", soundOutput);
    ar.sync("prv_sound_out", prvSoundOutput);
    ar.sync_array("attr_buf", std::span(attr_buf));
    ar.sync_array("attr_buf_tmp", std::span(attr_buf_tmp));
    ar.sync_array("char_buf", std::span(char_buf));
    ar.sync("shift_enabled", videoShiftRegisterEnabled);
    ar.sync("video_mode", videoMode);
    ar.sync("char_mask", characterMask);
    for (auto* c : {&shiftRegisterCharacter, &currentCharacter, &nextCharacter}) {
      ar.sync("ch_attr", c->attr);
      ar.sync("ch_chr", c->chr);
      ar.sync("ch_bitmap", c->bitmap);
      ar.sync("ch_flags", c->flags);
    }
    ar.sync_array("colours", std::span(colorRegisters));
    ar.sync("hscroll", horizontalScroll);
    ar.sync("vscroll", verticalScroll);
    ar.sync("dma_enabled", dmaEnabled);
    ar.sync("line_delay1", savedVideoLineDelay1);
    ar.sync("single_clock", singleClockModeFlags);
    ar.sync("ext_single_clock", externalFetchSingleClockFlag);
    ar.sync("dma_flags", dmaFlags);
    ar.sync("dma_active", dmaActive);
    ar.sync("inc_dma_pos", incrementingDMAPosition);
    ar.sync("inc_char_pos", incrementingCharacterPosition);
    ar.sync("cpu_halted", cpuHaltedFlag);
    ar.sync("cpu_running", cpu_running_);
    ar.sync("single_clock_length", singleClockCycleLength);
    ar.sync("events0", delayedEvents0);
    ar.sync("events1", delayedEvents1);
    ar.sync("saved_line", savedVideoLine);
    ar.sync("irq_line", videoInterruptLine);
    ar.sync("prv_irq", prvVideoInterruptState);
    ar.sync("prv_char_line", prvCharacterLine);
    ar.sync("refresh", dramRefreshAddrL);
    auto mode = static_cast<std::uint8_t>(render_mode_);
    auto current = static_cast<std::uint8_t>(current_render_);
    ar.sync("render_mode", mode);
    ar.sync("current_render", current);
    render_mode_ = static_cast<Render>(mode);
    current_render_ = static_cast<Render>(current);
    ar.sync_array("keyboard", std::span(keyboard));
    ar.sync("keyboard_select", keyboard_select);
    ar.sync("data_bus", data_bus);
    ar.sync("beam_x", beam_x_);
    ar.sync("beam_y", beam_y_);
    ar.sync("vsync_seen", vsync_seen_);
    ar.sync("last_rows", last_rows_);
  });
}

} // namespace vitrine::devices
