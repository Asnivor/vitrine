// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/ppc603/ppc603_recompiler.h"
#include "devices/cpu/ppc603/ppc_decode.h"
#include "devices/cpu/ppc603/ppc_float.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>

// The way of every instruction, without a call: it makes a difference of a tenth.
#ifdef _MSC_VER
#define VITRINE_PPC_INLINE __forceinline
#else
#define VITRINE_PPC_INLINE inline __attribute__((always_inline))
#endif

namespace vitrine::devices {

// What a bus transfer costs, in the processor's clocks.
struct Ppc603Timing {
  std::uint32_t time_base_clocks = 4; // to one count of the time base and the decrementer
  std::uint32_t line_fill = 14;       // a cache line of 32 bytes from memory
  std::uint32_t line_store = 10;      // and back to it
  std::uint32_t single = 10;          // a transfer that isn't cached
};

// Motorola's PowerPC 603 (README.md). `Link` is the machine:
//
//   const std::uint8_t* read_page(std::uint32_t address)   the 4K of memory at a physical address, bytes in their
//   std::uint8_t* write_page(std::uint32_t address)        order there; null where there are registers, or nothing
//   std::uint64_t io_read(std::uint32_t address, int size)              1, 2, 4 or 8 bytes, the first the highest
//   void io_write(std::uint32_t address, int size, std::uint64_t value)
//
// The machine calls run() for a stretch of time, and end_run() from inside an io_ call that makes an earlier event.
template <class Link>
class Ppc603 {
public:
  explicit Ppc603(Link& link, Ppc603Timing timing = {}, std::uint32_t version = 0x00030001)
      : link_(link), timing_(timing), version_(version) {
    reset();
  }

  void reset();
  // Until clocks() is at least `until`: an instruction is never split.
  void run(std::uint64_t until);
  void end_run(std::uint64_t at) {
    target_ = std::min(target_, at);
    limit_ = std::min(limit_, at);
  }
  // The clock may be moved on while the processor is held (in reset).
  void set_clocks(std::uint64_t clocks);
  [[nodiscard]] std::uint64_t clocks() const { return clocks_; }
  // The INT pin (true: low).
  void set_interrupt(bool on) {
    interrupt_ = on;
    limit_ = 0;
  }
  // The memory's map has changed.
  void flush_map();
  // Code made at run time in the interpreter's place, with the same results. Without a way to do that here, it stays
  // off. Not while run() is at work.
  void use_recompiler(bool on);
  [[nodiscard]] bool has_recompiler() const { return recompiler_ != nullptr; }
  // Somebody else wrote to memory, in the 4K that read_page() has at `page`.
  void memory_written(const std::uint8_t* page, std::uint32_t offset, std::uint32_t bytes) {
    if (recompiler_ != nullptr && recompiler_->written(page, offset, bytes)) {
      limit_ = 0;
    }
  }
  // The same, but anywhere.
  void memory_replaced() {
    if (recompiler_ != nullptr) {
      recompiler_->drop_all();
    }
  }

  [[nodiscard]] std::uint32_t pc() const { return pc_; }
  [[nodiscard]] std::uint32_t gpr(int index) const { return gpr_[static_cast<std::size_t>(index)]; }
  void set_gpr(int index, std::uint32_t value) { gpr_[static_cast<std::size_t>(index)] = value; }
  [[nodiscard]] std::uint64_t fpr(int index) const { return fpr_[static_cast<std::size_t>(index)]; }
  void set_fpr(int index, std::uint64_t value) { fpr_[static_cast<std::size_t>(index)] = value; }
  [[nodiscard]] std::uint32_t lr() const { return lr_; }
  [[nodiscard]] std::uint32_t ctr() const { return ctr_; }
  [[nodiscard]] std::uint32_t cr() const { return cr_; }
  [[nodiscard]] std::uint32_t xer() const { return carry_ | overflow_ | xer_; }
  [[nodiscard]] std::uint32_t msr() const { return msr_; }
  [[nodiscard]] std::uint32_t srr0() const { return srr0_; }
  [[nodiscard]] std::uint32_t srr1() const { return srr1_; }
  [[nodiscard]] std::uint32_t fpscr() const { return status(); }
  void set_pc(std::uint32_t value) { pc_ = value; }
  // The word an effective address holds, for tools: nothing changes. False where there is no memory.
  bool peek(std::uint32_t address, bool fetch, std::uint32_t& word);

