<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Teledisk TD0

Reads plain and advanced-compression `.td0` Teledisk images and converts them to the shared flux
format, MFM tracks and FM ones (a track's own mark, or the whole disk's in the header). It is used by the Colour Genie, SAM Coupé and other cores that list `td0`, and by
the shared disk loader. The source is based on Dave Dunfield's notes and Will Kranz's description
and says to read the format rather than port it; its implementation is Vitrine's own.

A packed image that was once sent as text, so that every line feed in it got a carriage return in front, is put right
before it is unpacked. The Compis disks that go round are like that.
