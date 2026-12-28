; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands in for the Neo Geo CD's own ROM in the tests; build.py puts it together with its letters, tiles, samples and
; sound program, and makes its disc. It says:
;   RAM, VECTORS  what it wrote is there again, and the ROM's vectors are over the RAM's until they are switched
;   WATCHDOG      it bites when nobody feeds it, after so many turns of a loop
;   WINDOW        the four RAMs behind it, each with its banks, and nothing from one that hasn't been asked for
;   DMA           copies, fills and addresses are there
;   TIMER, TALK   interrupts of the video chip's timer in a frame, and of the drive in 32 frames
;   TRACKS, END, SECOND  the drive's answers: its tracks, the disc's length and where the second track is
;   a line from the disc's sector 16, one letter of which is wrong on the disc
;   INDEX         the drive's answer about the track while the disc plays
;   MUSIC         the second track is heard, and what the drive says at its end
;   SOUND         the Z80 with its own RAM, then its voices
;   LINES         the controllers', until every one has been seen
        cpu 68000
PORT1   equ $300000
SOUND   equ $320000
PORT2   equ $340000
STATUS  equ $380000
VADDR   equ $3C0000
VDATA   equ $3C0002
VSTEP   equ $3C0004
VMODE   equ $3C0006
VTIMEH  equ $3C0008
VTIMEL  equ $3C000A
VACK    equ $3C000C
COLORS  equ $400000
WINDOW  equ $E00000
DISCINT equ $FF0002
VIDINT  equ $FF0004
DISCACK equ $FF000F
DMAGO   equ $FF0061
DMAREG  equ $FF0064
DMAPROG equ $FF007E
DECREG  equ $FF0101
DECDATA equ $FF0103
AREA    equ $FF0105
REPLIES equ $FF0161
ORDER   equ $FF0163
CLOCKED equ $FF0165
DOG     equ $FF016F
VARS    equ $100000
TICKS   equ VARS                ; the blank's interrupts
TIMES   equ VARS+2              ; the timer's
TIMES1  equ VARS+4              ; and in the last frame
PLACE   equ VARS+10             ; where the next letter goes
LOGAT   equ VARS+12
SEEN    equ VARS+16             ; the controllers' lines that were on
TALKS   equ VARS+20             ; the drive's interrupts
GOT     equ VARS+22             ; the sector is there
HEADER  equ VARS+24
REPLY   equ VARS+32
COMMAND equ VARS+48
MARK    equ VARS+64             ; "the watchdog is about to bite"
BITE    equ VARS+68             ; turns of the loop until it did
RESULT  equ VARS+72
PADSAT  equ VARS+76             ; where their lines are shown
LOG     equ $100100
BUFFER  equ $120000
MAGIC   equ $57444F47
SYSTEM  equ $C00000

        org SYSTEM
        dwbe $0010,$F300,$00C0,$0080
        dwbe $C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF
        dwbe $C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF
        dwbe $C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF,$C0,fault&$FFFF
        dwbe $C0,fault&$FFFF                    ; 50h
        dwbe $C0,disc&$FFFF,$C0,talk&$FFFF      ; 54h, 58h
        dwbe $C0,fault&$FFFF,$C0,fault&$FFFF    ; 5Ch, 60h
        dwbe $C0,times&$FFFF,$C0,blank&$FFFF    ; 64h, 68h
        ds $14

start:  move.w #$2700,sr
        cmp.l #MAGIC,MARK
        beq again
        moveq #0,d7                     ; a long word in each 64 bytes of the 2M
        lea $80,a0
.fill:  move.l a0,(a0)
        lea 64(a0),a0
        cmpa.l #$200000,a0
        bcs .fill
        lea $80,a0
.check: cmpa.l (a0),a0
        beq .same
        moveq #1,d7
.same:  lea 64(a0),a0
        cmpa.l #$200000,a0
        bcs .check
        move.w d7,RESULT
        move.l #MAGIC,MARK
        clr.l BITE
        move.b #0,DOG
        move.w #999,d0
.feed:  move.b d0,PORT1+1
        dbra d0,.feed
.bites: addq.l #1,BITE
        bra .bites

again:  lea $10F300,sp
        clr.l MARK
        move.b #1,DOG
        move.w RESULT,d6
        move.l BITE,d5
        lea VARS,a0
        move.w #$3BFF,d0
.clear: clr.l (a0)+
        dbra d0,.clear
        move.l #LOG,LOGAT
        move.w #2,PLACE
        move.b #$0A,COMMAND+9
        move.w #1,VSTEP
        move.w #$1000,VMODE
        move.w #7,VACK

