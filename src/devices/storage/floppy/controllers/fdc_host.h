// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::devices {

// A floppy controller's output lines, for a machine that wires them (the +3 wires neither).
class FdcHost {
public:
  virtual ~FdcHost() = default;
  virtual void on_fdc_interrupt(bool) {}
  virtual void on_fdc_data_request(bool) {}
};

} // namespace vitrine::devices
