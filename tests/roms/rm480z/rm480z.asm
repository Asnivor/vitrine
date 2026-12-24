; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the LINK 480Z. Both models' ROMs are cut from the one file: the Mk 2's two chips are its bytes
; from $C000 and from $8000, the Mk 1's ROS those from $E000 and its three BASIC chips those from $C000, $8000 and $A000. So
; the program, which both show at $E800, is there once. Every 2K has its number in its last byte, and the pages of the
; memory are checked by them.
; It tests every bank of the RAM and the graphics board's memory; steps eight instructions to the front panel's interrupt;
; counts loops between two of the frame's interrupts; reads the timer; shows every character; sounds the loudspeaker and
; the converter; draws colours with the graphics board; and shows the keyboard.
; A key held at the start asks for another picture: 1 for 640 dots in white, 2 for 16 colours, 3 for their second page, 4 for
; 40 columns, 5 for the second set of characters.
        cpu z80
BANK    equ $18                 ; written: the 16K for the quarter in B
PAGE    equ $19                 ; written: 0 to 2 the ROMs, 3 all RAM, 4 the single step, $40 the keyboard
OUTPUT  equ $1A                 ; written: 7 no tape, $20 the loudspeaker, $40 the second set, $80 80 columns
KEYBOARD equ $1B                ; written: the converter
CTC     equ $20
G_Y     equ $38
G_X     equ $39
G_MODE  equ $3A
G_DATA  equ $3B
RUN     equ $00
STEP    equ $04
SCAN    equ $40

STACK   equ $7000               ; RAM in every page
VARS    equ $7000
WIDTH   equ VARS
ROW     equ VARS+1
COLUMN  equ VARS+2
CONTROL equ VARS+3              ; the output port as it is now
MODE    equ VARS+4              ; the number of the key that was held
F_RAM   equ VARS+5
BANKS   equ VARS+6
STEPS   equ VARS+7
FRAMES  equ VARS+8
SEEN    equ VARS+16             ; the keys
VECTORS equ $7100

; ---- the characters: a set, with the first 128 on a light ground after them, and one the other way round ----
        org $6000
        include "../common/font16.asm"
