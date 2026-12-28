// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace vitrine::devices {

// What tells the processors apart (their data sheets, chapters 6 to 9).
struct Arm32Model {
  std::uint32_t id;     // coprocessor 15, register 0
  unsigned cache_lines; // of 16 bytes
  unsigned cache_ways;
  unsigned tlb_entries;
  bool always_late_abort; // the ARM610 has a control bit for it
  bool core_only = false; // no coprocessor 15: no cache, no memory management, and pins for its control bits
  bool big_endian = false;
};

inline constexpr Arm32Model kArm610{0x41560610, 256, 64, 32, false};
inline constexpr Arm32Model kArm710{0x41047100, 512, 4, 64, true};
inline constexpr Arm32Model kArm7500{0x41027100, 256, 4, 64, true};
inline constexpr Arm32Model kArm7500fe{0x41077100, 256, 4, 64, true};
// An ARM60 with its PROG32 and DATA32 pins high, as in Seta's ST018; and with BIGEND high too, as in the 3DO.
inline constexpr Arm32Model kArm60{0, 16, 1, 1, false, true, false};
inline constexpr Arm32Model kArm60BigEndian{0, 16, 1, 1, false, true, true};

// As arm_disassemble(), with MRS and MSR and 32-bit addresses.
std::string arm32_disassemble(std::uint32_t address, std::uint32_t instruction);

// Which lines the instruction and data cache holds. What is in them always comes from memory: the cache is written
// through, so the two differ only where a program changes its page tables and doesn't flush.
class Arm32Cache {
public:
  explicit Arm32Cache(const Arm32Model& model)
      : lines_(model.cache_lines), ways_(model.cache_ways), sets_(model.cache_lines / model.cache_ways) {}

  void flush();
  [[nodiscard]] bool holds(std::uint32_t address) {
    const std::uint32_t tag = tag_of(address);
    return tags_[hints_[hint_of(address)]] == tag || search(address);
  }
  // Puts a line in and returns the address of the one that made way for it, with bit 0 set if there was one.
  std::uint32_t install(std::uint32_t address);
  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] static constexpr std::uint32_t tag_of(std::uint32_t address) { return (address & ~15u) | 1u; }

private:
  static constexpr std::size_t kMostLines = 512;
  static constexpr std::size_t kHints = 1024;

  [[nodiscard]] static constexpr std::size_t hint_of(std::uint32_t address) { return (address >> 4) & (kHints - 1); }
  bool search(std::uint32_t address);

  unsigned lines_;
  unsigned ways_;
  unsigned sets_;
  std::array<std::uint32_t, kMostLines> tags_{};
  std::uint32_t random_ = 1;
  std::array<std::uint16_t, kHints> hints_{}; // where a line was last found; not state
};

// The registers, their banks, and what coprocessor 15 controls.
class Arm32State {
public:
  static constexpr std::uint32_t kNegative = 0x80000000;
  static constexpr std::uint32_t kZero = 0x40000000;
  static constexpr std::uint32_t kCarry = 0x20000000;
  static constexpr std::uint32_t kOverflow = 0x10000000;
  static constexpr std::uint32_t kFlags = 0xF0000000;
  static constexpr std::uint32_t kIrqDisable = 0x80;
  static constexpr std::uint32_t kFiqDisable = 0x40;
  static constexpr std::uint32_t kMode = 0x1F;
  static constexpr std::uint32_t k32Bit = 0x10; // of the mode: clear in the four modes of the older processors

  static constexpr std::uint32_t kUserMode = 0x10;
  static constexpr std::uint32_t kFiqMode = 0x11;
  static constexpr std::uint32_t kIrqMode = 0x12;
  static constexpr std::uint32_t kSupervisorMode = 0x13;
  static constexpr std::uint32_t kAbortMode = 0x17;
  static constexpr std::uint32_t kUndefinedMode = 0x1B;

