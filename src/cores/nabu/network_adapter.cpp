// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/nabu/network_adapter.h"

#include "common/zip_reader.h"
#include "devices/storage/floppy/media/flux_disk.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace vitrine::cores::nabu {
namespace {

constexpr std::size_t kHeader = 16;
constexpr std::size_t kChecksum = 2;
constexpr std::size_t kPacket = kHeader + Cycle::kPayload + kChecksum;
constexpr std::size_t kLength = 2; // before each packet in a .pak file
constexpr std::size_t kMostProgram = 0x10000;

constexpr std::uint32_t kFirstProgram = 1;
constexpr std::uint32_t kTimeProgram = 0x7FFFFF;

// What the adapter sends.
constexpr std::uint8_t kEscape = 0x10;
constexpr std::uint8_t kAcknowledged = 0x06;
constexpr std::uint8_t kConfirmed = 0xE4;
constexpr std::uint8_t kDone = 0xE1;
constexpr std::uint8_t kSignal = 0x1F;
constexpr std::uint8_t kNotAuthorised = 0x90;
constexpr std::uint8_t kAuthorised = 0x91;

// What it is sent.
constexpr std::uint8_t kReset = 0x80;
constexpr std::uint8_t kSetTiers = 0x81; // two bytes follow
constexpr std::uint8_t kGetStatus = 0x82;
constexpr std::uint8_t kStartUp = 0x83;
constexpr std::uint8_t kGetPacket = 0x84;
constexpr std::uint8_t kSetChannel = 0x85;

// A character's time on the line: eleven bits of sixteen clocks, each two of the processor's cycles. The adapter sends
// two stop bits, as nabud's documentation says serial leads must: the ROM's loop takes 326 cycles for a character.
constexpr std::int64_t kCharacterCycles = std::int64_t{11} * 16 * 2;
constexpr std::int64_t kAnswerCycles = 1000; // a guess: the adapter's own processor has to look first

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

void add_checksum(std::vector<std::uint8_t>& packet) {
  std::uint16_t crc = devices::crc16::kInit;
  for (const std::uint8_t byte : packet) {
    crc = devices::crc16::update(crc, byte);
  }
  crc = static_cast<std::uint16_t>(crc ^ 0xFFFF);
  packet.push_back(static_cast<std::uint8_t>(crc >> 8));
  packet.push_back(static_cast<std::uint8_t>(crc & 0xFF));
}

// The number in a file's name ("000001.nabu", in hex as the network's tools write it), or nothing.
std::optional<std::uint32_t> number_of(std::string_view name) {
  if (const auto slash = name.rfind('/'); slash != std::string_view::npos) {
    name.remove_prefix(slash + 1);
  }
  std::uint32_t number = 0;
  constexpr std::size_t kDigits = 6;
  if (name.size() <= kDigits || name[kDigits] != '.') {
    return std::nullopt;
  }
  for (const char character : name.substr(0, kDigits)) {
    const auto place = std::string_view("0123456789abcdef").find(static_cast<char>(std::tolower(character)));
    if (place == std::string_view::npos) {
      return std::nullopt;
    }
    number = number * 16 + static_cast<std::uint32_t>(place);
  }
  return number;
}

// How much of a .pak file is packets that follow one another as they should. The preserved cycles have files with filler
// after the last packet, one whose last packet lacks a byte of its checksum, and one that is damaged half way.
std::size_t packets_end(std::span<const std::uint8_t> image) {
  std::size_t at = 0;
  int packets = 0;
  while (at + kLength + kHeader + kChecksum <= image.size()) {
    const std::size_t length = static_cast<std::size_t>(image[at] | (image[at + 1] << 8));
    if (length < kHeader + kChecksum || length > kPacket || image[at + kLength + 3] != (packets & 0xFF) ||
        at + kLength + length - kChecksum > image.size()) {
      break;
    }
    at += kLength + length;
    ++packets;
  }
  return at;
}

// Makes the packet that holds `payload`, byte `offset` of a program onwards.
void make_packet(std::uint32_t program, int number, std::size_t offset, bool last,
                 std::span<const std::uint8_t> payload, std::vector<std::uint8_t>& packet) {
  constexpr std::uint8_t kUsual = 0x20;
  constexpr std::uint8_t kFirst = 0x81;
  constexpr std::uint8_t kLast = 0x10;
  int type = kUsual;
  if (number == 0) {
    type |= kFirst;
  }
  if (last) {
    type |= kLast;
  }
  const auto byte = [](std::size_t value) { return static_cast<std::uint8_t>(value & 0xFF); };
  packet.assign({byte(program >> 16), byte(program >> 8), byte(program), static_cast<std::uint8_t>(number),
                 0x01, // the owner
                 0x7F, // the tiers of subscribers it is for: all
                 0xFF, 0xFF, 0xFF, 0x7F, 0x80, static_cast<std::uint8_t>(type), static_cast<std::uint8_t>(number), 0x00,
                 byte(offset >> 8), byte(offset)});
  packet.insert(packet.end(), payload.begin(), payload.end());
  add_checksum(packet);
}

} // namespace