inverse:
        db $FF,$81,$BD,$BD,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 128
        db $FF,$81,$BD,$BD,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 129
        db $FF,$81,$BD,$BD,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 130
        db $FF,$81,$BD,$BD,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 131
        db $FF,$81,$BD,$BD,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 132
        db $FF,$81,$BD,$BD,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 133
        db $FF,$81,$BD,$BD,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 134
        db $FF,$81,$BD,$BD,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 135
        db $FF,$81,$BD,$BD,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 136
        db $FF,$81,$BD,$BD,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 137
        db $FF,$81,$BD,$BD,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 138
        db $FF,$81,$BD,$BD,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 139
        db $FF,$81,$BD,$BD,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 140
        db $FF,$81,$BD,$BD,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 141
        db $FF,$81,$BD,$BD,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 142
        db $FF,$81,$BD,$BD,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 143
        db $FF,$81,$BD,$B5,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 144
        db $FF,$81,$BD,$B5,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 145
        db $FF,$81,$BD,$B5,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 146
        db $FF,$81,$BD,$B5,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 147
        db $FF,$81,$BD,$B5,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 148
        db $FF,$81,$BD,$B5,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 149
        db $FF,$81,$BD,$B5,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 150
        db $FF,$81,$BD,$B5,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 151
        db $FF,$81,$BD,$B5,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 152
        db $FF,$81,$BD,$B5,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 153
        db $FF,$81,$BD,$B5,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 154
        db $FF,$81,$BD,$B5,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 155
        db $FF,$81,$BD,$B5,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 156
        db $FF,$81,$BD,$B5,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 157
        db $FF,$81,$BD,$B5,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 158
        db $FF,$81,$BD,$B5,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 159
        db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 160
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 161
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 162
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 163
        db $FF,$EF,$C3,$AF,$C7,$EB,$87,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 164
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 165
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 166
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 167
        db $FF,$F7,$EF,$DF,$DF,$DF,$EF,$F7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 168
        db $FF,$DF,$EF,$F7,$F7,$F7,$EF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 169
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 170
        db $FF,$FF,$EF,$EF,$83,$EF,$EF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 171
        db $FF,$FF,$FF,$FF,$FF,$CF,$EF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 172
        db $FF,$FF,$FF,$FF,$83,$FF,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 173
        db $FF,$FF,$FF,$FF,$FF,$FF,$CF,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 174
        db $FF,$FB,$FB,$F7,$EF,$DF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 175
        db $FF,$C7,$BB,$B3,$AB,$9B,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 176
        db $FF,$EF,$CF,$EF,$EF,$EF,$EF,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 177
        db $FF,$C7,$BB,$FB,$E7,$DF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 178
        db $FF,$87,$FB,$FB,$C7,$FB,$FB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 179
        db $FF,$F7,$E7,$D7,$B7,$83,$F7,$F7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 180
        db $FF,$83,$BF,$87,$FB,$FB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 181
        db $FF,$E7,$DF,$BF,$87,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 182
        db $FF,$83,$FB,$F7,$EF,$DF,$DF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 183
        db $FF,$C7,$BB,$BB,$C7,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 184
        db $FF,$C7,$BB,$BB,$C3,$FB,$F7,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 185
        db $FF,$FF,$CF,$CF,$FF,$CF,$CF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 186
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 187
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 188
        db $FF,$FF,$FF,$83,$FF,$83,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 189
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 190
        db $FF,$C7,$BB,$FB,$E7,$EF,$FF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 191
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 192
        db $FF,$C7,$BB,$BB,$83,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 193
        db $FF,$87,$BB,$BB,$87,$BB,$BB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 194
        db $FF,$C7,$BB,$BF,$BF,$BF,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 195
        db $FF,$87,$BB,$BB,$BB,$BB,$BB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 196
        db $FF,$83,$BF,$BF,$87,$BF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 197
        db $FF,$83,$BF,$BF,$87,$BF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 198
        db $FF,$C7,$BB,$BF,$A3,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 199
        db $FF,$BB,$BB,$BB,$83,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 200
        db $FF,$C7,$EF,$EF,$EF,$EF,$EF,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 201
        db $FF,$E3,$F7,$F7,$F7,$F7,$B7,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 202
        db $FF,$BB,$B7,$AF,$9F,$AF,$B7,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 203
        db $FF,$BF,$BF,$BF,$BF,$BF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 204
        db $FF,$BB,$93,$AB,$AB,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 205
        db $FF,$BB,$9B,$AB,$B3,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 206
        db $FF,$C7,$BB,$BB,$BB,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 207
        db $FF,$87,$BB,$BB,$87,$BF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 208
        db $FF,$C7,$BB,$BB,$BB,$AB,$B7,$CB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 209
        db $FF,$87,$BB,$BB,$87,$AF,$B7,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 210
        db $FF,$C3,$BF,$BF,$C7,$FB,$FB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 211
        db $FF,$83,$EF,$EF,$EF,$EF,$EF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 212
        db $FF,$BB,$BB,$BB,$BB,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 213
        db $FF,$BB,$BB,$BB,$BB,$BB,$D7,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 214
        db $FF,$BB,$BB,$BB,$AB,$AB,$93,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 215
        db $FF,$BB,$BB,$D7,$EF,$D7,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 216
        db $FF,$BB,$BB,$D7,$EF,$EF,$EF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 217
        db $FF,$83,$FB,$F7,$EF,$DF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 218
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 219
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 220
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 221
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 222
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 223
        db $FF,$81,$B5,$9D,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 224
        db $FF,$81,$B5,$9D,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 225
        db $FF,$81,$B5,$9D,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 226
        db $FF,$81,$B5,$9D,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 227
        db $FF,$81,$B5,$9D,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 228
        db $FF,$81,$B5,$9D,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 229
        db $FF,$81,$B5,$9D,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 230
        db $FF,$81,$B5,$9D,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 231
        db $FF,$81,$B5,$9D,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 232
        db $FF,$81,$B5,$9D,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 233
        db $FF,$81,$B5,$9D,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 234
        db $FF,$81,$B5,$9D,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 235
        db $FF,$81,$B5,$9D,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 236
        db $FF,$81,$B5,$9D,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 237
        db $FF,$81,$B5,$9D,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 238
        db $FF,$81,$B5,$9D,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 239
        db $FF,$81,$B5,$95,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 240
        db $FF,$81,$B5,$95,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 241
        db $FF,$81,$B5,$95,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 242
        db $FF,$81,$B5,$95,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 243
        db $FF,$81,$B5,$95,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 244
        db $FF,$81,$B5,$95,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 245
        db $FF,$81,$B5,$95,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 246
        db $FF,$81,$B5,$95,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 247
        db $FF,$81,$B5,$95,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 248
        db $FF,$81,$B5,$95,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 249
        db $FF,$81,$B5,$95,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 250
        db $FF,$81,$B5,$95,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 251
        db $FF,$81,$B5,$95,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 252
        db $FF,$81,$B5,$95,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 253
        db $FF,$81,$B5,$95,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 254
        db $FF,$81,$B5,$95,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 255
