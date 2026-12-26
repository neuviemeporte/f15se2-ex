; eghud.asm - the instruments of the head-up display
; Contains _drawInstrumentGaugesFar, _setupInstrumentLayoutFar, drawInstrumentGauges, setupInstrumentLayout

.MODEL large

EXTRN _gfxModeUnset:word
EXTRN _g_ourHead:word
EXTRN _g_ourPitch:word
EXTRN _g_ourRoll:word
EXTRN _g_altitude:word
EXTRN _g_flightKnots:word
EXTRN _ladderGeeFlag:byte
EXTRN _g_geesLabelBuf:byte
EXTRN _g_clipMaxX:word
EXTRN _g_clipMaxY:word
EXTRN _g_lineX1:word
EXTRN _g_lineX2:word
EXTRN _g_lineY1:word
EXTRN _g_lineY2:word
; HUD tape/sprite descriptor blocks: each field aliases to its byte offset
; within the g_tapeTextN[11] / g_tapeSpriteN[15] array.
g_tapeText0Page equ g_tapeText0
g_tapeText0X equ g_tapeText0 + 8
g_tapeText0Y equ g_tapeText0 + 0Ah
g_tapeText0Font equ g_tapeText0 + 0Ch
g_tapeText0ClipTop equ g_tapeText0 + 0Eh
g_tapeText0ClipBottom equ g_tapeText0 + 10h
g_tapeText1Page equ g_tapeText1
g_tapeText1X equ g_tapeText1 + 8
g_tapeText1Y equ g_tapeText1 + 0Ah
g_tapeText1Font equ g_tapeText1 + 0Ch
g_tapeText1ClipX1 equ g_tapeText1 + 12h
g_tapeText1ClipX2 equ g_tapeText1 + 14h
g_tapeText2Page equ g_tapeText2
g_tapeText2X equ g_tapeText2 + 8
g_tapeText2Y equ g_tapeText2 + 0Ah
g_tapeText2Font equ g_tapeText2 + 0Ch
g_tapeText2ClipTop equ g_tapeText2 + 0Eh
g_tapeText2ClipX1 equ g_tapeText2 + 12h
g_tapeText2ClipX2 equ g_tapeText2 + 14h
g_tapeText3Page equ g_tapeText3
g_tapeText3X equ g_tapeText3 + 8
g_tapeText3Y equ g_tapeText3 + 0Ah
g_tapeText3Font equ g_tapeText3 + 0Ch
g_tapeSprite0BufPtr equ g_tapeSprite0
g_tapeSprite0SrcY equ g_tapeSprite0 + 4
g_tapeSprite0Page equ g_tapeSprite0 + 6
g_tapeSprite0DstX equ g_tapeSprite0 + 8
g_tapeSprite0DstY equ g_tapeSprite0 + 0Ah
g_tapeSprite0Width equ g_tapeSprite0 + 0Ch
g_tapeSprite0Height equ g_tapeSprite0 + 0Eh
g_tapeSprite1BufPtr equ g_tapeSprite1
g_tapeSprite1SrcX equ g_tapeSprite1 + 2
g_tapeSprite1SrcY equ g_tapeSprite1 + 4
g_tapeSprite1Page equ g_tapeSprite1 + 6
g_tapeSprite1DstX equ g_tapeSprite1 + 8
g_tapeSprite1DstY equ g_tapeSprite1 + 0Ah
g_tapeSprite1Width equ g_tapeSprite1 + 0Ch
g_tapeSprite1Height equ g_tapeSprite1 + 0Eh
g_tapeSprite2BufPtr equ g_tapeSprite2
g_tapeSprite2Page equ g_tapeSprite2 + 6
g_tapeSprite3BufPtr equ g_tapeSprite3
g_tapeSprite3Page equ g_tapeSprite3 + 6

; External overlay slot calls (far)
EXTRN _gfx_getDisplayPage:PROC
EXTRN _gfx_fillDirty:PROC
EXTRN _gfx_complexRender:PROC
EXTRN _gfx_setDrawColor:PROC
EXTRN _gfx_drawLine:PROC
EXTRN _gfx_nop22:PROC
EXTRN _gfx_blitTransparent:PROC
EXTRN _gfx_copyBlock:PROC
EXTRN _gfx_blitVariant:PROC
EXTRN _gfx_blitCore:PROC
EXTRN _gfx_setBlitOffsetReg:PROC
EXTRN _gfx_drawStringUnclipped:PROC
EXTRN _gfx_setBlitOffset3:PROC
EXTRN _gfx_getPresetOffset1:PROC
EXTRN _gfx_getPresetOffset2:PROC

; External routines in other segments
EXTRN clipLineFar:PROC
EXTRN lookupSineFar:PROC

; External data variables
EXTRN _gfxBufSeg:WORD

PUBLIC videoPageDesc
PUBLIC g_rungLabelOffsets
PUBLIC g_tapeText0
PUBLIC g_tapeText1
PUBLIC g_tapeText2
PUBLIC g_tapeText3
PUBLIC g_tapeSprite0
PUBLIC g_tapeSprite1
PUBLIC g_tapeSprite2
PUBLIC g_tapeSprite3
PUBLIC g_headingBase
PUBLIC g_tapeOriginX
PUBLIC g_tapeCursorBackShift
PUBLIC g_tapeTickPitch
PUBLIC g_tapeScaleShift
PUBLIC g_speedTapeTickStep
PUBLIC g_altTapeTickStep
PUBLIC g_headingPixPerDeg
PUBLIC g_compassWrapLimit
PUBLIC g_headingModulus
PUBLIC g_headingWrapOffset
PUBLIC g_pitchVtxX0
PUBLIC g_pitchVtxX1
PUBLIC g_pitchVtxX2
PUBLIC g_pitchVtxX3
PUBLIC g_pitchRungVStep
PUBLIC g_pitchCenterY
PUBLIC g_pitchDrawX
PUBLIC g_pitchDrawY
PUBLIC g_pitchLabelY
PUBLIC g_pitchLabelX
PUBLIC g_pitchBlitOfs
PUBLIC g_pitchClipMaxX
PUBLIC g_pitchClipMaxY
PUBLIC g_geeReadoutX
PUBLIC _g_halfScaleRender
PUBLIC g_altRemainder
PUBLIC g_compassScrollIdx
PUBLIC g_compassDrawX
PUBLIC g_tapeRenderX
PUBLIC g_compassMarkerPhase
PUBLIC g_tapePageCounter
PUBLIC _g_hudDrawnFlag
PUBLIC g_speedLabelBuf
PUBLIC g_speedLabelHi
PUBLIC g_tapeRenderMode
PUBLIC g_altLabelBuf
PUBLIC g_tapeDigitStrip
PUBLIC g_compassTapeBuf
PUBLIC g_tapeColumn
PUBLIC g_tapeChar
PUBLIC g_tapeCursorX
PUBLIC g_tapeSegmentCount
PUBLIC g_pitchLabelTable
PUBLIC g_tapeDrawStr
PUBLIC g_tapeDrawStrY
PUBLIC g_tapeRollOfsB0
PUBLIC g_tapeRollOfsB1
PUBLIC g_tapeRollOfsB2
PUBLIC g_tapeRollOfsB3
PUBLIC g_tapeRollOfsA0
PUBLIC g_tapeRollOfsA1
PUBLIC g_tapeRollOfsA2
PUBLIC g_tapeRollOfsA3

