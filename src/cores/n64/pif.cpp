// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/n64/machine.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::cores::n64 {

std::array<std::uint8_t, 32768> Machine::blank_pak(unsigned port) {
  // N64brew Controller Pak filesystem. Give each port a stable serial.
  std::array<std::uint8_t, 32768> image{};
  for (unsigned offset : {0x20, 0x60, 0x80, 0xc0}) {
    auto* id = image.data() + offset;
    id[23] = static_cast<std::uint8_t>(port + 1);
    id[25] = 1;
    id[26] = 1;
    const auto sum = 0x101 + id[23];
    id[28] = static_cast<std::uint8_t>(sum >> 8);
    id[29] = static_cast<std::uint8_t>(sum);
    id[30] = static_cast<std::uint8_t>((0xfff2 - sum) >> 8);
    id[31] = static_cast<std::uint8_t>(0xfff2 - sum);
  }
  for (unsigned table : {0x100, 0x200}) {
    for (unsigned page = 5; page < 128; ++page) {
      image[table + 2 * page + 1] = 3;
      image[table + 1] += 3;
    }
  }
  return image;
}

void Machine::set_pak(unsigned port, Pak type) {
  if (port >= paks_.size() || paks_[port] == type) {
    return;
  }
  paks_[port] = type;
  motors_[port] = unlocked_[port] = pak_error_[port] = 0;
  pak_memory_[port].clear();
  if (type == Pak::Memory) {
    const auto image = blank_pak(port);
    pak_memory_[port].assign(image.begin(), image.end());
  }
}

void Machine::insert_pak(unsigned port, std::span<std::uint8_t> image) {
  if (port < pak_images_.size() && (image.empty() || image.size() == 32768)) {
    pak_images_[port] = image;
    motors_[port] = unlocked_[port] = pak_error_[port] = 0;
  }
}

void Machine::change_game_boy(unsigned port, std::span<const std::uint8_t> image) {
  auto& cartridge = game_boy_[port];
  cartridge.remove();
  if (!image.empty()) {
    cartridge.insert(image);
  }
  transfers_[port] = {};
  transfers_[port].last = cpu_.clocks();
  motors_[port] = unlocked_[port] = pak_error_[port] = 0;
}

void Machine::clock_transfer(unsigned port) {
  auto& pak = transfers_[port];
  const auto elapsed = cpu_.clocks() - pak.last;
  pak.last = cpu_.clocks();
  // Carry the remainder from VR4300 clocks to double-speed Game Boy ticks.
  pak.fraction += elapsed * 8388608;
  const auto ticks = static_cast<unsigned>(pak.fraction / 93750000);
  pak.fraction %= 93750000;
  game_boy_[port].run(ticks, pak.powered);
}

void Machine::transfer_block(unsigned port, unsigned address, std::span<const std::uint8_t> data,
                             std::span<std::uint8_t> reply) {
  auto& pak = transfers_[port];
  auto& cartridge = game_boy_[port];
  const bool write = !data.empty();
  const unsigned window = (address >> 12) & 7;
  if (cartridge.present()) {
    clock_transfer(port);
  }
  if (window < 2) {
    if (write) {
      if (data.back() == 0xfe) {
        pak.enabled = pak.powered = false;
      } else if (data.back() == 0x84 && !pak.enabled) {
        pak.enabled = true;
        pak.bank = 3;
        pak.reset = 0;
      }
    } else if (pak.enabled) {
      std::fill_n(reply.begin(), 32, 0x84);
    }
    return;
  }
  if (!pak.enabled) {
    return;
  }
  if (window == 2) {
    if (write) {
      pak.bank = data.back() < 4 ? data.back() : 0;
    } else {
      std::fill_n(reply.begin(), 32, pak.bank);
    }
  } else if (window == 3) {
    if (write) {
      const bool power = (data.back() & 1) != 0;
      if (power && !pak.powered) {
        pak.reset = 3;
        if (cartridge.present()) {
          cartridge.power_on();
        }
      }
      pak.powered = power;
    } else {
      const unsigned status = (cartridge.present() ? 0x80 : 0xc0) | (pak.powered ? 1 : 0);
      for (auto& byte : reply.first<32>()) {
        byte = static_cast<std::uint8_t>(status | (pak.reset << 2));
        if (pak.reset > (pak.powered ? 2 : 0)) {
          --pak.reset;
        }
      }
    }
  } else if (pak.powered && cartridge.present()) {
    const auto base = pak.bank * 0x4000 + (address & 0x3fff);
    for (unsigned i = 0; i < 32; ++i) {
      const auto location = static_cast<std::uint16_t>(base + i);
      if (write) {
        cartridge.write(location, data[i]);
      } else {
        reply[i] = cartridge.read(location, 0xff);
      }
    }
  }
}