; the second set
        db $FF,$81,$BD,$BD,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 128
        db $FF,$81,$BD,$BD,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 129
        db $FF,$81,$BD,$BD,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 130
        db $FF,$81,$BD,$BD,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 131
        db $FF,$81,$BD,$BD,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 132
        db $FF,$81,$BD,$BD,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 133
        db $FF,$81,$BD,$BD,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 134
        db $FF,$81,$BD,$BD,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 135
        db $FF,$81,$BD,$BD,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 136
        db $FF,$81,$BD,$BD,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 137
        db $FF,$81,$BD,$BD,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 138
        db $FF,$81,$BD,$BD,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 139
        db $FF,$81,$BD,$BD,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 140
        db $FF,$81,$BD,$BD,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 141
        db $FF,$81,$BD,$BD,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 142
        db $FF,$81,$BD,$BD,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 143
        db $FF,$81,$BD,$B5,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 144
        db $FF,$81,$BD,$B5,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 145
        db $FF,$81,$BD,$B5,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 146
        db $FF,$81,$BD,$B5,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 147
        db $FF,$81,$BD,$B5,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 148
        db $FF,$81,$BD,$B5,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 149
        db $FF,$81,$BD,$B5,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 150
        db $FF,$81,$BD,$B5,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 151
        db $FF,$81,$BD,$B5,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 152
        db $FF,$81,$BD,$B5,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 153
        db $FF,$81,$BD,$B5,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 154
        db $FF,$81,$BD,$B5,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 155
        db $FF,$81,$BD,$B5,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 156
        db $FF,$81,$BD,$B5,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 157
        db $FF,$81,$BD,$B5,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 158
        db $FF,$81,$BD,$B5,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 159
        db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 160
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 161
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 162
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 163
        db $FF,$EF,$C3,$AF,$C7,$EB,$87,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 164
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 165
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 166
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 167
        db $FF,$F7,$EF,$DF,$DF,$DF,$EF,$F7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 168
        db $FF,$DF,$EF,$F7,$F7,$F7,$EF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 169
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 170
        db $FF,$FF,$EF,$EF,$83,$EF,$EF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 171
        db $FF,$FF,$FF,$FF,$FF,$CF,$EF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 172
        db $FF,$FF,$FF,$FF,$83,$FF,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 173
        db $FF,$FF,$FF,$FF,$FF,$FF,$CF,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 174
        db $FF,$FB,$FB,$F7,$EF,$DF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 175
        db $FF,$C7,$BB,$B3,$AB,$9B,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 176
        db $FF,$EF,$CF,$EF,$EF,$EF,$EF,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 177
        db $FF,$C7,$BB,$FB,$E7,$DF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 178
        db $FF,$87,$FB,$FB,$C7,$FB,$FB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 179
        db $FF,$F7,$E7,$D7,$B7,$83,$F7,$F7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 180
        db $FF,$83,$BF,$87,$FB,$FB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 181
        db $FF,$E7,$DF,$BF,$87,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 182
        db $FF,$83,$FB,$F7,$EF,$DF,$DF,$DF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 183
        db $FF,$C7,$BB,$BB,$C7,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 184
        db $FF,$C7,$BB,$BB,$C3,$FB,$F7,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 185
        db $FF,$FF,$CF,$CF,$FF,$CF,$CF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 186
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 187
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 188
        db $FF,$FF,$FF,$83,$FF,$83,$FF,$FF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 189
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 190
        db $FF,$C7,$BB,$FB,$E7,$EF,$FF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 191
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 192
        db $FF,$C7,$BB,$BB,$83,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 193
        db $FF,$87,$BB,$BB,$87,$BB,$BB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 194
        db $FF,$C7,$BB,$BF,$BF,$BF,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 195
        db $FF,$87,$BB,$BB,$BB,$BB,$BB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 196
        db $FF,$83,$BF,$BF,$87,$BF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 197
        db $FF,$83,$BF,$BF,$87,$BF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 198
        db $FF,$C7,$BB,$BF,$A3,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 199
        db $FF,$BB,$BB,$BB,$83,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 200
        db $FF,$C7,$EF,$EF,$EF,$EF,$EF,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 201
        db $FF,$E3,$F7,$F7,$F7,$F7,$B7,$CF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 202
        db $FF,$BB,$B7,$AF,$9F,$AF,$B7,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 203
        db $FF,$BF,$BF,$BF,$BF,$BF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 204
        db $FF,$BB,$93,$AB,$AB,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 205
        db $FF,$BB,$9B,$AB,$B3,$BB,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 206
        db $FF,$C7,$BB,$BB,$BB,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 207
        db $FF,$87,$BB,$BB,$87,$BF,$BF,$BF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 208
        db $FF,$C7,$BB,$BB,$BB,$AB,$B7,$CB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 209
        db $FF,$87,$BB,$BB,$87,$AF,$B7,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 210
        db $FF,$C3,$BF,$BF,$C7,$FB,$FB,$87,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 211
        db $FF,$83,$EF,$EF,$EF,$EF,$EF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 212
        db $FF,$BB,$BB,$BB,$BB,$BB,$BB,$C7,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 213
        db $FF,$BB,$BB,$BB,$BB,$BB,$D7,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 214
        db $FF,$BB,$BB,$BB,$AB,$AB,$93,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 215
        db $FF,$BB,$BB,$D7,$EF,$D7,$BB,$BB,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 216
        db $FF,$BB,$BB,$D7,$EF,$EF,$EF,$EF,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 217
        db $FF,$83,$FB,$F7,$EF,$DF,$BF,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 218
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 219
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 220
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 221
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 222
        db $FF,$83,$BB,$BB,$BB,$BB,$BB,$83,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 223
        db $FF,$81,$B5,$9D,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 224
        db $FF,$81,$B5,$9D,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 225
        db $FF,$81,$B5,$9D,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 226
        db $FF,$81,$B5,$9D,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 227
        db $FF,$81,$B5,$9D,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 228
        db $FF,$81,$B5,$9D,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 229
        db $FF,$81,$B5,$9D,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 230
        db $FF,$81,$B5,$9D,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 231
        db $FF,$81,$B5,$9D,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 232
        db $FF,$81,$B5,$9D,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 233
        db $FF,$81,$B5,$9D,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 234
        db $FF,$81,$B5,$9D,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 235
        db $FF,$81,$B5,$9D,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 236
        db $FF,$81,$B5,$9D,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 237
        db $FF,$81,$B5,$9D,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 238
        db $FF,$81,$B5,$9D,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 239
        db $FF,$81,$B5,$95,$BD,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 240
        db $FF,$81,$B5,$95,$BD,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 241
        db $FF,$81,$B5,$95,$BD,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 242
        db $FF,$81,$B5,$95,$BD,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 243
        db $FF,$81,$B5,$95,$B5,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 244
        db $FF,$81,$B5,$95,$B5,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 245
        db $FF,$81,$B5,$95,$B5,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 246
        db $FF,$81,$B5,$95,$B5,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 247
        db $FF,$81,$B5,$95,$9D,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 248
        db $FF,$81,$B5,$95,$9D,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 249
        db $FF,$81,$B5,$95,$9D,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 250
        db $FF,$81,$B5,$95,$9D,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 251
        db $FF,$81,$B5,$95,$95,$BD,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 252
        db $FF,$81,$B5,$95,$95,$B5,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 253
        db $FF,$81,$B5,$95,$95,$9D,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 254
        db $FF,$81,$B5,$95,$95,$95,$BD,$81,$FF,$FF,$FF,$00,$FF,$FF,$FF,$FF ; 255
        db $00,$7E,$42,$42,$42,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 128
        db $00,$7E,$42,$42,$42,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 129
        db $00,$7E,$42,$42,$42,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 130
        db $00,$7E,$42,$42,$42,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 131
        db $00,$7E,$42,$42,$4A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 132
        db $00,$7E,$42,$42,$4A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 133
        db $00,$7E,$42,$42,$4A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 134
        db $00,$7E,$42,$42,$4A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 135
        db $00,$7E,$42,$42,$62,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 136
        db $00,$7E,$42,$42,$62,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 137
        db $00,$7E,$42,$42,$62,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 138
        db $00,$7E,$42,$42,$62,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 139
        db $00,$7E,$42,$42,$6A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 140
        db $00,$7E,$42,$42,$6A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 141
        db $00,$7E,$42,$42,$6A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 142
        db $00,$7E,$42,$42,$6A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 143
        db $00,$7E,$42,$4A,$42,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 144
        db $00,$7E,$42,$4A,$42,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 145
        db $00,$7E,$42,$4A,$42,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 146
        db $00,$7E,$42,$4A,$42,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 147
        db $00,$7E,$42,$4A,$4A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 148
        db $00,$7E,$42,$4A,$4A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 149
        db $00,$7E,$42,$4A,$4A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 150
        db $00,$7E,$42,$4A,$4A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 151
        db $00,$7E,$42,$4A,$62,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 152
        db $00,$7E,$42,$4A,$62,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 153
        db $00,$7E,$42,$4A,$62,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 154
        db $00,$7E,$42,$4A,$62,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 155
        db $00,$7E,$42,$4A,$6A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 156
        db $00,$7E,$42,$4A,$6A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 157
        db $00,$7E,$42,$4A,$6A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 158
        db $00,$7E,$42,$4A,$6A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 159
        db $00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$FF,$00,$00,$00,$00 ; 160
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 161
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 162
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 163
        db $00,$10,$3C,$50,$38,$14,$78,$10,$00,$00,$00,$FF,$00,$00,$00,$00 ; 164
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 165
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 166
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 167
        db $00,$08,$10,$20,$20,$20,$10,$08,$00,$00,$00,$FF,$00,$00,$00,$00 ; 168
        db $00,$20,$10,$08,$08,$08,$10,$20,$00,$00,$00,$FF,$00,$00,$00,$00 ; 169
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 170
        db $00,$00,$10,$10,$7C,$10,$10,$00,$00,$00,$00,$FF,$00,$00,$00,$00 ; 171
        db $00,$00,$00,$00,$00,$30,$10,$20,$00,$00,$00,$FF,$00,$00,$00,$00 ; 172
        db $00,$00,$00,$00,$7C,$00,$00,$00,$00,$00,$00,$FF,$00,$00,$00,$00 ; 173
        db $00,$00,$00,$00,$00,$00,$30,$30,$00,$00,$00,$FF,$00,$00,$00,$00 ; 174
        db $00,$04,$04,$08,$10,$20,$40,$40,$00,$00,$00,$FF,$00,$00,$00,$00 ; 175
        db $00,$38,$44,$4C,$54,$64,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 176
        db $00,$10,$30,$10,$10,$10,$10,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 177
        db $00,$38,$44,$04,$18,$20,$40,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 178
        db $00,$78,$04,$04,$38,$04,$04,$78,$00,$00,$00,$FF,$00,$00,$00,$00 ; 179
        db $00,$08,$18,$28,$48,$7C,$08,$08,$00,$00,$00,$FF,$00,$00,$00,$00 ; 180
        db $00,$7C,$40,$78,$04,$04,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 181
        db $00,$18,$20,$40,$78,$44,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 182
        db $00,$7C,$04,$08,$10,$20,$20,$20,$00,$00,$00,$FF,$00,$00,$00,$00 ; 183
        db $00,$38,$44,$44,$38,$44,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 184
        db $00,$38,$44,$44,$3C,$04,$08,$30,$00,$00,$00,$FF,$00,$00,$00,$00 ; 185
        db $00,$00,$30,$30,$00,$30,$30,$00,$00,$00,$00,$FF,$00,$00,$00,$00 ; 186
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 187
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 188
        db $00,$00,$00,$7C,$00,$7C,$00,$00,$00,$00,$00,$FF,$00,$00,$00,$00 ; 189
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 190
        db $00,$38,$44,$04,$18,$10,$00,$10,$00,$00,$00,$FF,$00,$00,$00,$00 ; 191
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 192
        db $00,$38,$44,$44,$7C,$44,$44,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 193
        db $00,$78,$44,$44,$78,$44,$44,$78,$00,$00,$00,$FF,$00,$00,$00,$00 ; 194
        db $00,$38,$44,$40,$40,$40,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 195
        db $00,$78,$44,$44,$44,$44,$44,$78,$00,$00,$00,$FF,$00,$00,$00,$00 ; 196
        db $00,$7C,$40,$40,$78,$40,$40,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 197
        db $00,$7C,$40,$40,$78,$40,$40,$40,$00,$00,$00,$FF,$00,$00,$00,$00 ; 198
        db $00,$38,$44,$40,$5C,$44,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 199
        db $00,$44,$44,$44,$7C,$44,$44,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 200
        db $00,$38,$10,$10,$10,$10,$10,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 201
        db $00,$1C,$08,$08,$08,$08,$48,$30,$00,$00,$00,$FF,$00,$00,$00,$00 ; 202
        db $00,$44,$48,$50,$60,$50,$48,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 203
        db $00,$40,$40,$40,$40,$40,$40,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 204
        db $00,$44,$6C,$54,$54,$44,$44,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 205
        db $00,$44,$64,$54,$4C,$44,$44,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 206
        db $00,$38,$44,$44,$44,$44,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 207
        db $00,$78,$44,$44,$78,$40,$40,$40,$00,$00,$00,$FF,$00,$00,$00,$00 ; 208
        db $00,$38,$44,$44,$44,$54,$48,$34,$00,$00,$00,$FF,$00,$00,$00,$00 ; 209
        db $00,$78,$44,$44,$78,$50,$48,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 210
        db $00,$3C,$40,$40,$38,$04,$04,$78,$00,$00,$00,$FF,$00,$00,$00,$00 ; 211
        db $00,$7C,$10,$10,$10,$10,$10,$10,$00,$00,$00,$FF,$00,$00,$00,$00 ; 212
        db $00,$44,$44,$44,$44,$44,$44,$38,$00,$00,$00,$FF,$00,$00,$00,$00 ; 213
        db $00,$44,$44,$44,$44,$44,$28,$10,$00,$00,$00,$FF,$00,$00,$00,$00 ; 214
        db $00,$44,$44,$44,$54,$54,$6C,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 215
        db $00,$44,$44,$28,$10,$28,$44,$44,$00,$00,$00,$FF,$00,$00,$00,$00 ; 216
        db $00,$44,$44,$28,$10,$10,$10,$10,$00,$00,$00,$FF,$00,$00,$00,$00 ; 217
        db $00,$7C,$04,$08,$10,$20,$40,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 218
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 219
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 220
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 221
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 222
        db $00,$7C,$44,$44,$44,$44,$44,$7C,$00,$00,$00,$FF,$00,$00,$00,$00 ; 223
        db $00,$7E,$4A,$62,$42,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 224
        db $00,$7E,$4A,$62,$42,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 225
        db $00,$7E,$4A,$62,$42,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 226
        db $00,$7E,$4A,$62,$42,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 227
        db $00,$7E,$4A,$62,$4A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 228
        db $00,$7E,$4A,$62,$4A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 229
        db $00,$7E,$4A,$62,$4A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 230
        db $00,$7E,$4A,$62,$4A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 231
        db $00,$7E,$4A,$62,$62,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 232
        db $00,$7E,$4A,$62,$62,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 233
        db $00,$7E,$4A,$62,$62,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 234
        db $00,$7E,$4A,$62,$62,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 235
        db $00,$7E,$4A,$62,$6A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 236
        db $00,$7E,$4A,$62,$6A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 237
        db $00,$7E,$4A,$62,$6A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 238
        db $00,$7E,$4A,$62,$6A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 239
        db $00,$7E,$4A,$6A,$42,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 240
        db $00,$7E,$4A,$6A,$42,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 241
        db $00,$7E,$4A,$6A,$42,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 242
        db $00,$7E,$4A,$6A,$42,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 243
        db $00,$7E,$4A,$6A,$4A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 244
        db $00,$7E,$4A,$6A,$4A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 245
        db $00,$7E,$4A,$6A,$4A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 246
        db $00,$7E,$4A,$6A,$4A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 247
        db $00,$7E,$4A,$6A,$62,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 248
        db $00,$7E,$4A,$6A,$62,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 249
        db $00,$7E,$4A,$6A,$62,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 250
        db $00,$7E,$4A,$6A,$62,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 251
        db $00,$7E,$4A,$6A,$6A,$42,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 252
        db $00,$7E,$4A,$6A,$6A,$4A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 253
        db $00,$7E,$4A,$6A,$6A,$62,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 254
        db $00,$7E,$4A,$6A,$6A,$6A,$42,$7E,$00,$00,$00,$FF,$00,$00,$00,$00 ; 255

        org $87FF
        db $50
        org $8FFF
        db $51
        org $97FF
        db $52
        org $9FFF
        db $53
        org $A7FF
        db $54
        org $AFFF
        db $55
        org $B7FF
        db $56
        org $BFFF
        db $57

