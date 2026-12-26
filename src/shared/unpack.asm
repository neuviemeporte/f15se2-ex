; unpack.asm - unpack a string from a compressed list
;
; Nothing calls it, but the picture decoder uses its dictionary.
.8086
.MODEL SMALL

PUBLIC picDictionary
PUBLIC _unpackString
PUBLIC lzwDecoderInit
PUBLIC lzwInitDictionary
PUBLIC lzwGetByte
PUBLIC lzwDecodeNext
PUBLIC lzwReadCode

; Not .DATA?, because these are stored in the file, as zeros
DGROUP group _BSS
_BSS segment word public 'BSS'
picDictionary db 2048 * 3 dup(0) ; previous code (word) and byte of each code
lzwBitCount db 0
lzwMaxBitCount db 0
lzwMaxCode dw 0
lzwNextSlot dw 0
lzwReadByte db 0
lzwBitPos db 0
lzwStack db 64 dup(0)
lzwStackPtr dw 0
lzwPrevCode dw 0
lzwCurCode dw 0
lzwFirstChar db 0
_BSS ends

.CODE

; char *unpackString(int index, char *buf, int segment)
_unpackString proc near
    push bp
    mov bp, sp
    push di
    mov ax, [bp+8]
    mov es, ax
    xor di, di
    call lzwDecoderInit
    mov cx, [bp+4]
    or cx, cx
    jz unpackStore
unpackSkip:
    call lzwGetByte
    or al, al
    jnz unpackSkip
    loop unpackSkip
unpackStore:
    mov bx, [bp+6]
    mov cx, 200h
unpackNext:
    push bx
    call lzwGetByte
    pop bx
    mov [bx], al
    inc bx
    or al, al
    loopnz unpackNext
    mov ax, [bp+6]
    pop di
    pop bp
    ret
_unpackString endp

lzwDecoderInit proc near
    call lzwInitDictionary
    mov lzwStackPtr, 0h
    mov lzwBitPos, 0h
    mov al, es:[di]
    inc di
    mov lzwMaxBitCount, al
    ret
lzwDecoderInit endp

lzwInitDictionary proc near
    mov lzwBitCount, 9h
    mov lzwMaxCode, 1ffh
    mov lzwNextSlot, 100h
    mov bx, offset picDictionary
    mov ax, 0ffffh
    mov cx, 800h
initFill:
    mov [bx], ax
    add bx, 3h
    loop initFill
    mov bx, offset picDictionary
    mov al, 0h
    mov cx, 100h
initValues:
    mov [bx+2], al
    inc al
    add bx, 3h
    loop initValues
    ret
lzwInitDictionary endp

lzwGetByte proc near
    mov bx, lzwStackPtr
    or bx, bx
    jnz getByteReady
    call lzwDecodeNext
getByteReady:
    dec lzwStackPtr
    mov bx, lzwStackPtr
    mov al, lzwStack[bx]
    ret
lzwGetByte endp

lzwDecodeNext proc near
    push cx
    call lzwReadCode
    mov lzwCurCode, cx
    cmp cx, lzwNextSlot
    jl decodeChain
    mov al, lzwFirstChar
    mov bx, lzwStackPtr
    mov lzwStack[bx], al
    inc lzwStackPtr
    mov cx, lzwPrevCode
    mov ax, lzwNextSlot
    mov lzwCurCode, ax
decodeChain:
    mov bx, offset picDictionary
    add bx, cx
    add bx, cx
    add bx, cx
    mov ax, [bx]
    inc ax
    jz decodeChainEnd
    dec ax
    mov cx, ax
    mov al, [bx+2]
    mov bx, lzwStackPtr
    cmp bx, 40h
    jnc decodeCount
    mov lzwStack[bx], al
decodeCount:
    inc lzwStackPtr
    jmp decodeChain
decodeChainEnd:
    mov al, [bx+2]
    mov lzwFirstChar, al
    mov bx, lzwStackPtr
    mov lzwStack[bx], al
    inc lzwStackPtr
    mov cx, lzwNextSlot
    mov bx, offset picDictionary
    add bx, cx
    add bx, cx
    add bx, cx
    mov [bx+2], al
    mov ax, lzwPrevCode
    mov [bx], ax
    inc lzwNextSlot
    mov ax, lzwNextSlot
    cmp ax, lzwMaxCode
    jle decodeWidthOk
    inc lzwBitCount
    stc
    rcl lzwMaxCode, 1h
decodeWidthOk:
    mov al, lzwBitCount
    cmp al, lzwMaxBitCount
    jle decodeDone
    call lzwInitDictionary
decodeDone:
    mov ax, lzwCurCode
    mov lzwPrevCode, ax
    pop cx
    ret
lzwDecodeNext endp

lzwReadCode proc near
    xor dh, dh
    mov dl, lzwReadByte
    mov bl, lzwBitPos
    mov cl, 8h
    sub cl, bl
    shr dx, cl
readCodeMore:
    cmp bl, lzwBitCount
    jge readCodeDone
    mov al, es:[di]
    inc di
    mov lzwReadByte, al
    mov cl, bl
    xor ah, ah
    shl ax, cl
    or dx, ax
    add bl, 8h
    jmp readCodeMore
readCodeDone:
    sub bl, lzwBitCount
    mov lzwBitPos, bl
    mov cx, dx
    and cx, lzwMaxCode
    ret
lzwReadCode endp

END
