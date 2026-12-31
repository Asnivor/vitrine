// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:F. Ulivi
// Derived from: MAME @ 9c3f2240e3 src/devices/machine/tms9914.cpp (the state diagrams' rules, the registers and the
//               auxiliary commands)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew for Vitrine.

#include "devices/io/tms9914/tms9914.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "common/least.h"

namespace vitrine::devices {

namespace {

// Interrupt status 0.
constexpr std::uint8_t kAddressChanged = 0x01;
constexpr std::uint8_t kRemoteChanged = 0x02;
constexpr std::uint8_t kSerialPolled = 0x04;
constexpr std::uint8_t kEndReceived = 0x08;
constexpr std::uint8_t kByteOut = 0x10;
constexpr std::uint8_t kByteIn = 0x20;
constexpr std::uint8_t kFromStatus1 = 0x40;
constexpr std::uint8_t kFromStatus0 = 0x80;
constexpr std::uint8_t kSources0 = 0x3F;

// Interrupt status 1.
constexpr std::uint8_t kServiceRequested = 0x02;
constexpr std::uint8_t kMyAddress = 0x04;
constexpr std::uint8_t kClearReceived = 0x08;
constexpr std::uint8_t kSecondaryAddress = 0x10;
constexpr std::uint8_t kUnrecognised = 0x20;
constexpr std::uint8_t kHandshakeError = 0x40;

// The address register.
constexpr std::uint8_t kAddressMask = 0x1F;
constexpr std::uint8_t kNoTalker = 0x20;
constexpr std::uint8_t kNoListener = 0x40;
constexpr std::uint8_t kTwoAddresses = 0x80;

constexpr std::uint8_t kRequest = 0x40; // of the serial poll's byte

// The interface's commands.
constexpr std::uint8_t kGoToLocal = 0x01, kSelectedClear = 0x04, kTrigger = 0x08, kTakeControl = 0x09;
constexpr std::uint8_t kLocalLockout = 0x11, kDeviceClear = 0x14, kSerialPollEnable = 0x18, kSerialPollDisable = 0x19;
constexpr std::uint8_t kUnlisten = 0x3F, kUntalk = 0x5F;
constexpr std::uint8_t kGroup = 0x60, kListenGroup = 0x20, kTalkGroup = 0x40, kSecondaryGroup = 0x60;
constexpr std::uint8_t kUniversalGroup = 0x10; // of the first group's commands: for everybody, addressed or not

enum Auxiliary : std::uint8_t {
  kSoftwareReset = 0x00,
  kReleaseCommand = 0x01,
  kReleaseData = 0x02,
  kHoldAll = 0x03,
  kHoldEnd = 0x04,
  kNewByteFalse = 0x05,
  kReturnToLocal = 0x07,
  kForceEnd = 0x08,
  kListenOnly = 0x09,
  kTalkOnly = 0x0A,
  kGoToStandby = 0x0B,
  kTakeControlNow = 0x0C,
  kTakeControlInStep = 0x0D,
  kParallelPoll = 0x0E,
  kSendInterfaceClear = 0x0F,
  kSendRemoteEnable = 0x10,
  kRequestControl = 0x11,
  kReleaseControl = 0x12,
  kDisableInterrupts = 0x13,
  kPassSecondary = 0x14,
  kShadow = 0x16,
  kRequestService2 = 0x18,
};

} // namespace

void Tms9914::reset() {
  hold_all_ = hold_end_ = return_to_local_ = poll_in_parallel_ = send_ifc_ = send_ren_ = interrupts_off_ = false;
  pass_through_ = shadow_ = request_service_ = end_with_next_ = false;
  serial_poll_ = next_serial_poll_ = parallel_poll_ = next_parallel_poll_ = 0;
  software_reset_ = true;
  clear_states();
  settle();
}

void Tms9914::clear_states() {
  status0_ = status1_ = 0;
  source_ = Source::Idle;
  out_empty_ = true;
  acceptor_ = Acceptor::Idle;
  command_held_ = data_held_ = end_held_ = false;
  talker_ = Talker::Idle;
  talker_primary_ = serial_mode_ = false;
  end_ = End::Idle;
  listener_ = Listener::Idle;
  listener_primary_ = false;
  service_ = Service::None;
  remote_ = Remote::Local;
  polled_ = false;
  control_ = Control::Idle;
  go_to_standby_ = false;
  source_due_ = acceptor_due_ = control_due_ = kNever;
}

bool Tms9914::interrupt() const { return !interrupts_off_ && ((status0_ & mask0_) != 0 || (status1_ & mask1_) != 0); }

// ---- the processor's side ----

std::uint8_t Tms9914::read(unsigned reg) {
  const auto bit = [](bool on, int number) { return static_cast<std::uint8_t>(on ? 1 << number : 0); };
  switch (reg & 7) {
  case 0: {
    const auto value = static_cast<std::uint8_t>(status0_ | ((status0_ & mask0_) != 0 ? kFromStatus0 : 0) |
                                                 ((status1_ & mask1_) != 0 ? kFromStatus1 : 0));
    status0_ = 0;
    return value;
  }
  case 1: {
    const std::uint8_t value = status1_;
    status1_ = 0;
    return value;
  }
  case 2:
    return static_cast<std::uint8_t>(bit(odd_address_, 0) | bit(talker_ != Talker::Idle, 1) |
                                     bit(listener_ != Listener::Idle, 2) | bit(talker_primary_, 3) |
                                     bit(listener_primary_, 4) | bit(atn(), 5) |
                                     bit(remote_ == Remote::RemoteLocked || remote_ == Remote::LocalLocked, 6) |
                                     bit(remote_ == Remote::Remote || remote_ == Remote::RemoteLocked, 7));
  case 3:
    return static_cast<std::uint8_t>(bit(ren(), 0) | bit(ifc_in(), 1) | bit(srq(), 2) | bit(eoi(), 3) | bit(nrfd(), 4) |
                                     bit(ndac(), 5) | bit(dav(), 6) | bit(atn(), 7));
  case 6:
    return dio();
  case 7: {
    const std::uint8_t value = in_;
    status0_ &= static_cast<std::uint8_t>(~kByteIn);
    if (!hold_all_ && data_held_) {
      data_held_ = false;
      settle();
    }
    return value;
  }
  default:
    return 0;
  }
}

void Tms9914::write(unsigned reg, std::uint8_t value) {
  switch (reg & 7) {
  case 0:
    mask0_ = value & kSources0;
    break;
  case 1:
    mask1_ = value;
    break;
  case 3:
    auxiliary(value & 0x1F, (value & 0x80) != 0);
    break;
  case 4:
    address_ = value;
    settle();
    break;
  case 5:
    next_serial_poll_ = value;
    settle();
    break;
  case 6:
    next_parallel_poll_ = value;
    break;
  case 7:
    out_ = value;
    if (end_with_next_ && !software_reset_) {
      end_ = end_ == End::Idle ? End::Ready : end_ == End::Armed ? End::Active : end_;
    }
    end_with_next_ = false;
    if (!software_reset_) {
      status0_ &= static_cast<std::uint8_t>(~kByteOut);
      end_ = end_ == End::Ready ? End::Active : end_ == End::Armed ? End::Idle : end_;
      out_empty_ = false;
      settle();
    }
    break;
  default:
    break;
  }
}

void Tms9914::auxiliary(unsigned command, bool set) {
  switch (command) {
  case kSoftwareReset:
    if (set && !software_reset_) {
      clear_states();
    }
    software_reset_ = set;
    break;
  case kReleaseCommand:
    if (!command_held_) {
      break;
    }
    command_held_ = false;
    if ((mask1_ & kSecondaryAddress) != 0) { // the processor has looked at a secondary address: `set`, it is ours
      if (set && !listener_reset() && listener_primary_) {
        become_listener();
      }
      if (!set && talker_ == Talker::Addressed && talker_primary_) {
        talker_ = Talker::Idle;
      }
      if (set && !talker_reset() && talker_primary_) {
        become_talker();
      }
    }
    break;
  case kReleaseData:
    data_held_ = end_held_ = false;
    break;
  case kHoldAll:
    hold_all_ = set && !software_reset_;
    break;
  case kHoldEnd:
    hold_end_ = set && !software_reset_;
    break;
  case kNewByteFalse:
    end_ = End::Idle;
    out_empty_ = true;
    break;
  case kReturnToLocal:
    return_to_local_ = set;
    if (set && remote_ == Remote::Remote) {
      remote_ = Remote::Local;
      status0_ |= kRemoteChanged;
    }
    break;
  case kForceEnd:
    end_with_next_ = true;
    break;
  case kListenOnly:
    if (!set) {
      listener_ = Listener::Idle;
    } else if (!listener_reset()) {
      become_listener();
    }
    break;
  case kTalkOnly:
    if (!set) {
      talker_ = Talker::Idle;
    } else if (!talker_reset()) {
      become_talker();
    }
    break;
  case kGoToStandby:
    go_to_standby_ = go_to_standby_ || control_ == Control::Active;
    break;
  case kTakeControlNow:
    if (control_ == Control::Standby) {
      control_ = Control::Hold;
      // The data manual says 8 clocks. MAME's author found that HP's own diagnostics need 10.
      control_due_ = after(10);
    }
    break;
  case kTakeControlInStep:
    if (control_ == Control::Standby) {
      control_ = Control::Wait;
    }
    break;
  case kParallelPoll:
    poll_in_parallel_ = set && !software_reset_;
    break;
  case kSendInterfaceClear:
    send_ifc_ = set;
    if (set && !controller_reset() && control_ == Control::Idle) {
      control_ = Control::Addressed;
    }
    break;
  case kSendRemoteEnable:
    send_ren_ = set;
    break;
  case kRequestControl:
    if (!controller_reset() && control_ == Control::Idle) {
      control_ = Control::Addressed;
    }
    break;
  case kReleaseControl:
    control_ = Control::Idle;
    control_due_ = kNever;
    break;
  case kDisableInterrupts:
    interrupts_off_ = set;
    break;
  case kPassSecondary:
    pass_through_ = true;
    break;
  case kShadow:
    if (!software_reset_) {
      shadow_ = set;
      data_held_ = data_held_ && !set;
    }
    break;
  case kRequestService2:
    request_service_ = set;
    break;
  default:
    break;
  }
  settle();
}

// ---- the cable's side ----

void Tms9914::update(const HpibLines& others) {
  if (others == others_) {
    return;
  }
  const bool asked = srq();
  others_ = others;
  if (controls() && !asked && srq()) {
    status1_ |= kServiceRequested;
  }
  settle();
}

void Tms9914::run_to(std::int64_t now) {
  while (next_event() <= now) {
    now_ = next_event();
    for (std::int64_t* const due : {&source_due_, &acceptor_due_, &control_due_}) {
      if (*due <= now_) {
        *due = kNever;
      }
    }
    settle();
  }
  now_ = std::max(now_, now);
}

std::int64_t Tms9914::next_event() const { return least(source_due_, acceptor_due_, control_due_); }

void Tms9914::settle() {
  constexpr int kEnough = 64; // it takes a few passes; a cable at odds with itself must not hang us
  for (int pass = 0; pass < kEnough && step(); ++pass) {
  }
}

bool Tms9914::step() {
  const auto states = [this] {
    return std::array<int, 11>{static_cast<int>(source_),
                               static_cast<int>(acceptor_),
                               static_cast<int>(talker_),
                               static_cast<int>(listener_),
                               static_cast<int>(service_),
                               static_cast<int>(remote_),
                               static_cast<int>(control_),
                               static_cast<int>(end_),
                               static_cast<int>(polled_),
                               static_cast<int>(serial_mode_),
                               static_cast<int>(status0_ | status1_ << 8)};
  };
  const auto before = states();
  const HpibLines driven = lines_;
  step_source();
  drive();
  step_acceptor();
  drive();
  step_talker_and_listener();
  if (!polled_ && !software_reset_ && atn() && eoi() && !controls()) {
    parallel_poll_ = next_parallel_poll_;
    polled_ = true;
  } else if (polled_ && (software_reset_ || !atn() || !eoi() || controls())) {
    polled_ = false;
  }
  step_service();
  if (remote_ != Remote::Local && (software_reset_ || !ren())) {
    remote_ = Remote::Local;
  }
  step_control();
  drive();
  return states() != before || !(lines_ == driven);
}

void Tms9914::step_source() {
  if (software_reset_ || (atn() && control_ != Control::Active) ||
      (!atn() && talker_ != Talker::Active && talker_ != Talker::SerialPoll)) {
    source_ = Source::Idle;
    source_due_ = kNever;
    return;
  }
  const Source before = source_;
  switch (source_) {
  case Source::Idle:
    if (talker_ == Talker::Active || talker_ == Talker::SerialPoll || control_ == Control::Active) {
      source_ = Source::Generate;
    }
    break;
  case Source::Generate:
    if (!out_empty_ || talker_ == Talker::SerialPoll) {
      source_ = Source::Delay;
      source_due_ = after(12);
    }
    break;
  case Source::Delay:
    if (!serial_mode_) {
      end_ = end_ == End::Ready ? End::Idle : end_ == End::Active ? End::Armed : end_;
    }
    if (!running(source_due_) && !nrfd()) {
      if (ndac()) {
        source_ = Source::Transfer;
      } else { // nobody is listening
        source_ = Source::Error;
        status1_ |= kHandshakeError;
      }
    }
    break;
  case Source::Error:
    if (ndac()) {
      source_ = Source::Transfer;
    }
    break;
  case Source::Transfer:
    if (talker_ != Talker::SerialPoll) {
      out_empty_ = true;
    }
    if (!ndac()) {
      source_ = Source::Generate;
    }
    break;
  }
  if (source_ == before) {
    return;
  }
  if (source_ == Source::Generate && out_empty_ && talker_ != Talker::SerialPoll) {
    status0_ |= kByteOut;
  }
  if (before == Source::Transfer && talker_ == Talker::SerialPoll &&
      (service_ == Service::Answered || service_ == Service::AnsweredOnce)) {
    status0_ |= kSerialPolled;
  }
}

void Tms9914::step_acceptor() {
  if (software_reset_ || (atn() && controls()) || (!atn() && listener_ == Listener::Idle)) {
    acceptor_ = Acceptor::Idle;
    acceptor_due_ = kNever;
    return;
  }
  const bool held = data_held_ || end_held_;
  switch (acceptor_) {
  case Acceptor::Idle:
    acceptor_ = Acceptor::NotReady;
    break;
  case Acceptor::NotReady:
    if (control_ != Control::Wait && !dav() && (atn() || !held)) {
      acceptor_ = Acceptor::Ready;
      acceptor_due_ = after(1);
    } else if (dav()) {
      acceptor_ = Acceptor::WaitForNew;
    }
    break;
  case Acceptor::Ready:
    if (!atn() && held) {
      acceptor_ = Acceptor::NotReady;
      acceptor_due_ = kNever;
    } else if (!running(acceptor_due_) && dav()) {
      acceptor_ = Acceptor::Accept1;
      acceptor_due_ = after(atn() ? 5 : 1);
    }
    break;
  case Acceptor::Accept1:
    if (!dav()) {
      acceptor_ = Acceptor::Ready;
      acceptor_due_ = after(1);
    } else if (!running(acceptor_due_)) {
      acceptor_ = Acceptor::Accept2;
      if (atn()) {
        command_received(dio() & 0x7F);
      } else {
        data_received(dio(), eoi());
      }
    }
    break;
  case Acceptor::Accept2:
    if (!command_held_ || !atn()) {
      acceptor_ = Acceptor::WaitForNew;
    } else if (!dav()) {
      acceptor_ = Acceptor::NotReady;
    }
    break;
  case Acceptor::WaitForNew:
    if (!dav()) {
      acceptor_ = Acceptor::NotReady;
    }
    break;
  }
}

void Tms9914::step_talker_and_listener() {
  if (talker_reset()) {
    talker_ = Talker::Idle;
  } else if (talker_ == Talker::Addressed && !atn()) {
    if (serial_mode_) {
      serial_poll_ = next_serial_poll_;
    }
    talker_ = serial_mode_ ? Talker::SerialPoll : Talker::Active;
  } else if (talker_ != Talker::Idle && atn()) {
    talker_ = Talker::Addressed;
  }
  serial_mode_ = serial_mode_ && !software_reset_ && !ifc_in() && !controls();
  if (listener_reset()) {
    listener_ = Listener::Idle;
  } else if (listener_ != Listener::Idle) {
    listener_ = atn() ? Listener::Addressed : Listener::Active;
  }
}

void Tms9914::step_service() {
  const bool wanted = (next_serial_poll_ & kRequest) != 0 || request_service_;
  const bool polled = talker_ == Talker::SerialPoll;
  if (software_reset_) {
    service_ = Service::None;
    return;
  }
  switch (service_) {
  case Service::None:
    if (!polled && wanted) {
      service_ = Service::Requested;
    }
    break;
  case Service::Requested:
    if (polled) {
      service_ = Service::Answered;
    } else if (!wanted) {
      service_ = Service::None;
    }
    break;
  case Service::Answered:
  case Service::AnsweredOnce:
    if (polled && source_ == Source::Transfer) {
      request_service_ = false;
    }
    if (service_ == Service::Answered) {
      if ((next_serial_poll_ & kRequest) == 0 && !request_service_) {
        service_ = Service::AnsweredOnce;
      }
    } else if (!polled) {
      service_ = Service::None;
    }
    break;
  }
}

void Tms9914::step_control() {
  if (controller_reset()) {
    control_ = Control::Idle;
    go_to_standby_ = false;
    control_due_ = kNever;
    return;
  }
  const auto wait = [this](Control state, int clocks) {
    control_ = state;
    control_due_ = after(clocks);
  };
  switch (control_) {
  case Control::Idle:
    if (send_ifc_) {
      control_ = Control::Addressed;
    }
    break;
  case Control::Addressed:
    if (!atn()) {
      control_ = Control::Active;
    }
    break;
  case Control::Active:
    if (poll_in_parallel_) {
      control_ = Control::ParallelPollWait;
      go_to_standby_ = false;
    } else if (go_to_standby_ && !source_active()) {
      control_ = Control::Standby;
      go_to_standby_ = false;
      source_ = Source::Idle; // so that a talker asks for its byte
    }
    break;
  case Control::Standby:
    break;
  case Control::Wait:
    if (acceptor_ == Acceptor::NotReady) {
      wait(Control::Hold, 8);
    }
    break;
  case Control::Hold:
    if (!running(control_due_)) {
      wait(Control::SynchronousWait, 2);
    }
    break;
  case Control::SynchronousWait:
    if (!running(control_due_)) {
      wait(Control::ActiveWait, 8);
    }
    break;
  case Control::ActiveWait:
    if (!running(control_due_)) {
      control_ = Control::Active;
    }
    break;
  case Control::ParallelPollWait:
    if (!poll_in_parallel_) {
      wait(Control::ActiveWait, 8);
    }
    break;
  }
}

void Tms9914::drive() {
  HpibLines next;
  std::uint8_t byte = 0;
  if (source_active()) {
    if (talker_ == Talker::SerialPoll) {
      byte = static_cast<std::uint8_t>(serial_poll_ & ~kRequest);
      if (service_ == Service::Answered || service_ == Service::AnsweredOnce) {
        byte |= kRequest;
      }
    } else {
      byte = out_;
    }
    next.eoi = end_ != End::Active && end_ != End::Armed;
  }
  if (polled_) {
    byte |= parallel_poll_;
  }
  next.dio = static_cast<std::uint8_t>(~byte);
  next.dav = source_ != Source::Transfer;
  next.nrfd = acceptor_ == Acceptor::Idle || acceptor_ == Acceptor::Ready;
  next.ndac = acceptor_ == Acceptor::Idle || acceptor_ == Acceptor::WaitForNew;
  next.srq = service_ != Service::Requested;
  next.atn = control_ != Control::Active && control_ != Control::SynchronousWait && control_ != Control::ActiveWait &&
             control_ != Control::ParallelPollWait;
  next.eoi = next.eoi && control_ != Control::ParallelPollWait;
  next.ifc = !send_ifc_;
  next.ren = !send_ren_;
  lines_ = next;
}

bool Tms9914::listener_reset() const {
  return software_reset_ || (address_ & kNoListener) != 0 || send_ifc_ || ifc_in();
}
bool Tms9914::talker_reset() const { return software_reset_ || (address_ & kNoTalker) != 0 || send_ifc_ || ifc_in(); }

bool Tms9914::is_mine(std::uint8_t address) {
  const int mask = (address_ & kTwoAddresses) != 0 ? kAddressMask & ~1 : kAddressMask;
  if (((address ^ address_) & mask) != 0) {
    return false;
  }
  odd_address_ = (address & 1) != 0;
  return true;
}

void Tms9914::become_listener() {
  if (listener_ == Listener::Idle) {
    listener_ = Listener::Addressed;
  }
  talker_ = Talker::Idle;
  if (remote_ == Remote::LocalLocked) {
    remote_ = Remote::RemoteLocked;
    status0_ |= kRemoteChanged;
  } else if (remote_ == Remote::Local && !return_to_local_ && ren()) {
    remote_ = Remote::Remote;
    status0_ |= kRemoteChanged;
  }
}

void Tms9914::become_talker() {
  if (talker_ == Talker::Idle) {
    talker_ = Talker::Addressed;
  }
  listener_ = Listener::Idle;
}

void Tms9914::command_received(std::uint8_t command) {
  // Asks the processor, which must let the command go if it wants to know of it at all.
  const auto ask = [this](std::uint8_t source) {
    status1_ |= source;
    command_held_ = command_held_ || (mask1_ & source) != 0;
  };
  const std::uint8_t group = command & kGroup;
  if (group != kSecondaryGroup) {
    listener_primary_ = talker_primary_ = false;
  }
  if (command == kUnlisten) {
    if (listener_ != Listener::Idle) {
      listener_ = Listener::Idle;
      status0_ |= kAddressChanged;
    }
  } else if (command == kUntalk) {
    if (talker_ != Talker::Idle) {
      talker_ = Talker::Idle;
      status0_ |= kAddressChanged;
    }
  } else if (group == kListenGroup || group == kTalkGroup) {
    const bool listen = group == kListenGroup;
    if (!is_mine(command)) {
      if (!listen && talker_ != Talker::Idle) { // somebody else talks now
        talker_ = Talker::Idle;
        status0_ |= kAddressChanged;
      }
      return;
    }
    (listen ? listener_primary_ : talker_primary_) = true;
    if ((mask1_ & kSecondaryAddress) != 0) {
      return; // the secondary decides
    }
    if (listen && !listener_reset()) {
      status0_ |= listener_ != Listener::Addressed ? kAddressChanged : 0;
      become_listener();
    } else if (!listen && !talker_reset()) {
      status0_ |= talker_ != Talker::Addressed ? kAddressChanged : 0;
      become_talker();
    }
    if (!serial_mode_) {
      ask(kMyAddress);
    }
  } else if (group == kSecondaryGroup) {
    if (pass_through_) {
      pass_through_ = false;
      ask(kUnrecognised);
    } else if (listener_primary_ || talker_primary_) {
      ask(kSecondaryAddress);
    }
  } else {
    switch (command) {
    case kGoToLocal:
      if (listener_ == Listener::Addressed && (remote_ == Remote::Remote || remote_ == Remote::RemoteLocked)) {
        remote_ = remote_ == Remote::Remote ? Remote::Local : Remote::LocalLocked;
        status0_ |= kRemoteChanged;
      }
      break;
    case kSelectedClear:
      if (listener_ == Listener::Addressed) {
        ask(kClearReceived);
      }
      break;
    case kDeviceClear:
      ask(kClearReceived);
      break;
    case kTrigger:
      break;
    case kTakeControl:
      if (talker_ == Talker::Addressed) {
        ask(kUnrecognised);
      }
      break;
    case kLocalLockout:
      if (remote_ == Remote::Local && ren()) {
        remote_ = Remote::LocalLocked;
      } else if (remote_ == Remote::Remote) {
        remote_ = Remote::RemoteLocked;
      }
      break;
    case kSerialPollEnable:
      serial_mode_ = !ifc_in();
      break;
    case kSerialPollDisable:
      serial_mode_ = false;
      break;
    default:
      if ((command & kUniversalGroup) != 0 || listener_ == Listener::Addressed) {
        ask(kUnrecognised);
      }
      break;
    }
  }
}

void Tms9914::data_received(std::uint8_t byte, bool end) {
  in_ = byte;
  if (!shadow_) {
    data_held_ = true;
    status0_ |= static_cast<std::uint8_t>(kByteIn | (end ? kEndReceived : 0));
  }
  end_held_ = end_held_ || (hold_end_ && end);
}

void Tms9914::sync_state(emu::StateArchive& archive) {
  archive.section("tms9914", 1, [&] {
    archive.sync("now", now_);
    for (const auto& [name, lines] : {std::pair{"others", &others_}, std::pair{"lines", &lines_}}) {
      const std::string prefix(name);
      archive.sync((prefix + "_dio").c_str(), lines->dio);
      archive.sync((prefix + "_atn").c_str(), lines->atn);
      archive.sync((prefix + "_eoi").c_str(), lines->eoi);
      archive.sync((prefix + "_dav").c_str(), lines->dav);
      archive.sync((prefix + "_nrfd").c_str(), lines->nrfd);
      archive.sync((prefix + "_ndac").c_str(), lines->ndac);
      archive.sync((prefix + "_ifc").c_str(), lines->ifc);
      archive.sync((prefix + "_ren").c_str(), lines->ren);
      archive.sync((prefix + "_srq").c_str(), lines->srq);
    }
    archive.sync("status0", status0_);
    archive.sync("status1", status1_);
    archive.sync("mask0", mask0_);
    archive.sync("mask1", mask1_);
    archive.sync("address", address_);
    archive.sync("serial_poll", serial_poll_);
    archive.sync("next_serial_poll", next_serial_poll_);
    archive.sync("parallel_poll", parallel_poll_);
    archive.sync("next_parallel_poll", next_parallel_poll_);
    archive.sync("in", in_);
    archive.sync("out", out_);
    archive.sync("odd_address", odd_address_);
    archive.sync("software_reset", software_reset_);
    archive.sync("hold_all", hold_all_);
    archive.sync("hold_end", hold_end_);
    archive.sync("return_to_local", return_to_local_);
    archive.sync("go_to_standby", go_to_standby_);
    archive.sync("poll_in_parallel", poll_in_parallel_);
    archive.sync("send_ifc", send_ifc_);
    archive.sync("send_ren", send_ren_);
    archive.sync("interrupts_off", interrupts_off_);
    archive.sync("pass_through", pass_through_);
    archive.sync("shadow", shadow_);
    archive.sync("request_service", request_service_);
    archive.sync("end_with_next", end_with_next_);
    archive.sync("source", source_);
    archive.sync("out_empty", out_empty_);
    archive.sync("acceptor", acceptor_);
    archive.sync("command_held", command_held_);
    archive.sync("data_held", data_held_);
    archive.sync("end_held", end_held_);
    archive.sync("talker", talker_);
    archive.sync("talker_primary", talker_primary_);
    archive.sync("serial_mode", serial_mode_);
    archive.sync("end", end_);
    archive.sync("listener", listener_);
    archive.sync("listener_primary", listener_primary_);
    archive.sync("service", service_);
    archive.sync("remote", remote_);
    archive.sync("polled", polled_);
    archive.sync("control", control_);
    archive.sync("source_due", source_due_);
    archive.sync("acceptor_due", acceptor_due_);
    archive.sync("control_due", control_due_);
  });
}

} // namespace vitrine::devices