.DATA

; drawing parameters for the page in video memory, and a pointer to them, not used
videoPageDesc dw 0A000h, 1, 0, 0Fh, 0, 0, 0, 0, 0, 0, 0
    dw DGROUP:videoPageDesc
; Where to place a label next to the end of a rung of the pitch ladder, for 64 steps of
; roll: x and y, then the same for the wider labels below the horizon
g_rungLabelOffsets dw 2, 2, 2, 2, 2, 1, 1, 1, 0, 0, 0, 0, -1, -1, -2, -2
    dw -3, -4, -4, -5, -5, -6, -6, -7, -7, -8, -8, -8, -9, -9, -9, -9
    dw -9, -9, -9, -9, -9, -8, -8, -8, -7, -7, -6, -6, -5, -5, -4, -4
    dw -3, -2, -2, -1, -1, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 2
    dw -1, -2, -2, -3, -3, -4, -4, -5, -5, -6, -6, -6, -7, -7, -7, -7
    dw -7, -7, -7, -7, -7, -6, -6, -6, -5, -5, -4, -4, -3, -3, -2, -2
    dw -1, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4
    dw 4, 4, 4, 4, 4, 3, 3, 3, 2, 2, 1, 1, 0, 0, 0, 0
    dw 0, 0, 0, 0, 0, 0, 0, 0, -1, -1, -2, -2, -3, -3, -4, -4
    dw -5, -6, -6, -7, -7, -8, -8, -9, -9, -10, -10, -10, -11, -11, -11, -11
    dw -11, -11, -11, -11, -11, -10, -10, -10, -9, -9, -8, -8, -7, -7, -6, -6
    dw -5, -4, -4, -3, -3, -2, -2, -1, -1, 0, 0, 0, 0, 0, 0, 0
    dw -1, -2, -2, -3, -3, -4, -4, -5, -5, -6, -6, -6, -7, -7, -7, -7
    dw -7, -7, -7, -7, -7, -6, -6, -6, -5, -5, -4, -4, -3, -3, -2, -2
    dw -1, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 4
    dw 4, 4, 4, 4, 4, 3, 3, 3, 2, 2, 1, 1, 0, 0, 0, 0
; Parameters for the text on the instruments: page, 2, color, 0, x, y, font, and the
; area to draw in. setupInstrumentLayout changes the positions.
g_tapeText0 dw 0, 2, 0Fh, 0, 0, 0, 0, 40h, 5Eh, 0, 140h
g_tapeText1 dw 0, 2, 0Fh, 0, 0, 0Ah, 0, 0, 0C8h, 5Ah, 0E6h
g_tapeText2 dw 0, 2, 7, 0, 0, 0, 0, 14h, 5Fh, 4Eh, 0F1h
g_tapeText3 dw 0, 2, 0Fh, 0, 0, 10h, 0, 14h, 6Bh, 4Eh, 186h
; Parameters for sprites: buffer, position in it, page, x, y, width, height and flags
g_tapeSprite0 dw 0, 0, 0, 0, 5Ah, 10h, 8Dh, 3, 0, 0C7h, 0, 136h, 0F01h, 7, 7
g_tapeSprite1 dw 0, 0, 29h, 0, 93h, 2Eh, 19h, 11h, 0, 0C7h, 0, 136h, 0F01h, 7, 7
g_tapeSprite2 dw 0, 0B8h, 10h, 0, 9Fh, 1Eh, 18h, 10h, 0, 0C7h, 0, 13Fh, 0D09h, 0Fh, 0Fh
g_tapeSprite3 dw 0, 0B8h, 10h, 0, 0A7h, 1Eh, 18h, 10h, 0, 0C7h, 0, 13Fh, 0D09h, 7, 7
; Layout, set by setupInstrumentLayout
g_headingBase db 6Dh
g_tapeOriginX dw 97
g_tapeCursorBackShift db 8
g_tapeTickPitch dw 10
g_tapeScaleShift db 0
g_speedTapeTickStep dw 98
g_altTapeTickStep dw 255
g_headingPixPerDeg dw 45
g_compassWrapLimit dw 248
g_headingModulus dw 0
g_headingWrapOffset dw 0
g_pitchVtxX0 dw -60
g_pitchVtxX1 dw -15
g_pitchVtxX2 dw 16
g_pitchVtxX3 dw 60
g_pitchRungVStep dw 52
g_pitchCenterY db 0
g_pitchDrawX dw 79
g_pitchDrawY dw 36
g_pitchLabelY dw 56
g_pitchLabelX dw 159
g_pitchBlitOfs dw 0
g_pitchClipMaxX dw 0
g_pitchClipMaxY dw 0
g_geeReadoutX dw 0
_g_halfScaleRender db 0
g_altRemainder dw 0
g_compassScrollIdx dw 0
g_compassDrawX dw 0
g_tapeRenderX dw 0
g_compassMarkerPhase db 0
g_tapePageCounter db 0
_g_hudDrawnFlag db 0
; text of labels, built while drawing
g_speedLabelBuf dw 0
g_speedLabelHi dw '00'
    db 0
g_tapeRenderMode db 0
g_altLabelBuf dw 0, 'K'
; Digits of the speed and altitude tapes. The numbers at the end of this are also the
; start of the ones for the compass.
g_tapeDigitStrip db 0, '00', 0, '900', 0
    db ' 0 0 1 1 2 2 3 3 4 4'
    db ' 5 5 6 6 7 7 8 8 9 9'
    db '10101111121213131414'
    db '15151616171718181919'
    db '00500050005000500050'
    db '00500050005000500050'
    db '00500050005000500050'
    db '00500050005000500050'
    db ' 0 1 2 3'