; the picture's memory and the colours
        move.w #0,VADDR
        move.w #$6FFF,d1
.vzero: move.w #0,VDATA
        dbra d1,.vzero
        move.w #$04FF,d1
.vmap:  move.w #$0020,VDATA
        dbra d1,.vmap
        move.w #$8000,VADDR
        move.w #$05FF,d1
.vtop:  move.w #0,VDATA
        dbra d1,.vtop
        lea colors,a0
        lea COLORS,a1
        move.w #(colors_end-colors)/2-1,d0
.pal:   move.w (a0)+,(a1)+
        dbra d0,.pal
        move.w #$0113,$401FFE

; the RAMs behind the window
        moveq #0,d7
        move.b #0,AREA
        move.w #$1234,WINDOW            ; not asked for: it stays empty
        move.b #0,$FF0121
        move.b #0,$FF01A1
        tst.w WINDOW
        beq .empty
        moveq #1,d7
.empty: moveq #3,d1                     ; a number in each of the four megabytes
.bank:  move.b d1,$FF01A1
        move.w d1,WINDOW+$FFFFE
        dbra d1,.bank
        moveq #3,d1
.banks: move.b d1,$FF01A1
        move.w WINDOW+$FFFFE,d0
        cmp.w d1,d0
        beq .bsame
        moveq #1,d7
.bsame: dbra d1,.banks
        lea d_tiles,a0                  ; bank 0 is left
        bsr dma
        move.b #0,$FF0141
        cmp.w #$FFFF,WINDOW
        beq .shut
        moveq #1,d7
.shut:  move.b #1,AREA                  ; the samples
        move.b #0,$FF0123
        move.b #1,$FF01A3
        move.b #$A5,WINDOW+1
        move.b #0,$FF01A3
        move.b #$5A,WINDOW+1
        move.b #1,$FF01A3
        cmp.w #$FFA5,WINDOW
        beq .ssame
        moveq #1,d7
.ssame: move.b #0,$FF01A3
        lea d_samples,a0
        bsr dma
        move.b #0,$FF0143
        move.b #5,AREA                  ; the characters
        move.b #0,$FF0129
        lea d_blank,a0
        bsr dma
        lea d_letters,a0
        bsr dma
        move.b $C04000+$41*32+2,d0      ; one line of the A
        cmp.b WINDOW+($41*32+2)*2+1,d0
        beq .lsame
        moveq #1,d7
.lsame: move.b #0,$FF0149
        move.b #4,AREA                  ; the Z80's
        move.b #0,$FF0183
        move.b #0,$FF0127
        lea d_sound,a0
        bsr dma
        cmp.w #$FFF3,WINDOW             ; DI
        beq .zsame
        moveq #1,d7
.zsame: move.b #0,$FF0147
        move.b #$FF,$FF0183
        move.w d7,-(sp)

; the DMA in the RAM
        moveq #0,d7
        lea d_fill,a0
        bsr dma
        cmp.l #$BEEFBEEF,BUFFER+$FFC
        beq .fsame
        moveq #1,d7
.fsame: cmp.w #$BEEF,BUFFER+$1000
        bne .fend
        moveq #1,d7
.fend:  lea d_count,a0
        bsr dma
        cmp.l #BUFFER+$7F0,BUFFER+$7F0
        beq .asame
        moveq #1,d7
.asame: lea d_copy,a0
        bsr dma
        cmp.l #BUFFER+$7F0,BUFFER+$27F0
        beq .csame
        moveq #1,d7
.csame: move.w d7,-(sp)

; the vectors
        moveq #0,d7
        move.b #1,$3A0013               ; the RAM's
        move.l #$12345678,$70
        move.b #1,$3A0003               ; the ROM's: a write does nothing
        cmp.l #$12345678,$70
        bne .rom
        moveq #1,d7
.rom:   move.l #0,$70
        move.b #1,$3A0013
        cmp.l #$12345678,$70
        beq .ram
        moveq #1,d7
.ram:   move.b #1,$3A0003
        move.w d7,-(sp)

        move.b #0,$FF0111               ; both layers, and the picture
        move.b #0,$FF0115
        move.b #1,$FF0119
        move.w #$0050,DISCINT
        move.w #$0331,VIDINT
        move.b #1,$FF0181
        move.w #$2000,sr

        lea t_title,a0
        bsr print
        lea t_ram,a0
        move.w d6,d7
        bsr verdict
        lea t_vectors,a0
        move.w (sp)+,d7
        bsr verdict
        lea t_dog,a0
        bsr print
        move.l d5,d0
        lsr.l #4,d0
        bsr hex4
        move.w (sp)+,d5
        lea t_window,a0
        move.w (sp)+,d7
        bsr verdict
        lea t_dma,a0
        move.w d5,d7
        bsr verdict