; ---- the processor starts here, in the Mk 2 and in the Mk 1 ----
        org $C000
        ld a,RUN+1              ; before the eighth instruction, should the single step be on
        out (PAGE),a
        jp $E800
        org $C7FF
        db $58
        org $CFFF
        db $59
        org $D7FF
        db $5A
        org $DFFF
        db $5B
        org $E000
        ld a,RUN+1
        out (PAGE),a
        jp $E800
        org $E7FF
        db $5C

        org $E800
; ---- the RAM: every bank in its turn in the second quarter. There is no stack yet: I has how many banks there are, B
; the bank, and C of the other registers any fault ----
        ld bc,$0118             ; has it a fifth bank?
        ld a,4
        out (c),a
        ld e,4
        ld hl,$4000
        ld (hl),$5A
        ld a,(hl)
        ld (hl),$A5
        cp $5A
        jr nz,.small
        ld a,(hl)
        cp $A5
        jr nz,.small
        ld e,16
.small: ld a,e
        ld i,a
        exx
        ld c,0
        exx
        ld b,0
.bank:  ld a,b
        ld bc,$0118
        out (c),a
        ld b,a
        ld hl,$4000
        ld de,$4000
        exx
        ld hl,$4000
        ld de,$4000
        exx
        ld ix,.tested
        jp ramtest
