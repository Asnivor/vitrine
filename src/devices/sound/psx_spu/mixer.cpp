// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "devices/sound/psx_spu/psx_spu.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

// Hardware Gaussian ROM values (psx-spx SPU, 4-point interpolation).
// Each row is a fractional phase, ordered from oldest to newest sample.
constexpr std::int16_t kWeights[256][4] = {
    {4807, 22963, 4871, -1}, {4744, 22962, 4935, -1}, {4681, 22960, 5000, -1}, {4619, 22957, 5065, -1},
    {4557, 22953, 5131, -1}, {4495, 22948, 5197, -1}, {4435, 22942, 5264, -1}, {4374, 22935, 5332, -1},
    {4315, 22927, 5399, -1}, {4255, 22918, 5468, -1}, {4197, 22908, 5536, -1}, {4138, 22897, 5606, -1},
    {4081, 22885, 5676, -1}, {4023, 22872, 5746, -1}, {3967, 22857, 5817, -1}, {3910, 22842, 5888, -1},
    {3855, 22826, 5959, 0}, {3799, 22809, 6032, 0}, {3745, 22791, 6104, 0}, {3691, 22772, 6177, 0},
    {3637, 22752, 6251, 0}, {3584, 22731, 6325, 0}, {3531, 22709, 6400, 0}, {3479, 22686, 6475, 1},
    {3427, 22662, 6550, 1}, {3376, 22637, 6626, 1}, {3325, 22611, 6702, 1}, {3275, 22584, 6779, 2},
    {3225, 22556, 6856, 2}, {3176, 22527, 6934, 2}, {3128, 22498, 7012, 3}, {3079, 22467, 7091, 3},
    {3032, 22435, 7170, 3}, {2985, 22402, 7249, 4}, {2938, 22369, 7329, 4}, {2892, 22334, 7409, 5},
    {2846, 22299, 7490, 5}, {2801, 22262, 7571, 6}, {2756, 22225, 7653, 7}, {2712, 22187, 7735, 7},
    {2668, 22148, 7817, 8}, {2624, 22107, 7900, 9}, {2582, 22066, 7983, 9}, {2539, 22025, 8066, 10},
    {2497, 21982, 8150, 11}, {2456, 21938, 8234, 12}, {2415, 21893, 8319, 13}, {2374, 21848, 8404, 14},
    {2334, 21801, 8489, 15}, {2295, 21754, 8575, 16}, {2256, 21706, 8661, 17}, {2217, 21657, 8748, 18},
    {2179, 21607, 8834, 19}, {2141, 21556, 8922, 21}, {2104, 21505, 9009, 22}, {2067, 21452, 9097, 24},
    {2031, 21399, 9185, 25}, {1995, 21345, 9273, 27}, {1959, 21290, 9362, 28}, {1924, 21235, 9451, 30},
    {1890, 21178, 9541, 32}, {1856, 21121, 9630, 33}, {1822, 21063, 9720, 35}, {1789, 21004, 9811, 37},
    {1756, 20944, 9901, 39}, {1723, 20884, 9992, 41}, {1691, 20822, 10083, 44}, {1660, 20760, 10174, 46},
    {1628, 20698, 10266, 48}, {1598, 20634, 10358, 51}, {1567, 20570, 10450, 53}, {1537, 20505, 10542, 56},
    {1508, 20439, 10635, 58}, {1479, 20373, 10727, 61}, {1450, 20306, 10820, 64}, {1422, 20238, 10913, 67},
    {1394, 20169, 11007, 70}, {1366, 20100, 11100, 73}, {1339, 20030, 11194, 77}, {1312, 19959, 11288, 80},
    {1286, 19888, 11382, 84}, {1260, 19816, 11476, 87}, {1234, 19744, 11571, 91}, {1209, 19671, 11665, 95},
    {1184, 19597, 11760, 99}, {1160, 19522, 11855, 103}, {1136, 19447, 11950, 107}, {1112, 19372, 12045, 111},
    {1089, 19295, 12140, 116}, {1066, 19219, 12236, 120}, {1043, 19141, 12331, 125}, {1020, 19063, 12427, 130},
    {999, 18985, 12522, 135}, {977, 18905, 12618, 140}, {956, 18826, 12714, 145}, {935, 18746, 12809, 150},
    {914, 18665, 12905, 156}, {894, 18584, 13001, 161}, {874, 18502, 13097, 167}, {854, 18420, 13193, 173},
    {835, 18337, 13289, 179}, {816, 18254, 13385, 186}, {797, 18170, 13481, 192}, {779, 18086, 13577, 199},
    {761, 18001, 13673, 205}, {743, 17916, 13769, 212}, {726, 17830, 13865, 219}, {708, 17744, 13961, 227},
    {692, 17658, 14056, 234}, {675, 17571, 14152, 242}, {659, 17484, 14248, 250}, {643, 17396, 14343, 257},
    {627, 17308, 14439, 266}, {612, 17220, 14534, 274}, {597, 17131, 14630, 283}, {582, 17042, 14725, 291},
    {567, 16953, 14820, 300}, {553, 16863, 14915, 309}, {539, 16773, 15010, 319}, {525, 16682, 15104, 328},
    {512, 16592, 15199, 338}, {498, 16500, 15293, 348}, {485, 16409, 15387, 358}, {473, 16317, 15481, 369},
    {460, 16226, 15575, 379}, {448, 16133, 15669, 390}, {436, 16041, 15762, 401}, {424, 15948, 15855, 412},
    {412, 15855, 15948, 424}, {401, 15762, 16041, 436}, {390, 15669, 16133, 448}, {379, 15575, 16226, 460},
    {369, 15481, 16317, 473}, {358, 15387, 16409, 485}, {348, 15293, 16500, 498}, {338, 15199, 16592, 512},
    {328, 15104, 16682, 525}, {319, 15010, 16773, 539}, {309, 14915, 16863, 553}, {300, 14820, 16953, 567},
    {291, 14725, 17042, 582}, {283, 14630, 17131, 597}, {274, 14534, 17220, 612}, {266, 14439, 17308, 627},
    {257, 14343, 17396, 643}, {250, 14248, 17484, 659}, {242, 14152, 17571, 675}, {234, 14056, 17658, 692},
    {227, 13961, 17744, 708}, {219, 13865, 17830, 726}, {212, 13769, 17916, 743}, {205, 13673, 18001, 761},
    {199, 13577, 18086, 779}, {192, 13481, 18170, 797}, {186, 13385, 18254, 816}, {179, 13289, 18337, 835},
    {173, 13193, 18420, 854}, {167, 13097, 18502, 874}, {161, 13001, 18584, 894}, {156, 12905, 18665, 914},
    {150, 12809, 18746, 935}, {145, 12714, 18826, 956}, {140, 12618, 18905, 977}, {135, 12522, 18985, 999},
    {130, 12427, 19063, 1020}, {125, 12331, 19141, 1043}, {120, 12236, 19219, 1066}, {116, 12140, 19295, 1089},
    {111, 12045, 19372, 1112}, {107, 11950, 19447, 1136}, {103, 11855, 19522, 1160}, {99, 11760, 19597, 1184},
    {95, 11665, 19671, 1209}, {91, 11571, 19744, 1234}, {87, 11476, 19816, 1260}, {84, 11382, 19888, 1286},
    {80, 11288, 19959, 1312}, {77, 11194, 20030, 1339}, {73, 11100, 20100, 1366}, {70, 11007, 20169, 1394},
    {67, 10913, 20238, 1422}, {64, 10820, 20306, 1450}, {61, 10727, 20373, 1479}, {58, 10635, 20439, 1508},
    {56, 10542, 20505, 1537}, {53, 10450, 20570, 1567}, {51, 10358, 20634, 1598}, {48, 10266, 20698, 1628},
    {46, 10174, 20760, 1660}, {44, 10083, 20822, 1691}, {41, 9992, 20884, 1723}, {39, 9901, 20944, 1756},
    {37, 9811, 21004, 1789}, {35, 9720, 21063, 1822}, {33, 9630, 21121, 1856}, {32, 9541, 21178, 1890},
    {30, 9451, 21235, 1924}, {28, 9362, 21290, 1959}, {27, 9273, 21345, 1995}, {25, 9185, 21399, 2031},
    {24, 9097, 21452, 2067}, {22, 9009, 21505, 2104}, {21, 8922, 21556, 2141}, {19, 8834, 21607, 2179},
    {18, 8748, 21657, 2217}, {17, 8661, 21706, 2256}, {16, 8575, 21754, 2295}, {15, 8489, 21801, 2334},
    {14, 8404, 21848, 2374}, {13, 8319, 21893, 2415}, {12, 8234, 21938, 2456}, {11, 8150, 21982, 2497},
    {10, 8066, 22025, 2539}, {9, 7983, 22066, 2582}, {9, 7900, 22107, 2624}, {8, 7817, 22148, 2668},
    {7, 7735, 22187, 2712}, {7, 7653, 22225, 2756}, {6, 7571, 22262, 2801}, {5, 7490, 22299, 2846},
    {5, 7409, 22334, 2892}, {4, 7329, 22369, 2938}, {4, 7249, 22402, 2985}, {3, 7170, 22435, 3032},
    {3, 7091, 22467, 3079}, {3, 7012, 22498, 3128}, {2, 6934, 22527, 3176}, {2, 6856, 22556, 3225},
    {2, 6779, 22584, 3275}, {1, 6702, 22611, 3325}, {1, 6626, 22637, 3376}, {1, 6550, 22662, 3427},
    {1, 6475, 22686, 3479}, {0, 6400, 22709, 3531}, {0, 6325, 22731, 3584}, {0, 6251, 22752, 3637},
    {0, 6177, 22772, 3691}, {0, 6104, 22791, 3745}, {0, 6032, 22809, 3799}, {0, 5959, 22826, 3855},
    {-1, 5888, 22842, 3910}, {-1, 5817, 22857, 3967}, {-1, 5746, 22872, 4023}, {-1, 5676, 22885, 4081},
    {-1, 5606, 22897, 4138}, {-1, 5536, 22908, 4197}, {-1, 5468, 22918, 4255}, {-1, 5399, 22927, 4315},
    {-1, 5332, 22935, 4374}, {-1, 5264, 22942, 4435}, {-1, 5197, 22948, 4495}, {-1, 5131, 22953, 4557},
    {-1, 5065, 22957, 4619}, {-1, 5000, 22960, 4681}, {-1, 4935, 22962, 4744}, {-1, 4871, 22963, 4807},
};

