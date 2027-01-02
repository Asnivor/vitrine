// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

namespace vitrine::devices::rsp {

template <class Bus>
bool Processor::execute(Bus& bus, const Instruction& i) {
  auto& r = state_.r;
  const auto a = r[i.rs], b = r[i.rt];
  const auto sa = static_cast<std::int32_t>(a), sb = static_cast<std::int32_t>(b);
  const auto imm = extend(i.immediate, 0x8000);
  const auto address = a + imm;
  const auto pc = state_.pc;
  state_.pc = state_.next;
  state_.next = (state_.pc + 4) & 0xffc;
  const auto branch = [&](bool take) {
    if (take) {
      state_.pipeline.taken = true;
      state_.next = (pc + 4 + imm * 4) & 0xffc;
    }
  };
  switch (i.op) {
  case 2:
  case 3:
    if (i.op == 3) {
      r[31] = (pc + 8) & 0xffc;
    }
    state_.pipeline.taken = true;
    state_.next = (i.immediate << 2) & 0xffc;
    break;
  case 4: branch(a == b); break;
  case 5: branch(a != b); break;
  case 6: branch(sa <= 0); break;
  case 7: branch(sa > 0); break;
  case 8:
  case 9: r[i.rt] = address; break;
  case 10: r[i.rt] = sa < static_cast<std::int32_t>(imm); break;
  case 11: r[i.rt] = a < imm; break;
  case 12: r[i.rt] = a & i.immediate; break;
  case 13: r[i.rt] = a | i.immediate; break;
  case 14: r[i.rt] = a ^ i.immediate; break;
  case 15: r[i.rt] = i.immediate << 16; break;
  case 16:
    if (i.rs == 0) {
      r[i.rt] = bus.rsp_read(i.rd & 15);
    } else if (i.rs == 4) {
      bus.rsp_write(i.rd & 15, b);
      return true;
    }
    break;
  case 18: cop2(i); break;
  case 50:
  case 58: transfer(i, a + transfer_offset(i)); break;
  case 32: r[i.rt] = extend(load(address, 1), 0x80); break;
  case 33: r[i.rt] = extend(load(address, 2), 0x8000); break;
  case 35:
  case 39: r[i.rt] = load(address, 4); break;
  case 36: r[i.rt] = load(address, 1); break;
  case 37: r[i.rt] = load(address, 2); break;
  case 40: store(address, b, 1); break;
  case 41: store(address, b, 2); break;
  case 43: store(address, b, 4); break;

  // SPECIAL. Signed arithmetic wraps too. Capture both operands before
  // writing the link since JALR can use the same register twice.
  case 64: r[i.rd] = b << i.shift; break;
  case 66: r[i.rd] = b >> i.shift; break;
  case 67: r[i.rd] = static_cast<std::uint32_t>(sb >> i.shift); break;
  case 68: r[i.rd] = b << (a & 31); break;
  case 70: r[i.rd] = b >> (a & 31); break;
  case 71: r[i.rd] = static_cast<std::uint32_t>(sb >> (a & 31)); break;
  case 72:
  case 73:
    state_.pipeline.taken = true;
    state_.next = a & 0xffc;
    if (i.op == 73) {
      r[i.rd] = (pc + 8) & 0xffc;
    }
    break;
  case 77:
    bus.rsp_break();
    return true;
  case 96:
  case 97: r[i.rd] = a + b; break;
  case 98:
  case 99: r[i.rd] = a - b; break;
  case 100: r[i.rd] = a & b; break;
  case 101: r[i.rd] = a | b; break;
  case 102: r[i.rd] = a ^ b; break;
  case 103: r[i.rd] = ~(a | b); break;
  case 106: r[i.rd] = sa < sb; break;
  case 107: r[i.rd] = a < b; break;
  case 128:
  case 129:
  case 144:
  case 145:
    branch((i.op & 1) ? sa >= 0 : sa < 0);
    if (i.op >= 144) {
      r[31] = (pc + 8) & 0xffc;
    }
    break;
  }
  return false;
}

} // namespace vitrine::devices::rsp