.tested:                        ; the other registers are in now
        or c
        ld c,a
        exx
        ld a,b
        ld ($4000),a            ; its number, for afterwards
        inc b
        ld a,i
        cp b
        jr nz,.bank
.number:
        dec b
        ld a,b
        ld bc,$0118
        out (c),a
        ld b,a
        ld a,($4000)
        cp b
        jr z,.own
        exx
        ld c,1
        exx
.own:   ld a,b
        or a
        jr nz,.number
        ld a,1                  ; the second quarter has the second bank again
        ld bc,$0118
        out (c),a
        ld sp,STACK
        exx
        ld a,c
        ld (F_RAM),a
        ld a,i
        ld (BANKS),a

; ---- no key has been seen yet; the keyboard starts to look ----
        ld a,0
        ld (MODE),a
        ld (FRAMES),a
        ld hl,SEEN
        ld b,8
.unseen:
        ld (hl),a
        inc hl
        djnz .unseen
        ld a,RUN+SCAN+1
        out (PAGE),a

; ---- the CTC's last channel counts the picture's ends; an interrupt for each ----
        ld a,hi(VECTORS)
        ld i,a
        im 2
        ld hl,interrupt
        ld (VECTORS+6),hl
        ld a,lo(VECTORS)
        out (CTC),a
        ld a,$D7
        out (CTC+3),a
        ld a,1
        out (CTC+3),a
        ei
        ld b,4                  ; frames for the keyboard
