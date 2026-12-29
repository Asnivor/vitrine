// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/drives/hp_amigo/amigo_drive.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

// The interface's commands, sent with ATN (the parity bit is left out).
constexpr std::uint8_t kSelectedDeviceClear = 0x04;
constexpr std::uint8_t kDeviceClear = 0x14;
constexpr std::uint8_t kListen = 0x20; // and the address
constexpr std::uint8_t kUnlisten = 0x3F;
constexpr std::uint8_t kTalk = 0x40;
constexpr std::uint8_t kUntalk = 0x5F;
constexpr std::uint8_t kSecondary = 0x60;
constexpr std::uint8_t kGroup = 0x60;
constexpr std::uint8_t kAddress = 0x1F;

// The secondaries.
constexpr std::uint8_t kData = 0x00;
constexpr std::uint8_t kCommandFirst = 0x08; // 08 to 0C take commands; talk 08 gives the status
constexpr std::uint8_t kCommandLast = 0x0C;
constexpr std::uint8_t kClearOrDsj = 0x10;

// The commands' opcodes.
constexpr std::uint8_t kColdLoadRead = 0x00;
constexpr std::uint8_t kSeek = 0x02;
constexpr std::uint8_t kRequestStatus = 0x03;
constexpr std::uint8_t kRead = 0x05;
constexpr std::uint8_t kVerify = 0x07;
constexpr std::uint8_t kWrite = 0x08;
constexpr std::uint8_t kInitialise = 0x0B;
constexpr std::uint8_t kSetAddressRecord = 0x0C;
constexpr std::uint8_t kRequestAddress = 0x14;
constexpr std::uint8_t kEnd = 0x15;
constexpr std::uint8_t kFormat = 0x18;
constexpr std::uint8_t kInitialiseD = 0x2B;

constexpr std::uint8_t kDriveType = 0x06 << 1;               // in the status's third byte
constexpr std::uint8_t kStatusError = 0x80;                  // there too: the fourth byte says what
constexpr std::uint8_t kWriteProtected = 0x40;               // of the fourth byte
constexpr std::uint8_t kFirstStatus = 0x08;
constexpr std::uint8_t kSeekCheck = 0x04;
constexpr std::uint8_t kNotReady = 0x03;

} // namespace

void AmigoDrive::reset() {
  lines_ = {};
  atn_ = false;
  accepted_ = false;
  offered_ = false;
  listening_ = false;
  talking_ = false;
  last_primary_ = Addressed::None;
  receiving_ = Receiving::Nothing;
  sending_ = Sending::Nothing;
  report_ = Sending::Status;
  send_at_ = 0;
  send_count_ = 0;
  received_ = 0;
  command_bytes_ = 0;
  poll_answer_ = false;
  dsj_ = 2;
  status_ = kNormal;
  unit_ = 0;
  first_status_.fill(1);
  cylinder_ = 0;
  head_ = 0;
  sector_ = 0;
  reading_ = false;
  writing_ = false;
  seek_check_ = false;
}

void AmigoDrive::insert(int unit, Disk* disk) {
  disks_[static_cast<std::size_t>(unit)] = disk;
  first_status_[static_cast<std::size_t>(unit)] = 1;
}

void AmigoDrive::note(std::uint8_t byte, std::uint16_t flags) {
  log_[logged_ % kLogSize] = static_cast<std::uint16_t>(byte | flags);
  ++logged_;
}

// ---- the cable ----

void AmigoDrive::update(const HpibLines& others) {
  if (!others.ifc) { // interface clear: nobody is addressed
    end_listening();
    listening_ = false;
    talking_ = false;
    last_primary_ = Addressed::None;
  }
  const bool atn = !others.atn;
  if (atn && !atn_) {
    offered_ = false; // a talker lets go at once
  }
  atn_ = atn;

  HpibLines next;
  const bool poll = atn && !others.eoi; // a parallel poll: address 0 answers on DIO8
  if (poll && poll_answer_) {
    next.dio = static_cast<std::uint8_t>(~(0x80u >> (address_ & 7u)));
  }
  if (poll && !polled_) {
    note(poll_answer_ ? 1 : 0, kLogPoll);
  }
  polled_ = poll;
  if (atn || listening_) {
    // An acceptor: ready until a byte is offered, then "accepted" until it is taken away.
    if (!others.dav) {
      if (!accepted_) {
        accepted_ = true;
        const auto byte = static_cast<std::uint8_t>(~others.dio);
        const bool last = !others.eoi;
        if (atn) {
          note(byte, kLogAtn);
          command_byte(byte & 0x7F);
        } else {
          note(byte, last ? kLogEoi : std::uint16_t{0});
          data_byte(byte, last);
        }
      }
      next.nrfd = false;
    } else {
      accepted_ = false;
      next.ndac = false;
    }
  } else if (talking_ && sending_ != Sending::Nothing && send_at_ < send_count_) {
    // A source: a byte goes out when a listener is there and ready, and stays until it is accepted.
    if (!offered_) {
      offered_ = others.nrfd && !others.ndac;
    } else if (others.ndac) {
      offered_ = false;
      const bool last = ends_message();
      note(buffer_[send_at_], static_cast<std::uint16_t>(kLogSent | (last ? kLogEoi : 0)));
      if (++send_at_ == send_count_) {
        sent_all();
      }
    }
    if (offered_) {
      next.dio = static_cast<std::uint8_t>(~buffer_[send_at_]);
      next.dav = false;
      next.eoi = !ends_message();
    }
  }
  lines_ = next;
}

