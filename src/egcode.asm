.8086
DOSSEG
.MODEL SMALL

EXTRN _waitForKeyPress:PROC
EXTRN _renderFrame:PROC
EXTRN _renderHudFrame:PROC
EXTRN _drawInstrumentGaugesFar:PROC
EXTRN _setDrawColor:PROC
EXTRN _drawFuelGauge:PROC
EXTRN _fillRectBoth:PROC
EXTRN _strupr:PROC
EXTRN _strlen:PROC
EXTRN __aNlshl:PROC
EXTRN __aNlshr:PROC


EXTRN _drawStringBothPages:PROC

drawFuelGauge equ _drawFuelGauge
waitForKeyPress equ _waitForKeyPress

; ---------------------------------------------------------------------------

SREGS		struc ;	(sizeof=0x8, align=0x2,	copyof_10) ; XREF: load15Flt3d3/r
					; load3D3/r
_es		dw ?
_cs		dw ?
_ss		dw ?
_ds		dw ?			; XREF:	load3D3+13E/r load3D3+399/r ...
SREGS		ends

; ---------------------------------------------------------------------------

ViewSnapshot		struc ;	(sizeof=0x10, mappedto_11) ; XREF: dseg:g_viewSnapshotRing/r
field_0		dd ?			; XREF:	stepFlightModel+1198/w
					; stepFlightModel+119C/w
field_4		dd ?			; XREF:	stepFlightModel+11A7/w
					; stepFlightModel+11AB/w
field_8		dw ?			; XREF:	stepFlightModel+11B2/w
field_A		dw ?			; XREF:	stepFlightModel+117F/w
					; stepFlightModel+121D/r
field_C		dw ?			; XREF:	stepFlightModel+1186/w
					; stepFlightModel+1227/r
field_E		dw ?			; XREF:	stepFlightModel+118D/w
ViewSnapshot		ends

; ---------------------------------------------------------------------------

Projectile		struc ;	(sizeof=0x18, mappedto_12) ; XREF: dseg:g_projectiles/r
field_0		dw ?
field_2		dw ?
field_4		dw ?
field_6		dw ?
field_8		dw ?			; heading
field_A		dw ?			; pitch
field_C		dw ?			; bank
field_E		dw ?
field_10	db 8 dup(?)
Projectile		ends

; ---------------------------------------------------------------------------

SimObject		struc ;	(sizeof=0x24, mappedto_13) ; XREF: dseg:stru_3B208/r
field_0		dw ?
field_2		dd ?
field_6		dd ?
field_A		db 26 dup(?)		; XREF:	updateFrame+DA8/r	updateFrame+DB0/r	...
SimObject		ends

; ---------------------------------------------------------------------------

MapTarget		struc ;	(sizeof=0x10, mappedto_14) ; XREF: dseg:g_mapTargets.targets/r
field_0		dw ?			; XREF:	updateTracerParticles+60/r findWaypointFeatures+60/r ...
field_2		dw ?			; XREF:	updateTracerParticles+68/r findWaypointFeatures+40/r ...
field_4		dw ?
field_6		dw ?			; XREF:	updateFrame+D7F/r
					; stepFlightModel+6C/r	...
field_8		db 4 dup(?)		; XREF:	updateFrame+D77/r
field_C		dw ?			; XREF:	placeString+A/r	placeString+43/r ...
field_E		dw ?
MapTarget		ends

; ---------------------------------------------------------------------------

Waypoint	struc ;	(sizeof=0x4, mappedto_15) ; XREF: dseg:waypoints/r
field_0		dw ?
field_2		dw ?
Waypoint	ends

; ---------------------------------------------------------------------------

Missile		struc ;	(sizeof=0x1A, mappedto_16) ; XREF: dseg:missiles/r
field_0		db 10 dup(?)		; string(C)
field_A		db 12 dup(?)		; string(C)
field_16	dw ?
field_18	dw ?
Missile		ends

; ---------------------------------------------------------------------------

Sam		struc ;	(sizeof=0x12, mappedto_17) ; XREF: dseg:sams/r
field_0		db 8 dup(?)		; string(C)
field_8		dw ?
field_A		dw ?
field_C		dw ?
field_E		dw ?
field_10	dw ?
Sam		ends

; ---------------------------------------------------------------------------

MissileSpec	struc ;	(sizeof=0x4, mappedto_18) ; XREF: dseg:missleSpec/r
weaponIdx		dw ?
ammo		dw ?
MissileSpec	ends

; ---------------------------------------------------------------------------