int clamp(int sample) {
  return std::clamp(sample, -32768, 32767);
}

int scale(int sample, int volume) {
  return (sample * volume) >> 15;
}

// ADSR and volume sweeps share a rate divider. Fast rates change the
// slope, slow rates change the interval between steps.
int ramp(unsigned& counter, int level, unsigned rate, bool down, bool exponential, bool inverted = false) {
  if (rate == 127) {
    return level;
  }
  const int shift = static_cast<int>(rate >> 2);
  const int base = 7 - static_cast<int>(rate & 3);
  int step = (down != inverted ? ~base : base) * (1 << std::max(0, 11 - shift));
  unsigned increment = 32768u >> std::max(0, shift - 11);
  if (exponential && down) {
    step = scale(step, level);
  } else if (exponential && level > 0x6000) {
    const int slow = std::clamp(shift - 9, 0, 2);
    increment >>= slow;
    step >>= 2 - slow;
  }
  counter += std::max(1u, increment);
  if (counter < 32768) {
    return level;
  }
  counter = 0;
  const int next = clamp(level + step);
  return !down ? next : inverted ? std::min(next, 0) : std::max(next, 0);
}

} // namespace

unsigned PsxSpu::flags(unsigned offset) const {
  return read(offset) | (read(offset + 2) << 16);
}