  // Coprocessor 15's register 1.
  static constexpr std::uint32_t kMmuOn = 0x001;
  static constexpr std::uint32_t kAlignmentFaults = 0x002;
  static constexpr std::uint32_t kCacheOn = 0x004;
  static constexpr std::uint32_t kWriteBufferOn = 0x008;
  static constexpr std::uint32_t k32BitProgram = 0x010;
  static constexpr std::uint32_t k32BitData = 0x020;
  static constexpr std::uint32_t kLateAbort = 0x040;
  static constexpr std::uint32_t kSystemBit = 0x100;
  static constexpr std::uint32_t kRomBit = 0x200;

  explicit Arm32State(const Arm32Model& model) : model_(model), cache_(model) {}

  [[nodiscard]] std::uint32_t pc() const { return next_; }
  [[nodiscard]] std::uint32_t cpsr() const { return cpsr_; }
  [[nodiscard]] std::uint32_t spsr() const { return spsr_[bank_of(cpsr_)]; }
  [[nodiscard]] std::uint32_t reg(unsigned index) const { return index == 15 ? next_ : r_[index]; }
  [[nodiscard]] std::uint32_t control() const { return control_; }
  [[nodiscard]] bool user() const { return (cpsr_ & 0x0F) == 0; }

protected:
  static constexpr unsigned kLink = 14;
  static constexpr unsigned kPc = 15;
  static constexpr std::uint32_t kProgram26 = 0x03FFFFFC;
  static constexpr std::size_t kTlbMost = 64;
  static constexpr std::uint32_t kNoLine = 2; // never a tag

  // What an access needs, and what a page allows.
  static constexpr std::uint8_t kPrivilegedRead = 1;
  static constexpr std::uint8_t kPrivilegedWrite = 2;
  static constexpr std::uint8_t kUserRead = 4;
  static constexpr std::uint8_t kUserWrite = 8;
  static constexpr std::uint8_t kAllRights = 15;

  // The fault status register's codes; those for a page have bit 1 set too.
  static constexpr std::uint8_t kVectorFault = 0;
  static constexpr std::uint8_t kAlignmentFault = 1;
  static constexpr std::uint8_t kTranslationFault = 5;
  static constexpr std::uint8_t kExternalFault = 8;
  static constexpr std::uint8_t kDomainFault = 9;
  static constexpr std::uint8_t kPermissionFault = 13;
  static constexpr std::uint8_t kPageFault = 2;

  // An entry of the translation look-aside buffer.
  struct Translation {
    std::uint32_t mask = 0; // 0: empty
    std::uint32_t virtual_base = 0;
    std::uint32_t physical_base = 0;
    std::uint8_t permissions = 0; // two bits for each quarter
    std::uint8_t domain = 0;
    std::uint8_t cached = 0; // bit 1 cacheable, bit 0 bufferable
    std::uint8_t page = 0;   // 1: from a second-level table
  };

  // The control bits after a reset: pins, where there is no coprocessor 15.
  [[nodiscard]] std::uint32_t first_control() const { return model_.core_only ? k32BitProgram | k32BitData : 0; }
  // Which of a word's bytes in memory, whose words are little-endian whatever the processor is, has an address.
  [[nodiscard]] std::uint32_t lane(std::uint32_t address) const { return model_.big_endian ? address ^ 3 : address; }
  [[nodiscard]] bool is_26_bit() const { return (cpsr_ & k32Bit) == 0; }
  // The status bits that R15 has in the 26-bit modes.
  [[nodiscard]] std::uint32_t psr26() const {
    return is_26_bit() ? (cpsr_ & (kFlags | 3u)) | (cpsr_ & (kIrqDisable | kFiqDisable)) << 20 : 0;
  }
  [[nodiscard]] static unsigned bank_of(std::uint32_t psr);
  void change_mode(std::uint32_t mode); // the banked registers only
  [[nodiscard]] std::uint32_t& user_reg(unsigned index);

  [[nodiscard]] std::uint8_t rights(const Translation& entry, std::uint32_t address, std::uint8_t& fault) const;
  [[nodiscard]] Translation* find_translation(std::uint32_t address);
  void sync_registers(emu::StateArchive& archive);