struc_9		struc ;	(sizeof=0x8, mappedto_19) ; XREF: dseg:stru_33402/r
field_0		dw ?
field_2		dw ?
field_4		dw ?
field_6		dw ?
struc_9		ends

; ---------------------------------------------------------------------------

; enum enum_1, mappedto_2
DOS_SET_IRQH	 = 25h
PORT_PIT_TIME0	 = 40h
PORT_PIT_CNTRL	 = 43h

; ---------------------------------------------------------------------------

; enum Pointers, mappedto_3
COMM_GFXOVL_SEG	 = 1Ah
COMM_SNDOVL_SEG	 = 1Ch
COMM_MISCOVL_SEG  = 1Eh
COMM_GFXBUF_PTR	 = 20h
COMM_HERC_FLAG	 = 24h
COMM_SETUP_DONE_OFFSET	= 26h
COMM_SETUP_GFXMODE_OFFSET  = 30h
COMM_UNK7	 = 38h ; weaponType
COMM_JOYDATA_OFF  = 48h
COMM_USEJOY_OFF	 = 72h
COMM_GFXMODE_OFFSET  = 78h
COMM_WORLDBUF	 = 7Ah
OFF_IACA_START	 = 4F0h
COMM_GAMEDATA_OFFSET  =	120Eh

; ---------------------------------------------------------------------------

; enum Interrupt, mappedto_4
IRQ_CBREAK	 = 1Bh

; ---------------------------------------------------------------------------

; enum Game, mappedto_5
GAMEDATA_THEATER  = 38h
GAMEDATA_DIFFICULTY  = 3Eh
GAMEDATA_FLIGHT_REALISM	 = 40h

; ---------------------------------------------------------------------------

; enum Misc, mappedto_6
WAYPT_PRIMARY	 = 1
WAYPT_SECONDARY	 = 2
WAYPT_BASE	 = 3
IRQ_VIDEO	 = 10h
OVL_HDR_CODESEG	 = 18h
OVL_HDR_FIRSTIDX  = 1Ch
OVL_HDR_SLOTCOUNT  = 22h
OVL_HDR_FIRSTPTR  = 24h

; ==============================================================================

; --- data symbols referenced by code (defined in egslots.asm) ---
EXTRN _allocSize:WORD
EXTRN _g_horizonGroundColor:BYTE
EXTRN _gfx_drawString:PROC
EXTRN _g_viewMode:WORD
EXTRN _g_modelStreamPtr:WORD
EXTRN _g_modelWideVtxFlag:BYTE
EXTRN _g_vtxSignMaskLo:WORD
EXTRN _g_vtxSignMaskHi:WORD
EXTRN _g_nightMode:WORD
EXTRN _g_hudVisible:WORD
EXTRN _g_hudBottomY:WORD
EXTRN aF15dgtl_bin:BYTE
EXTRN _g_dacGroundPaletteSrc:BYTE
g_dacGroundPaletteSrc EQU _g_dacGroundPaletteSrc
EXTRN _g_frameSyncPending:BYTE
EXTRN _g_missionEndedFlag:BYTE
EXTRN _dacValues:BYTE
dacValues EQU _dacValues
g_dacGroundPalette EQU _dacValues + 30h
EXTRN _dacValues1:BYTE
dacValues1 EQU _dacValues1
EXTRN f15dgtlAddr:WORD
EXTRN _gfx_dacAnimate:PROC
EXTRN _gfx_getFreeMem:PROC
EXTRN _gfx_getRowOffset:PROC
EXTRN _otherDacValues:BYTE
otherDacValues EQU _otherDacValues
; LZW pic dictionary base: overlaid scratch region migrated to egdata.c
; (struct VtxScratch vtxScratch). word_3424C/3424E are the dict value/increment
; fields at the region base; see struct.h and egseg1.asm.
EXTRN _vtxScratch:word
word_3424E equ _vtxScratch+2h
EXTRN g_sineTableBase:WORD
EXTRN g_sineTableDelta:WORD
EXTRN _g_angleLut:WORD

PUBLIC _setupDac
PUBLIC _runGameLoop
PUBLIC gameMainLoop
PUBLIC _loadF15DgtlBin
PUBLIC _fixedMulQ14
PUBLIC _sine
PUBLIC _drawCenteredLabelBox
PUBLIC _cosine

.CODE ;seg000 segment byte public 'CODE' use16
; ------------------------------seg000:0x299------------------------------
    nop
; ------------------------------seg000:0x2e2------------------------------
_loadF15DgtlBin proc near
    call far ptr _gfx_getFreeMem
    mov bx, ax
    sub bx, 2
    cmp bx, 0FFFh
    jbe short loc_102F5
    mov bx, 0FFFh
