// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/rom/backup/eeprom.cc, changed for Vitrine (README.md)

#include <nba/rom/backup/eeprom.hh>

using namespace nba::core;

namespace nba {

static constexpr int g_addr_bits[2] = { 6, 14 };
static constexpr int g_save_size[2] = { 512, 8192 };

EEPROM::EEPROM(Size size_hint, core::Scheduler& scheduler)
    : Backup(g_save_size[SIZE_64K])
    , size(size_hint == DETECT ? SIZE_64K : size_hint)
    , scheduler(scheduler)
    , detect_size(size_hint == DETECT) {
  scheduler.Register(Scheduler::EventClass::EEPROM_ready, this, &EEPROM::OnReadyAfterWrite);

  Reset();
}

void EEPROM::Reset() {
  state = STATE_ACCEPT_COMMAND;
  address = 0;
  ResetSerialBuffer();
}

auto EEPROM::Cell(int index) -> u8& {
  return memory[index & (g_save_size[size] - 1)];
}

void EEPROM::ResetSerialBuffer() {
  serial_buffer = 0;
  transmitted_bits = 0;
}

auto EEPROM::Read(u32 address) -> u8 {
  if(state & STATE_READING) {
    if(state & STATE_DUMMY_NIBBLE) {
      // Four bits that simply are ignored but will be send.
      if(++transmitted_bits == 4) {
        state &= ~STATE_DUMMY_NIBBLE;
        ResetSerialBuffer();
      }
      return 0;
    }

    int bit   = transmitted_bits % 8;
    int index = transmitted_bits / 8;

    if(++transmitted_bits == 64) {
      state = STATE_ACCEPT_COMMAND;
      ResetSerialBuffer();
    }

    return (Cell(this->address + index) >> (7 - bit)) & 1;
  }

  return (state & STATE_BUSY) ? 0 : 1;
}

void EEPROM::Write(u32 address, u8 value) {
  if(state & (STATE_READING | STATE_BUSY)) return;

  value &= 1;

  serial_buffer = (serial_buffer << 1) | value;
  transmitted_bits++;

  if(state == STATE_ACCEPT_COMMAND && transmitted_bits == 2) {
    switch(serial_buffer) {
      case 2: {
        state = STATE_WRITE_MODE  |
                STATE_GET_ADDRESS |
                STATE_WRITING     |
                STATE_EAT_DUMMY;
        break;
      }
      case 3: {
        state = STATE_READ_MODE   |
                STATE_GET_ADDRESS |
                STATE_EAT_DUMMY;
        break;
      }
    }
    ResetSerialBuffer();
  } else if(state & STATE_GET_ADDRESS) {
    if(transmitted_bits == g_addr_bits[size]) {
      this->address  = serial_buffer * 8;
      this->address &= 0x1FFF;

      if(state & STATE_WRITE_MODE) {
        for(int i = 0; i < 8; i++) Cell(this->address + i) = 0;
      }

      state &= ~STATE_GET_ADDRESS;
      ResetSerialBuffer();
    }
  } else if(state & STATE_WRITING) {
    int bit   = (transmitted_bits - 1) % 8;
    int index = (transmitted_bits - 1) / 8;

    Cell(this->address + index) |= value << (7 - bit);

    // @todo: should the EEPROM be reprogrammed if the dummy bit is never read?
    if(transmitted_bits == 64) {
      state &= ~STATE_WRITING;
      ResetSerialBuffer();
    }
  } else if(state & STATE_EAT_DUMMY) {
    state &= ~STATE_EAT_DUMMY;

    if(state & STATE_READ_MODE) {
      state |= STATE_READING | STATE_DUMMY_NIBBLE;
    } else if(state & STATE_WRITE_MODE) {
      /**
       * It takes ~6 ms for the EEPROM chip to actually write the data.
       * Presumably a new command cannot be submitted during those ~6 ms.
       * The exact timing varies based on environmental temperature and likely from cartridge to cartridge.
       */
      state = STATE_BUSY;
      scheduler.Add(101400, Scheduler::EventClass::EEPROM_ready);
    }

    ResetSerialBuffer();
  }
}

void EEPROM::SetSizeHint(Size size) {
  if(detect_size) {
    this->size = size;
    detect_size = false;
  }
}

void EEPROM::OnReadyAfterWrite() {
  state = STATE_ACCEPT_COMMAND;
}

} // namespace nba