; time
        move.w #0,VTIMEH
        move.w #32*384-1,VTIMEL
        move.w #$10F0,VMODE
        bsr frame
        bsr frame
        lea t_timer,a0
        bsr print
        move.w TIMES1,d0
        bsr hex2
        move.w #$1000,VMODE
        lea t_talk,a0
        bsr print
        move.w TALKS,d3
        moveq #31,d2
.waits: bsr frame
        dbra d2,.waits
        move.w TALKS,d0
        sub.w d3,d0
        bsr hex2

; the disc
        move.w #299,d2
.ready: lea c_tracks,a0                 ; the first report tells the drive to look at the disc
        bsr order
        cmp.b #9,REPLY
        beq .there
        cmp.b #11,REPLY
        beq .there
        dbra d2,.ready
.there: lea t_tracks,a0
        bsr show
        cmp.b #9,REPLY
        bne no_disc
        lea c_end,a0
        bsr order
        lea t_end,a0
        bsr show
        lea c_second,a0
        bsr order
        lea t_second,a0
        bsr show

        move.b #1,DECREG                ; the decoder: its interrupts, with corrections
        move.b #$E2,DECDATA
        move.b #10,DECREG
        move.b #$A7,DECDATA
        move.b #$F0,DECDATA
        move.w #$0550,DISCINT
        lea c_play,a0
        bsr order
        move.w #200,d2
.reads: bsr frame
        tst.w GOT
        bne .read
        dbra d2,.reads
.read:  move.b #10,DECREG
        move.b #0,DECDATA
        move.w #$0050,DISCINT
        lea t_line,a0
        bsr print
        lea BUFFER,a0
        bsr print
        lea c_place,a0
        bsr order
        lea t_index,a0
        bsr show

        lea c_music,a0
        bsr order
        moveq #30,d2                    ; the head takes a while
.moves: bsr frame
        dbra d2,.moves
        moveq #1,d7
        move.w #9999,d1
.hears: move.w $FF0188,d0
        or.w $FF018A,d0
        beq .quiet
        moveq #0,d7
.quiet: dbra d1,.hears
        lea t_music,a0
        bsr verdict
        moveq #60,d2
.plays: bsr frame
        dbra d2,.plays
        lea c_nothing,a0
        bsr order
        moveq #32,d0
        bsr letter
        move.b REPLY,d0
        bsr digit
no_disc:

; the Z80
        lea t_sound,a0
        bsr print
        moveq #1,d0
        bsr ask
        bsr letter
        moveq #4,d0
        bsr ask
        bsr letter

        bsr sprites

; the controllers, for ever
        lea t_lines,a0
        bsr print
        move.w PLACE,PADSAT
.pads:  bsr frame
        move.w PADSAT,PLACE
        lea SEEN,a2
        move.b PORT1,d0
        bsr pad
        move.b PORT2,d0
        bsr pad
        move.b STATUS,d0
        or.b #$F0,d0
        bsr pad
        cmp.l #$FFFF0F00,SEEN
        bne .pads
        lea t_all,a0
        bsr print
.done:  bsr frame
        bra .done
pad:    move.b d0,d1
        not.b d1
        or.b d1,(a2)+
        move.l LOGAT,-(sp)              ; not into the log
        bsr hex2
        moveq #32,d0
        bsr letter
        move.l (sp)+,LOGAT
        rts


; ---- the DMA: A0 has the program's first word, the two addresses, the length and the word ----
dma:    lea DMAPROG,a1
        move.b #0,DMAGO
        move.w (a0)+,(a1)+
        moveq #7,d0
.rest:  move.w #0,(a1)+
        dbra d0,.rest
        lea DMAREG,a1
        move.l (a0)+,(a1)+
        move.l (a0)+,(a1)+
        move.w (a0)+,(a1)
        move.l (a0)+,DMAREG+12
        move.b #$40,DMAGO
        nop
        rts
; what is done, the first address, the second, the word, how many
d_tiles: dwbe $FE6D,$00C0,$5000,$00E0,0,0,0,$400
d_samples: dwbe $F2DD,$00C0,$7000,$00E0,0,0,0,$800
d_blank: dwbe $FFDD,$00E0,0,0,0,0,2,0
d_letters: dwbe $F2DD,$00C0,$4000,$00E0,0,0,0,$800
d_sound: dwbe $F2DD,$00C0,$6000,$00E0,0,0,0,$400
d_fill: dwbe $FFCD,$0012,0,0,0,$BEEF,0,$800
d_count: dwbe $FEF5,$0012,0,0,0,0,0,$200
d_copy: dwbe $FE3D,$0012,0,$0012,$2000,0,0,$400
d_disc: dwbe $FF89,$0012,0,0,0,0,0,$400