unsigned Machine::pak_command(unsigned port, std::span<const std::uint8_t> request, std::span<std::uint8_t> reply) {
  // N64brew Joybus Protocol. The low five bits protect the block address.
  constexpr unsigned parity[] = {0x15, 0x1f, 0x0b, 0x16, 0x19, 7, 0x0e, 0x1c, 0x0d, 0x1a, 1};
  const unsigned raw = (request[1] << 8) | request[2];
  const unsigned address = raw & 0xffe0;
  unsigned check = raw & 31;
  for (unsigned bit = 0; bit < 11; ++bit) {
    if (address & (32u << bit)) {
      check ^= parity[bit];
    }
  }
  pak_error_[port] = check ? 4 : 0;
  const bool write = request[0] == 3;
  const auto type = game_boy_[port].present() ? Pak::Transfer :
                    !pak_images_[port].empty() ? Pak::Memory : paks_[port];
  const bool present = type != Pak::None && !check;
  if (present && type == Pak::Transfer) {
    transfer_block(port, address, request.subspan(3), reply);
  } else if (present && type == Pak::Memory && address < 0x8000) {
    auto* bytes = active_memory(port).data() + address;
    if (write) {
      std::copy_n(request.begin() + 3, 32, bytes);
    } else {
      std::copy_n(bytes, 32, reply.begin());
    }
  } else if (present && type == Pak::Bio && !write && address >= 0x8000) {
    // The Bio Sensor pulls the signal low for 200 ms per beat.
    const bool pulse = cpu_.clocks() % beat_period_ < 18750000;
    std::fill_n(reply.begin(), 32, address < 0xc000 ? 0x81 : pulse ? 0 : 3);
  } else if (present && type == Pak::Rumble && address >= 0x8000) {
    // The OEM Rumble Pak decodes A14 separately from the unlock register.
    const bool motor = address >= 0xc000;
    auto& latch = motor ? motors_[port] : unlocked_[port];
    if (write) {
      latch = motor ? request.back() & 1 : request.back() == 0x80 ? 0x80 : 0;
    } else {
      std::fill_n(reply.begin(), 32, latch);
    }
  }
  const auto crc = joybus_crc(write ? request.subspan(3) : std::span<const std::uint8_t>(reply.first(32)));
  reply[write ? 0 : 32] = present ? crc : static_cast<std::uint8_t>(~crc);
  return write ? 1 : 33;
}

std::uint8_t joybus_crc(std::span<const std::uint8_t> data) {
  std::uint8_t crc = 0;
  for (const auto byte : data) {
    crc ^= byte;
    for (unsigned bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint8_t>((crc << 1) ^ ((crc & 0x80) ? 0x85 : 0));
    }
  }
  return crc;
}

void Machine::set_heart_rate(unsigned bpm) {
  beat_period_ = 60ull * 93750000 / std::clamp(bpm, 30u, 180u);
}

void Machine::set_mouse(unsigned port, bool left, bool right, int x, int y) {
  if (port >= pads_.size()) {
    return;
  }
  // The ball counters accumulate between Joybus polls. Host Y grows down.
  const auto previous = mouse_[port] ? pads_[port] : 0u;
  const auto counter = [](unsigned byte, int delta) {
    const int old = static_cast<std::int8_t>(byte);
    return static_cast<std::uint8_t>(std::clamp(old + delta, -128, 127));
  };
  mouse_[port] = true;
  connected_[port] = true;
  pads_[port] = (left ? 0x80000000u : 0) | (right ? 0x40000000u : 0) |
                (counter(previous >> 8, x) << 8) | counter(previous, -y);
}

