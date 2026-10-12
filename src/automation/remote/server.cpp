// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "automation/remote/server.h"

#include <asio.hpp>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace vitrine::automation {

namespace {

constexpr std::uint8_t kJson = 0;
constexpr std::uint8_t kBinary = 1;
constexpr std::uint32_t kMaxFrame = 256u * 1024 * 1024;

struct Frame {
  std::uint8_t kind = 0;
  std::vector<std::uint8_t> payload;
};

Frame read_frame(asio::ip::tcp::socket& socket) {
  std::uint8_t header[5];
  asio::read(socket, asio::buffer(header));
  const std::uint32_t length = header[0] | (header[1] << 8) | (header[2] << 16) | (static_cast<std::uint32_t>(header[3]) << 24);
  if (length == 0 || length > kMaxFrame) {
    throw std::runtime_error("bad frame length");
  }
  Frame f;
  f.kind = header[4];
  f.payload.resize(length - 1);
  asio::read(socket, asio::buffer(f.payload));
  return f;
}

void write_frame(asio::ip::tcp::socket& socket, std::uint8_t kind, const void* data, std::size_t size) {
  const auto length = static_cast<std::uint32_t>(size + 1);
  const std::uint8_t header[5] = {static_cast<std::uint8_t>(length), static_cast<std::uint8_t>(length >> 8),
                                  static_cast<std::uint8_t>(length >> 16), static_cast<std::uint8_t>(length >> 24), kind};
  std::array<asio::const_buffer, 2> buffers = {asio::buffer(header), asio::buffer(data, size)};
  asio::write(socket, buffers);
}

} // namespace

struct RemoteServer::Impl {
  asio::io_context io;
  asio::ip::tcp::acceptor acceptor{io};
  std::thread thread;
  std::atomic<bool> stopping{false};

  std::mutex mutex;
  std::condition_variable cv;
  std::optional<RemoteMessage> request;   // waiting for the main thread
  std::optional<RemoteMessage> response;  // waiting for the network thread
  bool awaiting_response = false;
  asio::ip::tcp::socket* client = nullptr;

  void serve() {
    while (!stopping) {
      asio::ip::tcp::socket socket(io);
      asio::error_code ec;
      acceptor.accept(socket, ec);
      if (ec) {
        if (stopping) {
          return;
        }
        continue;
      }
      socket.set_option(asio::ip::tcp::no_delay(true));
      {
        std::lock_guard lock(mutex);
        client = &socket;
      }
      try {
        for (;;) {
          RemoteMessage msg;
          const Frame head = read_frame(socket);
          if (head.kind != kJson) {
            throw std::runtime_error("expected a JSON frame");
          }
          msg.json.assign(head.payload.begin(), head.payload.end());
          int attachments = 0;
          try {
            attachments = nlohmann::json::parse(msg.json).value("attachments", 0);
          } catch (const nlohmann::json::exception&) {
            // Malformed JSON: let the main thread report it as an error response.
          }
          for (int i = 0; i < attachments; ++i) {
            Frame bin = read_frame(socket);
            if (bin.kind != kBinary) {
              throw std::runtime_error("expected a binary frame");
            }
            msg.attachments.push_back(std::move(bin.payload));
          }
          RemoteMessage reply;
          {
            std::unique_lock lock(mutex);
            request = std::move(msg);
            awaiting_response = true;
            cv.notify_all();
            cv.wait(lock, [&] { return response.has_value() || stopping; });
            if (stopping) {
              break;
            }
            reply = std::move(*response);
            response.reset();
            awaiting_response = false;
          }
          write_frame(socket, kJson, reply.json.data(), reply.json.size());
          for (const auto& a : reply.attachments) {
            write_frame(socket, kBinary, a.data(), a.size());
          }
        }
      } catch (const std::exception&) {
        // Client went away or sent garbage: drop it and accept the next.
      }
      std::lock_guard lock(mutex);
      client = nullptr;
      request.reset();
      response.reset();
      awaiting_response = false;
    }
  }
};

RemoteServer::RemoteServer(const std::string& address, std::uint16_t port) : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  const asio::ip::tcp::endpoint endpoint(asio::ip::make_address(address), port);
  s.acceptor.open(endpoint.protocol());
  s.acceptor.set_option(asio::ip::tcp::acceptor::reuse_address(true));
  asio::error_code ec;
  s.acceptor.bind(endpoint, ec);
  if (ec) {
    throw std::runtime_error("could not listen on " + address + ":" + std::to_string(port) + ": " + ec.message());
  }
  s.acceptor.listen();
  s.thread = std::thread([&s] { s.serve(); });
}

RemoteServer::~RemoteServer() {
  auto& s = *impl_;
  s.stopping = true;
  {
    std::lock_guard lock(s.mutex);
    asio::error_code ec;
    if (s.client != nullptr) {
      s.client->shutdown(asio::ip::tcp::socket::shutdown_both, ec);
      s.client->close(ec);
    }
    s.acceptor.close(ec);
  }
  s.cv.notify_all();
  if (s.thread.joinable()) {
    s.thread.join();
  }
}

std::uint16_t RemoteServer::port() const { return impl_->acceptor.local_endpoint().port(); }

std::optional<RemoteMessage> RemoteServer::next(int timeout_ms) {
  auto& s = *impl_;
  std::unique_lock lock(s.mutex);
  if (!s.request && timeout_ms > 0) {
    s.cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return s.request.has_value(); });
  }
  if (!s.request) {
    return std::nullopt;
  }
  auto msg = std::move(*s.request);
  s.request.reset();
  return msg;
}

void RemoteServer::respond(RemoteMessage response) {
  auto& s = *impl_;
  std::lock_guard lock(s.mutex);
  if (s.awaiting_response) {
    s.response = std::move(response);
    s.cv.notify_all();
  }
}

} // namespace vitrine::automation