// EOI goes with the last byte of the identity and the DSJ, not of a status or a sector: the HP 150's ROM asks for it
// with the first two and takes it for a fault with the others.
bool AmigoDrive::ends_message() const {
  return send_at_ + 1 == send_count_ && sending_ != Sending::Status &&
         sending_ != Sending::Sectors;
}

void AmigoDrive::command_byte(std::uint8_t byte) {
  const bool mine = (byte & kAddress) == address_;
  if (byte == kUnlisten) {
    end_listening();
    listening_ = false;
    if (last_primary_ == Addressed::Listen) {
      last_primary_ = Addressed::None;
    }
  } else if (byte == kUntalk) {
    talking_ = false;
    sending_ = Sending::Nothing;
    last_primary_ = Addressed::Untalk;
  } else if ((byte & kGroup) == kListen) {
    if (mine) {
      end_listening();
      listening_ = true;
      talking_ = false;
      last_primary_ = Addressed::Listen;
    } else {
      last_primary_ = Addressed::None;
    }
  } else if ((byte & kGroup) == kTalk) {
    talking_ = mine;
    sending_ = Sending::Nothing;
    if (mine) {
      end_listening();
      listening_ = false;
    }
    last_primary_ = mine ? Addressed::Talk : Addressed::None;
  } else if ((byte & kGroup) == kSecondary) {
    secondary(byte & kAddress);
  } else if (byte == kDeviceClear || (byte == kSelectedDeviceClear && listening_)) {
    clear();
  }
}

void AmigoDrive::secondary(std::uint8_t number) {
  switch (last_primary_) {
  case Addressed::Untalk: // Identify: no talk address, the secondary names the unit
    if (number == address_) {
      std::copy(model_.identity.begin(), model_.identity.end(), buffer_.begin());
      talking_ = true;
      start_sending(Sending::Identity, model_.identity.size());
    }
    break;
  case Addressed::Listen:
    poll_answer_ = false;
    received_ = 0;
    command_bytes_ = 0;
    if (number == kData) {
      receiving_ = writing_ ? Receiving::Sectors : Receiving::Nothing;
    } else if (number == kClearOrDsj) {
      receiving_ = Receiving::Clear;
    } else if (number >= kCommandFirst && number <= kCommandLast) {
      receiving_ = Receiving::Command;
    } else {
      receiving_ = Receiving::Nothing;
    }
    break;
  case Addressed::Talk:
    poll_answer_ = false;
    if (number == kData && reading_) {
      load_sector();
      start_sending(Sending::Sectors, kSectorBytes);
    } else if (number == kData) { // nothing to read: one byte and END, so that the controller isn't left waiting
      buffer_[0] = 0;
      start_sending(Sending::Identity, 1); // (a kind that changes nothing when it is sent)
    } else if (number == kCommandFirst && report_ == Sending::Address) {
      buffer_[0] = static_cast<std::uint8_t>(cylinder_ >> 8);
      buffer_[1] = static_cast<std::uint8_t>(cylinder_);
      buffer_[2] = head_;
      buffer_[3] = sector_;
      start_sending(Sending::Address, 4);
      report_ = Sending::Status;
    } else if (number == kCommandFirst) {
      fill_status();
      start_sending(Sending::Status, 4);
    } else if (number == kClearOrDsj) {
      buffer_[0] = dsj_;
      start_sending(Sending::Dsj, 1);
    }
    break;
  case Addressed::None:
    break;
  }
}

void AmigoDrive::start_sending(Sending what, std::size_t count) {
  sending_ = what;
  send_at_ = 0;
  send_count_ = static_cast<std::uint32_t>(count);
  offered_ = false;
}

