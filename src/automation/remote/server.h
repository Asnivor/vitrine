// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::automation {

// The remote-control protocol (plan §12.3). Every message is a frame:
//
//   u32 little-endian length of what follows | u8 kind (0 = JSON, 1 = binary) | payload
//
// A request is a JSON frame {"id": n, "method": "...", "params": {...}, "attachments": k} followed
// by k binary frames; a response is {"id": n, "result": ...} or {"id": n, "error": "..."}, also with
// "attachments": k and k binary frames (screenshots, memory, states). Strict request/response, one
// client at a time. Binds to 127.0.0.1 unless told otherwise.
struct RemoteMessage {
  std::string json;
  std::vector<std::vector<std::uint8_t>> attachments;
};

class RemoteServer {
public:
  // Starts listening; throws std::runtime_error if the address is taken.
  RemoteServer(const std::string& address, std::uint16_t port);
  ~RemoteServer();
  RemoteServer(const RemoteServer&) = delete;
  RemoteServer& operator=(const RemoteServer&) = delete;

  [[nodiscard]] std::uint16_t port() const;

  // The next request, waiting up to `timeout_ms` (0: don't wait). After taking one, the caller must
  // respond() before taking another.
  [[nodiscard]] std::optional<RemoteMessage> next(int timeout_ms);
  void respond(RemoteMessage response);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::automation
