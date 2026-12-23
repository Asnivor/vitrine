<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Teledisk TD0

Reads plain and advanced-compression `.td0` Teledisk images and converts their MFM and FM tracks to the shared
flux format. It is used by the Colour Genie, SAM Coupé and other cores that list `td0`, and by
the shared disk loader. The source is based on Dave Dunfield's notes and Will Kranz's description
and says to read the format rather than port it; its implementation is Vitrine's own.
