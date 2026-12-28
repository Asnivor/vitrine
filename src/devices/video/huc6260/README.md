<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6260

PC Engine palette RAM and colour encoder. Hudson's Video Color Encoder Manual
H6-2 to H6-4 describes register access and GRB layout. H6-3 only lists divide by
four and three. The divide by two modes, extra line and monochrome control follow
the behaviour in ares pce/vdp/vce.cpp. The output uses linear RGB levels and an
integer luma approximation. Analogue composite artefacts are outside this model.

The caller schedules scanlines and supplies already composited VDC indices.
The 1128-clock picture width accommodates 282, 376 or 564 dots. Save control,
palette address and palette contents. Tests use [huc6260].