  void sync_state(emu::StateArchive& archive);

private:
  friend class Ppc603Recompiler<Link>;

  // The machine state register.
  static constexpr std::uint32_t kPow = 0x40000, kTgpr = 0x20000, kIle = 0x10000, kEe = 0x8000, kPr = 0x4000,
                                 kFp = 0x2000, kMe = 0x1000, kFe0 = 0x800, kSe = 0x400, kBe = 0x200, kFe1 = 0x100,
                                 kIp = 0x40, kIr = 0x20, kDr = 0x10, kLe = 0x01;
  static constexpr std::uint32_t kMsrBits = 0x7FF73;
  static constexpr std::uint32_t kCa = 0x20000000, kOv = 0x40000000, kSo = 0x80000000;
  // The hardware implementation register.
  static constexpr std::uint32_t kDoze = 0x00800000, kNap = 0x00400000, kSleep = 0x00200000, kIce = 0x8000,
                                 kDce = 0x4000, kIcfi = 0x800, kDcfi = 0x400;
  // A page's attributes.
  static constexpr std::uint32_t kWriteThrough = 8, kUncached = 4, kGuarded = 1;

  enum class Access : std::uint8_t { kFetch, kLoad, kStore };
  enum Vector : std::uint32_t {
    kResetVector = 0x100,
    kDataVector = 0x300,
    kFetchVector = 0x400,
    kInterruptVector = 0x500,
    kAlignVector = 0x600,
    kProgramVector = 0x700,
    kNoFloatVector = 0x800,
    kDecrementerVector = 0x900,
    kCallVector = 0xC00,
    kTraceVector = 0xD00,
    kFetchMissVector = 0x1000,
    kLoadMissVector = 0x1100,
    kStoreMissVector = 0x1200,
    kBreakVector = 0x1300,
  };
  // The causes of a program exception, as SRR1 has them.
  static constexpr std::uint32_t kFloatCause = 0x00100000, kIllegalCause = 0x00080000, kPrivilegeCause = 0x00040000,
                                 kTrapCause = 0x00020000;

  // One of 64 translations: two ways of 32 sets.
  struct TlbEntry {
    std::uint32_t space = 0; // the segment's identifier, and bit 31: valid
    std::uint32_t tag = 0;   // the effective address from bit 17 up, its segment aside
    std::uint32_t low = 0;   // the page table entry's second word
  };
  struct Tlb {
    std::array<std::array<TlbEntry, 2>, 32> sets{};
    std::uint32_t oldest = 0; // a bit for each set
  };
  // The tags of a cache of 8K: 128 sets of two lines of 32 bytes. Only what they cost is of interest here.
  struct CacheTags {
    std::array<std::array<std::uint32_t, 2>, 128> lines{}; // the address, with bit 0: valid, bit 1: written to
    std::array<std::uint8_t, 128> oldest{};
  };
  // What the last translations came to. Not state.
  struct Translation {
    std::uint64_t tag = ~std::uint64_t{0};
    std::uint8_t* host = nullptr;
    std::uint32_t physical = 0;
    std::uint32_t set = 0;    // its set's bit in the table, none if it came from elsewhere
    std::uint32_t oldest = 0; // what that bit is to be once it has been used
    bool cached = false;
  };
  static constexpr std::size_t kTranslations = 1024;

