.8086
DOSSEG
.MODEL SMALL


PUBLIC g_spanMinX
PUBLIC g_tapeSegmentCount
PUBLIC g_kbdActiveScan
PUBLIC g_kbdLastTick
PUBLIC g_kbdPrevScan
PUBLIC g_kbdLastDirKey
PUBLIC g_kbdDelayCounter
PUBLIC g_kbdDirKeyTable
PUBLIC aF15dgtl_bin
PUBLIC f15dgtlAddr
PUBLIC g_sineTableBase
PUBLIC g_sineTableDelta

; --- data symbols (definitions in .DATA / .DATA? below) ---
PUBLIC byte_36BAE
PUBLIC g_spanMaxX
PUBLIC word_35AF8
PUBLIC g_vtxScale
PUBLIC g_clipVtxA0
PUBLIC g_clipVtxA1
PUBLIC g_clipVtxA2
PUBLIC g_clipVtxA3
PUBLIC g_clipVtxB0
PUBLIC g_clipVtxB1
PUBLIC g_clipVtxB2
PUBLIC g_clipVtxB3

.DATA ;dseg segment para public 'DATA' use16

aF15dgtl_bin db 'F15DGTL.BIN',0
f15dgtlAddr dw 0
; Overlaid scratch region (word_3424C..0x35AF7, 0x1878 bytes) migrated to
; egdata.c as struct VtxScratch vtxScratch: the LZW pic dictionary time-shares
; this memory with the render/numerator scratch and the vertex-projection
; cluster. egseg1.asm and shared/picdec.asm reach the sub-objects via _vtxScratch EQUs.
word_35AF8 dw 0
    db 68 dup(0)
g_vtxScale dw 0
    db 0 ;align 2
    db 1
    db 0
    db 2
    db 0
    db 4
    db 0
    db 8
    db 0
    db 10h
    db 0
    db 20h
    db 0
    db 40h
    db 0
    db 80h
    db 2 dup(0)
    db 1
    db 0
    db 2
    db 0
    db 4
    db 0
    db 8
    db 0
    db 10h
    db 0
    db 20h
    db 0
    db 40h
    db 0
    db 80h
byte_36BAE db 0
    db 97 dup(0)
g_clipVtxA0 dw 0
g_clipVtxA1 dw 0
g_clipVtxA2 dw 0
g_clipVtxA3 dw 0
g_clipVtxB0 dw 0
g_clipVtxB1 dw 0
g_clipVtxB2 dw 0
g_clipVtxB3 dw 0
    db 8 dup(0)
    db 6 dup(0)
    db 2Ah
    db 0
    db 2Ah
    db 2 dup(0)
    db 3 dup(2Ah)
    db 2 dup(0)
    db 2Ah
    db 0
    db 2 dup(2Ah)
    db 15h
    db 0
    db 3 dup(2Ah)
    db 5 dup(15h)
    db 3Fh
    db 15h
    db 3Fh
    db 2 dup(15h)
    db 3 dup(3Fh)
    db 2 dup(15h)
    db 3Fh
    db 15h
    db 3 dup(3Fh)
    db 15h
    db 3 dup(3Fh)