g_compassTapeBuf db ' 4 5 6 7 8 910111213'
    db '14151617181920212223'
    db '24252627282930313233'
    db '34353637383940414243'
    db '44454647484950515253'
    db '54555657585960616263'
    db '646566676869'
    db '000', 0
    db '   ', 0
    db '045', 0
    db '   ', 0
    db '090', 0
    db '   ', 0
    db '135', 0
    db '   ', 0
    db '180', 0
    db '   ', 0
    db '225', 0
    db '   ', 0
    db '270', 0
    db '   ', 0
    db '315', 0
    db '   ', 0
; pixels to the next tick
    dw 27, 24, 21, 18, 15, 12, 9, 6, 3, 0
    dw 32, 30, 36, 34, 15, 12, 9, 6, 3, 0
; ends of the rungs of the pitch ladder: 56 x and 56 y
    dw 112 dup(0)
    db 28 dup(0) ; how many of them are visible
    db 28 dup(0) ; where they start
g_tapeColumn db 0
g_tapeChar db 0
g_tapeCursorX dw 0
g_tapeSegmentCount dw 0
g_pitchLabelTable db '-70', 0
    db '-80', 0
    db '-90', 0
    db '-80', 0
    db '-70', 0
    db '-60', 0
    db '-50', 0
    db '-40', 0
    db '-30', 0
    db '-20', 0
    db '-10', 0
    db '00', 0, 0
    db '10', 0, 0
    db '20', 0, 0
    db '30', 0, 0
    db '40', 0, 0
    db '50', 0, 0
    db '60', 0, 0
    db '70', 0, 0
    db '80', 0, 0
    db '90', 0, 0
    db '80', 0, 0
    db '70', 0, 0
g_tapeDrawStr dw 0
g_tapeDrawStrY dw 0
g_tapeRollOfsB0 dw 0
g_tapeRollOfsB1 dw 0
g_tapeRollOfsB2 dw 0
g_tapeRollOfsB3 dw 0
g_tapeRollOfsA0 dw 0
g_tapeRollOfsA1 dw 0
g_tapeRollOfsA2 dw 0
g_tapeRollOfsA3 dw 0

; joystick.asm is in this segment too
JOYSTICK_TEXT SEGMENT WORD PUBLIC 'CODE'
ASSUME CS:JOYSTICK_TEXT, DS:DGROUP, SS:DGROUP

; offset 0x000A
    PUBLIC _drawInstrumentGaugesFar
_drawInstrumentGaugesFar proc far
    call drawInstrumentGauges
    retf
_drawInstrumentGaugesFar endp

; offset 0x000E
    PUBLIC _setupInstrumentLayoutFar
_setupInstrumentLayoutFar proc far
    call setupInstrumentLayout
    retf
_setupInstrumentLayoutFar endp

; offset 0x0012, not used
; Lays out the instruments for the current g_halfScaleRender, without setting it back
    PUBLIC _updateInstrumentLayoutFar
_updateInstrumentLayoutFar proc far
    call updateInstrumentLayout
    retf
_updateInstrumentLayoutFar endp

; offset 0x0016
    PUBLIC drawInstrumentGauges
drawInstrumentGauges proc near
    call far ptr _gfx_getDisplayPage
    sub AH,AH
    mov [g_tapeText0Page],AX
    mov [g_tapeText1Page],AX
    mov [g_tapeText2Page],AX
    mov [g_tapeText3Page],AX
    mov [g_tapeSprite1Page],AX
    mov [g_tapeSprite0Page],AX
    mov [g_tapeSprite3Page],AX
    mov [g_tapeSprite2Page],AX
    mov BP,offset DGROUP:g_tapeText0Page
    mov AX,[_g_flightKnots]
    mov DH,32h
    div DH
    mov DL,AL
    dec DL
    mov CL,byte ptr [g_tapeScaleShift]
    db 086h, 0C4h ; xchg al,ah
    sub AH,AH
    shl AX,CL
    mov DH,5h
    div DH
    add AL,byte ptr [g_tapeOriginX]
    mov byte ptr [g_tapeText0Y],AL
    mov byte ptr [g_tapeRenderMode],DL
    sub AL,byte ptr [g_tapeCursorBackShift]
    mov byte ptr [g_tapeRenderX],AL
    shl DL,1h
    sub DH,DH
    mov DI,DX
    mov byte ptr [g_tapePageCounter],4h
loc_21a7_006e:
    mov AL,byte ptr [g_tapeTickPitch]
    sub byte ptr [g_tapeText0Y],AL
    mov AX,[g_speedTapeTickStep]
    mov [g_tapeText0X],AX
    cmp DI,28h
    jc loc_21a7_008f
    sub DI,DI
    dec byte ptr [g_tapePageCounter]
    mov AX,[g_tapeTickPitch]
    sub word ptr [g_tapeRenderX],AX
    jmp loc_21a7_006e
loc_21a7_008f:
    mov AX,word ptr [DI+offset DGROUP:g_tapeDigitStrip+8h]
    mov [g_speedLabelBuf],AX
    mov AX,word ptr [DI+offset DGROUP:g_tapeDigitStrip+58h]
    mov [g_speedLabelHi],AX
    mov BX,offset DGROUP:g_speedLabelBuf
    push DI
    call far ptr _gfx_fillDirty
    pop DI
    inc DI
    inc DI
    dec byte ptr [g_tapePageCounter]
    jnz loc_21a7_006e
    mov SI,0h
    mov BX,word ptr [g_tapeRenderX]
    mov CL,byte ptr [_g_halfScaleRender]
    mov DL,byte ptr [g_tapeRenderMode]
    call far ptr _gfx_complexRender
    mov AH,0Fh
    call far ptr _gfx_setDrawColor
    cmp byte ptr [_g_halfScaleRender],0h
    jz loc_21a7_0107
    mov AX,7Ah
    mov CX,7Ch
    mov BX,52h
    mov DX,52h
    call far ptr _gfx_drawLine
    mov AX,0C4h
    mov CX,0C6h
    mov BX,52h
    mov DX,52h
    call far ptr _gfx_drawLine
    mov AX,9Fh
    mov CX,9Fh
    mov BX,43h
    mov DX,44h
    call far ptr _gfx_drawLine
    jmp loc_21a7_013a
    db 90h
