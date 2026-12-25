; ovlload.asm - load overlays and connect them to the jump table
;
; Only start.exe loads overlays (LOADER), the other programs get their addresses
; through commData.

.8086
; without .MODEL, because that aligns the code to a word
_DATA segment word public 'DATA'
_DATA ends
DGROUP group _DATA

EXTRN _gfx_allocPage:BYTE ; the first slot of the jump table

IFDEF LOADER
PUBLIC _loadOverlay

ENDIF
PUBLIC savedSp
PUBLIC _setupOverlaySlots
PUBLIC _freeOverlay

_DATA segment

IFDEF LOADER
ovlSeg dw 0
ovlParCnt dw 0
ovlParBlock dw 2 dup(0) ; for DOS: segment to load at, relocation factor
ENDIF
ovlInsaneFlag db 0 ; meant for returning without restoring registers, always 0
IFDEF LOADER
aAlloc1M db 'Allocated 1Mb of space????$'
aDosLied db 'MS-DOS lied to us about how much memory was available$'
aFileNFound db 'Filename not found$'
aEnoughMem db 'Not enough memory to load file$'
aOvlFail db 'Overlay load failed for some reason$'
aOvlOvrrun db 'Overlay has overrun allocated memory$'
aOvlShrink db 'Unable to shrink overlay memory allocation$'
ENDIF
aOvlRel db 'Error releasing overlay memory$'

_DATA ends

_TEXT segment byte public 'CODE'
    assume cs:_TEXT, ds:DGROUP

savedSp dw 0

IFDEF LOADER
; int loadOverlay(const char *filename), returns the segment it is loaded at
_loadOverlay proc near

    push bp
    mov bp, sp
    push di
    push si
    push es
    push ds
    push bp
    mov dx, [bp+4]
    mov ovlInsaneFlag, 0
    jmp short loadSane
    nop
    mov ovlInsaneFlag, 1
loadSane:
    mov ax, DGROUP
    mov es, ax
    push dx
    mov ah, 48h
    mov bx, 0FFFFh
    int 21h
    jb short loadAllocAll
    mov dx, offset DGROUP:aAlloc1M
    mov ah, 9
    int 21h
    jmp ovlExit
loadAllocAll:
    mov ah, 48h
    sub bx, 400h
    mov ovlParCnt, bx
    int 21h
    jnb short loadExec
    mov dx, offset DGROUP:aDosLied
    mov ah, 9
    int 21h
    jmp ovlExit
loadExec:
    mov ovlSeg, ax
    mov ovlParBlock, ax
    mov ovlParBlock+2, ax
    mov bx, offset DGROUP:ovlParBlock
    mov ax, 4B03h
    pop dx
    mov cs:savedSp, sp
    int 21h
    jnb short loadLoaded
    cmp ax, word ptr 2
    jnz short loadNoMem
    mov dx, offset DGROUP:aFileNFound
    mov ah, 9
    int 21h
    jmp ovlExit
loadNoMem:
    cmp ax, word ptr 8
    jnz short loadOther
    mov dx, offset DGROUP:aEnoughMem
    mov ah, 9
    int 21h
    jmp short ovlExit
    nop
loadOther:
    mov dx, offset DGROUP:aOvlFail
    mov ah, 9
    int 21h
    jmp short ovlExit
    nop
loadLoaded:
    mov sp, cs:savedSp
    mov ax, DGROUP
    mov ss, ax
    mov ds, ax
    mov es, ax
    mov ax, ovlSeg
    mov es, ax
    mov di, 1Eh
    mov bx, es:[di]
    shr bx, 1
    shr bx, 1
    shr bx, 1
    shr bx, 1
    mov di, 20h
    mov cx, es:[di]
    shr cx, 1
    shr cx, 1
    shr cx, 1
    shr cx, 1
    add bx, cx
    cmp bx, ovlParCnt
    jbe short loadShrink
    mov dx, offset DGROUP:aOvlOvrrun
    mov ah, 9
    int 21h
    jmp short ovlExit
    nop
loadShrink:
    add bx, 8
    mov ah, 4Ah
    mov cx, ovlSeg
    mov es, cx
    int 21h
    jnb short loadDone
    mov dx, offset DGROUP:aOvlShrink
    mov ah, 9
    int 21h
    jmp short ovlExit
    nop
loadDone:
    mov ax, DGROUP
    mov ds, ax
    mov es, ax
    mov ax, ovlSeg
    cmp ovlInsaneFlag, 0
    jnz short loadRet
    pop bp
    pop ds
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
loadRet:
    ret
ovlExit:
    mov ax, 4C00h
    int 21h
_loadOverlay endp
ENDIF

; void setupOverlaySlots(int segment)
; The overlay's header has the number of its first slot at 1Ch, its code segment
; at 18h, the number of its routines at 22h, and their offsets from 24h on.
_setupOverlaySlots proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push ds
    push bp
    mov dx, [bp+4]
    mov ovlInsaneFlag, 0
    jmp short ovlSane
    nop
    mov ovlInsaneFlag, 1
ovlSane:
    mov es, dx
    mov bx, offset DGROUP:_gfx_allocPage
    mov di, 1Ch
    mov ax, es:[di]
    mov dl, 5
    mul dl
    add bx, ax
    mov di, 22h
    mov cx, es:[di]
    mov si, 24h
    mov di, 18h
    mov di, es:[di]
writeSlots:
    mov ax, es:[si]
    mov [bx+1], ax
    mov [bx+3], di
    add si, 2
    add bx, 5
    loop writeSlots
    cmp ovlInsaneFlag, 0
    jnz short sosExit
    pop bp
    pop ds
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
sosExit:
    ret
_setupOverlaySlots endp

; void freeOverlay(int segment)
_freeOverlay proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push ds
    push bp
    mov ax, [bp+4]
    mov ovlInsaneFlag, 0
    jmp short freeSane
    nop
    mov ovlInsaneFlag, 1
freeSane:
    mov es, ax
    mov ah, 49h
    int 21h
    jae short freeDone
    mov dx, offset DGROUP:aOvlRel
    mov ah, 9
    int 21h
IFDEF LOADER
    jmp ovlExit
ELSE
    jmp short ovlExit
    nop
ENDIF
freeDone:
    cmp ovlInsaneFlag, 0
    jne short freeRet
    pop bp
    pop ds
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
freeRet:
    ret
IFNDEF LOADER
ovlExit:
    mov ax, 4C00h
    int 21h
ENDIF
_freeOverlay endp

_TEXT ends

END
