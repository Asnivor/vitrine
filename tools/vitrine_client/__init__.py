# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Python client for Vitrine's remote-control protocol (plan §12.3).

Start a driven emulator, then connect:

    vitrine-cli serve --core testcore --port 47800

    from vitrine_client import Vitrine
    with Vitrine(port=47800) as v:
        v.frame_advance(60)
        v.set_buttons({"P1 Fire": True})
        v.frame_advance()
        assert v.digest()["video"] == "..."
        png = v.screenshot_png()

Frames only run when asked, so a test is fully deterministic. Every message is
    u32 little-endian length | u8 kind (0 JSON, 1 binary) | payload
and a JSON request or response may be followed by "attachments" binary frames.
"""

from __future__ import annotations

import json
import socket
import struct
import subprocess
import sys
from typing import Any


class VitrineError(RuntimeError):
    """The emulator rejected a request."""


class Vitrine:
    def __init__(self, host: str = "127.0.0.1", port: int = 47800, timeout: float = 30.0):
        self._sock = socket.create_connection((host, port), timeout=timeout)
        self._sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._next_id = 1

    # ---- transport -------------------------------------------------------------------------

    def _send_frame(self, kind: int, payload: bytes) -> None:
        self._sock.sendall(struct.pack("<IB", len(payload) + 1, kind) + payload)

    def _recv_exact(self, n: int) -> bytes:
        chunks = []
        while n:
            chunk = self._sock.recv(n)
            if not chunk:
                raise ConnectionError("emulator closed the connection")
            chunks.append(chunk)
            n -= len(chunk)
        return b"".join(chunks)

    def _recv_frame(self) -> tuple[int, bytes]:
        length, kind = struct.unpack("<IB", self._recv_exact(5))
        return kind, self._recv_exact(length - 1)

    def call(self, method: str, attachments: list[bytes] | None = None, **params: Any) -> tuple[Any, list[bytes]]:
        """Sends one request; returns (result, attachments) or raises VitrineError."""
        attachments = attachments or []
        request = {"id": self._next_id, "method": method, "params": params, "attachments": len(attachments)}
        self._next_id += 1
        self._send_frame(0, json.dumps(request).encode())
        for blob in attachments:
            self._send_frame(1, blob)
        kind, payload = self._recv_frame()
        if kind != 0:
            raise ConnectionError("expected a JSON response")
        response = json.loads(payload)
        blobs = [self._recv_frame()[1] for _ in range(response.get("attachments", 0))]
        if "error" in response:
            raise VitrineError(response["error"])
        return response.get("result"), blobs

    def close(self) -> None:
        self._sock.close()

    def __enter__(self) -> "Vitrine":
        return self

    def __exit__(self, *exc: object) -> None:
        self.close()

    # ---- conveniences ----------------------------------------------------------------------

    def info(self) -> dict:
        return self.call("emu.info")[0]

    def frame_advance(self, n: int = 1) -> dict:
        return self.call("emu.frame_advance", n=n)[0]

    def run_to_frame(self, frame: int) -> dict:
        return self.call("emu.run_to_frame", frame=frame)[0]

    def digest(self) -> dict:
        return self.call("emu.digest")[0]

    def registers(self) -> dict:
        return self.call("emu.registers")[0]

    def set_buttons(self, buttons: dict[str, bool], axes: dict[str, int] | None = None) -> None:
        """Forces controls for the next frame only (BizHawk's joypad.set)."""
        self.call("joypad.set", buttons=buttons, axes=axes or {})

    def controls(self) -> dict:
        return self.call("joypad.definition")[0]

    def read_memory(self, address: int, length: int, domain: str = "") -> bytes:
        return self.call("memory.read", domain=domain, address=address, length=length)[1][0]

    def write_memory(self, address: int, data: bytes, domain: str = "") -> None:
        self.call("memory.write", [data], domain=domain, address=address)

    def screenshot_png(self) -> bytes:
        return self.call("video.png")[1][0]

    def save_state(self) -> bytes:
        return self.call("state.save")[1][0]

    def load_state(self, state: bytes) -> None:
        self.call("state.load", [state])

    def insert_media(self, slot: int, path: str) -> None:
        self.call("media.insert", slot=slot, path=path)

    def verify_determinism(self, frames: int = 600, seed: int = 1) -> dict:
        return self.call("emu.verify_determinism", frames=frames, seed=seed)[0]

    # ---- the debugger (debug.*): it stops mid-frame; each step answers where it stopped ----
    def add_breakpoint(self, address: int, kind: str = "execute", domain: str = "") -> None:
        self.call("debug.add_breakpoint", address=address, kind=kind, domain=domain)

    def clear_breakpoints(self) -> None:
        self.call("debug.clear_breakpoints")

    def step(self, how: str = "into", max_frames: int = 600) -> dict:
        return self.call("debug.step", how=how, max_frames=max_frames)[0]

    def run_to(self, address: int, max_frames: int = 600) -> dict:
        return self.call("debug.run_to", address=address, max_frames=max_frames)[0]

    def resume(self, max_frames: int = 0) -> dict:
        return self.call("debug.resume", max_frames=max_frames)[0]

    def disassemble(self, address: int, count: int = 16) -> list:
        return self.call("debug.disassemble", address=address, count=count)[0]

    def exit(self, code: int = 0) -> None:
        try:
            self.call("client.exit", code=code)
        except ConnectionError:
            pass


def launch(cli: str, core: str, *extra: str) -> tuple[subprocess.Popen, int]:
    """Starts `vitrine-cli serve` on a free port; returns (process, port)."""
    proc = subprocess.Popen([cli, "serve", "--core", core, "--port", "0", *extra],
                            stdout=subprocess.PIPE, text=True)
    line = proc.stdout.readline().strip()  # "listening 127.0.0.1:<port>"
    if not line.startswith("listening "):
        proc.kill()
        raise RuntimeError(f"vitrine-cli did not start: {line!r}")
    return proc, int(line.rsplit(":", 1)[1])


def smoke(cli: str) -> int:
    """End-to-end check: python -m vitrine_client <path to vitrine-cli>."""
    proc, port = launch(cli, "testcore")
    with Vitrine(port=port) as v:
        print("controls", v.controls())
        v.frame_advance(100)
        state = v.save_state()
        v.set_buttons({"P1 Fire": True})
        first = v.frame_advance(50)
        v.load_state(state)
        assert v.info()["frame"] == 100
        v.set_buttons({"P1 Fire": True})
        again = v.frame_advance(50)
        assert again["digest"] == first["digest"], "same input from the same state must give the same frame"
        v.write_memory(0x20, bytes([1, 2, 3]), "RAM")
        assert v.read_memory(0x20, 3, "RAM") == bytes([1, 2, 3])
        png = v.screenshot_png()
        assert png[:8] == bytes([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]), "PNG signature"
        report = v.verify_determinism(200)
        assert report["passed"], report
        try:
            v.call("no.such.method")
            raise AssertionError("an unknown method must be an error")
        except VitrineError as e:
            print("error reported:", e)
        print("frame", v.info()["frame"], "png bytes", len(png), "determinism", report["passed"])
        v.exit(0)
    code = proc.wait(timeout=10)
    print("exit code", code)
    return code