  // ---- memory ----
  static void use(Tlb& tlb, const Translation& known) { tlb.oldest = (tlb.oldest & ~known.set) | known.oldest; }
  // The translation that translate() has just made.
  Translation remember(std::uint64_t tag, const std::uint8_t* host, std::uint32_t physical, std::uint32_t attributes) {
    return {tag,          const_cast<std::uint8_t*>(host), physical & 0xFFFFF000, used_set_,
            used_oldest_, (attributes & kUncached) == 0};
  }
  [[nodiscard]] static std::size_t place(std::uint32_t address) { return address >> 12 & (kTranslations - 1); }
  [[nodiscard]] std::uint64_t tag(std::uint32_t address) const { return context_ | (address >> 12); }
  void update_context();
  bool translate(std::uint32_t address, Access access, std::uint32_t& physical, std::uint32_t& attributes);
  bool translate_block(std::uint32_t address, Access access, std::uint32_t& physical, std::uint32_t& attributes,
                       bool& allowed) const;
  void table_miss(std::uint32_t address, Access access, std::uint32_t segment, unsigned way);
  void access_fault(std::uint32_t address, Access access, std::uint32_t cause);
  template <class T>
  bool load(std::uint32_t address, T& value);
  template <class T>
  bool store(std::uint32_t address, T value);
  template <class T>
  bool load_slow(std::uint32_t address, T& value);
  template <class T>
  bool store_slow(std::uint32_t address, T value);
  VITRINE_PPC_INLINE bool fetch(std::uint32_t& word);
  bool fetch_page();
  void data_line(std::uint32_t physical, bool write);
  void fetch_line(std::uint32_t physical);
  [[nodiscard]] static bool touch(CacheTags& cache, std::uint32_t physical, bool write, bool& dirty_out);
  void clear_line(CacheTags& cache, std::uint32_t physical, bool store_it);
  void load_translation(Tlb& tlb, std::uint32_t address, std::uint32_t compare);

  // ---- exceptions ----
  void exception(std::uint32_t vector, std::uint32_t return_to, std::uint32_t cause = 0);
  void program(std::uint32_t cause) { exception(kProgramVector, pc_, cause); }
  void alignment(std::uint32_t word, std::uint32_t address);
  void set_msr(std::uint32_t value);
  void attend();
  [[nodiscard]] bool privileged() {
    if ((msr_ & kPr) == 0) {
      return true;
    }
    program(kPrivilegeCause);
    return false;
  }
  [[nodiscard]] bool has_float() {
    if ((msr_ & kFp) != 0) [[likely]] {
      return true;
    }
    exception(kNoFloatVector, pc_);
    return false;
  }

  // ---- the time base and the decrementer ----
  [[nodiscard]] std::uint64_t time_base() const { return time_offset_ + clocks_ / timing_.time_base_clocks; }
  [[nodiscard]] std::uint32_t decrementer() const {
    return static_cast<std::uint32_t>(decrementer_zero_ - clocks_ / timing_.time_base_clocks);
  }
  void set_decrementer(std::uint32_t value);
  void schedule_decrementer();

  // ---- instructions ----
  VITRINE_PPC_INLINE void step();
  VITRINE_PPC_INLINE void execute(std::uint32_t word);
  void execute_float(ppc::Op op, std::uint32_t word);
  bool read_special(std::uint32_t number, std::uint32_t& value);
  bool write_special(std::uint32_t number, std::uint32_t value);
  void load_string(std::uint32_t address, std::uint32_t reg, std::uint32_t count);
  void store_string(std::uint32_t address, std::uint32_t reg, std::uint32_t count);