void PsxSpu::envelope(unsigned channel) {
  auto& v = voices_[channel];
  const unsigned base = channel * 8;
  const unsigned first = registers_[base + 4];
  const unsigned second = registers_[base + 5];
  auto& current = registers_[base + 6];
  int level = current & 0x7fff;
  switch (v.stage) {
  case kAttack:
    level = ramp(v.counter, level, (first >> 8) & 127, false, (first & 0x8000) != 0);
    if (level == 32767) {
      v.stage = kDecay;
    }
    break;
  case kDecay:
    level = ramp(v.counter, level, (first >> 2) & 60, true, true);
    if (level <= static_cast<int>(((first & 15) + 1) << 11)) {
      v.stage = kSustain;
    }
    break;
  case kSustain:
    level = ramp(v.counter, level, (second >> 6) & 127, (second & 0x4000) != 0, (second & 0x8000) != 0);
    break;
  case kRelease:
    if ((second & 31) != 31) {
      level = ramp(v.counter, level, (second & 31) << 2, true, (second & 32) != 0);
    }
    if (level == 0) {
      v.stage = kIdle;
    }
    break;
  }
  current = static_cast<std::uint16_t>(level);
}

int PsxSpu::volume(unsigned channel, unsigned side) {
  const unsigned control = registers_[channel * 8 + side];
  auto& current = registers_[(channel == 24 ? 0xdc : 256 + 2 * channel) + side];
  auto& phase = sweep_[2 * channel + side];
  if ((control & 0x8000) == 0) {
    current = static_cast<std::uint16_t>(control << 1);
    phase = 0;
  } else {
    const int previous = static_cast<std::int16_t>(current);
    current = static_cast<std::uint16_t>(ramp(phase, previous, control & 127, (control & 0x2000) != 0,
                                              (control & 0x4000) != 0, (control & 0x1000) != 0));
  }
  return static_cast<std::int16_t>(current);
}