void AmigoDrive::sent_all() {
  const Sending what = sending_;
  sending_ = Sending::Nothing;
  switch (what) {
  case Sending::Sectors: // the next sector follows if the controller goes on taking bytes
    ++transfers_;
    next_sector();
    load_sector();
    start_sending(Sending::Sectors, kSectorBytes);
    poll_answer_ = true;
    break;
  case Sending::Dsj:
    dsj_ = 0;
    break;
  case Sending::Status:
  case Sending::Address:
    poll_answer_ = true;
    break;
  case Sending::Identity:
  case Sending::Nothing:
    break;
  }
}

void AmigoDrive::data_byte(std::uint8_t byte, bool last) {
  switch (receiving_) {
  case Receiving::Command:
    if (command_bytes_ < command_.size()) {
      command_[command_bytes_++] = byte;
    }
    if (last) {
      run_command();
    }
    break;
  case Receiving::Sectors:
    buffer_[received_++] = byte;
    if (received_ == kSectorBytes) {
      take_sector();
    } else if (last) { // a sector cut short by END: the rest is zeros
      std::fill(buffer_.begin() + received_, buffer_.end(), std::uint8_t{0});
      take_sector();
    }
    break;
  case Receiving::Clear:
    clear();
    receiving_ = Receiving::Nothing;
    break;
  case Receiving::Nothing:
    break;
  }
}

// The controller turns away: a command without its END runs now, and a sector cut short is filled with zeros.
void AmigoDrive::end_listening() {
  if (receiving_ == Receiving::Command && command_bytes_ != 0) {
    run_command();
  } else if (receiving_ == Receiving::Sectors && received_ != 0) {
    std::fill(buffer_.begin() + received_, buffer_.end(), std::uint8_t{0});
    take_sector();
  }
  receiving_ = Receiving::Nothing;
}

void AmigoDrive::clear() {
  reading_ = false;
  writing_ = false;
  sending_ = Sending::Nothing;
  report_ = Sending::Status;
  status_ = kNormal;
  dsj_ = 0;
  seek_check_ = false;
  poll_answer_ = true;
}

void AmigoDrive::finish(std::uint8_t status) {
  status_ = status;
  dsj_ = status == kNormal ? 0 : 1;
  poll_answer_ = true;
}

// ---- the unit ----

bool AmigoDrive::ready_for_access(bool writing) {
  const Disk* in = disk();
  if (in == nullptr || in->data.size() < model_.disk_bytes() || (writing && in->write_protected)) {
    finish(kStatus2Error);
    return false;
  }
  return true;
}

std::size_t AmigoDrive::sector_number() const {
  return static_cast<std::size_t>(((cylinder_ % model_.cylinders) * model_.heads + head_ % model_.heads) *
                                      model_.sectors +
                                  sector_ % model_.sectors);
}

void AmigoDrive::next_sector() {
  if (++sector_ >= model_.sectors) {
    sector_ = 0;
    if (++head_ >= model_.heads) {
      head_ = 0;
      cylinder_ = static_cast<std::uint16_t>((cylinder_ + 1) % model_.cylinders);
    }
  }
}

void AmigoDrive::load_sector() {
  const Disk* in = disk();
  if (in == nullptr || in->data.size() < model_.disk_bytes()) {
    buffer_.fill(0);
    return;
  }
  std::copy_n(in->data.begin() + static_cast<std::ptrdiff_t>(sector_number() * kSectorBytes), kSectorBytes, buffer_.begin());
}

void AmigoDrive::take_sector() {
  received_ = 0;
  Disk* in = disk();
  if (in != nullptr && in->data.size() >= model_.disk_bytes() && !in->write_protected) {
    std::copy(buffer_.begin(), buffer_.end(), in->data.begin() + static_cast<std::ptrdiff_t>(sector_number() * kSectorBytes));
    in->note_written(sector_number());
  }
  ++transfers_;
  next_sector();
  poll_answer_ = true;
}

void AmigoDrive::fill_status() {
  const Disk* in = disk();
  const std::size_t unit = unit_ & 1u;
  std::uint8_t state = 0;
  if (in == nullptr) {
    state |= kNotReady;
  } else if (in->write_protected) {
    state |= kWriteProtected;
  }
  if (first_status_[unit] != 0) {
    state |= kFirstStatus;
  }
  if (seek_check_) {
    state |= kSeekCheck;
  }
  buffer_[0] = status_;
  buffer_[1] = unit_;
  buffer_[2] = static_cast<std::uint8_t>(kDriveType | ((state & (kNotReady | kSeekCheck)) != 0 ? kStatusError : 0));
  buffer_[3] = state;
  first_status_[unit] = 0;
  seek_check_ = false;
  status_ = kNormal;
}