// ---- Cycle ----

void Cycle::add(std::uint32_t number, std::vector<std::uint8_t> data, bool cut) {
  const std::size_t end = cut ? packets_end(data) : data.size();
  if (end == 0 || (!cut && end > kMostProgram)) {
    throw std::runtime_error("A NABU network program has up to 64 KB, or is a .pak file of its packets");
  }
  data.resize(end);
  programs_[number] = {std::move(data), cut};
}

Cycle Cycle::read(std::span<const std::uint8_t> image, const std::string& name) {
  Cycle cycle;
  const std::string file = lower(name);
  if (image.size() > 2 && image[0] == 'P' && image[1] == 'K') {
    const ZipReader zip(std::as_bytes(image));
    const auto entries = zip.entries();
    for (std::size_t index = 0; index < entries.size(); ++index) {
      const std::string entry = lower(entries[index].name);
      const auto number = number_of(entry);
      if (!number || (!entry.ends_with(".nabu") && !entry.ends_with(".pak"))) {
        continue;
      }
      const auto bytes = zip.read_at(index);
      std::vector<std::uint8_t> data(bytes.size());
      std::ranges::transform(bytes, data.begin(), [](std::byte value) { return std::to_integer<std::uint8_t>(value); });
      cycle.add(*number, std::move(data), entry.ends_with(".pak"));
    }
    if (cycle.programs_.empty()) {
      throw std::runtime_error("This archive has no NABU network programs (000001.nabu and so on)");
    }
    return cycle;
  }
  cycle.add(kFirstProgram, {image.begin(), image.end()}, file.ends_with(".pak") || packets_end(image) == image.size());
  return cycle;
}

void Cycle::read_packet(std::uint32_t program, int number, std::vector<std::uint8_t>& packet) const {
  packet.clear();
  const auto found = programs_.find(program);
  if (found == programs_.end()) {
    return;
  }
  const std::vector<std::uint8_t>& data = found->second.data;
  if (found->second.cut) {
    std::size_t at = 0;
    for (int before = 0; at < data.size(); ++before) {
      const std::size_t length = static_cast<std::size_t>(data[at] | (data[at + 1] << 8));
      if (before == number) {
        const auto from = data.begin() + static_cast<std::ptrdiff_t>(at + kLength);
        packet.assign(from, from + static_cast<std::ptrdiff_t>(length - kChecksum));
        add_checksum(packet); // some files' first packets were changed and their checksums not
        return;
      }
      at += kLength + length;
    }
    return;
  }
  const std::size_t offset = static_cast<std::size_t>(number) * kPayload;
  if (offset >= data.size()) {
    return;
  }
  const std::size_t size = std::min(kPayload, data.size() - offset);
  make_packet(program, number, offset, offset + size == data.size(), std::span(data).subspan(offset, size), packet);
}

// ---- NetworkAdapter ----

namespace {

// The time, which the adapter gives as a program of its own: that of 24 December 1984, from midnight at power-on.
void make_time_packet(std::int64_t now, std::vector<std::uint8_t>& packet) {
  constexpr std::int64_t kDay = std::int64_t{24} * 60 * 60;
  const std::int64_t of_day = now / NetworkAdapter::kClockHz % kDay;
  const std::array<std::uint8_t, 9> time = {0x02,
                                            0x02,
                                            2, // Monday
                                            84,
                                            12,
                                            24,
                                            static_cast<std::uint8_t>(of_day / 3600),
                                            static_cast<std::uint8_t>(of_day / 60 % 60),
                                            static_cast<std::uint8_t>(of_day % 60)};
  make_packet(kTimeProgram, 0, 0, true, time, packet);
}

} // namespace