loc_102F5:
    mov _allocSize, bx
    mov ah, 48h
    int 21h ;DOS - 2+ - ALLOCATE MEMORY
    mov f15dgtlAddr, ax
    sub cx, cx
    mov es, cx
    mov es:4FEh, ax
    mov ah, 3Dh
    mov al, 0
    mov dx, offset aF15dgtl_bin ;"F15DGTL.BIN"
    int 21h ;DOS - 2+ - OPEN DISK FILE WITH HANDLE
    mov bx, ax
    mov cx, _allocSize
    shl cx, 1
    shl cx, 1
    shl cx, 1
    shl cx, 1
    push ds
    mov ax, f15dgtlAddr
    mov ds, ax
    mov dx, 0
    mov ah, 3Fh
    int 21h ;DOS - 2+ - READ FROM FILE WITH HANDLE
    pop ds
    push ax
    mov ah, 3Eh
    int 21h ;DOS - 2+ - CLOSE A FILE WITH HANDLE
    pop ax
    retn
_loadF15DgtlBin endp
; ------------------------------seg000:0x720------------------------------
EXTRN _updateFrame:NEAR
updateFrame equ _updateFrame
; ------------------------------seg000:0x21c4------------------------------
    nop
; ------------------------------seg000:0x21c9------------------------------
; _render3DView - now in C (egame2.c)
; _loadColorPalette - now in C (egame2.c)
; ------------------------------seg000:0x345e------------------------------
    nop
; ------------------------------seg000:0x34ac------------------------------


; ------------------------------seg000:0x39aa------------------------------
; rasterize3DWorld reconstructed in C (eg3dmap.c)
; ------------------------------seg000:0x3a90------------------------------
; raw bytes for unlabeled code between 0x3aa1 and 0x3aee
; --- two far-pointer readers (decoded from raw bytes; originally @0x3aa1) ---
loc_3aa1:                       ; dword reader, advances _g_modelStreamPtr by 4
    cmp byte ptr [_g_modelWideVtxFlag], 0
    jz  short loc_3ad1
    mov bx, [_g_modelStreamPtr]
    add word ptr [_g_modelStreamPtr], 4
    mov es, [_g_modelStreamPtr+2]
    mov ax, es:[bx]
    mov dx, es:[bx+2h]
    and ax, [_g_vtxSignMaskLo]
    and dx, [_g_vtxSignMaskHi]
    or  dx, ax
    jz  short loc_3acd
    mov ax, 1
    retn
    nop
loc_3acd:
    sub ax, ax
    retn
    nop
loc_3ad1:                       ; word reader, advances _g_modelStreamPtr by 2
    mov bx, [_g_modelStreamPtr]
    add word ptr [_g_modelStreamPtr], 2
    mov es, [_g_modelStreamPtr+2]
    mov ax, es:[bx]
    and ax, [_g_vtxSignMaskLo]
    retn
    nop

; ------------------------------seg000:0x3aa6------------------------------
    nop
    nop
    nop
; ------------------------------seg000:0x3aee------------------------------
_setupDac proc near
    mov ax, ds
    mov es, ax
    mov bx, 10h
    mov cx, 50h
    mov dx, offset dacValues1
    mov ax, 1012h
    int 10h ;- VIDEO - SET BLOCK OF DAC REGISTERS (EGA, VGA/MCGA)
    cmp _g_horizonGroundColor, 2
    jz short loc_13B16
    mov cx, 30h
    push si
    push di
    mov si, offset g_dacGroundPaletteSrc
    mov di, offset g_dacGroundPalette
    rep movsb
    pop di
    pop si
loc_13B16:
    mov dx, offset dacValues
    cmp _g_nightMode, 0
    jz short loc_13B23
    mov dx, offset otherDacValues
loc_13B23:
    mov bx, 60h
    mov cx, 0A0h
    mov ax, 1012h
    int 10h ;- VIDEO - SET BLOCK OF DAC REGISTERS (EGA, VGA/MCGA)
    retn
_setupDac endp
; ------------------------------seg000:0x3b2f------------------------------
fixedMulQ14 proc near
_fixedMulQ14:
    mov BX,SP
    mov AX,word ptr SS:[BX + 2h]
    imul word ptr SS:[BX + 4h]
    shl AX,1h
    rcl DX,1h
    shl AX,1h
    adc DX,0h
    mov AX,DX
    ret