  Arm32Model model_;
  std::array<std::uint32_t, 16> r_{}; // R15 is the executing address and 8, during an instruction
  std::uint32_t next_ = 0;            // the next instruction's address
  std::uint32_t cpsr_ = 0;
  std::array<std::uint32_t, 6> spsr_{};
  std::array<std::array<std::uint32_t, 2>, 6> banked_{}; // R13 and R14 of each
  std::array<std::uint32_t, 5> fiq_high_{};              // R8 to R12, whichever set isn't in use
  std::int64_t time_ = 0;

  std::uint32_t control_ = 0;
  std::uint32_t table_base_ = 0;
  std::uint32_t domains_ = 0;
  std::uint32_t fault_status_ = 0;
  std::uint32_t fault_address_ = 0;
  std::array<Translation, kTlbMost> tlb_{};
  unsigned tlb_next_ = 0;
  Arm32Cache cache_;

  // The write buffer: when each of its (up to four) runs of words will be in memory.
  static constexpr unsigned kWriteSlots = 4;
  static constexpr unsigned kWriteWords = 8;
  struct PendingWrite {
    std::int64_t done = 0;
    std::uint32_t words = 0;
  };
  std::array<PendingWrite, kWriteSlots> pending_{};
  unsigned pending_next_ = 0; // the oldest
  std::int64_t bus_free_ = 0;
  std::int64_t bus_time_ = 0;

  // Instructions already in the pipeline when the memory management was turned on or off.
  std::array<std::uint32_t, 2> pipeline_{};
  unsigned pipeline_count_ = 0;
  bool sequential_ = false; // the last external access was the word before
};

// The 32-bit ARM processors of architecture 3: ARM610, ARM710 and the ARM7500's (README.md has the sources, the timing
// and what Link supplies). They also run 26-bit programs, in the four modes of the ARM2 and ARM3.
template <class Link>
class Arm32 : public Arm32State {
public:
  // `clock` is the time one cycle of the core takes, in the machine's units.
  Arm32(Link& link, const Arm32Model& model, int clock) : Arm32State(model), link_(link), clock_(clock) {}

  void reset();
  void run(std::int64_t until);
  // run() ends at this time instead, if it is sooner. For the Link, during an access.
  void stop_at(std::int64_t time) {
    if (time < deadline_) {
      deadline_ = time;
    }
  }

  [[nodiscard]] std::int64_t time() const { return time_; }
  void delay(std::int64_t time) { time_ += time; }
  // How long its accesses have had the memory for, in all: what a machine needs to work out what DMA costs it.
  [[nodiscard]] std::int64_t bus_time() const { return bus_time_; }
  void set_clock(int clock) { clock_ = clock; }
  void set_interrupts(bool irq, bool fiq) {
    irq_ = irq;
    fiq_ = fiq;
    update_attention();
  }
  // The access that the Link is answering fails (the ABORT pin). During read_device() and write_device() only.
  void refuse_access() { refused_ = true; }
  // Pages have come, gone or changed speed.
  void memory_changed() { forget_pages(); }

  void set_register(unsigned index, std::uint32_t value);
  void set_cpsr(std::uint32_t value) { write_cpsr(value); }

  // Called before each instruction, and as each interrupt is taken (-1 for the FIQ, -2 for the IRQ).
  void set_step_hook(std::function<void(std::int64_t)> hook) {
    step_hook_ = std::move(hook);
    update_attention();
  }
  void set_access_hook(std::function<void(std::uint32_t address, bool write)> hook) {
    access_hook_ = std::move(hook);
    watching_ = static_cast<bool>(access_hook_);
  }

  // Where a virtual address is, without changing anything.
  [[nodiscard]] std::optional<std::uint32_t> physical(std::uint32_t address) const;

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr unsigned kLoad = 1u << 20;
  static constexpr unsigned kSetFlags = 1u << 20;
  static constexpr unsigned kWriteBack = 1u << 21;
  static constexpr unsigned kByte = 1u << 22;
  static constexpr unsigned kUserBank = 1u << 22;
  static constexpr unsigned kUp = 1u << 23;
  static constexpr unsigned kPre = 1u << 24;
  static constexpr unsigned kImmediate = 1u << 25;

  static constexpr std::size_t kPages = 1024;
  static constexpr std::uint32_t kNoPage = 0xFFFFFFFF;