void PsxSpu::noise() {
  const int reload = 0x20000 >> ((applied_ >> 10) & 15);
  // Switching to a faster noise clock selects fewer divider bits.
  // Carry the low phase instead of waiting out the old slow period.
  noise_timer_ &= reload - 1;
  noise_timer_ -= 4 + static_cast<int>((applied_ >> 8) & 3);
  if (noise_timer_ < 0) {
    const unsigned parity = 1 ^ (noise_ >> 15) ^ (noise_ >> 12) ^ (noise_ >> 11) ^ (noise_ >> 10);
    noise_ = ((noise_ << 1) | (parity & 1)) & 0xffff;
    noise_timer_ += reload;
    if (noise_timer_ < 0) {
      noise_timer_ += reload;
    }
  }
}

void PsxSpu::decode(unsigned channel) {
  constexpr int kFirst[] = {0, 60, 115, 98, 122, 0, 0, 0};
  constexpr int kSecond[] = {0, 0, -52, -55, -60, 0, 0, 0};
  auto& v = voices_[channel];
  auto& samples = v.samples;
  std::copy_n(samples.begin() + 28, 3, samples.begin());
  check_irq(v.address);
  check_irq(v.address + 4);
  const unsigned header = ram_[v.address];
  v.flags = header >> 8;
  if ((v.flags & 4) != 0) {
    registers_[channel * 8 + 7] = static_cast<std::uint16_t>(v.address >> 2);
  }
  const unsigned filter = (header >> 4) & 7;
  const unsigned shift = (header & 15) > 12 ? 9 : header & 15;
  for (unsigned i = 0; i < 28; ++i) {
    const unsigned word = ram_[v.address + 1 + i / 4];
    const int nibble = static_cast<std::int16_t>((word >> (4 * (i & 3))) << 12);
    const int prediction = samples[i + 2] * kFirst[filter] + samples[i + 1] * kSecond[filter];
    samples[i + 3] = static_cast<std::int16_t>(clamp((nibble >> shift) + ((prediction + 32) >> 6)));
  }
  v.decoded = true;
}