  [[nodiscard]] static constexpr std::size_t field_d(std::uint32_t w) { return (w >> 21) & 31; }
  [[nodiscard]] static constexpr std::size_t field_a(std::uint32_t w) { return (w >> 16) & 31; }
  [[nodiscard]] static constexpr std::size_t field_b(std::uint32_t w) { return (w >> 11) & 31; }
  [[nodiscard]] static constexpr std::size_t field_c(std::uint32_t w) { return (w >> 6) & 31; }
  [[nodiscard]] static constexpr std::uint32_t immediate(std::uint32_t w) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(w & 0xFFFF)));
  }
  [[nodiscard]] std::uint32_t base(std::uint32_t w) const { return field_a(w) != 0 ? gpr_[field_a(w)] : 0; }
  [[nodiscard]] VITRINE_PPC_INLINE std::uint32_t at_offset(std::uint32_t w) const { return base(w) + immediate(w); }
  [[nodiscard]] std::uint32_t at_index(std::uint32_t w) const { return base(w) + gpr_[field_b(w)]; }

  void set_field(int field, std::uint32_t value) {
    const int shift = 28 - 4 * field;
    cr_ = (cr_ & ~(0xFu << shift)) | value << shift;
  }
  void record(std::uint32_t result) {
    const auto value = static_cast<std::int32_t>(result);
    set_field(0, (value < 0 ? 8u : value > 0 ? 4u : 2u) | xer_ >> 31);
  }
  void result(std::uint32_t word, std::uint32_t value) {
    gpr_[field_d(word)] = value;
    if ((word & 1) != 0) {
      record(value);
    }
  }
  void logic(std::uint32_t word, std::uint32_t value) {
    gpr_[field_a(word)] = value;
    if ((word & 1) != 0) {
      record(value);
    }
  }
  // OE: whether the sum of a and b went over.
  void overflow(std::uint32_t word, bool over) {
    if ((word & 0x400) != 0) {
      overflow_ = over ? kOv : 0;
      if (over) {
        xer_ |= kSo;
      }
    }
  }
  void add(std::uint32_t word, std::uint32_t a, std::uint32_t b, std::uint32_t carry, bool keep_carry) {
    const std::uint64_t sum = std::uint64_t{a} + b + carry;
    const auto value = static_cast<std::uint32_t>(sum);
    if (keep_carry) {
      carry_ = (sum >> 32) != 0 ? kCa : 0;
    }
    overflow(word, ((a ^ value) & (b ^ value) & 0x80000000u) != 0);
    result(word, value);
  }
  VITRINE_PPC_INLINE void compare(std::uint32_t word, bool less, bool greater) {
    set_field(static_cast<int>(word >> 23 & 7), (less ? 8u : greater ? 4u : 2u) | xer_ >> 31);
  }
  [[nodiscard]] bool trap(std::uint32_t word, std::uint32_t a, std::uint32_t b) const {
    const auto sa = static_cast<std::int32_t>(a);
    const auto sb = static_cast<std::int32_t>(b);
    const std::uint32_t to = word >> 21 & 31;
    return ((to & 16) != 0 && sa < sb) || ((to & 8) != 0 && sa > sb) || ((to & 4) != 0 && a == b) ||
           ((to & 2) != 0 && a < b) || ((to & 1) != 0 && a > b);
  }
  [[nodiscard]] static constexpr std::uint32_t mask(std::uint32_t word) {
    const std::uint32_t begin = word >> 6 & 31;
    const std::uint32_t end = word >> 1 & 31;
    const std::uint32_t from = 0xFFFFFFFFu >> begin;
    const std::uint32_t to = 0xFFFFFFFFu << (31 - end);
    return begin <= end ? from & to : from | to;
  }
  [[nodiscard]] bool condition(std::uint32_t word, bool count) {
    const std::uint32_t bo = word >> 21;
    if (count && (bo & 4) == 0) {
      --ctr_;
      if ((ctr_ != 0) == ((bo & 2) != 0)) {
        return false;
      }
    }
    return (bo & 16) != 0 || (cr_ >> (31 - (word >> 16 & 31)) & 1) == (bo >> 3 & 1);
  }
  [[nodiscard]] bool bit(std::uint32_t index) const { return (cr_ >> (31 - index) & 1) != 0; }
  void set_bit(std::uint32_t word, bool value) {
    const std::uint32_t one = 0x80000000u >> (word >> 21 & 31);
    cr_ = value ? cr_ | one : cr_ & ~one;
  }

  template <class T>
  void load_to(std::uint32_t word, std::uint32_t address, bool update, bool extend) {
    T value{};
    if (load<T>(address, value)) {
      if (update) {
        gpr_[field_a(word)] = address;
      }
      gpr_[field_d(word)] =
          extend ? static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::make_signed_t<T>>(value)))
                 : static_cast<std::uint32_t>(value);
    }
  }
  template <class T>
  void store_from(std::uint32_t word, std::uint32_t address, bool update) {
    if (store<T>(address, static_cast<T>(gpr_[field_d(word)])) && update) {
      gpr_[field_a(word)] = address;
    }
  }
  void load_float(std::uint32_t word, std::uint32_t address, bool update, bool single);
  void store_float(std::uint32_t word, std::uint32_t address, bool update, bool single);

  // ---- floating point ----
  [[nodiscard]] double number(std::size_t reg) const { return std::bit_cast<double>(fpr_[reg]); }
  [[nodiscard]] std::uint32_t status() const {
    return lazy_class_ ? (fpscr_ & ~ppc::fpscr::kFprf) | ppc::result_class(last_result_, last_single_) << 12 : fpscr_;
  }
  void settle_status() {
    fpscr_ = status();
    lazy_class_ = false;
  }
  void summarise();
  // Sets exceptions' bits. True if the instruction is to be given up for one that is enabled.
  bool raise(std::uint32_t bits);
  void float_done(std::uint32_t word, std::uint64_t bits, bool single);
  void float_record(std::uint32_t word) {
    if ((word & 1) != 0) {
      set_field(1, fpscr_ >> 28);
    }
  }
  void special_result(std::uint32_t word, std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t bits,
                      std::uint32_t invalid, bool divide_by_zero, bool single, bool negate);
  template <bool Single, class Compute, class Inexact>
  void arithmetic(std::uint32_t word, double a, double b, std::uint32_t invalid, Compute compute, Inexact inexact);
  template <bool Single>
  void multiply_add(std::uint32_t word, bool subtract, bool negate);
  void compare_float(std::uint32_t word, bool ordered);
  void to_integer(std::uint32_t word, bool truncate);

  Link& link_;
  Ppc603Timing timing_;
  std::uint32_t version_;
  const ppc::DecodeTable& decode_ = ppc::decode_table();
  const std::array<std::uint8_t, static_cast<std::size_t>(ppc::Op::kCount)>& extra_ = ppc::extra_clocks();

  std::uint64_t clocks_ = 0;
  std::uint64_t limit_ = 0;  // where the inner loop stops to look round. Not state.
  std::uint64_t target_ = 0; // the end of the run. Not state.
  std::uint32_t pc_ = 0;
  std::uint32_t next_ = 0; // Not state.
  std::array<std::uint32_t, 32> gpr_{};
  std::array<std::uint32_t, 4> other_gpr_{}; // r0 to r3 of the other set
  std::array<std::uint64_t, 32> fpr_{};
  std::uint32_t cr_ = 0, lr_ = 0, ctr_ = 0;
  std::uint32_t xer_ = 0; // without these two
  std::uint32_t carry_ = 0, overflow_ = 0;
  std::uint32_t fpscr_ = 0;
  std::uint64_t last_result_ = 0; // that FPRF is to be made from
  bool last_single_ = false, lazy_class_ = false;

  std::uint32_t msr_ = 0, srr0_ = 0, srr1_ = 0, dsisr_ = 0, dar_ = 0, sdr1_ = 0, ear_ = 0;
  std::array<std::uint32_t, 4> sprg_{};
  std::array<std::uint32_t, 16> segments_{};
  std::array<std::uint32_t, 8> fetch_blocks_{}, data_blocks_{};
  std::uint32_t miss_address_ = 0, miss_compare_ = 0, hash1_ = 0, hash2_ = 0, fetch_miss_address_ = 0,
                fetch_miss_compare_ = 0, table_low_ = 0;
  std::uint32_t hid0_ = 0, breakpoint_ = 0;
  Tlb fetch_tlb_, data_tlb_;
  CacheTags fetch_cache_, data_cache_;
  bool reserved_ = false;
  bool interrupt_ = false;
  bool decrementer_pending_ = false;
  bool asleep_ = false;
  std::uint64_t time_offset_ = 0;
  std::uint64_t decrementer_zero_ = 0;                                        // in counts
  std::uint64_t decrementer_due_ = std::numeric_limits<std::uint64_t>::max(); // in clocks

  // Not state.
  std::uint64_t context_ = 0, fetch_context_ = 0;
  std::uint64_t generation_ = 1;
  std::array<Translation, kTranslations> fetches_{}, loads_{}, stores_{};
  std::uint32_t used_set_ = 0, used_oldest_ = 0;
  const std::uint8_t* fetch_host_ = nullptr;
  std::uint32_t fetch_page_ = 1; // the effective page, 1 for none
  std::uint32_t fetch_physical_ = 0;
  std::uint32_t fetch_line_ = 1;
  bool fetch_cached_ = false;
  std::unique_ptr<Ppc603Recompiler<Link>> recompiler_;
};

} // namespace vitrine::devices

#include "devices/cpu/ppc603/ppc603.inl"
#include "devices/cpu/ppc603/ppc603_recompiler.inl"