void AmigoDrive::run_command() {
  const std::uint8_t opcode = command_[0];
  const std::uint8_t count = command_bytes_;
  command_bytes_ = 0;
  receiving_ = Receiving::Nothing;
  const auto take_unit = [&] {
    if (count > 1) {
      unit_ = command_[1];
    }
  };
  switch (opcode) {
  case kSeek:
  case kSetAddressRecord: {
    if (opcode == kSeek) {
      take_unit();
    }
    const auto cylinder = static_cast<std::uint16_t>(command_[2] << 8 | command_[3]);
    if (count < 6 || cylinder >= model_.cylinders || command_[4] >= model_.heads || command_[5] >= model_.sectors) {
      seek_check_ = true;
      finish(kStatus2Error);
      break;
    }
    if (!ready_for_access(false)) { // a drive with no disk can't seek
      break;
    }
    cylinder_ = cylinder;
    head_ = command_[4];
    sector_ = command_[5];
    finish(kNormal);
    break;
  }
  case kRequestStatus:
    take_unit();
    report_ = Sending::Status;
    poll_answer_ = true;
    break;
  case kRequestAddress:
    report_ = Sending::Address;
    poll_answer_ = true;
    break;
  case kColdLoadRead: // from the disk's first sector
    unit_ = 0;
    cylinder_ = 0;
    head_ = 0;
    sector_ = 0;
    [[fallthrough]];
  case kRead:
    if (opcode == kRead) {
      take_unit();
    }
    writing_ = false;
    reading_ = ready_for_access(false);
    if (reading_) {
      finish(kNormal);
    }
    break;
  case kWrite:
  case kInitialise:
  case kInitialiseD:
    take_unit();
    reading_ = false;
    writing_ = ready_for_access(true);
    if (writing_) {
      finish(kNormal);
    }
    break;
  case kVerify: {
    take_unit();
    const int sectors = count >= 4 ? command_[2] << 8 | command_[3] : 0;
    if (ready_for_access(false)) {
      // Verifying past the disk's end stops there, the address one cylinder beyond the last: the Series 80 asks for
      // more sectors than any disk has and then for the address, to learn how big the disk is.
      const int here = (cylinder_ * model_.heads + head_) * model_.sectors + sector_;
      if (sectors >= static_cast<int>(model_.disk_sectors()) - here) {
        cylinder_ = static_cast<std::uint16_t>(model_.cylinders);
        head_ = 0;
        sector_ = 0;
      } else {
        for (int index = 0; index < sectors; ++index) {
          next_sector();
        }
      }
      finish(kNormal);
    }
    break;
  }
  case kFormat:
    take_unit();
    if (ready_for_access(true)) {
      Disk* in = disk();
      std::fill(in->data.begin(), in->data.end(), count >= 5 ? command_[4] : std::uint8_t{0xFF});
      for (std::size_t sector = 0; sector < model_.disk_sectors(); ++sector) {
        in->note_written(sector);
      }
      cylinder_ = 0;
      head_ = 0;
      sector_ = 0;
      finish(kNormal);
    }
    break;
  case kEnd:
    reading_ = false;
    writing_ = false;
    poll_answer_ = false;
    break;
  default:
    finish(kIllegalOpcode);
    break;
  }
}

void AmigoDrive::sync_state(emu::StateArchive& archive) {
  archive.section("amigo_drive", 1, [&] {
    archive.sync("dio", lines_.dio);
    archive.sync("eoi", lines_.eoi);
    archive.sync("dav", lines_.dav);
    archive.sync("nrfd", lines_.nrfd);
    archive.sync("ndac", lines_.ndac);
    archive.sync("atn", atn_);
    archive.sync("accepted", accepted_);
    archive.sync("offered", offered_);
    archive.sync("listening", listening_);
    archive.sync("talking", talking_);
    archive.sync("last_primary", last_primary_);
    archive.sync("receiving", receiving_);
    archive.sync("sending", sending_);
    archive.sync("report", report_);
    archive.sync("send_at", send_at_);
    archive.sync("send_count", send_count_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("received", received_);
    archive.sync_array("command", std::span(command_));
    archive.sync("command_bytes", command_bytes_);
    archive.sync("poll_answer", poll_answer_);
    archive.sync("dsj", dsj_);
    archive.sync("status", status_);
    archive.sync("unit", unit_);
    archive.sync_array("first_status", std::span(first_status_));
    archive.sync("cylinder", cylinder_);
    archive.sync("head", head_);
    archive.sync("sector", sector_);
    archive.sync("reading", reading_);
    archive.sync("writing", writing_);
    archive.sync("seek_check", seek_check_);
    archive.sync("transfers", transfers_);
    send_at_ = std::min(send_at_, static_cast<std::uint32_t>(kSectorBytes));
    send_count_ = std::min(send_count_, static_cast<std::uint32_t>(kSectorBytes));
    received_ = std::min(received_, static_cast<std::uint32_t>(kSectorBytes - 1));
  });
}

} // namespace vitrine::devices