void Machine::set_pad(unsigned port, bool connected, std::uint16_t buttons, int x, int y) {
  if (port >= pads_.size()) {
    return;
  }
  connected_[port] = connected || has_accessory_image(port);
  mouse_[port] = false;
  // The gate joins (80,0) and (68,68) in each octant. Scale both
  // components by the same factor so the requested angle is preserved.
  x = std::clamp(x, -80, 80);
  y = std::clamp(y, -80, 80);
  const int extent = 17 * std::max(std::abs(x), std::abs(y)) + 3 * std::min(std::abs(x), std::abs(y));
  if (extent > 1360) {
    x = x * 1360 / extent;
    y = y * 1360 / extent;
  }
  buttons &= 0xff3f;
  if ((buttons & 0x0c00) == 0x0c00) {
    buttons &= 0xf3ff;
  }
  if ((buttons & 0x0300) == 0x0300) {
    buttons &= 0xfcff;
  }
  if ((buttons & 0x1030) == 0x1030) {
    buttons ^= 0x1080; // L + R + Start asserts reset in place of Start
    x = y = 0;
  }
  pads_[port] = (std::uint32_t{buttons} << 16) | (static_cast<std::uint8_t>(x) << 8) |
                static_cast<std::uint8_t>(y);
}

// N64brew PIF-NUS. Command 01 configures a sequence of transfers once.
// Repeated SI reads reuse the offsets, but take the flags and payload
// from the current contents of PIF RAM.
void Machine::configure_joybus() {
  const auto ram = std::span(pif_).last<64>();
  joybus_offsets_.fill(0xff);
  unsigned at = 0;
  for (auto& offset : joybus_offsets_) {
    while (at < 63 && ram[at] == 0xff) {
      ++at; // padding between channels
    }
    if (at >= 63 || ram[at] == 0xfe) {
      break; // end of frame
    }
    if (ram[at] == 0 || ram[at] == 0xfd) {
      ++at; // skip or reset this channel
      continue;
    }
    if (at + 1 >= 63) {
      break;
    }
    const auto sent = ram[at] & 63u;
    const auto received = ram[at + 1] & 63u;
    const auto next = at + 2 + sent + received;
    if (next > 63) {
      break; // incomplete handshake
    }
    offset = static_cast<std::uint8_t>(at);
    at = next;
  }
}

void Machine::tick_rtc() {
  if (rtc_[1] & 6) {
    return;
  }
  auto date = std::span(rtc_).last<8>();
  auto decimal = [](unsigned bcd) { return (bcd >> 4) * 10 + (bcd & 15); };
  auto increment = [&](unsigned field, unsigned limit, unsigned first = 0) {
    const unsigned flag = field == 2 ? 0x80 : 0;
    const auto value = decimal(date[field] & ~flag) + 1;
    const auto next = value > limit ? first : value;
    date[field] = static_cast<std::uint8_t>(flag | ((next / 10) << 4) | (next % 10));
    return value > limit;
  };
  if (!increment(0, 59) || !increment(1, 59) || !increment(2, 23)) {
    return;
  }
  increment(4, 6);
  constexpr unsigned days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const auto month = std::clamp(decimal(date[5]), 1u, 12u);
  const auto year = 1900 + (date[7] & 1) * 100 + decimal(date[6]);
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  if (increment(3, days[month - 1] + (month == 2 && leap), 1) && increment(5, 12, 1) && increment(6, 99)) {
    date[7] ^= 1;
  }
}

unsigned Machine::rtc_command(std::span<const std::uint8_t> request, std::span<std::uint8_t> reply) {
  auto status = [&]() -> std::uint8_t { return (rtc_[1] & 6) ? 0x80 : 0; };
  if (request[0] == 6 && request.size() == 1) {
    if (has_rtc_) {
      reply[1] = 0x10;
      reply[2] = status();
    }
    return 3;
  }
  if (!has_rtc_ || request.size() < 2) {
    return 0;
  }
  const auto block = request[1] & 3;
  if (request[0] == 7 && request.size() == 2) {
    if (block != 3) {
      std::copy_n(rtc_.begin() + block * 8, 8, reply.begin());
    }
    reply[8] = status();
    return 9;
  }
  if (request[0] == 8 && request.size() == 10) {
    if (block == 0) {
      rtc_[0] = request[2] & 3;
      rtc_[1] = request[3] & 0x86;
      rtc_[4] = request[6] & 0x7f;
      rtc_[5] = request[7] & 0x3f;
    } else if ((block == 1 && !(rtc_[0] & 1)) || (block == 2 && !(rtc_[0] & 2) && status())) {
      std::copy_n(request.begin() + 2, 8, rtc_.begin() + block * 8);
    }
    reply[0] = status();
    return 1;
  }
  return 0;
}

void Machine::poll_joybus() {
  auto ram = std::span(pif_).last<64>();
  for (unsigned port = 0; port < joybus_offsets_.size(); ++port) {
    const auto offset = joybus_offsets_[port];
    if (offset >= 62 || (ram[offset] & 0xc0) != 0) {
      continue; // no handshake, skip or reset
    }
    auto& receive = ram[offset + 1];
    receive &= 63;
    const bool serial = port == pads_.size();
    const bool voice = port == 3 && has_vru_;
    if (serial ? (!eeprom_size_ && !has_rtc_) : !voice && !connected_[port]) {
      receive |= 0x80;
      continue;
    }
    const auto sent = ram[offset] & 63u;
    const auto start = offset + 2u;
    if (!sent || start + sent + receive > 63) {
      receive |= 0x40;
      continue;
    }
    const auto command = ram[start];
    auto response = ram.subspan(start + sent, receive);
    std::array<std::uint8_t, 37> reply{};
    unsigned length = 0;
    if (voice) {
      length = vru_.command(ram.subspan(start, sent), reply, cpu_.clocks(), rom_[0x3e] == 'J');
    } else if (serial && command >= 6 && command <= 8) {
      length = rtc_command(ram.subspan(start, sent), reply);
    } else if (serial && !eeprom_size_) {
      receive |= 0x80;
      continue;
    } else if (serial) {
      const bool busy = deadlines_[EepromDone] != UINT64_MAX;
      if ((command == 0 || command == 0xff) && sent == 1) {
        reply[1] = eeprom_size_ == 512 ? 0x80 : 0xc0;
        reply[2] = busy ? 0x80 : 0;
        length = 3;
      } else if (command == 4 && sent == 2) {
        const auto block = ram[start + 1] & (eeprom_size_ / 8 - 1);
        std::copy_n(eeprom_.begin() + block * 8, 8, reply.begin());
        length = 8;
      } else if (command == 5 && sent == 10) {
        reply[0] = busy ? 0x80 : 0;
        if (!busy) {
          eeprom_block_ = static_cast<std::uint8_t>(ram[start + 1] & (eeprom_size_ / 8 - 1));
          std::copy_n(ram.begin() + start + 2, 8, eeprom_latch_.begin());
          // Use the six millisecond upper bound from N64brew.
          schedule(EepromDone, cpu_.clocks() + 562500);
        }
        length = 1;
      }
    } else if ((command == 0 || command == 0xff) && sent == 1) {
      reply[0] = mouse_[port] ? 2 : 5;
      const bool present = !mouse_[port] && (paks_[port] != Pak::None || has_accessory_image(port));
      reply[2] = static_cast<std::uint8_t>((present ? 1 : 2) | pak_error_[port]);
      pak_error_[port] = 0;
      length = 3;
    } else if (command == 1 && sent == 1) {
      for (unsigned n = 0; n < 4; ++n) {
        reply[n] = static_cast<std::uint8_t>(pads_[port] >> (24 - n * 8));
      }
      if (mouse_[port]) {
        pads_[port] &= 0xffff0000u;
      }
      length = 4;
    } else if (!mouse_[port] && ((command == 2 && sent == 3) || (command == 3 && sent == 35))) {
      length = pak_command(port, ram.subspan(start, sent), reply);
    }
    std::copy_n(reply.begin(), std::min<std::size_t>(length, response.size()), response.begin());
    if (!length || response.size() > length) {
      receive |= 0x40;
    }
  }
}

} // namespace vitrine::cores::n64
