; picdec.asm - picture decoder: LZW with a run length code
;
; A row can be 320 bytes, or 160 with two pixels in each (picIsPacked).
.8086
.MODEL SMALL

EXTRN fileReadBuf:BYTE
EXTRN fileReadPos:WORD
EXTRN picDecodedRowBuf:BYTE
EXTRN picReadFromFilePtr:WORD

PUBLIC decodePicRow
PUBLIC picReadDataAndMakeDict
PUBLIC picMakeDict
PUBLIC doPicDecode
PUBLIC dictionaryLookup
IFNDEF EGAME
PUBLIC picDictionary
ENDIF

IFDEF EGAME
EXTRN _vtxScratch:BYTE ; also holds the vertices of the 3D view
picDictionary equ _vtxScratch
ENDIF

; Not .DATA?, because these are stored in the file, as zeros
DGROUP group _BSS
_BSS segment word public 'BSS'
picReadBufEndPtr dw 0
picStackPtr dw 0
picRowLength dw 0
picProcessFlag db 0 ; how often to repeat picLookupResult
picLookupResult db 0
picBitCount db 0 ; bits per code
picMaxBitCount db 0
picMaxCode dw 0 ; with picBitCount bits
picNumberDictSlots dw 0
picFileWord dw 0
picRemainingBitCount db 0
picIsPacked db 0
picPrevCode dw 0
picLastByte db 0
    db 512 dup(0) ; the stack while decoding, it grows down from picStack
picStack db 0
IFNDEF EGAME
picDictionary db 2048 * 3 dup(0) ; previous code (word) and byte of each code
ENDIF
_BSS ends

.CODE

decodePicRow proc near
    push es
    push ds
    pop es
    cld
    mov si, fileReadPos
    add si, offset fileReadBuf
    shr di, 1
    jnz short picRowNonZero
    call picReadDataAndMakeDict
picRowNonZero:
    mov cx, 320
    mov picRowLength, cx
    mov di, offset picDecodedRowBuf
    call doPicDecode
    sub si, offset fileReadBuf
    mov fileReadPos, si
    pop es
    ret
decodePicRow endp

picReadDataAndMakeDict proc near
    mov ax, offset fileReadBuf
    add ax, 200h
    mov picReadBufEndPtr, ax
    mov ax, offset picStack
    mov picStackPtr, ax
    mov picProcessFlag, 0
    mov picLookupResult, 0
    cmp si, picReadBufEndPtr
    jb short picSiBelowBufEnd
    push bx
    push cx
    push dx
    call picReadFromFilePtr
    pop dx
    pop cx
    pop bx
    mov si, offset fileReadBuf
picSiBelowBufEnd:
    lodsw
    mov picFileWord, ax
    mov picRemainingBitCount, 8
    mov picIsPacked, 1
    or al, al
    jns short picByteUnsigned
    dec picIsPacked
    neg al
picByteUnsigned:
    mov picMaxBitCount, al
picReadDataAndMakeDict endp

picMakeDict proc near
    mov picBitCount, 9
    mov picMaxCode, 1FFh
    mov dx, 256
    mov picNumberDictSlots, dx
    mov ax, 0FFFFh
    xor bx, bx
    mov cx, 2048
picFillFF:
    mov word ptr picDictionary[bx], ax
    add bx, 3
    loop picFillFF
    mov al, 0
    xor bx, bx
    mov cx, 256
picFillValues:
    mov picDictionary[bx+2], al
    inc al
    add bx, 3
    loop picFillValues
    ret
picMakeDict endp

doPicDecode proc near
    cmp picIsPacked, 0
    jz short picUnsigned
    shr picRowLength, 1
picUnsigned:
    mov ax, picStackPtr
    mov picStackPtr, sp
    mov sp, ax
    mov dx, picNumberDictSlots
picLookupLoop:
    cmp picProcessFlag, 0
    jnz short picRepeat
    call dictionaryLookup
    cmp al, 90h
    jz short picLookupRes90
    mov picLookupResult, al
    jmp short picLookupFound
    nop
picLookupRes90:
    call dictionaryLookup
    or al, al
    jnz short picRleCount
    mov al, 90h
    mov picLookupResult, al
    jmp short picLookupFound
    nop
picRleCount:
    dec al
    mov picProcessFlag, al
picRepeat:
    mov al, picLookupResult
    dec picProcessFlag
picLookupFound:
    cmp picIsPacked, 0
    jz short picByteWasSigned
    mov ah, al
    and al, 0Fh
    shr ah, 1
    shr ah, 1
    shr ah, 1
    shr ah, 1
    stosw
    dec picRowLength
    jnz short picLookupLoop
    jmp short picRowDone
    nop
picByteWasSigned:
    stosb
    dec picRowLength
    jnz short picLookupLoop
picRowDone:
    mov picNumberDictSlots, dx
    mov ax, picStackPtr
    mov picStackPtr, sp
    mov sp, ax
    ret
doPicDecode endp

dictionaryLookup proc near
    pop bp
    cmp sp, offset picStack
    jz short picWorkBufOk
picJumpOut:
    pop ax
    jmp bp
picWorkBufOk:
    mov bx, picFileWord
    mov cl, 16
    mov ch, picRemainingBitCount
    sub cl, ch
    shr bx, cl
    mov cl, ch
picProcessLoop:
    cmp cl, picBitCount
    jge short picTooManyBits
    cmp si, picReadBufEndPtr
    jb short picSkipFileRead
    push bx
    push cx
    push dx
    call picReadFromFilePtr
    pop dx
    pop cx
    pop bx
    mov si, offset fileReadBuf
picSkipFileRead:
    lodsw
    mov picFileWord, ax
    shl ax, cl
    or bx, ax
    add cl, 16
    jmp short picProcessLoop
picTooManyBits:
    sub cl, picBitCount
    mov picRemainingBitCount, cl
    mov ax, bx
    and ax, picMaxCode
    mov cx, ax
    cmp ax, dx
    jl short picWithinDict
    mov cx, dx
    mov ax, picPrevCode
    mov bl, picLastByte
    push bx
picWithinDict:
    mov bx, ax
    add bx, ax
    add bx, ax
    mov ax, word ptr picDictionary[bx]
    inc ax
    jz short picDictValNull
    dec ax
    mov bl, picDictionary[bx+2]
    push bx
    jmp short picWithinDict
picDictValNull:
    mov al, picDictionary[bx+2]
    mov picLastByte, al
    push ax
    mov bx, dx
    add bx, dx
    add bx, dx
    mov picDictionary[bx+2], al
    mov ax, picPrevCode
    mov word ptr picDictionary[bx], ax
    inc dx
    cmp dx, picMaxCode
    jle short picSlotOk
    inc picBitCount
    stc
    rcl picMaxCode, 1
picSlotOk:
    mov al, picBitCount
    cmp al, picMaxBitCount
    jle short picDone
    call picMakeDict
picDone:
    mov picPrevCode, cx
    jmp picJumpOut
dictionaryLookup endp

END
