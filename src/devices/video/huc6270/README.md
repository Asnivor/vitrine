<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6270

PC Engine display controller from Hudson's CMOS Video Display Controller Manual.
The host calls begin_line at horizontal sync and advances in VCE dot clocks.
The palette indices in dots_ include background, sprite and blanking colours.
The host checks needs_vram and accessible when servicing data ports.

H7-4 and H7-12 say that VRAM DMA stops at active display without a completion
interrupt and that the high byte of DVSSR arms SATB. The local ares VDC instead
signals completion on cancellation and queues either byte. Here the manual wins.
The manual's overflow wording says more than 17, ares raises on slot 16, and
this device reports the first rejected 16-pixel fetch (slot 17). Check on hardware.

Raster comparison follows the ares HDW timing. Fetches are grouped at display
start, so mid-line VRAM changes, sprite fetch starvation and blanking slots need
more work. Two dots per DMA word is provisional. External sync fixes line length.
Tests use [huc6270].