int PsxSpu::voice(unsigned channel, int previous) {
  auto& v = voices_[channel];
  const unsigned bit = 1u << channel;
  const unsigned base = channel * 8;
  auto& end = registers_[0xce + channel / 16];
  const auto mask = static_cast<std::uint16_t>(1u << (channel & 15));
  if ((key_off_ & bit) != 0 && v.stage != kIdle) {
    v.stage = kRelease;
    v.counter = 0;
  }
  if ((key_on_ & bit) != 0) {
    v = {};
    v.stage = kAttack;
    v.address = (registers_[base + 3] & 0xfffeu) << 2;
    registers_[base + 6] = 0;
    end &= ~mask;
  }
  if (v.stage == kIdle) {
    return 0;
  }
  if (!v.decoded) {
    decode(channel);
  }
  const bool noisy = (flags(0x194) & bit) != 0;
  int sample = 0;
  if (noisy) {
    sample = static_cast<std::int16_t>(noise_);
  } else {
    const auto& weights = kWeights[(v.pitch >> 4) & 255];
    for (unsigned i = 0; i < 4; ++i) {
      sample += scale(v.samples[(v.pitch >> 12) + i], weights[i]);
    }
  }
  const int result = scale(clamp(sample), registers_[base + 6] & 0x7fff);
  envelope(channel);
  unsigned pitch = registers_[base + 2];
  if (channel != 0 && (flags(0x190) & bit) != 0) {
    pitch = static_cast<std::uint16_t>(scale(static_cast<std::int16_t>(pitch), previous + 32768));
  }
  v.pitch += std::min(0x4000u, pitch);
  if (v.pitch >= 28 * 4096) {
    v.pitch -= 28 * 4096;
    v.decoded = false;
    v.address = (v.address + 8) & 0x3ffff;
    if ((v.flags & 1) != 0) {
      end |= mask;
      v.address = (registers_[base + 7] & 0xfffeu) << 2;
      if ((v.flags & 2) == 0 && !noisy) {
        v.stage = kIdle;
        registers_[base + 6] = 0;
      }
    }
  }
  return result;
}

