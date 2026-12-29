// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ 9c3f2240e3 src/devices/machine/tms9914.h, src/devices/machine/tms9914.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine: the cable's lines
// as one value each way, deadlines on the machine's clock instead of timers, savestates in Vitrine's archive.

#pragma once

#include "devices/storage/drives/hp_amigo/hpib_lines.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <limits>

namespace vitrine::devices {

// Texas Instruments' TMS9914A: one end of an HP-IB (IEEE-488) cable, as a talker, a listener and the controller. The
// processor sees eight registers; the chip does the three-wire handshake, the addressing and the polls. It is written
// as the data manual's state diagrams, which settle together after each change.
//
// The machine gives it the time (run_to(), and run it again at next_event()) and what the other parties put on the
// cable (update()); lines() is what the chip puts there. The levels are the cable's: low when asserted.
//
// Not here: the group execute trigger, the forced group execute trigger, and the faster settling times (stdl, vstdl).
class Tms9914 {
public:
  // `clock_divider`: the machine's clocks to one of the chip's.
  explicit Tms9914(int clock_divider) : clock_divider_(clock_divider) {}

  void reset();

  // The registers. Read: 0 and 1 the interrupts (which reading ends), 2 the address status, 3 the bus, 6 the byte on
  // the cable, 7 the byte that came. Written: 0 and 1 the interrupt masks, 3 the auxiliary commands, 4 the address,
  // 5 and 6 the answers to the polls, 7 the byte to send.
  [[nodiscard]] std::uint8_t read(unsigned reg);
  void write(unsigned reg, std::uint8_t value);

  void update(const HpibLines& others);
  [[nodiscard]] const HpibLines& lines() const { return lines_; }

  void run_to(std::int64_t now);
  [[nodiscard]] std::int64_t next_event() const;

  [[nodiscard]] bool interrupt() const;
  [[nodiscard]] bool controls() const { return control_ != Control::Idle && control_ != Control::Addressed; }

  void sync_state(emu::StateArchive& archive);

private:
  // The states have the names of the standard's, in the order of its diagrams: SIDS, SGNS, SDYS, SERS and STRS, and
  // so on.
  enum class Source : std::uint8_t { Idle, Generate, Delay, Error, Transfer };
  enum class Acceptor : std::uint8_t { Idle, NotReady, Ready, Accept1, Accept2, WaitForNew };
  enum class Talker : std::uint8_t { Idle, Addressed, Active, SerialPoll };
  enum class End : std::uint8_t { Idle, Ready, Active, Armed }; // ENIS, ENRS, ERAS, ENAS
  enum class Listener : std::uint8_t { Idle, Addressed, Active };
  enum class Service : std::uint8_t { None, Requested, Answered, AnsweredOnce };
  enum class Remote : std::uint8_t { Local, Remote, RemoteLocked, LocalLocked };
  enum class Control : std::uint8_t {
    Idle,
    Addressed,
    Active,
    Standby,
    Wait,
    Hold,
    SynchronousWait,
    ActiveWait,
    ParallelPollWait
  };

  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  // Asserted by anybody.
  [[nodiscard]] bool atn() const { return !others_.atn || !lines_.atn; }
  [[nodiscard]] bool eoi() const { return !others_.eoi || !lines_.eoi; }
  [[nodiscard]] bool dav() const { return !others_.dav || !lines_.dav; }
  [[nodiscard]] bool nrfd() const { return !others_.nrfd || !lines_.nrfd; }
  [[nodiscard]] bool ndac() const { return !others_.ndac || !lines_.ndac; }
  [[nodiscard]] bool srq() const { return !others_.srq || !lines_.srq; }
  [[nodiscard]] bool ren() const { return !others_.ren || !lines_.ren; }
  [[nodiscard]] bool ifc_in() const { return !others_.ifc && !send_ifc_; } // its own doesn't count
  [[nodiscard]] std::uint8_t dio() const { return static_cast<std::uint8_t>(~(others_.dio & lines_.dio)); }

  [[nodiscard]] bool running(std::int64_t deadline) const { return deadline != kNever && now_ < deadline; }
  [[nodiscard]] std::int64_t after(int clocks) const { return now_ + std::int64_t{clocks} * clock_divider_; }
  [[nodiscard]] bool source_active() const {
    return source_ == Source::Delay || source_ == Source::Transfer || source_ == Source::Error;
  }
  [[nodiscard]] bool listener_reset() const;
  [[nodiscard]] bool talker_reset() const;
  [[nodiscard]] bool controller_reset() const { return software_reset_ || ifc_in(); }

  void clear_states();
  void settle();
  [[nodiscard]] bool step(); // one pass over every diagram; whether anything changed
  void step_source();
  void step_acceptor();
  void step_talker_and_listener();
  void step_service();
  void step_control();
  void drive();
  [[nodiscard]] bool is_mine(std::uint8_t address);
  void become_listener();
  void become_talker();
  void command_received(std::uint8_t command);
  void data_received(std::uint8_t byte, bool end);
  void auxiliary(unsigned command, bool set);

  const int clock_divider_;
  std::int64_t now_ = 0;
  HpibLines others_;
  HpibLines lines_;

  std::uint8_t status0_ = 0;
  std::uint8_t status1_ = 0;
  std::uint8_t mask0_ = 0;
  std::uint8_t mask1_ = 0;
  std::uint8_t address_ = 0;
  std::uint8_t serial_poll_ = 0; // the answer being given
  std::uint8_t next_serial_poll_ = 0;
  std::uint8_t parallel_poll_ = 0;
  std::uint8_t next_parallel_poll_ = 0;
  std::uint8_t in_ = 0;
  std::uint8_t out_ = 0;
  bool odd_address_ = false; // the last bit of the address that was recognised

  // set by the auxiliary commands
  bool software_reset_ = true;
  bool hold_all_ = false; // hold off after every byte
  bool hold_end_ = false; // or after the last
  bool return_to_local_ = false;
  bool go_to_standby_ = false;
  bool poll_in_parallel_ = false;
  bool send_ifc_ = false;
  bool send_ren_ = false;
  bool interrupts_off_ = false;
  bool pass_through_ = false; // the next secondary
  bool shadow_ = false;
  bool request_service_ = false;
  bool end_with_next_ = false;

  Source source_ = Source::Idle;
  bool out_empty_ = true;
  Acceptor acceptor_ = Acceptor::Idle;
  bool command_held_ = false; // ADHS: until the processor lets the command go
  bool data_held_ = false;    // ANHS
  bool end_held_ = false;     // AEHS
  Talker talker_ = Talker::Idle;
  bool talker_primary_ = false;
  bool serial_mode_ = false;
  End end_ = End::Idle;
  Listener listener_ = Listener::Idle;
  bool listener_primary_ = false;
  Service service_ = Service::None;
  Remote remote_ = Remote::Local;
  bool polled_ = false; // a parallel poll is being answered
  Control control_ = Control::Idle;

  std::int64_t source_due_ = kNever;
  std::int64_t acceptor_due_ = kNever;
  std::int64_t control_due_ = kNever;
};

} // namespace vitrine::devices