loc_21a7_0107:
    mov AX,49h
    mov CX,4Ch
    mov BX,38h
    mov DX,38h
    call far ptr _gfx_drawLine
    mov AX,0F3h
    mov CX,0F6h
    mov BX,38h
    mov DX,38h
    call far ptr _gfx_drawLine
    mov AX,9Fh
    mov CX,9Fh
    mov BX,14h
    mov DX,16h
    call far ptr _gfx_drawLine
loc_21a7_013a:
    call far ptr _gfx_nop22
    mov AX,[_g_altitude]
    sub DX,DX
    mov CX,3E8h
    div CX
    mov BX,AX
    dec BX
    mov AX,DX
    mov word ptr [g_altRemainder],DX
    sub DX,DX
    mov CL,byte ptr [g_tapeScaleShift]
    shl AX,CL
    mov CX,64h
    div CX
    shl BX,1h
    mov DI,BX
    mov BP,offset DGROUP:g_tapeText0Page
    mov byte ptr [g_tapePageCounter],4h
    cmp DI,0h
    jge loc_21a7_01e6
    mov AX,[g_altRemainder]
    mov DH,64h
    div DH
    mov DL,AL
    dec DL
    mov CL,byte ptr [g_tapeScaleShift]
    db 086h, 0C4h ; xchg al,ah
    sub AH,AH
    shl AX,CL
    mov DH,0Ah
    div DH
    add AL,byte ptr [g_tapeOriginX]
    mov byte ptr [g_tapeText0Y],AL
    mov byte ptr [g_tapeRenderMode],DL
    sub AL,byte ptr [g_tapeCursorBackShift]
    mov byte ptr [g_tapeRenderX],AL
    shl DL,1h
    sub DH,DH
    mov DI,DX
loc_21a7_01a1:
    mov AL,byte ptr [g_tapeTickPitch]
    sub byte ptr [g_tapeText0Y],AL
    mov AX,[g_altTapeTickStep]
    mov [g_tapeText0X],AX
    cmp DI,28h
    jc loc_21a7_01c2
    sub DI,DI
    dec byte ptr [g_tapePageCounter]
    mov AX,[g_tapeTickPitch]
    sub word ptr [g_tapeRenderX],AX
    jmp loc_21a7_01a1
loc_21a7_01c2:
    mov AL,byte ptr [DI+offset DGROUP:g_tapeDigitStrip+0A9h]
    mov [g_tapeDigitStrip],AL
    mov BX,offset DGROUP:g_tapeDigitStrip
    push DI
    call far ptr _gfx_fillDirty
    pop DI
    inc DI
    inc DI
    dec byte ptr [g_tapePageCounter]
    jz loc_21a7_022a
    cmp DI,14h
    jc loc_21a7_01a1
    mov DI,2h
    jmp loc_21a7_01f9
    db 90h
loc_21a7_01e6:
    add AX,word ptr [g_tapeOriginX]
    mov [g_tapeText0Y],AX
    mov byte ptr [g_tapeRenderMode],2h
    sub AL,byte ptr [g_tapeCursorBackShift]
    mov byte ptr [g_tapeRenderX],AL
loc_21a7_01f9:
    mov AL,byte ptr [g_tapeTickPitch]
    sub byte ptr [g_tapeText0Y],AL
    mov AX,[g_altTapeTickStep]
    mov [g_tapeText0X],AX
    cmp DI,0h
    jnz loc_21a7_0211
    mov BX,offset DGROUP:g_tapeDigitStrip+4
    jmp loc_21a7_021b
    db 90h
loc_21a7_0211:
    mov AX,word ptr [DI+offset DGROUP:g_tapeDigitStrip+0A8h]
    mov [g_altLabelBuf],AX
    mov BX,offset DGROUP:g_altLabelBuf
loc_21a7_021b:
    push DI
    call far ptr _gfx_fillDirty
    pop DI
    inc DI
    inc DI
    dec byte ptr [g_tapePageCounter]
    jnz loc_21a7_01f9
loc_21a7_022a:
    mov SI,2h
    mov BX,word ptr [g_tapeRenderX]
    mov CL,byte ptr [_g_halfScaleRender]
    mov DL,byte ptr [g_tapeRenderMode]
    call far ptr _gfx_complexRender
    mov AX,[_g_ourHead]
    sub AX,2000h
    mov DL,AH
    and AX,1F80h
    shl AX,1h
    db 086h, 0C4h ; xchg al,ah
    mov DH,byte ptr [g_headingPixPerDeg]
    mul DH
    shr AX,1h
    shr AX,1h
    shr AX,1h
    shr AX,1h
    shr AX,1h
    shr AX,1h
    mov [g_compassMarkerPhase],AL
    db 086h, 0C4h ; xchg al,ah
    mov AL,[g_headingBase]
    sub AL,AH
    sub AH,AH
    mov [g_compassDrawX],AX
    mov [g_tapeText1X],AX
    sub DH,DH
    shr DX,1h
    shr DX,1h
    and DX,38h
    mov word ptr [g_compassScrollIdx],DX
    mov BX,offset DGROUP:g_compassTapeBuf+132
    add BX,DX
    mov BP,offset DGROUP:g_tapeText1Page
    call far ptr _gfx_blitTransparent
    mov BX,offset DGROUP:g_compassTapeBuf+132
    add word ptr [g_compassScrollIdx],8h
    and word ptr [g_compassScrollIdx],3Fh
    add BX,word ptr [g_compassScrollIdx]
    mov AX,[g_compassDrawX]
    add AX,word ptr [g_headingPixPerDeg]
    mov [g_compassDrawX],AX
    mov [g_tapeText1X],AX
    call far ptr _gfx_copyBlock
    mov BX,offset DGROUP:g_compassTapeBuf+132
    add word ptr [g_compassScrollIdx],8h
    and word ptr [g_compassScrollIdx],3Fh
    add BX,word ptr [g_compassScrollIdx]
    mov AX,[g_compassDrawX]
    add AX,word ptr [g_headingPixPerDeg]
    mov [g_compassDrawX],AX
    mov [g_tapeText1X],AX
    call far ptr _gfx_copyBlock
    mov AX,[g_compassWrapLimit]
    cmp word ptr [g_compassDrawX],AX
    jnc loc_21a7_0351
    mov BX,offset DGROUP:g_compassTapeBuf+132
    add word ptr [g_compassScrollIdx],8h
    and word ptr [g_compassScrollIdx],3Fh
    add BX,word ptr [g_compassScrollIdx]
    mov AX,word ptr [BX]
    mov word ptr [BX+4h],AX
    mov AX,word ptr [BX+2h]
    mov word ptr [BX+6h],AX
    add BX,4h
    mov AX,[g_compassDrawX]
    add AX,word ptr [g_headingPixPerDeg]
    mov [g_compassDrawX],AX
    mov [g_tapeText1X],AX
    call far ptr _gfx_blitVariant
    mov AL,[g_compassMarkerPhase]
    sub AH,AH
    mov DL,byte ptr [g_headingModulus]
    div DL
    db 086h, 0C4h ; xchg al,ah
    sub AH,AH
    test word ptr [_g_ourHead],2000h
    jz loc_21a7_0326
    add AX,word ptr [g_headingWrapOffset]