fixedMulQ14 endp
; ------------------------------seg000:0x3b86------------------------------
cosine proc near
    mov BX,SP
    mov BX,word ptr SS:[BX + 2h]
    add BX,4000h
    call sineLookup
    mov AX,BX
    ret
cosine endp
_cosine equ cosine
; ------------------------------seg000:0x3b96------------------------------
sine proc near
_sine:
    mov BX,SP
    mov BX,word ptr SS:[BX + 2h]
    call sineLookup
    mov AX,BX
    ret
sine endp
; ------------------------------seg000:0x3ba2------------------------------
sineLookup proc near
    mov DL,BL
    sub DH,DH
    mov BL,BH
    mov BH,DH
    shl BX,1h
    mov AX,word ptr [BX + offset g_sineTableDelta]
    mov BX,word ptr [BX + offset g_sineTableBase]
    sub AX,BX
    imul DX
    mov DH,DL
    mov DL,AH
    shl AL,1h
    adc BX,DX
    ret
sineLookup endp
; ------------------------------seg000:0x3bc1------------------------------
PUBLIC sineLookup
PUBLIC lookupSine
PUBLIC lookupCosine
PUBLIC lookupSineFar
PUBLIC lookupCosineFar
lookupSineFar proc far
    call lookupSine
    retf
lookupSineFar endp
; ------------------------------seg000:0x3bc5------------------------------
lookupCosineFar proc far
    call lookupCosine
    retf
lookupCosineFar endp
; ------------------------------seg000:0x3bc9------------------------------
lookupCosine proc near
    add BX,4000h
lookupCosine endp
; ------------------------------seg000:0x3bcd------------------------------
lookupSine proc near
    mov DL,BL
    sub DH,DH
    mov BL,BH
    mov BH,DH
    shl BX,1h
    mov AX,word ptr [BX + offset _g_angleLut+2]
    mov BX,word ptr [BX + offset _g_angleLut]
    sub AX,BX
    imul DX
    mov DH,DL
    mov DL,AH
    shl AL,1h
    adc BX,DX
    ret
lookupSine endp
; ------------------------------seg000:0x3bec------------------------------
IFDEF DEBUG
    PUBLIC _getRowOffsetHelper
_getRowOffsetHelper proc near
    push bp
    mov bp, sp
    mov di, [bp+4]
    call far ptr _gfx_getRowOffset
    pop bp
    retn
_getRowOffsetHelper endp
ENDIF
; ------------------------------seg000:0x3c3b------------------------------
_runGameLoop proc near
    push bp
    push si
    push di
    push es
    call gameMainLoop
    pop es
    pop di
    pop si
    pop bp
    retn
_runGameLoop endp
; ------------------------------seg000:0x3c47------------------------------
gameMainLoop proc near
    call _renderFrame
    call _renderHudFrame
    cmp _g_viewMode, 0
    jnz short loc_13C59
    call far ptr _drawInstrumentGaugesFar ;call _drawInstrumentGaugesFar
loc_13C59:
    mov bx, 0
    mov ax, _g_hudBottomY
    call far ptr _gfx_dacAnimate
    mov _g_frameSyncPending, 1
    call _stepFlightModel
    call updateFrame
    cmp _g_missionEndedFlag, 0
    jz short gameMainLoop
    retn
gameMainLoop endp
; ------------------------------seg000:0x3c78------------------------------
    nop
; ------------------------------seg000:0x3f72------------------------------
EXTRN _stepFlightModel:NEAR
; ------------------------------seg000:0x606c------------------------------
drawFuelGauge equ _drawFuelGauge
; ------------------------------seg000:0x613b------------------------------
waitForKeyPress equ _waitForKeyPress
; ------------------------------seg000:0x8aa4------------------------------
    nop
; ------------------------------seg000:0x9c83------------------------------

; ------------------------------seg000:0xa030------------------------------
drawCenteredLabelBox proc near
    push BP
    mov BP,SP
    sub SP,6h
    jmp LAB_1000_a0c7
    push word ptr [BP + 6h]
    call _strlen
    add SP,2h
    or AX,AX
    jz LAB_1000_a04d
    cmp word ptr [_g_hudVisible],0h
    jnz LAB_1000_a04f
LAB_1000_a04d:
    jmp LAB_1000_a0c7
LAB_1000_a04f:
    cmp word ptr [BP + 4h],1h
    jnz LAB_1000_a066
    mov word ptr [BP + -2h],18h
    mov word ptr [BP + -6h],60h
    mov word ptr [BP + -4h],70h
    jmp LAB_1000_a075
LAB_1000_a066:
    mov word ptr [BP + -2h],78h
    mov word ptr [BP + -6h],0c7h
    mov word ptr [BP + -4h],68h