; ---- the drive: nine nibbles at A0, and the answer is in REPLY ----
order:  move.w #$2100,sr                ; not in the middle of its interrupt
        move.w #$2200,sr
        lea COMMAND,a1
        moveq #5,d1
        moveq #8,d0
.each:  add.b (a0),d1
        move.b (a0)+,(a1)+
        dbra d0,.each
        not.b d1
        and.b #15,d1
        move.b d1,(a1)
        move.w #$2000,sr
        move.w TALKS,d1
        addq.w #3,d1
.wait:  cmp.w TALKS,d1
        bne .wait
        rts
show:   bsr print
        lea REPLY,a2
        moveq #8,d3
.each:  move.b (a2)+,d0
        bsr digit
        dbra d3,.each
        rts
c_nothing: db 0,0,0,0,0,0,0,0,0
c_tracks: db 2,0,0,4,0,0,0,0,0
c_end:  db 2,0,0,3,0,0,0,0,0
c_second: db 2,0,0,5,0,2,0,0,0
c_place: db 2,0,0,2,0,0,0,0,0
c_play: db 3,0,0,0,0,2,1,0,0            ; six sectors before the one that is wanted
c_music: db 11,0,0,2,0,0,0,0,0
        align 2

; a command, and the answer to it, which isn't the one before
ask:    move.b d0,SOUND
        moveq #1,d1
.wait:  bsr frame
        dbra d1,.wait
        move.b SOUND,d0
        rts

frame:  move.w TICKS,-(sp)
.wait:  move.w TICKS,d0
        cmp.w (sp),d0
        beq .wait
        addq.l #2,sp
        rts

; the map goes down first; a line's end is 13
print:  move.b (a0)+,d0
        beq .done
        cmp.b #10,d0
        bne .letter
        bsr log
        move.w PLACE,d0
        and.w #31,d0
        add.w #$7000+2*32+1,d0
        move.w d0,PLACE
        bra print
.letter: bsr letter
        bra print
.done:  rts
letter: bsr log
        move.w PLACE,VADDR
        and.w #$FF,d0
        or.w #$1000,d0
        move.w d0,VDATA
        add.w #32,PLACE
        rts
log:    move.l a1,-(sp)
        move.l LOGAT,a1
        move.b d0,(a1)+
        move.l a1,LOGAT
        move.l (sp)+,a1
        rts
verdict:
        bsr print
        lea t_good,a0
        tst.w d7
        beq print
        lea t_bad,a0
        bra print
hex4:   move.w d0,-(sp)
        lsr.w #8,d0
        bsr hex2
        move.w (sp)+,d0
hex2:   move.w d0,-(sp)
        lsr.b #4,d0
        bsr digit
        move.w (sp)+,d0
digit:  and.w #15,d0
        cmp.w #10,d0
        blt .low
        addq.w #7,d0
.low:   add.w #48,d0
        bra letter


; ---- the interrupts ----
blank:  move.w #4,VACK
        addq.w #1,TICKS
        move.w TIMES,TIMES1
        clr.w TIMES
        rte
times:  move.w #2,VACK
        addq.w #1,TIMES
        rte
; the drive: ten nibbles in, ten out, and after an order it is asked for nothing
talk:   move.b #$10,DISCACK
        movem.l d0-d1/a0,-(sp)
        lea REPLY,a0
        moveq #9,d1
.in:    move.b #2,CLOCKED
        move.b REPLIES,d0
        and.b #15,d0
        move.b d0,(a0)+
        move.b #3,CLOCKED
        dbra d1,.in
        lea COMMAND,a0
        moveq #9,d1
.out:   move.b (a0),ORDER
        clr.b (a0)+
        move.b #1,CLOCKED
        dbra d1,.out
        move.b #$0A,COMMAND+9
        addq.w #1,TALKS
        movem.l (sp)+,d0-d1/a0
        rte
; a sector, or the end of a transfer
disc:   move.b #$20,DISCACK
        movem.l d0-d1/a0-a1,-(sp)
        move.b #1,DECREG
        move.b DECDATA,d0
        btst #5,d0
        beq .sector
        move.b #7,DECREG
        move.b d0,DECDATA
        bra .done
.sector: move.b #15,DECREG
        move.b DECDATA,d0
        move.b #4,DECREG
        lea HEADER,a0
        moveq #3,d1