loc_21a7_0326:
    cmp AX,word ptr [g_headingModulus]
    jl loc_21a7_0330
    sub AX,word ptr [g_headingModulus]
loc_21a7_0330:
    mov DI,AX
    shl DI,1h
    cmp byte ptr [_g_halfScaleRender],1h
    jnz loc_21a7_0342
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+0D8h]
    jmp loc_21a7_0346
    db 90h
loc_21a7_0342:
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+0C4h]
loc_21a7_0346:
    mov [g_tapeSprite0SrcY],AX
    mov BP,offset DGROUP:g_tapeSprite0BufPtr
    call far ptr _gfx_blitCore
loc_21a7_0351:
    cmp byte ptr [_g_halfScaleRender],0h
    jz loc_21a7_035b
    jmp loc_21a7_03dc
loc_21a7_035b:
    mov AX,2Eh
    mov CX,2Eh
    mov BX,60h
    mov DX,0Fh
    call far ptr _gfx_drawLine
    mov AX,112h
    mov CX,112h
    mov BX,60h
    mov DX,0Fh
    call far ptr _gfx_drawLine
    mov AH,8h
    call far ptr _gfx_setDrawColor
    mov AX,2Dh
    mov CX,2Dh
    mov BX,60h
    mov DX,0Fh
    call far ptr _gfx_drawLine
    mov AX,113h
    mov CX,113h
    mov BX,60h
    mov DX,0Fh
    call far ptr _gfx_drawLine
    mov AX,113h
    mov CX,0E8h
    mov BX,0Fh
    mov DX,3h
    call far ptr _gfx_drawLine
    mov AX,0E8h
    mov CX,5Ah
    mov BX,3h
    mov DX,3h
    call far ptr _gfx_drawLine
    mov AX,2Dh
    mov CX,59h
    mov BX,0Fh
    mov DX,3h
    call far ptr _gfx_drawLine
    jmp loc_21a7_045a
    db 90h
loc_21a7_03dc:
    mov AX,67h
    mov CX,67h
    mov BX,60h
    mov DX,3Fh
    call far ptr _gfx_drawLine
    mov AX,0D9h
    mov CX,0D9h
    mov BX,60h
    mov DX,3Fh
    call far ptr _gfx_drawLine
    mov AH,8h
    call far ptr _gfx_setDrawColor
    mov AX,66h
    mov CX,66h
    mov BX,60h
    mov DX,3Fh
    call far ptr _gfx_drawLine
    mov AX,0DAh
    mov CX,0DAh
    mov BX,60h
    mov DX,3Fh
    call far ptr _gfx_drawLine
    mov AX,0D9h
    mov CX,0C4h
    mov BX,3Fh
    mov DX,39h
    call far ptr _gfx_drawLine
    mov AX,0C4h
    mov CX,7Ch
    mov BX,39h
    mov DX,39h
    call far ptr _gfx_drawLine
    mov AX,7Ch
    mov CX,67h
    mov BX,39h
    mov DX,3Fh
    call far ptr _gfx_drawLine
loc_21a7_045a:
    call far ptr _gfx_nop22
    cmp byte ptr [_g_hudDrawnFlag],0h
    jz loc_21a7_046e
    mov BP,offset DGROUP:g_tapeSprite1BufPtr
    call far ptr _gfx_blitCore
loc_21a7_046e:
    mov BX,offset _g_geesLabelBuf
    mov BP,offset DGROUP:g_tapeText3Page
    mov AX,[g_geeReadoutX]
    mov [g_tapeText3X],AX
    call far ptr _gfx_copyBlock
    mov AX,[_g_ourPitch]
    db 03Dh, 000h, 000h ; cmp AX,0 (force imm16 encoding)
    jge loc_21a7_0489
    neg AX
loc_21a7_0489:
    shr AX,1h
    shr AX,1h
    shr AX,1h
    shr AX,1h
    shr AX,1h
    shr AX,1h
    mov BX,168h
    mul BX
    mov AL,AH
    mov AH,DL
    mov BL,28h
    div BL
    mov CH,AL
    mov AL,AH
    sub AH,AH
    mov BH,byte ptr [g_pitchRungVStep]
    mul BH
    mov BX,28h
    mov DX,0h
    div BX
    cmp word ptr [_g_ourPitch],0h
    jge loc_21a7_04c5
    mov AH,byte ptr [g_pitchRungVStep]
    sub AH,AL
    db 086h, 0E0h ; xchg ah,al
loc_21a7_04c5:
    add AL,byte ptr [g_pitchCenterY]
    sub AH,AH
    mov BX,AX
    cmp word ptr [_g_ourPitch],0h
    jge loc_21a7_04d8
    neg CH
    dec CH
loc_21a7_04d8:
    mov AL,CH
    cbw
    db 02Dh, 002h, 000h ; sub AX,2 (force imm16 encoding)
    mov [g_tapeCursorX],AX
    mov DX,AX
    mov CL,5h
    mov DI,0h
    mov SI,DI
    mov CH,0h
loc_21a7_04ec:
    cmp DL,9h
    jz loc_21a7_0504
    jg loc_21a7_0507
    cmp DL,0F7h
    jz loc_21a7_050d
    jl loc_21a7_050a
    cmp DL,0h
    jz loc_21a7_050d
    jg loc_21a7_0564
    jmp loc_21a7_06d2
loc_21a7_0504:
    jmp loc_21a7_061c
loc_21a7_0507:
    jmp loc_21a7_05c0
loc_21a7_050a:
    jmp loc_21a7_0660