.keys:  push bc
        ld a,(FRAMES)
        ld b,a
.key:   call key
        jr c,.none
        cp 64
        jr nc,.none
        ld hl,choices
        ld c,0
.choice:
        inc c
        cp (hl)
        jr z,.chosen
        inc hl
        bit 3,c
        jr z,.choice
        jr .none
.chosen:
        ld a,c
        ld (MODE),a
.none:  ld a,(FRAMES)
        cp b
        jr z,.key
        pop bc
        djnz .keys

        ld hl,80*256+$87        ; the width, and the output port
        ld a,(MODE)
        cp 4
        jr nz,.wide
        ld hl,40*256+$07
.wide:  cp 5
        jr nz,.first_set
        set 6,l
.first_set:
        ld a,h
        ld (WIDTH),a
        ld a,l
        ld (CONTROL),a
        out (OUTPUT),a

        ld c,0                  ; an empty picture
.row:   ld b,0
        ld a,' '
.blank: out (c),a
        inc b
        ld d,a
        ld a,b
        cp 80
        ld a,d
        jr nz,.blank
        inc c
        ld a,c
        cp 24
        jr nz,.row
        ld a,0
        ld (ROW),a
        ld (COLUMN),a

        ld hl,t_title
        call print
        ld hl,t_64
        ld a,(BANKS)
        cp 4
        jr z,.size
        ld hl,t_256
.size:  call print
        ld a,(F_RAM)
        call verdict

; ---- the ROMs, by the numbers at their ends. The first says which model it is ----
        ld hl,t_mark1
        ld de,mark1
        di
        ld a,RUN+SCAN
        out (PAGE),a
        ld a,($07FF)
        cp $5C
        jr z,.model
        ld hl,t_mark2
        ld de,mark2
.model: push de
        call print
        pop de
        ld c,0
.rom:   ld a,(de)               ; the page, the address's high byte, the number
        cp $FF
        jr z,.roms_done
        or RUN+SCAN
        out (PAGE),a
        inc de
        ld a,(de)
        ld h,a
        ld l,$FF
        inc de
        ld a,(de)
        inc de
        cp (hl)
        jr z,.rom
        ld c,1
        jr .rom
.roms_done:
        ld a,RUN+SCAN+1
        out (PAGE),a
        ld a,c
        call verdict

; ---- the RAM behind the program: a piece of it is copied to RAM and shuts the ROM out ----
        ld hl,behind
        ld de,$8000
        ld bc,behind_end-behind
        ldir
        call $8000
        ld a,c
        ld hl,t_behind
        push af
        call print
        pop af
        call verdict

