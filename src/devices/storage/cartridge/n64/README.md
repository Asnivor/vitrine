<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nintendo 64 Game Pak header

The PI configuration word identifies the byte order. XOR each byte offset
with the returned mask to read the image in bus order. Four bytes suffice
for recognition. With the complete 64-byte header the shelf also gets the
country at offset 0x3e. Cartridge loading and CIC identification live in
`src/cores/n64`.