PsxSpu::Stereo PsxSpu::reverb(Stereo input) {
  // Alternating sides share a 22.05 kHz work pointer. One half-band
  // filter decimates the send and another interpolates the return.
  const auto filter = [&](const auto& ring, unsigned side, int shift) {
    constexpr int kPairs[] = {-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246};
    const auto at = [&](unsigned age) { return ring[side * 64 + ((tap_ - age) & 63)]; };
    int total = at(19) * 16384;
    for (unsigned i = 0; i < 10; ++i) {
      total += kPairs[i] * (at(i * 2) + at(38 - i * 2));
    }
    return clamp(total >> shift);
  };
  for (unsigned i = 0; i < 2; ++i) {
    send_[64 * i + tap_] = static_cast<std::int16_t>(clamp(input[i]));
    wet_[64 * i + tap_] = 0;
  }
  const unsigned side = tap_ & 1;
  const unsigned base = registers_[0xd1] * 4u;
  const unsigned size = 0x40000 - base;
  const auto* settings = registers_.data() + 0xe0;
  const auto gain = [&](unsigned index) { return static_cast<std::int16_t>(settings[index]); };
  const auto address = [&](unsigned index, unsigned delay = 0) {
    const unsigned offset = reverb_address_ + 4u * settings[index];
    return base + (offset + size - delay % size) % size;
  };
  const auto load = [&](unsigned index, unsigned delay = 0) {
    const unsigned pos = address(index, delay);
    check_irq(pos);
    return static_cast<std::int16_t>(ram_[pos]);
  };
  const auto store = [&](unsigned index, int value) {
    if ((applied_ & 128) != 0) {
      const unsigned pos = address(index);
      check_irq(pos);
      ram_[pos] = static_cast<std::uint16_t>(clamp(value));
    }
  };
  if ((applied_ & 128) != 0) {
    const int dry = scale(filter(send_, side, 15), gain(30 + side));
    for (unsigned cross = 0; cross < 2; ++cross) {
      const unsigned dest = 10 + 8 * cross + side;
      const int echo = load(16 + 8 * cross + (side ^ cross));
      const int last = load(dest, 1);
      const int delta = dry + scale(echo, gain(7)) - last;
      const int next = last + static_cast<int>((static_cast<std::int64_t>(delta) * gain(2)) >> 15);
      store(dest, gain(2) == -32768 ? -next : next);
    }
  }
  constexpr unsigned kComb[] = {12, 14, 20, 22};
  int total = 0;
  for (unsigned i = 0; i < 4; ++i) {
    total += scale(load(kComb[i] + side), gain(3 + i));
  }
  for (unsigned i = 0; i < 2; ++i) {
    const unsigned dest = 26 + i * 2 + side;
    const int delayed = load(dest, settings[i] * 4u);
    const int feedback = clamp(total - scale(delayed, gain(8 + i)));
    store(dest, feedback);
    total = delayed + scale(feedback, gain(8 + i));
  }
  wet_[64 * side + tap_] = static_cast<std::int16_t>(clamp(total));
  Stereo result{};
  for (unsigned i = 0; i < 2; ++i) {
    result[i] = scale(filter(wet_, i, 14), static_cast<std::int16_t>(registers_[0xc2 + i]));
  }
  tap_ = (tap_ + 1) & 63;
  if (side != 0) {
    reverb_address_ = (reverb_address_ + 1) % size;
  }
  return result;
}

PsxSpu::Stereo PsxSpu::sample(Stereo cd) {
  noise();
  Stereo mix{}, send{};
  const unsigned echo = flags(0x198);
  int previous = 0;
  std::array<int, 4> capture{cd[0], cd[1], 0, 0};
  for (unsigned channel = 0; channel < 24; ++channel) {
    previous = voice(channel, previous);
    if (channel == 1 || channel == 3) {
      capture[2 + channel / 2] = previous;
    }
    for (unsigned side = 0; side < 2; ++side) {
      const int output = scale(previous, volume(channel, side));
      mix[side] += output;
      if ((echo & (1u << channel)) != 0) {
        send[side] += output;
      }
    }
  }
  key_on_ = key_off_ = 0;
  if ((applied_ & 0xc000) != 0xc000) {
    mix = {};
    send = {};
  }
  if ((registers_[kRamControl / 2] & 12) != 0) {
    for (unsigned i = 0; i < capture.size(); ++i) {
      const unsigned address = i * 512 + capture_;
      check_irq(address);
      ram_[address] = static_cast<std::uint16_t>(capture[i]);
    }
    capture_ = (capture_ + 1) & 511;
  }
  for (unsigned side = 0; side < 2; ++side) {
    if ((applied_ & 1) != 0) {
      const int input = scale(cd[side], static_cast<std::int16_t>(registers_[0xd8 + side]));
      mix[side] += input;
      if ((applied_ & 4) != 0) {
        send[side] += input;
      }
    }
  }
  const auto wet = reverb(send);
  for (unsigned side = 0; side < 2; ++side) {
    mix[side] = clamp(scale(clamp(mix[side] + wet[side]), volume(24, side)));
  }
  return mix;
}

} // namespace vitrine::devices
