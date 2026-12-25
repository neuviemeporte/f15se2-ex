; dosmem.asm - DOS memory allocation
.8086
.MODEL SMALL

PUBLIC _dos_alloc
PUBLIC _dos_free

.CODE

; int dos_alloc(unsigned size), returns the segment
; BUGFIX: errors aren't reported, the error code is returned as if it were a segment
_dos_alloc proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    mov ah, 48h
    mov bx, [bp+4]
    shr bx, 1
    shr bx, 1
    shr bx, 1
    shr bx, 1
    test word ptr [bp+4], 0Fh
    jz short allocAligned
    inc bx
allocAligned:
    int 21h
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_dos_alloc endp

; int dos_free(int segment), returns 0 or the error code
_dos_free proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    mov ah, 49h
    mov bx, [bp+4]
    mov es, bx
    int 21h
    jc short freeFailed
    mov ax, 0
freeFailed:
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_dos_free endp

END