LAB_1000_a075:
    sub word ptr [BP + -4h],8h
    mov AX,8h
    push AX
    call _setDrawColor
    add SP,2h
    mov AX,word ptr [BP + -4h]
    db 05h, 04h, 00h ; add AX,4h (force imm16 encoding)
    push AX
    mov AX,word ptr [BP + -6h]
    db 2Dh, 05h, 00h ; sub AX,5h (force imm16 encoding)
    push AX
    push word ptr [BP + -4h]
    mov AX,word ptr [BP + -2h]
    db 05h, 05h, 00h ; add AX,5h (force imm16 encoding)
    push AX
    call _fillRectBoth
    add SP,8h
    mov AX,0bh
    push AX
    push word ptr [BP + -4h]
    push word ptr [BP + 6h]
    call _strlen
    add SP,2h
    shl AX,1h
    mov CX,word ptr [BP + -2h]
    add CX,word ptr [BP + -6h]
    sar CX,1h
    sub CX,AX
    push CX
    push word ptr [BP + 6h]
    call _drawStringBothPages
    add SP,8h
LAB_1000_a0c7:
    mov SP,BP
    pop BP
    ret
drawCenteredLabelBox endp
_drawCenteredLabelBox equ drawCenteredLabelBox
; ------------------------------seg000:0xa139------------------------------
_drawStringCentered proc near
    push BP
    mov BP,SP
    mov BX,word ptr [BP + 4h]
    mov word ptr [BX + 0ch],0h
    mov BX,word ptr [BP + 4h]
    mov AX,word ptr [BP + 8h]
    mov word ptr [BX + 8h],AX
    mov BX,word ptr [BP + 4h]
    mov AX,word ptr [BP + 0ah]
    mov word ptr [BX + 0ah],AX
    mov BX,word ptr [BP + 4h]
    mov AX,word ptr [BP + 0ch]
    mov word ptr [BX + 4h],AX
    push word ptr [BP + 6h]
    call _strlen
    add SP,2h
    push AX
    push word ptr [BP + 6h]
    call _strupr
    add SP,2h
    push AX
    push word ptr [BP + 4h]
    call far ptr _gfx_drawString
    add SP,6h
    mov SP,BP
    pop BP
    ret
_drawStringCentered endp
; ------------------------------seg000:0xa934------------------------------
; cacheScopePanel reconstructed in C (egui.c)
; ------------------------------seg000:0xa962------------------------------
; restoreScopePanel reconstructed in C (egui.c)
; ------------------------------seg000:0xa9bc------------------------------
; captureScopePanel reconstructed in C (egui.c)
; ------------------------------seg000:0xd178------------------------------
; _sinMul - now in C (egame2.c)
; ------------------------------seg000:0xd190------------------------------
; _cosMul - now in C (egame2.c)
; ------------------------------seg000:0xd1a4------------------------------
    nop
    nop
; ------------------------------seg000:0xddc4------------------------------
; These are compiler helper wrappers called by game code
shiftLongLeftInPlace proc near
    push BP
    mov BP,SP
    mov BX,word ptr [BP + 4h]
    mov AX,word ptr [BX]
    mov DX,word ptr [BX + 2h]
    mov CX,word ptr [BP + 6h]
    call __aNlshl
    mov BX,word ptr [BP + 4h]
    mov word ptr [BX],AX
    mov word ptr [BX + 2h],DX
    mov SP,BP
    pop BP
    ret 4h
shiftLongLeftInPlace endp
PUBLIC shiftLongLeftInPlace
shiftLongRightInPlace proc near
    push BP
    mov BP,SP
    mov BX,word ptr [BP + 4h]
    mov AX,word ptr [BX]
    mov DX,word ptr [BX + 2h]
    mov CX,word ptr [BP + 6h]
    call __aNlshr
    mov BX,word ptr [BP + 4h]
    mov word ptr [BX],AX
    mov word ptr [BX + 2h],DX
    mov SP,BP
    pop BP
    ret 4h
shiftLongRightInPlace endp
PUBLIC shiftLongRightInPlace
; ==============================================================================
; NOTE: The first 0x42 bytes of DGROUP (NULL segment) are provided by slibce.lib.
; The seg001 raw binary code uses DGROUP-relative offsets for data access.
; ORG values in _DATA correspond to DGROUP offsets (offset = ORG value).
; _DATA starts at DGROUP:0x42 (after the 0x42-byte NULL segment from the library).
; Therefore the first ORG value used must be >= 0x42.

END
