// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::devices {

template <class Link>
void Arm<Link>::internal() {
  if constexpr (requires { link_.fast(); }) {
    if (model_ == ArmModel::Arm3 && cache_.fast()) {
      link_.fast();
      return;
    }
  }
  link_.idle(ArmCycle::I);
}

template <class Link>
ArmRead Arm<Link>::bus_read(ArmCycle cycle, std::uint32_t address, bool byte, bool user, bool fetch) {
  if (model_ != ArmModel::Arm3 || !cache_.enabled()) {
    return link_.read(cycle, address, byte, user, fetch);
  }
  const auto index = (address >> 2) & 3;
  std::uint32_t value;
  if (const auto* hit = cache_.find(address, user)) {
    internal();
    value = (*hit)[index];
  } else if (cache_.cacheable(address)) {
    // VL86C020 Line Fetch (figure 26). Only the first access can abort.
    ArmCache::Line line{};
    const auto base = address & ~15u;
    const auto first = link_.read(ArmCycle::N, base, false, user, fetch);
    if (first.abort) {
      return first;
    }
    line[0] = first.value;
    for (unsigned i = 1; i < line.size(); ++i) {
      line[i] = link_.read(ArmCycle::S, base + 4 * i, false, user, fetch).value;
    }
    cache_.install(address, user, line);
    value = line[index];
  } else {
    return link_.read(cycle, address, byte, user, fetch);
  }
  return {byte ? (value >> ((address & 3) * 8)) & 255 : value};
}

template <class Link>
bool Arm<Link>::write(ArmCycle cycle, std::uint32_t address, std::uint32_t value, bool byte, bool user) {
  const bool aborted = link_.write(cycle, address, value, byte, user);
  if (!aborted && model_ == ArmModel::Arm3) {
    cache_.written(address, value, byte, user);
  }
  return aborted;
}

template <class Link>
void Arm<Link>::fetch(unsigned slot, std::uint32_t address) {
  const auto read = bus_read(sequential_ ? ArmCycle::S : ArmCycle::N, address, false, mode() == ArmMode::User, true);
  pipeline_[slot] = read.value;
  faults_[slot] = static_cast<std::uint8_t>(read.abort);
  sequential_ = true;
}

template <class Link>
void Arm<Link>::jump(std::uint32_t address) {
  registers_[kPc] = psr() | (address & kProgram);
  sequential_ = false;
  fetch(0, pc());
  fetch(1, ahead(4));
}

template <class Link>
void Arm<Link>::reset() {
  if (model_ == ArmModel::Arm3) {
    cache_ = {};
  }
  registers_.fill(0);
  registers_[kPc] = kIrqDisable | kFiqDisable | static_cast<unsigned>(ArmMode::Supervisor);
  jump(static_cast<unsigned>(Vector::Reset));
}

template <class Link>
void Arm<Link>::trap(Vector vector) {
  // VLSI chapter 2, Exception Entry and Exit. IRQ and FIQ precede execution,
  // so SUBS PC,R14,#4 must retry the current instruction. Data faults occur
  // one pipeline stage later and save PC+8.
  const bool late = vector == Vector::Data || vector == Vector::Address;
  const auto bank = vector == Vector::Fiq ? ArmMode::Fiq : vector == Vector::Irq ? ArmMode::Irq : ArmMode::Supervisor;
  reg(kLink, bank) = ahead(late ? 8 : 4) | psr();
  registers_[kPc] =
      (psr() & ~3u) | static_cast<unsigned>(bank) | kIrqDisable | (vector == Vector::Fiq ? kFiqDisable : 0);
  jump(static_cast<unsigned>(vector));
}