// Room for the largest packet, each of whose bytes may need another before it, so that none is made while it runs.
NetworkAdapter::NetworkAdapter() {
  packet_.reserve(kPacket);
  outgoing_.reserve(2 * (kPacket + kHeader));
}

void NetworkAdapter::reset() {
  state_ = State::kIdle;
  received_ = 0;
  packet_ready_ = false;
  packet_.clear();
  outgoing_.clear();
  sent_ = 0;
  next_at_ = 0;
}

void NetworkAdapter::put(std::initializer_list<std::uint8_t> values) {
  outgoing_.insert(outgoing_.end(), values.begin(), values.end());
}

void NetworkAdapter::prepare_packet(std::int64_t now) {
  const int number = request_[0];
  const std::uint32_t program = static_cast<std::uint32_t>(request_[1]) |
                                (static_cast<std::uint32_t>(request_[2]) << 8) |
                                (static_cast<std::uint32_t>(request_[3]) << 16);
  if (program == kTimeProgram && number == 0) {
    make_time_packet(now, packet_);
  } else {
    cycle_.read_packet(program, number, packet_);
  }
  packet_ready_ = !packet_.empty();
  put({kConfirmed, packet_ready_ ? kAuthorised : kNotAuthorised});
}

void NetworkAdapter::receive(std::uint8_t value, std::int64_t now) {
  if (sent_ >= static_cast<std::int32_t>(outgoing_.size())) {
    outgoing_.clear();
    sent_ = 0;
    next_at_ = now + kAnswerCycles;
  }
  switch (state_) {
  case State::kIdle:
    received_ = 0;
    switch (value) {
    case kReset:
    case kStartUp:
      put({kEscape, kAcknowledged, kConfirmed});
      break;
    case kSetTiers:
      put({kEscape, kAcknowledged});
      state_ = State::kTwoBytes;
      break;
    case kGetStatus:
      put({kEscape, kAcknowledged});
      state_ = State::kStatus;
      break;
    case kGetPacket:
      put({kEscape, kAcknowledged});
      state_ = State::kRequest;
      break;
    case kSetChannel:
      put({kEscape, kAcknowledged});
      state_ = State::kChannel;
      break;
    default:
      break;
    }
    break;
  case State::kStatus:
    put({kSignal, kEscape, kDone}); // a channel is set, and it is heard
    state_ = State::kIdle;
    break;
  case State::kTwoBytes:
  case State::kChannel:
    ++received_;
    if (received_ == 2) {
      put({kConfirmed});
      state_ = State::kIdle;
    }
    break;
  case State::kRequest:
    request_[static_cast<std::size_t>(received_)] = value;
    ++received_;
    if (received_ == static_cast<int>(request_.size())) {
      prepare_packet(now);
      received_ = 0;
      state_ = State::kAcknowledge;
    }
    break;
  case State::kAcknowledge:
    ++received_;
    if (value != (received_ == 1 ? kEscape : kAcknowledged)) {
      state_ = State::kIdle; // something else: it begins again
      if (value >= kReset) {
        receive(value, now);
      }
    } else if (received_ == 2) {
      if (packet_ready_) {
        for (const std::uint8_t byte : packet_) {
          if (byte == kEscape) {
            put({kEscape});
          }
          put({byte});
        }
        put({kEscape, kDone});
      }
      state_ = State::kIdle;
    }
    break;
  }
}

std::optional<std::uint8_t> NetworkAdapter::send(std::int64_t now) {
  if (sent_ >= static_cast<std::int32_t>(outgoing_.size()) || now < next_at_) {
    return std::nullopt;
  }
  next_at_ = std::max(next_at_ + kCharacterCycles, now);
  const std::uint8_t value = outgoing_[static_cast<std::size_t>(sent_)];
  ++sent_;
  return value;
}

void NetworkAdapter::sync_state(emu::StateArchive& archive) {
  archive.section("network_adapter", 1, [&] {
    archive.sync("state", state_);
    archive.sync_array("request", std::span(request_));
    archive.sync("received", received_);
    archive.sync("packet_ready", packet_ready_);
    archive.sync_vector("packet", packet_);
    archive.sync_vector("outgoing", outgoing_);
    archive.sync("sent", sent_);
    archive.sync("next_at", next_at_);
  });
}

} // namespace vitrine::cores::nabu