loc_21a7_050d:
    mov AX,[g_pitchVtxX0]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh],AX
    mov AX,[g_pitchVtxX1]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0EEh],AX
    mov AX,[g_pitchVtxX2]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F0h],AX
    mov AX,[g_pitchVtxX3]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F2h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Eh],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+160h],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+162h],BX
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh],1h
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CDh],1h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h],DI
    add DI,6h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E9h],DI
    add DI,2h
    add SI,2h
    sub BX,word ptr [g_pitchRungVStep]
    add CH,2h
    inc DL
    dec CL
    jnz loc_21a7_04ec
    jmp loc_21a7_0741
loc_21a7_0564:
    mov AX,[g_pitchVtxX0]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0EEh],AX
    mov AX,[g_pitchVtxX3]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F0h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F2h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Eh],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+160h],BX
    mov AX,BX
    db 005h, 005h, 000h ; add AX,5 (force imm16 encoding)
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+162h],AX
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh],3h
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CDh],0h
    add DI,2h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h],DI
    add DI,2h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E9h],DI
    add DI,4h
    add SI,2h
    sub BX,word ptr [g_pitchRungVStep]
    add CH,3h
    inc DL
    dec CL
    jnz loc_21a7_05bd
    jmp loc_21a7_0741
loc_21a7_05bd:
    jmp loc_21a7_04ec
loc_21a7_05c0:
    mov AX,[g_pitchVtxX0]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0EEh],AX
    mov AX,[g_pitchVtxX3]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F0h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F2h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Eh],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+160h],BX
    mov AX,BX
    db 02Dh, 005h, 000h ; sub AX,5 (force imm16 encoding)
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+162h],AX
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh],3h
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CDh],0h
    add DI,2h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h],DI
    add DI,2h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E9h],DI
    add DI,4h
    add SI,2h
    sub BX,word ptr [g_pitchRungVStep]
    add CH,3h
    inc DL
    dec CL
    jnz loc_21a7_0619
    jmp loc_21a7_0741
loc_21a7_0619:
    jmp loc_21a7_04ec
loc_21a7_061c:
    mov AX,[g_pitchVtxX0]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh],AX
    mov AX,[g_pitchVtxX3]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0EEh],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Eh],BX
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh],1h
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CDh],0h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h],DI
    add DI,2h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E9h],DI
    add DI,2h
    add SI,2h
    sub BX,word ptr [g_pitchRungVStep]
    add CH,1h
    inc DL
    dec CL
    jnz loc_21a7_065d
    jmp loc_21a7_0741
loc_21a7_065d:
    jmp loc_21a7_04ec
loc_21a7_0660:
    mov AX,[g_pitchVtxX0]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0EEh],AX
    mov AX,[g_pitchVtxX1]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F0h],AX
    mov AX,[g_pitchVtxX2]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F2h],AX
    mov AX,[g_pitchVtxX3]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F4h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F6h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Eh],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+160h],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+162h],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+164h],BX
    mov AX,BX
    db 005h, 005h, 000h ; add AX,5 (force imm16 encoding)
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+166h],AX
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh],2h
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CDh],2h
    add DI,2h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h],DI
    add DI,6h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E9h],DI
    add DI,4h
    add SI,2h
    sub BX,word ptr [g_pitchRungVStep]
    add CH,4h
    inc DL
    dec CL
    jnz loc_21a7_06cf
    jmp loc_21a7_0741
    db 90h
loc_21a7_06cf:
    jmp loc_21a7_04ec
loc_21a7_06d2:
    mov AX,[g_pitchVtxX0]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0EEh],AX
    mov AX,[g_pitchVtxX1]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F0h],AX
    mov AX,[g_pitchVtxX2]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F2h],AX
    mov AX,[g_pitchVtxX3]
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F4h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0F6h],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Eh],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+160h],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+162h],BX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+164h],BX
    mov AX,BX
    db 02Dh, 005h, 000h ; sub AX,5 (force imm16 encoding)
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch],AX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+166h],AX
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh],2h
    mov byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CDh],2h
    add DI,2h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h],DI
    add DI,6h
    mov word ptr [SI+offset DGROUP:g_compassTapeBuf+1E9h],DI
    add DI,4h
    add SI,2h
    sub BX,word ptr [g_pitchRungVStep]
    add CH,4h
    inc DL
    dec CL
    jz loc_21a7_0741
    jmp loc_21a7_04ec
loc_21a7_0741:
    mov byte ptr [g_tapeChar],CH
    sub DI,2h
    mov BX,word ptr [_g_ourRoll]
    neg BX
    add BX,4000h
    call far ptr lookupSineFar
    mov BP,BX
    mov BX,word ptr [_g_ourRoll]
    neg BX
    call far ptr lookupSineFar
loc_21a7_0764:
    mov AX,BP
    imul word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh]
    shl AX,1h
    rcl DX,1h
    mov SI,DX
    mov AX,BP
    imul word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch]
    push BX
    push CX
    mov BX,AX
    mov CX,DX
    shl AX,1h
    rcl DX,1h
    add AX,BX
    adc DX,CX
    sar DX,1h
    pop CX
    pop BX
    mov CX,DX
    mov AX,BX
    imul word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch]
    shl AX,1h
    rcl DX,1h
    sub SI,DX
    mov AX,BX
    imul word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh]
    push BX
    push CX
    mov BX,AX
    mov CX,DX
    shl AX,1h
    rcl DX,1h
    add AX,BX
    adc DX,CX
    sar DX,1h
    pop CX
    pop BX
    add CX,DX
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh],SI
    mov word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch],CX
    sub DI,2h
    jns loc_21a7_0764
    push word ptr [_g_clipMaxX]
    push word ptr [_g_clipMaxY]
    cmp byte ptr [_ladderGeeFlag],0h
    jnz loc_21a7_07cf
    jmp loc_21a7_0993
loc_21a7_07cf:
    mov AH,7h
    cmp byte ptr [_gfxModeUnset],0h
    jz loc_21a7_07da
    mov AH,0h
loc_21a7_07da:
    call far ptr _gfx_setDrawColor
    mov AX,[g_pitchBlitOfs]
    call far ptr _gfx_setBlitOffsetReg
    mov AX,[g_pitchClipMaxX]
    mov [_g_clipMaxX],AX
    mov AX,[g_pitchClipMaxY]
    mov [_g_clipMaxY],AX
    mov DI,0h
    mov SI,DI
    mov byte ptr [g_tapeColumn],0h