template <class Link>
void Arm<Link>::step(bool irq, bool fiq) {
  const auto instruction = pipeline_[0];
  const bool aborted = faults_[0] != 0;
  pipeline_[0] = pipeline_[1];
  faults_[0] = faults_[1];
  // Even a taken branch performs this prefetch. A fault only matters when
  // its instruction reaches execution (VLSI table 6 and Prefetch Abort).
  fetch(1, ahead(8));
  if (fiq && (psr() & kFiqDisable) == 0) {
    trap(Vector::Fiq);
    return;
  }
  if (irq && (psr() & kIrqDisable) == 0) {
    trap(Vector::Irq);
    return;
  }
  if (aborted) {
    trap(Vector::Prefetch);
    return;
  }
  if (!condition(instruction >> 28)) {
    registers_[kPc] = ahead(4) | psr();
    return;
  }
  switch ((instruction >> 25) & 7) {
  case 0:
    if ((instruction & 0x90) == 0x90) { // bits 7 and 4 distinguish multiply and swap
      if ((instruction & 0x0fc000f0) == 0x00000090) {
        const auto steps = multiply(instruction);
        for (unsigned i = 0; i < steps; ++i) {
          internal();
        }
        break;
      }
      if (model_ != ArmModel::Arm2 && (instruction & 0x0fb00ff0) == 0x01000090) {
        single(instruction, true);
        return;
      }
      internal();
      trap(Vector::Undefined);
      return;
    }
    if ((instruction & kRegisterShift) != 0) {
      internal();
    }
    [[fallthrough]];
  case 1:
    if (data_processing(instruction)) {
      jump(pc());
      return;
    }
    break;
  case 3:
    if ((instruction & kRegisterShift) != 0) { // undefined encoding, table 19
      internal();
      trap(Vector::Undefined);
      return;
    }
    [[fallthrough]];
  case 2:
    single(instruction, false);
    return;
  case 4:
    multiple(instruction);
    return;
  case 5:
    if ((instruction & (1 << 24)) != 0) { // BL
      reg(kLink) = ahead(4) | psr();
    }
    jump(ahead(8 + (instruction << 2)));
    return;
  case 7:
    if ((instruction & (1 << 24)) != 0) {
      trap(Vector::Swi);
      return;
    }
    [[fallthrough]];
  case 6:
    coprocessor(instruction);
    return;
  }
  registers_[kPc] = ahead(4) | psr();
}

template <class Link>
void Arm<Link>::single(std::uint32_t instruction, bool swap) {
  const unsigned base = (instruction >> 16) & 15;
  const unsigned destination = (instruction >> 12) & 15;
  const bool pre = (instruction & kPre) != 0;
  const bool write_back = (instruction & kWriteBack) != 0;
  const bool load = swap || (instruction & kLoad) != 0;
  const bool byte = (instruction & kByte) != 0;
  const bool user = mode() == ArmMode::User || (!pre && write_back); // LDRT/STRT
  const auto original = base == kPc ? ahead(8) : reg(base);
  const auto offset = (instruction & kImmediate) != 0 ? shifted(instruction).value : instruction & 0xfff;
  const auto updated = (instruction & kUp) != 0 ? original + offset : original - offset;
  const auto address = pre && !swap ? updated : original;
  const bool invalid = address > kAddress;
  ArmRead data{};
  // VLSI tables 9 and 10. Suppress writes for an address exception.
  if (load || invalid) {
    // SWP reads external memory even on a hit (VL86C020 p. 3-64).
    data = swap ? link_.read(ArmCycle::N, address & kAddress, byte, user, false)
                : bus_read(ArmCycle::N, address & kAddress, byte, user, false);
  }
  if ((!load || swap) && !invalid && !data.abort) {
    const auto value = operand(swap ? instruction & 15 : destination, 12);
    data.abort = write(ArmCycle::N, address, byte ? value & 255 : value, byte, user);
  }
  sequential_ = load;
  if (load) {
    internal();
  }
  if (invalid || data.abort) {
    trap(invalid ? Vector::Address : Vector::Data);
    return;
  }
  const bool update = !swap && (!pre || write_back);
  if (update && base != kPc) {
    reg(base) = updated;
  }
  if (load) {
    // MEMC returns the aligned word even for unaligned accesses (p. 2-38).
    const auto value = byte ? data.value & 255 : std::rotr(data.value, static_cast<int>(address & 3) * 8);
    if (destination == kPc) {
      jump(value);
      return;
    }
    reg(destination) = value;
  }
  if (update && base == kPc) {
    jump(updated);
    return;
  }
  registers_[kPc] = ahead(4) | psr();
}

