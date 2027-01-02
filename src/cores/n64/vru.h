// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) gopher64 contributors
// Derived from: gopher64 @ b8f9a70ad2183b376195e77ada582f18cca1844c src/device/controller/vru.rs
// Modifications: Copyright (C) 2026 Vitrine contributors. Clocked input, explicit byte order and fixed storage.

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <span>

namespace vitrine::cores::n64 {

std::uint8_t joybus_crc(std::span<const std::uint8_t> data);

// Voice Recognition Unit on port 4. The game uploads its own vocabulary.
// A recorded input selects a word by its position in that vocabulary.
struct Vru {
  std::uint64_t until = 0;
  std::uint16_t choice = 0, words = 0;
  std::uint8_t state = 0, status = 0;
  bool loading = false, starting = false;

  void reset(bool japan) {
    *this = {};
    state = japan ? 0 : 1;
  }

  void select(unsigned number, std::uint64_t now) {
    if (number && number <= words && now < until) {
      choice = static_cast<std::uint16_t>(number);
    }
  }

  unsigned command(std::span<const std::uint8_t> tx, std::span<std::uint8_t> rx, std::uint64_t now, bool japan) {
    switch (tx.front()) {
    case 0xff:
      reset(japan);
      [[fallthrough]];
    case 0:
      if (starting) {
        starting = false;
        state = 1;
      } else if (state == 1 && now < until) {
        state = 5;
        status = 0;
      } else if (state == 5 && now >= until) {
        state = status = 0;
      }
      rx[1] = 1;
      rx[2] = status;
      return 3;
    case 9: {
      // Result words on the wire are little endian. Unused candidates
      // carry 0x7fff and each has a second word for the error count.
      const auto put = [&](unsigned index, unsigned value) {
        rx[index * 2] = static_cast<std::uint8_t>(value);
        rx[index * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
      };
      put(0, 0x8000);
      put(1, 0x0f00);
      put(3, choice ? 1 : 0);
      put(4, 3000);
      put(5, 3000);
      put(6, 0x8004);
      for (unsigned i = 0; i < 5; ++i) {
        put(7 + i * 2, i == 0 && choice ? choice - 1 : 0x7fff);
      }
      put(17, 0x40);
      rx[36] = joybus_crc(rx.first(36));
      state = 1;
      choice = 0;
      return 37;
    }
    case 10:
      if (tx.size() < 23) {
        return 0;
      }
      rx[0] = joybus_crc(tx.subspan(3, 20));
      loading = true;
      status = 0;
      return 1;
    case 11:
      rx[0] = state;
      rx[2] = joybus_crc(rx.first(2));
      if (loading && words < 256) {
        ++words;
      }
      loading = false;
      status = 1;
      return 3;
    case 12:
      if (tx.size() < 7) {
        return 0;
      }
      rx[0] = joybus_crc(tx.subspan(3, 4));
      status = 0;
      if (rx[0] == 0x4e) {
        starting = true;
        choice = 0;
        until = now + 187500000;
      } else if (rx[0] == 0xef) {
        until = 0;
      } else if (tx[3] == 2) {
        words = choice = state = 0;
        loading = false;
      }
      return 1;
    case 13:
      if (tx.size() < 3) {
        return 0;
      }
      if (!tx[1] && !tx[2]) {
        until = 0;
      }
      return 1;
    default:
      return 0;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.sync("vru_until", until);
    archive.sync("vru_choice", choice);
    archive.sync("vru_words", words);
    archive.sync("vru_state", state);
    archive.sync("vru_status", status);
    archive.sync("vru_loading", loading);
    archive.sync("vru_starting", starting);
  }
};

} // namespace vitrine::cores::n64