loc_21a7_07fd:
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh]
    add AX,word ptr [g_pitchDrawX]
    mov [_g_lineX1],AX
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch]
    add AX,word ptr [g_pitchDrawY]
    mov word ptr [_g_lineY1],AX
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+0EEh]
    add AX,word ptr [g_pitchDrawX]
    mov [_g_lineX2],AX
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+15Eh]
    add AX,word ptr [g_pitchDrawY]
    mov word ptr [_g_lineY2],AX
    push DI
    push SI
    call far ptr clipLineFar
    pop SI
    pop DI
    add DI,2h
    inc byte ptr [g_tapeColumn]
    dec byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh]
    jnz loc_21a7_07fd
    add DI,2h
    inc SI
    cmp byte ptr [SI+offset DGROUP:g_compassTapeBuf+1CCh],0h
    jnz loc_21a7_084b
    inc SI
loc_21a7_084b:
    mov BL,byte ptr [g_tapeChar]
    cmp byte ptr [g_tapeColumn],BL
    jl loc_21a7_07fd
    call far ptr _gfx_nop22
    add word ptr [g_tapeCursorX],0Bh
    mov SI,0h
    mov word ptr [g_tapeSegmentCount],5h
    mov BP,offset DGROUP:g_tapeText2Page
    mov AX,[_g_ourRoll]
    shr AH,1h
    shr AH,1h
    db 086h, 0E0h ; xchg ah,al
    sub AH,AH
    mov DI,AX
    shl DI,1h
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets]
    mov [g_tapeRollOfsA0],AX
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets+80h]
    mov [g_tapeRollOfsA1],AX
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets+100h]
    mov [g_tapeRollOfsA2],AX
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets+180h]
    mov [g_tapeRollOfsA3],AX
    mov AX,[_g_ourRoll]
    add AH,80h
    shr AH,1h
    shr AH,1h
    db 086h, 0E0h ; xchg ah,al
    sub AH,AH
    mov DI,AX
    shl DI,1h
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets]
    mov [g_tapeRollOfsB0],AX
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets+80h]
    mov [g_tapeRollOfsB1],AX
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets+100h]
    mov [g_tapeRollOfsB2],AX
    mov AX,word ptr [DI+offset DGROUP:g_rungLabelOffsets+180h]
    mov [g_tapeRollOfsB3],AX
loc_21a7_08c4:
    mov DI,word ptr [g_tapeCursorX]
    shl DI,1h
    shl DI,1h
    mov AX,word ptr [DI+offset DGROUP:g_pitchLabelTable]
    mov [g_tapeDrawStr],AX
    mov AX,word ptr [DI+offset DGROUP:g_pitchLabelTable+2h]
    mov [g_tapeDrawStrY],AX
    mov BX,DI
    mov DI,word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h]
    and DI,0FFh
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh]
    cmp BX,2Ch
    jge loc_21a7_08f4
    add AX,word ptr [g_tapeRollOfsB2]
    jmp loc_21a7_08f8
    db 90h
loc_21a7_08f4:
    add AX,word ptr [g_tapeRollOfsB0]
loc_21a7_08f8:
    add AX,word ptr [g_pitchLabelX]
    mov [g_tapeText2X],AX
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch]
    cmp DI,2Ch
    jge loc_21a7_090f
    add AX,word ptr [g_tapeRollOfsB3]
    jmp loc_21a7_0913
    db 90h
loc_21a7_090f:
    add AX,word ptr [g_tapeRollOfsB1]
loc_21a7_0913:
    add AX,word ptr [g_pitchLabelY]
    mov [g_tapeText2Y],AX
    mov BX,offset DGROUP:g_tapeDrawStr
    push SI
    call far ptr _gfx_drawStringUnclipped
    pop SI
    inc SI
    mov DI,word ptr [g_tapeCursorX]
    shl DI,1h
    shl DI,1h
    mov AX,word ptr [DI+offset DGROUP:g_pitchLabelTable]
    mov [g_tapeDrawStr],AX
    mov AX,word ptr [DI+offset DGROUP:g_pitchLabelTable+2h]
    mov [g_tapeDrawStrY],AX
    mov BX,DI
    mov DI,word ptr [SI+offset DGROUP:g_compassTapeBuf+1E8h]
    and DI,0FFh
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+0ECh]
    cmp BX,2Ch
    jge loc_21a7_0955
    add AX,word ptr [g_tapeRollOfsA2]
    jmp loc_21a7_0959
    db 90h
loc_21a7_0955:
    add AX,word ptr [g_tapeRollOfsA0]
loc_21a7_0959:
    add AX,word ptr [g_pitchLabelX]
    mov [g_tapeText2X],AX
    mov AX,word ptr [DI+offset DGROUP:g_compassTapeBuf+15Ch]
    cmp DI,2Ch
    jge loc_21a7_0970
    add AX,word ptr [g_tapeRollOfsA3]
    jmp loc_21a7_0974
    db 90h
loc_21a7_0970:
    add AX,word ptr [g_tapeRollOfsA1]
loc_21a7_0974:
    add AX,word ptr [g_pitchLabelY]
    mov [g_tapeText2Y],AX
    mov BX,offset DGROUP:g_tapeDrawStr
    push SI
    call far ptr _gfx_drawStringUnclipped
    pop SI
    inc SI
    inc word ptr [g_tapeCursorX]
    dec word ptr [g_tapeSegmentCount]
    jz loc_21a7_0993
    jmp loc_21a7_08c4
loc_21a7_0993:
    pop word ptr [_g_clipMaxY]
    pop word ptr [_g_clipMaxX]
    call far ptr _gfx_setBlitOffset3
    ret

drawInstrumentGauges endp

; setupInstrumentLayout - display configuration setup
    PUBLIC setupInstrumentLayout
setupInstrumentLayout proc near
    mov ax, _gfxBufSeg
    mov g_tapeSprite0BufPtr, ax
    mov g_tapeSprite1BufPtr, ax
    mov g_tapeSprite2BufPtr, ax
    mov g_tapeSprite3BufPtr, ax
    mov _g_halfScaleRender, 0
updateInstrumentLayout:
    cmp _g_halfScaleRender, 1
    jz short loc_2242F
    jmp loc_22545