; ---- the front panel's single step: an interrupt at $0066 after eight instructions ----
        ld hl,stepped
        ld ($0067),hl
        ld a,$C3
        ld ($0066),a
        ld c,0
        ld a,STEP+SCAN+1
        out (PAGE),a
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        inc c
        ld a,RUN+SCAN+1
        out (PAGE),a
        ld hl,t_step
        call print
        ld a,(STEPS)
        call hex

        ei
        ld hl,t_loops
        call print
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loop:  inc de
        ld a,(FRAMES)
        cp l
        jr z,.loop
        ex de,hl
        call hexword

        ld hl,t_timer           ; the second channel counts 125 kHz
        call print
        di
        ld a,$57
        out (CTC+1),a
        ld a,0
        out (CTC+1),a
        ld b,64
.count: djnz .count
        in a,(CTC+1)
        ei
        call hex

        ld hl,t_serial          ; the two channels' states, and the tape's and network's lines
        call print
        in a,(CTC+6)
        ld h,a
        in a,(CTC+7)
        ld l,a
        call hexword
        ld hl,t_inputs
        call print
        in a,(OUTPUT)
        call hex

        ld hl,t_graphics
        call print
        call graphics
        ld a,10
        call putc

; ---- every character ----
        ld c,0
.all:   ld a,c
        cp 10                   ; the one that putc takes for itself
        jr nz,.any
        ld a,' '
.any:   call putc
        inc c
        jr nz,.all

        call sound
        ld hl,t_done
        call print

; ---- the keyboard, for ever ----
        ld hl,(ROW)
        push hl
.watch: halt
        pop hl
        push hl
        ld (ROW),hl
        ld hl,SEEN
        ld b,8
.line:  ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        djnz .line
        ld a,(FRAMES)
        ld b,a
.more:  call key
        ld a,(FRAMES)
        cp b
        jr z,.more
        jr .watch

; A key that has changed: its number, with $80 as it comes up; carry for none. One that went down is kept in SEEN.
key:    in a,(PAGE)
        and 4
        scf
        ret nz
        in a,(KEYBOARD)
        cp 64
        jr c,.down
        or a
        ret
.down:  push hl
        push bc
        ld c,a
        rrca
        rrca
        rrca
        and 7
        ld hl,SEEN
        ld b,0
        push bc
        ld c,a
        add hl,bc
        pop bc
        ld a,c
        and 7
        ld b,a
        inc b
        ld a,$80
.shift: rlca
        djnz .shift
        or (hl)
        ld (hl),a
        ld a,c
        pop bc
        pop hl
        or a
        ret
choices: db 43,46,11,14,19,255,255,255 ; the keys 1 to 5

interrupt:
        push af
        ld a,(FRAMES)
        inc a
        ld (FRAMES),a
        pop af
        ei
        reti

stepped:
        ld a,RUN+SCAN+1
        out (PAGE),a
        ld a,c
        ld (STEPS),a
        retn

; ---- copied to RAM: C is 1 for a fault ----
behind: ld c,0
        ld hl,$E800
        ld d,(hl)               ; the ROM
        ld a,RUN+SCAN+3
        out (PAGE),a
        ld a,d
        cpl
        ld (hl),a
        cp (hl)
        jr z,.kept
        ld c,1
.kept:  ld a,RUN+SCAN+1
        out (PAGE),a
        ld a,(hl)
        cp d
        jr z,.rom
        ld c,1
.rom:   ret
behind_end:

; ---- a character at the cursor ----
putc:   push af
        push hl
        push bc
        cp 10
        jr z,.newline
        ld hl,(ROW)             ; the column too
        ld c,l
        ld b,h
        out (c),a
        ld a,(COLUMN)
        inc a
        ld (COLUMN),a
        ld hl,WIDTH
        cp (hl)
        jr nz,.done
.newline:
        ld a,0
        ld (COLUMN),a
        ld a,(ROW)
        inc a
        cp 24
        jr nz,.row
        ld a,0
.row:   ld (ROW),a
.done:  pop bc
        pop hl
        pop af
        ret

; ---- three tones of the loudspeaker's line, and three ramps of the converter ----
sound:  ld hl,t_sound
        call print
        ld c,3
.tone:  ld hl,300
.wave:  ld a,(CONTROL)
        or $20
        call .half
        ld a,(CONTROL)
        call .half
        dec hl
        ld a,h
        or l
        jr nz,.wave
        call .rest
        dec c
        jr nz,.tone
        ld c,3
.ramps: ld hl,100
.ramp:  ld a,0
.level: out (KEYBOARD),a
        add a,c
        jr nc,.level
        dec hl
        ld a,h
        or l
        jr nz,.ramp
        call .rest
        dec c
        jr nz,.ramps
        ret
.half:  out (OUTPUT),a
        ld a,c
        rlca
        rlca
        rlca
        rlca
        ld b,a
.wait:  djnz .wait
        ret
.rest:  ld b,5
.pause: halt
        djnz .pause
        ret

; ---- the graphics board: 192 lines of 80 bytes, and 64 of 16 ----
graphics:
        ld a,0
        out (G_MODE),a
        ld d,0                  ; the line
        ld e,0                  ; a fault
.fill:  call first
.fill_byte:
        call pattern
        out (G_DATA),a
        inc c
        ld a,c
        cp 80
        jr nz,.fill_byte
        inc d
        jr nz,.fill
.check: call first
.check_byte:
        call pattern
        ld b,a
        in a,(G_DATA)
        cp b
        jr z,.good
        ld e,1