; sin(i * 2*pi / 256) * 7FFFh, plus a wrap-around entry. The original carries this
; table twice; the other copy is g_angleLut in egdata.c.
; g_sineTableDelta is entry 1, used for interpolation.
g_sineTableBase dw 0
g_sineTableDelta dw 324h
    dw 648h, 96Bh, 0C8Ch, 0FABh, 12C8h, 15E2h, 18F9h, 1C0Ch
    dw 1F1Ah, 2224h, 2528h, 2827h, 2B1Fh, 2E11h, 30FCh, 33DFh
    dw 36BAh, 398Dh, 3C57h, 3F17h, 41CEh, 447Bh, 471Dh, 49B4h
    dw 4C40h, 4EC0h, 5134h, 539Bh, 55F6h, 5843h, 5A82h, 5CB4h
    dw 5ED7h, 60ECh, 62F2h, 64E9h, 66D0h, 68A7h, 6A6Eh, 6C24h
    dw 6DCAh, 6F5Fh, 70E3h, 7255h, 73B6h, 7505h, 7642h, 776Ch
    dw 7885h, 798Ah, 7A7Dh, 7B5Dh, 7C2Ah, 7CE4h, 7D8Ah, 7E1Eh
    dw 7E9Dh, 7F0Ah, 7F62h, 7FA7h, 7FD9h, 7FF6h, 7FFFh, 7FF6h
    dw 7FD9h, 7FA7h, 7F62h, 7F0Ah, 7E9Dh, 7E1Eh, 7D8Ah, 7CE4h
    dw 7C2Ah, 7B5Dh, 7A7Dh, 798Ah, 7885h, 776Ch, 7642h, 7505h
    dw 73B6h, 7255h, 70E3h, 6F5Fh, 6DCAh, 6C24h, 6A6Eh, 68A7h
    dw 66D0h, 64E9h, 62F2h, 60ECh, 5ED7h, 5CB4h, 5A82h, 5843h
    dw 55F6h, 539Bh, 5134h, 4EC0h, 4C40h, 49B4h, 471Dh, 447Bh
    dw 41CEh, 3F17h, 3C57h, 398Dh, 36BAh, 33DFh, 30FCh, 2E11h
    dw 2B1Fh, 2827h, 2528h, 2224h, 1F1Ah, 1C0Ch, 18F9h, 15E2h
    dw 12C8h, 0FABh, 0C8Ch, 96Bh, 648h, 324h, 0h, 0FCDCh
    dw 0F9B8h, 0F695h, 0F374h, 0F055h, 0ED38h, 0EA1Eh, 0E707h, 0E3F4h
    dw 0E0E6h, 0DDDCh, 0DAD8h, 0D7D9h, 0D4E1h, 0D1EFh, 0CF04h, 0CC21h
    dw 0C946h, 0C673h, 0C3A9h, 0C0E9h, 0BE32h, 0BB85h, 0B8E3h, 0B64Ch
    dw 0B3C0h, 0B140h, 0AECCh, 0AC65h, 0AA0Ah, 0A7BDh, 0A57Eh, 0A34Ch
    dw 0A129h, 9F14h, 9D0Eh, 9B17h, 9930h, 9759h, 9592h, 93DCh
    dw 9236h, 90A1h, 8F1Dh, 8DABh, 8C4Ah, 8AFBh, 89BEh, 8894h
    dw 877Bh, 8676h, 8583h, 84A3h, 83D6h, 831Ch, 8276h, 81E2h
    dw 8163h, 80F6h, 809Eh, 8059h, 8027h, 800Ah, 8001h, 800Ah
    dw 8027h, 8059h, 809Eh, 80F6h, 8163h, 81E2h, 8276h, 831Ch
    dw 83D6h, 84A3h, 8583h, 8676h, 877Bh, 8894h, 89BEh, 8AFBh
    dw 8C4Ah, 8DABh, 8F1Dh, 90A1h, 9236h, 93DCh, 9592h, 9759h
    dw 9930h, 9B17h, 9D0Eh, 9F14h, 0A129h, 0A34Ch, 0A57Eh, 0A7BDh
    dw 0AA0Ah, 0AC65h, 0AECCh, 0B140h, 0B3C0h, 0B64Ch, 0B8E3h, 0BB85h
    dw 0BE32h, 0C0E9h, 0C3A9h, 0C673h, 0C946h, 0CC21h, 0CF04h, 0D1EFh
    dw 0D4E1h, 0D7D9h, 0DAD8h, 0DDDCh, 0E0E6h, 0E3F4h, 0E707h, 0EA1Eh
    dw 0ED38h, 0F055h, 0F374h, 0F695h, 0F9B8h, 0FCDCh, 0h
g_spanMinX db 0FFh
    db 439 dup(0FFh)
g_spanMaxX db 0
    db 439 dup(0)
    db 0
g_tapeSegmentCount dw 0
g_kbdActiveScan db 0
g_kbdLastTick dw 0
g_kbdPrevScan db 0
g_kbdLastDirKey db 0
g_kbdDelayCounter db 0
; keyboard scancode -> direction-key bitmask table; egseg3 indexes it by
; (scancode - 29h), range 0..28h, via xlat on offset g_kbdDirKeyTable.
g_kbdDirKeyTable db 1
    db 0
    db 4
    db 27 dup(0)
    db 5
    db 1
    db 9
    db 2
    db 4
    db 80h
    db 2 dup(8)
    db 6
    db 2
    db 0Ah
; ==============================================================================

.DATA?
IFDEF DEBUG
PUBLIC __bss_start
ENDIF
__bss_start label byte
__bss_end label byte

END