loc_2242F:
    mov ax, 64h
    mov g_tapeOriginX, ax
    mov al, 8
    mov g_tapeCursorBackShift, al
    mov ax, 0Ah
    mov g_tapeTickPitch, ax
    mov al, 0
    mov g_tapeScaleShift, al
    mov ax, 66h
    mov g_speedTapeTickStep, ax
    mov ax, 0CCh
    mov g_altTapeTickStep, ax
    mov al, 88h
    mov g_headingBase, al
    mov ax, 12h
    mov g_headingPixPerDeg, ax
    mov ax, 0AFh
    mov g_compassWrapLimit, ax
    mov ax, 4
    mov g_headingModulus, ax
    mov ax, 2
    mov g_headingWrapOffset, ax
    mov ax, 0FFE9h
    mov g_pitchVtxX0, ax
    mov ax, 0FFF8h
    mov g_pitchVtxX1, ax
    mov ax, 9
    mov g_pitchVtxX2, ax
    mov ax, 17h
    mov g_pitchVtxX3, ax
    mov ax, 1Ah
    mov g_pitchRungVStep, ax
    mov al, 34h
    mov g_pitchCenterY, al
    mov ax, 1Fh
    mov g_pitchDrawX, ax
    mov ax, 0Dh
    mov g_pitchDrawY, ax
    mov ax, 50h
    mov g_pitchLabelY, ax
    mov ax, 9Fh
    mov g_pitchLabelX, ax
    call far ptr _gfx_getPresetOffset1
    mov g_pitchBlitOfs, ax
    mov ax, 42h
    mov g_pitchClipMaxX, ax
    mov ax, 25h
    mov g_pitchClipMaxY, ax
    mov ax, 6Ch
    mov g_geeReadoutX, ax
    mov ax, 44h
    mov g_tapeText0ClipTop, ax
    mov ax, 60h
    mov g_tapeText0ClipBottom, ax
    mov ax, 2
    mov g_tapeText0Font, ax
    mov g_tapeText1Font, ax
    mov g_tapeText2Font, ax
    mov g_tapeText3Font, ax
    mov ax, 3Bh
    mov g_tapeText1Y, ax
    mov ax, 82h
    mov g_tapeText1ClipX1, ax
    mov ax, 0BCh
    mov g_tapeText1ClipX2, ax
    mov ax, 93h
    mov g_tapeSprite1SrcX, ax
    mov ax, 14h
    mov g_tapeSprite1SrcY, ax
    mov ax, 99h
    mov g_tapeSprite1DstX, ax
    mov ax, 4Ch
    mov g_tapeSprite1DstY, ax
    mov ax, 0Dh
    mov g_tapeSprite1Width, ax
    mov ax, 9
    mov g_tapeSprite1Height, ax
    mov ax, 82h
    mov g_tapeSprite0DstX, ax
    mov ax, 40h
    mov g_tapeSprite0DstY, ax
    mov ax, 3Bh
    mov g_tapeSprite0Width, ax
    mov ax, 2
    mov g_tapeSprite0Height, ax
    mov ax, 44h
    mov g_tapeText2ClipTop, ax
    mov ax, 7Fh
    mov g_tapeText2ClipX1, ax
    mov ax, 0C3h
    mov g_tapeText2ClipX2, ax
    mov ax, 3Fh
    mov g_tapeText3Y, ax
    retn
loc_22545:
    mov ax, 5Eh
    mov g_tapeOriginX, ax
    mov al, 11h
    mov g_tapeCursorBackShift, al
    mov ax, 14h
    mov g_tapeTickPitch, ax
    mov al, 1
    mov g_tapeScaleShift, al
    mov ax, 31h
    mov g_speedTapeTickStep, ax
    mov ax, 0FFh
    mov g_altTapeTickStep, ax
    mov al, 6Dh
    mov g_headingBase, al
    mov ax, 2Dh
    mov g_headingPixPerDeg, ax
    mov ax, 0F8h
    mov g_compassWrapLimit, ax
    mov ax, 0Ah
    mov g_headingModulus, ax
    mov ax, 5
    mov g_headingWrapOffset, ax
    mov ax, 0FFC4h
    mov g_pitchVtxX0, ax
    mov ax, 0FFF1h
    mov g_pitchVtxX1, ax
loc_22590:
    mov ax, 10h
loc_22593:
    mov g_pitchVtxX2, ax
loc_22596:
    mov ax, 3Ch
loc_22599:
    mov g_pitchVtxX3, ax
    mov ax, 34h
    mov g_pitchRungVStep, ax
    mov al, 68h
    mov g_pitchCenterY, al
    mov ax, 4Fh
    mov g_pitchDrawX, ax
    mov ax, 24h
    mov g_pitchDrawY, ax
    mov ax, 38h
    mov g_pitchLabelY, ax
    mov ax, 9Fh
    mov g_pitchLabelX, ax
loc_225BF:
    call far ptr _gfx_getPresetOffset2
loc_225C4:
    mov g_pitchBlitOfs, ax
loc_225C7:
    mov ax, 0A0h
    mov g_pitchClipMaxX, ax
    mov ax, 4Ch
    mov g_pitchClipMaxY, ax
    mov ax, 3Ch
    mov g_geeReadoutX, ax
    mov ax, 1Ah
    mov g_tapeText0ClipTop, ax
    mov ax, 56h
    mov g_tapeText0ClipBottom, ax
    mov ax, 0
    mov g_tapeText0Font, ax
    mov g_tapeText1Font, ax
    mov g_tapeText2Font, ax
    mov g_tapeText3Font, ax
    mov ax, 0Ah
    mov g_tapeText1Y, ax
    mov ax, 5Ah
    mov g_tapeText1ClipX1, ax
    mov ax, 0E6h
    mov g_tapeText1ClipX2, ax
    mov ax, 82h
    mov g_tapeSprite1SrcX, ax
    mov ax, 26h
    mov g_tapeSprite1SrcY, ax
    mov ax, 93h
    mov g_tapeSprite1DstX, ax
    mov ax, 30h
    mov g_tapeSprite1DstY, ax
    mov ax, 19h
    mov g_tapeSprite1Width, ax
    mov ax, 0Fh
    mov g_tapeSprite1Height, ax
    mov ax, 5Ah
    mov g_tapeSprite0DstX, ax
    mov ax, 10h
    mov g_tapeSprite0DstY, ax
    mov ax, 8Dh
    mov g_tapeSprite0Width, ax
    mov ax, 3
    mov g_tapeSprite0Height, ax
    mov ax, 14h
    mov g_tapeText2ClipTop, ax
    mov ax, 4Eh
    mov g_tapeText2ClipX1, ax
    mov ax, 0F1h
    mov g_tapeText2ClipX2, ax
    mov ax, 10h
    mov g_tapeText3Y, ax
    retn
setupInstrumentLayout endp

JOYSTICK_TEXT ENDS
END