.good:  ld a,b
        cpl
        ld b,a
        out (G_DATA),a
        in a,(G_DATA)
        cp b
        jr z,.good2
        ld e,1
.good2: ld a,0
        out (G_DATA),a
        inc c
        ld a,c
        cp 80
        jr nz,.check_byte
        inc d
        jr nz,.check
        ld a,e
        call verdict

        ld hl,m_high            ; how it is shown, and the four bars' bytes
        ld a,(MODE)
        cp 1
        jr nz,.not_white
        ld hl,m_white
.not_white:
        cp 2
        jr nz,.not_medium
        ld hl,m_medium
.not_medium:
        cp 3
        jr nz,.not_second
        ld hl,m_second
.not_second:
        ld de,colours
        ld b,16
.palette:
        ld a,(de)               ; the port wants a colour the other way round
        cpl
        inc de
        out (G_Y),a
        ld a,16
        sub b
        or $80
        out (G_MODE),a
        djnz .palette

; bars on the right, from column 48 to 79, in the first six rows of 16 lines; each row starts a bar further
        ld d,0
.line:  ld a,d
        out (G_Y),a
        ld c,48
.column:
        ld a,c
        out (G_X),a
        rrca
        and 15
        ld b,a
        ld a,d
        rrca
        rrca
        rrca
        rrca
        and 15
        add a,b
        and 15                  ; 16 bars of two columns
        ld b,a
        ld a,(hl)
        and $30
        cp $30
        jr z,.medium
        ld a,b                  ; four, of 0, 1, 2 and 3 in each two bits
        and 3
        ld b,a
        rlca
        rlca
        or b
        ld b,a
        rlca
        rlca
        rlca
        rlca
        or b
        jr .put
.medium:
        ld a,b                  ; the lines of the second page have the bars the other way round
        bit 0,d
        jr z,.page
        ld a,15
        sub b
.page:  push hl
        ld hl,medium
        ld b,0
        push bc
        ld c,a
        add hl,bc
        pop bc
        ld a,(hl)
        pop hl
.put:   out (G_DATA),a
        inc c
        ld a,c
        cp 80
        jr nz,.column
        inc d
        ld a,d
        cp 96
        jr nz,.line
        ld a,(hl)
        out (G_MODE),a
        ret
; the first byte of line D
first:  ld a,d
        out (G_Y),a
        ld c,0
        cp 192
        ret c
        ld c,64
        ret
; what byte C of line D gets, and its place
pattern:
        ld a,c
        out (G_X),a
        rlca
        xor c
        xor d
        xor $55
        ret

m_high: db $56                  ; $40 the picture has the memory, 4 the text, 2 for a monitor without colours
m_white: db $46
m_medium: db $76
m_second: db $7E
; two dots of a colour: its low bits in 0-1 and 2-3, its high ones in 4-5 and 6-7
medium: db $00,$05,$0A,$0F,$50,$55,$5A,$5F,$A0,$A5,$AA,$AF,$F0,$F5,$FA,$FF
; green is $80, red $40, blue $10
colours: db $00,$40,$80,$10,$C0,$50,$90,$D0,$00,$40,$80,$10,$C0,$50,$90,$D0

; which 2K is where: a page, the high byte of its last address, its number
mark2:  db 0,$07,$58,0,$0F,$51,0,$17,$52,0,$1F,$53,0,$7F,$5F,0,$EF,$5D,0,$F7,$5E,1,$EF,$5D,1,$F7,$5E
        db 2,$9F,$53,2,$A7,$54,2,$AF,$55,2,$B7,$56,2,$BF,$57,2,$C7,$50
        db 2,$CF,$59,2,$D7,$5A,2,$DF,$5B,2,$E7,$5C,2,$EF,$5D,2,$F7,$5E,$FF
mark1:  db 0,$07,$5C,0,$0F,$59,0,$17,$5A,0,$1F,$53,0,$3F,$5F,0,$EF,$5D,0,$F7,$5E,1,$EF,$5D,1,$F7,$5E
        db 2,$9F,$53,2,$A7,$54,2,$AF,$55,2,$B7,$56,2,$BF,$57,2,$C7,$50,2,$CF,$51,2,$D7,$52
        db 2,$DF,$5B,2,$E7,$58,2,$EF,$5D,2,$F7,$5E,$FF

        include "../common/z80_ram.asm"
        include "../common/z80_print.asm"

t_title: db "VITRINE TEST ROM - 480Z",10,10,0
t_64:   db "64K RAM ",0
t_256:  db "256K RAM ",0
t_mark1: db 10,"MK 1 ROMS ",0
t_mark2: db 10,"MK 2 ROMS ",0
t_behind: db 10,"RAM BEHIND ",0
t_step: db 10,"SINGLE STEP ",0
t_loops: db 10,"LOOPS A FRAME ",0
t_timer: db 10,"TIMER ",0
t_serial: db "  SERIAL ",0
t_inputs: db "  IN ",0
t_graphics: db 10,"GRAPHICS MEMORY ",0
t_sound: db 10,"SOUND: THREE TONES, THREE RAMPS",0
t_done: db 10,"DONE",10,"KEYS ",0
        org $EFFF
        db $5D
        org $F7FF
        db $5E
        org $FFFF
        db $5F