template <class Link>
void Arm<Link>::multiple(std::uint32_t instruction) {
  const unsigned base = (instruction >> 16) & 15;
  const bool load = (instruction & kLoad) != 0;
  const bool up = (instruction & kUp) != 0;
  const bool pre = (instruction & kPre) != 0;
  const bool write_back = (instruction & kWriteBack) != 0 && base != kPc;
  const bool special = (instruction & kUserBank) != 0;
  auto list = instruction & 0xffff;
  const unsigned bytes = list == 0 ? 64u : 4u * static_cast<unsigned>(std::popcount(list));
  if (list == 0) {
    list = 1 << kPc;
  }
  const bool reload = load && (list & (1 << kPc)) != 0;
  const auto bank = special && !reload ? ArmMode::User : mode();
  const auto original = operand(base);
  const auto updated = up ? original + bytes : original - bytes;
  auto address = (up ? original : updated) + (up == pre ? 4u : 0u);
  // Only the first address is checked. Later transfers wrap at 64 MiB (VLSI,
  // Block Data Transfer, Address Exceptions).
  const bool invalid = address > kAddress;
  bool aborted = invalid;
  auto cycle = ArmCycle::N;
  std::uint32_t target = 0;
  while (list != 0) {
    const auto index = static_cast<unsigned>(std::countr_zero(list));
    list &= list - 1;
    ArmRead data{};
    if (load || invalid) {
      data = bus_read(cycle, address & kAddress, false, mode() == ArmMode::User, false);
    } else {
      const auto value = index == kPc ? operand(kPc, 12) : reg(index, bank);
      data.abort = write(cycle, address & kAddress, value, false, mode() == ArmMode::User);
    }
    // Write-back follows the first store but precedes the first load (table 11).
    if (cycle == ArmCycle::N && write_back) {
      // RISC OS 3.11 &038FE5C4 restores user R0-R14 with LDMIA R13!^,
      // then loads PC from the advanced supervisor stack at &038FE5CC.
      // VLSI explicitly puts STM^ write-back in the user bank.
      reg(base, load ? mode() : bank) = updated;
    }
    aborted |= data.abort;
    if (load && !aborted) {
      if (index == kPc) {
        target = data.value;
      } else {
        reg(index, bank) = data.value;
      }
    }
    cycle = ArmCycle::S;
    address += 4;
  }
  sequential_ = load;
  if (load) {
    internal();
  }
  if (aborted) {
    if (load && base != kPc) {
      reg(base) = write_back ? updated : original;
    }
    trap(invalid ? Vector::Address : Vector::Data);
  } else if (reload) {
    if (special) {
      status(target);
    }
    jump(target);
  } else {
    registers_[kPc] = ahead(4) | psr();
  }
}

template <class Link>
void Arm<Link>::coprocessor(std::uint32_t instruction) {
  const unsigned destination = (instruction >> 12) & 15;
  auto value = operand(destination, 12);
  int waits = -1;
  if (model_ == ArmModel::Arm3 && ((instruction >> 8) & 15) == 15) {
    if (mode() != ArmMode::User && cache_.transfer(instruction, value)) {
      waits = 0;
    }
  } else if constexpr (requires { link_.coprocessor(instruction, value); }) {
    waits = link_.coprocessor(instruction, value);
  }
  if (waits < 0) {
    internal(); // CPA and CPB float high, table 19
    trap(Vector::Undefined);
    return;
  }
  for (int i = 0; i < waits; ++i) {
    internal();
  }
  const bool load = (instruction & kLoad) != 0;
  if ((instruction & kImmediate) == 0) { // LDC/STC, tables 15 and 16
    const unsigned base = (instruction >> 16) & 15;
    const auto original = base == kPc ? ahead(8) : reg(base);
    const unsigned offset = (instruction & 255) * 4;
    const auto updated = (instruction & kUp) != 0 ? original + offset : original - offset;
    auto address = (instruction & kPre) != 0 ? updated : original;
    const bool invalid = address > kAddress;
    bool aborted = false;
    auto cycle = ArmCycle::N;
    bool more = false;
    do {
      if (load || invalid) {
        auto data = bus_read(cycle, address & kAddress, false, mode() == ArmMode::User, false);
        aborted |= data.abort;
        value = data.value;
      }
      if constexpr (requires { link_.coprocessor_word(value); }) {
        more = link_.coprocessor_word(value);
      }
      if (!load && !invalid) {
        aborted |= write(cycle, address & kAddress, value, false, mode() == ArmMode::User);
      }
      cycle = ArmCycle::S;
      address += 4;
    } while (more);
    sequential_ = false;
    if (invalid || aborted) {
      trap(invalid ? Vector::Address : Vector::Data);
      return;
    }
    if ((instruction & kWriteBack) != 0 && base != kPc) {
      reg(base) = updated;
    }
  } else if ((instruction & (1 << 4)) != 0) { // MCR/MRC
    link_.idle(ArmCycle::C);
    if (load) {
      internal();
      if (destination == kPc) {
        registers_[kPc] = (registers_[kPc] & ~kFlags) | (value & kFlags);
      } else {
        reg(destination) = value;
      }
    }
  }
  registers_[kPc] = ahead(4) | psr();
}

} // namespace vitrine::devices