  // A page's translation as the accesses use it. Not state: made again from the TLB as it is needed.
  struct Page {
    std::uint32_t number = kNoPage;
    std::uint32_t physical = 0;
    std::uint8_t* memory = nullptr; // null: a device
    std::int32_t first = 0;         // what an access costs outside the processor, and each that follows it
    std::int32_t next = 0;
    std::uint8_t rights = 0;
    bool cacheable = false;
    bool bufferable = false;
    bool writable = false; // memory that is not ROM
  };

  struct Operand {
    std::uint32_t value;
    bool carry;
  };

  void update_attention() {
    attention_ = pipeline_count_ > 0 || static_cast<bool>(step_hook_) || (irq_ && (cpsr_ & kIrqDisable) == 0) ||
                 (fiq_ && (cpsr_ & kFiqDisable) == 0);
  }
  void forget_pages();
  void forget_translation(const Translation& entry);

  bool attend(); // false: an exception was taken
  std::uint32_t fetch(std::uint32_t address);
  std::uint32_t fetch_line(std::uint32_t address);
  void execute(std::uint32_t instruction);

  const Page* find_page(std::uint32_t address, std::uint8_t need);
  const Page* translate(std::uint32_t address, std::uint8_t need);
  void fill_page(Page& page, std::uint32_t address, std::uint32_t physical);
  std::uint32_t read_table(std::uint32_t physical);
  void data_fault(std::uint8_t status, std::uint32_t address);
  [[nodiscard]] bool check_data(std::uint32_t address, bool byte, bool write);

  void use_bus(std::int64_t time) {
    time_ += time;
    bus_time_ += time;
  }
  void wait_for_writes() {
    if (time_ < bus_free_) {
      time_ = bus_free_;
    }
  }
  // The word at the address, or the byte in its low bits. False: an abort.
  bool read(std::uint32_t address, bool byte, bool as_user, bool locked, std::uint32_t& value);
  bool write(std::uint32_t address, std::uint32_t value, bool byte, bool as_user, bool locked);
  void buffer_write(const Page& page);

  void write_cpsr(std::uint32_t value);
  void write_psr26(std::uint32_t value);
  void restore_cpsr() { write_cpsr(spsr_[bank_of(cpsr_)]); }
  void jump(std::uint32_t address);
  void enter(std::uint32_t vector, std::uint32_t mode, std::uint32_t link);
  void undefined();
  void data_abort();

  [[nodiscard]] std::uint32_t source(unsigned index, unsigned ahead = 0) const {
    return index == kPc ? ((r_[kPc] + ahead) & program_mask()) | psr26() : r_[index];
  }
  [[nodiscard]] std::uint32_t base(unsigned index, unsigned ahead = 0) const {
    return index == kPc ? (r_[kPc] + ahead) & program_mask() : r_[index];
  }
  [[nodiscard]] std::uint32_t program_mask() const { return is_26_bit() ? kProgram26 : ~3u; }
  [[nodiscard]] Operand shifted(std::uint32_t instruction);
  void data_processing(std::uint32_t instruction);
  void status_transfer(std::uint32_t instruction);
  void multiply(std::uint32_t instruction);
  void swap(std::uint32_t instruction);
  void single(std::uint32_t instruction);
  void multiple(std::uint32_t instruction);
  void coprocessor(std::uint32_t instruction);
  void write_control(std::uint32_t value);

  Link& link_;
  int clock_;
  std::int64_t deadline_ = 0;
  bool irq_ = false;
  bool fiq_ = false;
  bool attention_ = false;
  bool watching_ = false;
  bool abort_address_ = false;   // the last failed access was an address exception
  bool refused_ = false;         // refuse_access() was called
  std::uint8_t fault_code_ = 0;  // what translate() refused an access for
  std::uint32_t line_ = kNoLine; // the tag of the line that instructions are coming from
  const std::uint8_t* line_memory_ = nullptr;
  std::array<Page, kPages> pages_{};
  Page odd_page_; // one whose quarters have different permissions
  std::function<void(std::int64_t)> step_hook_;
  std::function<void(std::uint32_t, bool)> access_hook_;
};

} // namespace vitrine::devices

#include "devices/cpu/arm/arm32.inl"