.head:  move.b DECDATA,(a0)+
        dbra d1,.head
        cmp.l #$00021601,HEADER
        bne .done
        move.b #15,DECREG               ; the block stays valid, however often one asks
        tst.b DECDATA
        bmi .done
        move.b #8,DECREG
        moveq #0,d1
        move.b DECDATA,d1
        moveq #0,d0
        move.b DECDATA,d0
        lsl.w #8,d0
        or.w d1,d0
        addq.w #4,d0
        move.b #2,DECREG
        move.b #$FF,DECDATA
        move.b #7,DECDATA
        move.b d0,DECDATA
        lsr.w #8,d0
        move.b d0,DECDATA
        move.b d0,DECDATA
        lea d_disc,a0
        bsr dma
        move.w #1,GOT
.done:  movem.l (sp)+,d0-d1/a0-a1
        rte
fault:  move.w #$4F00,$401FFE
        bra fault

; ---- the sprites: number, tiles in a row down, and the four words of their places ----
sprites:
        lea table,a0
.each:  move.w (a0)+,d1                 ; the sprite
        beq .done
        move.w d1,d0
        lsl.w #6,d0
        move.w d0,VADDR
        move.w (a0)+,d2                 ; its tile, and how they are drawn
        move.w (a0)+,d3
        moveq #31,d0
.tiles: move.w d2,VDATA
        move.w d3,VDATA
        dbra d0,.tiles
        move.w #$200,VSTEP
        add.w #$8000,d1
        move.w d1,VADDR
        move.w (a0)+,VDATA              ; how much is left of it
        move.w (a0)+,VDATA              ; its top and height
        move.w (a0)+,VDATA              ; its left
        move.w #1,VSTEP
        bra .each
.done:  rts
TOP     equ (496-176)*128
TOP2    equ (496-200)*128
table:  dwbe 1,1,$0200,$0FFF,TOP+1,24*128
        dwbe 2,1,$0201,$0FFF,TOP+1,44*128       ; turned across, down, and both
        dwbe 3,1,$0202,$0FFF,TOP+1,64*128
        dwbe 4,1,$0203,$0FFF,TOP+1,84*128
        dwbe 5,1,$0300,$07FF,TOP+1,104*128      ; half as wide, half as high, both
        dwbe 6,1,$0300,$0F7F,TOP+1,116*128
        dwbe 7,1,$0300,$077F,TOP+1,136*128
        dwbe 8,2,$0200,$0FFF,TOP+2,152*128      ; two that are joined to it
        dwbe 9,2,$0300,$0BFF,$40,0
        dwbe 10,2,$0400,$03FF,$40,0
        dwbe 11,8,$0308,$0FFF,TOP+1,204*128     ; eight pictures, and four
        dwbe 12,8,$0404,$0FFF,TOP+1,224*128
        dwbe 13,1,$0400,$0F1F,TOP2+$21,248*128  ; higher than its tiles: the same over and over
        dwbe 14,1,$0300,$0FFF,TOP+1,504*128     ; over the left edge
        dwbe 0


t_title: db 10,"VITRINE NEO GEO CD TEST",10,0
t_ram:  db 10,"RAM     ",0
t_vectors: db 10,"VECTORS ",0
t_dog:  db 10,"WATCHDOG ",0
t_window: db 10,"WINDOW  ",0
t_dma:  db 10,"DMA     ",0
t_timer: db 10,"TIMER   ",0
t_talk: db " TALK ",0
t_tracks: db 10,"TRACKS  ",0
t_end:  db 10,"END     ",0
t_second: db 10,"SECOND  ",0
t_line: db 10,0
t_index: db 10,"INDEX   ",0
t_music: db 10,"MUSIC   ",0
t_sound: db 10,"SOUND   ",0
t_lines: db 10,"LINES   ",0
t_all:  db "ALL SEEN",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2
; the letters' set at 16, and the tiles' three from 32 on: the first of a set is never shown
colors: ds 32
        dwbe $8000,$7FFF
        ds 28
        dwbe $8000,$4F00,$20F0,$100F,$6FF0,$30FF,$5F0F,$7FFF,$0888,$2F80,$4808,$1088,$0444,$0CCC,$2084,$4840
        dwbe $8000,$4100,$4200,$4300,$4400,$4500,$4600,$4700,$4800,$4900,$4A00,$4B00,$4C00,$4D00,$4E00,$4F00
        dwbe $8000,$0111,$0222,$0333,$0444,$0555,$0666,$0777,$0888,$0999,$0AAA,$0BBB,$0CCC,$0DDD,$0EEE,$7FFF
colors_end:
