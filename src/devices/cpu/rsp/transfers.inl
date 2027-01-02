// SPDX-License-Identifier: ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 ares/n64/rsp/{interpreter-vpu,rsp}.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

namespace vitrine::devices::rsp {

inline unsigned byte_at(const Vector& v, unsigned index) {
  return (v[(index >> 1) & 7] >> ((index & 1) ? 0 : 8)) & 255;
}

inline void put_byte(Vector& v, unsigned index, unsigned value) {
  auto& lane = v[(index >> 1) & 7];
  const unsigned shift = (index & 1) ? 0 : 8;
  lane = static_cast<std::uint16_t>((lane & ~(255u << shift)) | ((value & 255) << shift));
}

inline void Processor::cop2(const Instruction& i) {
  if (i.rs >= 16) {
    compute(i);
    return;
  }
  const unsigned e = (i.immediate >> 7) & 15;
  auto& v = state_.v[i.rd];
  auto& r = state_.r[i.rt];
  auto& flags = (i.rd & 3) == 0 ? state_.vco : (i.rd & 3) == 1 ? state_.vcc : state_.vce;
  switch (i.rs) {
  case 0:
    r = extend((byte_at(v, e) << 8) | byte_at(v, e + 1), 0x8000);
    break;
  case 2:
    r = extend(flags, 0x8000);
    break;
  case 4:
    put_byte(v, e, r >> 8);
    if (e != 15) {
      put_byte(v, e + 1, r);
    }
    break;
  case 6:
    flags = static_cast<std::uint16_t>(r & ((i.rd & 2) ? 255 : 65535));
    break;
  }
}

inline void Processor::transfer(const Instruction& i, std::uint32_t address) {
  static constexpr auto kTransfers = []<std::size_t... n>(std::index_sequence<n...>) {
    return std::array<void (Processor::*)(const Instruction&, std::uint32_t), 64>{
        &Processor::move_bytes<n / 2, (n & 1) != 0>...};
  }(std::make_index_sequence<64>{});
  (this->*kTransfers[2 * i.rd + (i.op == 58)])(i, address);
}

template <unsigned kind, bool writing>
void Processor::move_bytes(const Instruction& i, std::uint32_t address) {
  const unsigned e = (i.immediate >> 7) & 15;
  auto& v = state_.v[i.rt];
  const auto read = [&](unsigned a) { return state_.data[a & 4095]; };
  const auto write = [&](unsigned a, unsigned value) { state_.data[a & 4095] = static_cast<std::uint8_t>(value); };
  if constexpr (kind <= 5) {
    // Byte through doubleword, quad to next boundary and reverse quad.
    // Stores wrap around the vector. Loads stop at its last byte.
    const unsigned tail = address & 15;
    const auto count = kind < 4 ? 1u << kind : kind == 4 ? 16 - tail : tail;
    const auto start = kind == 5 ? address - tail : address;
    const auto element = kind == 5 ? e + 16 - tail : e;
    if (((element | count) & 1) == 0 && element + count <= 16 && (start & 4095) + count <= 4096) { // whole lanes
      auto* bytes = state_.data.data() + (start & 4095);
      for (unsigned lane = element / 2; lane < (element + count) / 2; ++lane, bytes += 2) {
        if constexpr (writing) {
          bytes[0] = static_cast<std::uint8_t>(v[lane] >> 8);
          bytes[1] = static_cast<std::uint8_t>(v[lane]);
        } else {
          v[lane] = static_cast<std::uint16_t>(bytes[0] << 8 | bytes[1]);
        }
      }
      return;
    }
    for (unsigned j = 0; j < count; ++j) {
      if (writing) {
        write(start + j, byte_at(v, element + j));
      } else if (element + j < 16) {
        put_byte(v, element + j, read(start + j));
      }
    }
    return;
  }

  // Packed and transpose transfers rotate inside a 16-byte window
  // beginning at an eight-byte boundary.
  const auto window = [&](unsigned offset) { return (address & ~7u) + (offset & 15); };
  const unsigned base = address & 7;
  if constexpr (kind == 6 || kind == 7) {
    for (unsigned j = 0; j < 8; ++j) {
      if (writing) {
        const unsigned shift = ((e + j) & 8) == 0 ? 14 - kind : kind + 1;
        write(address + j, v[(e + j) & 7] >> shift);
      } else {
        v[j] = static_cast<std::uint16_t>(read(window(base + j - e)) << (14 - kind));
      }
    }
  } else if constexpr (kind == 8) {
    for (unsigned j = 0; j < 16; j += 2) {
      if (writing) {
        write(window(base + j), (byte_at(v, e + j) << 1) | (byte_at(v, e + j + 1) >> 7));
      } else {
        v[j / 2] = static_cast<std::uint16_t>(read(window(base + j - e)) << 7);
      }
    }
  } else if constexpr (kind == 9) {
    if constexpr (writing) {
      constexpr unsigned kFirst[] = {0, 6, 8, 8, 1, 7, 8, 8, 4, 8, 8, 3, 5, 8, 8, 0};
      const unsigned first = kFirst[e];
      for (unsigned j = 0; j < 4; ++j) {
        const unsigned lane = (first & 4) | ((first + j) & 3);
        write(window(base + 4 * j), first == 8 ? 0 : v[lane] >> 7);
      }
    } else {
      Vector temp{};
      for (unsigned j = 0; j < 8; ++j) {
        temp[j] = static_cast<std::uint16_t>(read(window(base - e + 4 * j + (j >= 4 ? 8 : 0))) << 7);
      }
      for (unsigned j = e; j < std::min(16u, e + 8); ++j) {
        put_byte(v, j, byte_at(temp, j));
      }
    }
  } else if constexpr (kind == 10 && writing) {
    for (unsigned j = 0; j < 16; ++j) {
      write(window(base + j), byte_at(v, e + j));
    }
  } else if constexpr (kind == 11) {
    const auto group = i.rt & 24;
    for (unsigned j = 0; j < 16; ++j) {
      if (writing) {
        const auto offset = j - (e & 14);
        write(window(base + offset), byte_at(state_.v[group + j / 2], offset));
      } else {
        const unsigned reg = group + (((e >> 1) + j / 2) & 7);
        put_byte(state_.v[reg], j, read(window(e + (address & 8) + j)));
      }
    }
  }
}

} // namespace vitrine::devices::rsp
