; egloop.asm - main loop
.8086
EXTRN _drawInstrumentGaugesFar:FAR
EXTRN _gfx_dacAnimate:FAR

_DATA segment word public 'DATA'
EXTRN _g_cameraViewKind:WORD
EXTRN _g_hudBottomY:WORD
EXTRN _g_frameSyncPending:BYTE
EXTRN _g_flightOverFlag:BYTE
_DATA ends
DGROUP group _DATA

_TEXT segment byte public 'CODE'
    assume cs:_TEXT, ds:DGROUP

EXTRN _renderFrame:NEAR
EXTRN _renderHudFrame:NEAR
EXTRN _stepFlightModel:NEAR
EXTRN _updateFrame:NEAR

PUBLIC _runGameLoop
PUBLIC gameMainLoop

; ==== seg000:0x3c3b ====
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
; ==== seg000:0x3c47 ====
gameMainLoop proc near
    call _renderFrame
    call _renderHudFrame
    cmp _g_cameraViewKind, 0
    jnz short loc_13C59
    call far ptr _drawInstrumentGaugesFar
loc_13C59:
    mov bx, 0
    mov ax, _g_hudBottomY
    call far ptr _gfx_dacAnimate
    mov _g_frameSyncPending, 1
    call _stepFlightModel
    call _updateFrame
    cmp _g_flightOverFlag, 0
    jz short gameMainLoop
    retn
gameMainLoop endp

_TEXT ends

END
