// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: Hatari @ 7deb4ff4c4 src/falcon/dsp_cpu.c, src/falcon/dsp_core.c, src/falcon/dsp_core.h
//   DSP M56001 emulation, (C) 2003-2008 ARAnyM developer team, (C) Hatari developers
//   (GPL-2.0-or-later; see licenses/Hatari-GPL-2.0-or-later.txt)

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vitrine::devices {

// Motorola's DSP56001 as the Falcon030 has it: 512 words of program memory and 256 words each of X and Y inside the
// chip, 32K words of fast static RAM outside it, and the host and SSI ports. The outside RAM has one bus, so an
// instruction that uses it twice waits.
//
// The host port is the eight byte registers the 68030 sees. The SSI is the serial port the Falcon's crossbar
// clocks: the crossbar calls transmit() and receive() once for every word on the line.
class Dsp56001 {
public:
  enum class Space { kX, kY, kP };

  static constexpr int kExternalWords = 0x8000;
  static constexpr int kInternalProgramWords = 0x200;
  static constexpr int kInternalDataWords = 0x100;

  Dsp56001();

  // The RESET pin: the chip then waits for its program from the host port.
  void reset();

  // Runs for `clocks` of the chip's own clock (two for the shortest instruction).
  void run(int clocks);

  // --- The host port, as the 68030 sees it: registers 0 to 7 (ICR, CVR, ISR, IVR, -, RXH, RXM, RXL) ---
  [[nodiscard]] std::uint8_t read_host(int reg);
  [[nodiscard]] std::uint8_t peek_host(int reg) const { return host_[static_cast<std::size_t>(reg & 7)]; }
  void write_host(int reg, std::uint8_t value);
  // The HREQ pin, and the vector the chip gives when its interrupt is acknowledged.
  [[nodiscard]] bool host_request() const { return (host_[kIsr] & kIsrHreq) != 0; }
  [[nodiscard]] std::uint8_t host_vector() const { return host_[kIvr]; }

  // --- The SSI ---
  // The transmitter's frame sync (SC2) for the word that transmit() then sends; true on a frame's first word.
  void transmit_frame_sync(bool first);
  [[nodiscard]] std::uint32_t transmit();
  // The receiver's frame sync (SC1), and one word received.
  void receive_frame_sync(bool first);
  void receive(std::uint32_t value);
  // Port C driven by the program, for transfers it paces itself. A pulse on SC1 asks for the next word from the
  // sound DMA; the call takes it. SC2 says the word in the transmitter may be recorded.
  [[nodiscard]] bool take_receive_request();
  [[nodiscard]] bool transmit_ready() const { return transmit_ready_; }
  void clear_transmit_ready() { transmit_ready_ = false; }

  // --- For the debugger and the tests ---
  [[nodiscard]] std::uint32_t peek(Space space, std::uint16_t address) const;
  void poke(Space space, std::uint16_t address, std::uint32_t value);
  [[nodiscard]] std::uint16_t program_counter() const { return pc_; }
  void set_program_counter(std::uint16_t value) { pc_ = value; }
  [[nodiscard]] bool running() const { return running_; }
  void set_running(bool running) { running_ = running; }
  // Registers by the number the instructions give them (kX0 and so on).
  [[nodiscard]] std::uint32_t register_value(int number) const;
  void set_register(int number, std::uint32_t value);
  // Runs one instruction and gives the clocks it took.
  int step();

  void sync_state(emu::StateArchive& archive);

  enum Register {
    kX0 = 0x04,
    kX1 = 0x05,
    kY0 = 0x06,
    kY1 = 0x07,
    kA0 = 0x08,
    kB0 = 0x09,
    kA2 = 0x0a,
    kB2 = 0x0b,
    kA1 = 0x0c,
    kB1 = 0x0d,
    kA = 0x0e,
    kB = 0x0f,
    kR0 = 0x10,
    kN0 = 0x18,
    kM0 = 0x20,
    kSr = 0x39,
    kOmr = 0x3a,
    kSp = 0x3b,
    kSsh = 0x3c,
    kSsl = 0x3d,
    kLa = 0x3e,
    kLc = 0x3f
  };

  enum HostRegister { kIcr, kCvr, kIsr, kIvr, kUnused, kHigh, kMiddle, kLow };

private:
  static constexpr std::uint8_t kIsrRxdf = 0x01; // the host may read
  static constexpr std::uint8_t kIsrTxde = 0x02; // the host may write
  static constexpr std::uint8_t kIsrTrdy = 0x04; // and nothing is waiting on the other side
  static constexpr std::uint8_t kIsrHreq = 0x80;

  enum class InterruptState : std::uint8_t { kNone, kFast, kLong };

  // The AGU sees a new value of an R, N or M register one instruction late.
  struct Delayed {
    std::uint8_t reg = 0; // 0: none
    std::uint16_t value = 0;
  };

  std::uint32_t read_program(std::uint16_t address);
  std::uint32_t read_data(int space, std::uint16_t address);
  void write_data(int space, std::uint16_t address, std::uint32_t value);
  void write_program(std::uint16_t address, std::uint32_t value);
  std::uint32_t read_peripheral(int space, int reg);
  void write_peripheral(int space, int reg, std::uint32_t value);

  void execute();
  void execute_control();
  void execute_bit_or_jump();
  void execute_move_parallel();
  void move_long();
  void move_single();
  void move_double();
  void move_register_and_memory();
  void move_accumulator_and_memory();
  void alu();
  void alu_register_group(int operation, int which);
  void alu_multiply();
  void undefined();

  std::uint32_t next_word();
  bool effective_address(int mode, std::uint16_t& address);
  void update_address(int number, std::uint16_t value, int modifier, std::uint16_t modulo);
  [[nodiscard]] std::uint16_t address_register(int reg) const;
  [[nodiscard]] bool condition(int code) const;
  std::uint32_t read_source(int number); // scaled and limited when it is a whole accumulator
  std::uint32_t read_limited(int which, bool& limited);
  std::uint32_t read_source_popping(int number); // as read_source, and SSH pops
  std::uint32_t read_control_popping(int number);
  void write_register(int number, std::uint32_t value, bool delayed);
  void load_accumulator(int which, std::uint32_t value);
  [[nodiscard]] std::uint32_t accumulator_part(int which, int part) const;
  void set_accumulator_part(int which, int part, std::uint32_t value);

  void push(std::uint16_t high, std::uint16_t low, bool high_only);
  void pop(std::uint16_t& high, std::uint16_t& low);
  void jump(std::uint16_t address);
  void call(std::uint16_t address, std::uint16_t back);
  void start_repeat(std::uint32_t count);
  void start_loop(std::uint32_t count, std::uint16_t last);

  void set_flags(std::int64_t value);
  void set_logical_flags(int which);
  void set_flag(std::uint16_t flag, bool on);
  std::int64_t shift_left(std::int64_t value, std::uint16_t& flags) const;
  std::int64_t shift_right(std::int64_t value, std::uint16_t& flags) const;
  std::int64_t add(std::int64_t left, std::int64_t right, std::uint16_t& flags) const;
  std::int64_t subtract(std::int64_t left, std::int64_t right, std::uint16_t& flags) const;
  std::int64_t round(std::int64_t value) const;
  void finish_arithmetic(int which, std::int64_t value, const std::uint16_t& flags, bool store);

  void finish_instruction();
  void service_interrupts();
  bool begin_interrupt();
  void begin_long_interrupt();
  void raise(int interrupt, bool on);
  void enable(int interrupt, bool on);
  void set_priorities(std::uint32_t value);

  void update_host_ready();
  void update_host_request();
  void move_to_host();
  void move_from_host();
  void start_program();
  void write_port_c(std::uint32_t value);
  void configure_ssi();
  [[nodiscard]] std::uint32_t mirrored(std::uint32_t value) const;

  std::array<std::uint32_t, kExternalWords> external_{}; // P directly; Y in its first half, X in its second
  std::array<std::uint32_t, kInternalProgramWords> program_{};
  std::array<std::array<std::uint32_t, kInternalDataWords>, 2> data_{};
  std::array<std::array<std::uint32_t, 64>, 2> peripheral_{};

  std::array<std::int64_t, 2> accumulator_{};            // 56 bits, sign-extended
  std::array<std::uint32_t, 4> input_{};                 // X0, X1, Y0, Y1
  std::array<std::uint16_t, 24> address_{};              // R0-7, N0-7, M0-7
  std::array<std::array<std::uint16_t, 16>, 2> stack_{}; // SSH and SSL
  std::uint16_t pc_ = 0;
  std::uint16_t status_ = 0;
  std::uint8_t mode_ = 0;
  std::uint8_t stack_pointer_ = 0;
  std::uint16_t loop_address_ = 0;
  std::uint32_t loop_count_ = 0;
  std::uint32_t saved_loop_count_ = 0;
  bool repeating_ = false;
  bool repeat_starts_ = false;
  bool running_ = false;
  bool waiting_ = false; // WAIT or STOP
  bool stopped_ = false;
  std::array<Delayed, 2> delayed_{}; // the one in force, and the one this instruction made
  std::int32_t clocks_ = 0;          // still to run

  InterruptState interrupt_state_ = InterruptState::kNone;
  std::uint8_t interrupt_stage_ = 0;
  std::uint8_t interrupt_level_ = 0;
  std::uint16_t interrupt_vector_ = 0;
  std::uint16_t interrupt_return_ = 0;
  std::uint32_t interrupt_pending_ = 0;
  std::uint32_t interrupt_enabled_ = 0; // by the priority register
  std::uint32_t interrupt_mask_ = 0;    // by each peripheral
  std::array<std::uint32_t, 3> interrupt_levels_{};
  std::uint32_t interrupt_edges_ = 0;

  std::array<std::uint8_t, 8> host_{};       // what the 68030 reads
  std::array<std::uint8_t, 3> host_write_{}; // TXH, TXM, TXL
  std::uint32_t host_receive_ = 0;           // HRX
  std::uint32_t host_transmit_ = 0;          // HTX
  std::uint16_t bootstrap_ = 0;

  std::uint32_t ssi_transmit_ = 0;
  std::uint32_t ssi_receive_ = 0;
  std::uint8_t ssi_word_length_ = 8;
  bool ssi_wait_transmit_ = true;
  bool ssi_wait_receive_ = true;
  bool ssi_paced_ = false;
  bool transmit_ready_ = false;
  bool receive_request_ = false;

  // Of the instruction being run; not part of the state.
  std::uint32_t instruction_ = 0;
  std::uint32_t immediate_ = 0; // when an effective address is #data
  int instruction_words_ = 1;
  int instruction_clocks_ = 2;
  std::uint8_t external_spaces_ = 0;
  bool polling_ = false;
};

// One instruction as text, in Motorola's syntax. `following` is the word after it.
[[nodiscard]] std::string disassemble_dsp56001(std::uint16_t address, std::uint32_t instruction,
                                               std::uint32_t following, int& words);

// The tables in the chip's data ROMs, seen at X:$100 and Y:$100 when OMR's DE bit is set.
extern const std::array<std::uint32_t, 256> kDsp56001LogTable;
extern const std::array<std::uint32_t, 256> kDsp56001SineTable;

} // namespace vitrine::devices
