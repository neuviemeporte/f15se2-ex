; strmem.asm - string, memory and BIOS helpers
;
; Those named like a C library function replace it, for the library itself as well.
.8086
.MODEL SMALL

PUBLIC _outportByte
PUBLIC _strupr
PUBLIC _strEqual
PUBLIC _strcpy
PUBLIC _strcpyToFar
PUBLIC _strcpyFromFar
PUBLIC _strlen
PUBLIC _strcat
PUBLIC _strchr
PUBLIC _memset
PUBLIC _farmemset
PUBLIC _memcpy
PUBLIC _memcpyFromFar
PUBLIC _memEqual
PUBLIC _intDispatch
PUBLIC _itoa
PUBLIC base10_itoa
PUBLIC base16_itoa
PUBLIC base2_itoa
PUBLIC _printColored
PUBLIC _dos_printstring

.CODE

; void outportByte(int port, int value)
_outportByte proc near
    push bp
    mov bp, sp
    mov dx, [bp+4]
    sub ax, ax
    mov al, [bp+6]
    out dx, al
    pop bp
    ret
_outportByte endp

; void strupr(char *str)
; BUGFIX: SI isn't saved, a register variable of the caller is lost
_strupr proc near
    push bp
    mov bp, sp
    push ds
    pop es
    mov si, [bp+4]
struprNext:
    cmp byte ptr [si], 0
    je short struprDone
    mov al, [si]
    cmp al, 'a'
    jl short struprSkip
    cmp al, 'z'
    jg short struprSkip
    sub al, 20h
    mov [si], al
struprSkip:
    inc si
    jmp short struprNext
struprDone:
    pop bp
    ret
_strupr endp

; int strEqual(const char *a, const char *b)
; BUGFIX: SI and DI aren't saved, and it never moves past the first character:
; it hangs if both strings start with the same one
_strEqual proc near
    push bp
    mov bp, sp
    push ds
    pop es
    mov si, [bp+4]
    mov di, [bp+6]
strEqualNext:
    cmp byte ptr [si], 0
    jne short strEqualCompare
    cmp byte ptr [di], 0
    je short strEqualYes
    jmp short strEqualNo
    nop
strEqualCompare:
    cmp byte ptr [di], 0
    je short strEqualNo
    mov al, [si]
    cmp al, [di]
    jne short strEqualNo
    jmp short strEqualNext
strEqualYes:
    mov ax, 1
    jmp short strEqualDone
    nop
strEqualNo:
    mov ax, 0
strEqualDone:
    pop bp
    ret
_strEqual endp

; char *strcpy(char *dst, const char *src), without the return value
_strcpy proc near
    push bp
    mov bp, sp
    push si
strcpyNext:
    mov bx, [bp+4]
    inc word ptr [bp+4]
    mov si, [bp+6]
    inc word ptr [bp+6]
    mov al, [si]
    mov [bx], al
    or al, al
    jne short strcpyNext
    pop si
    pop bp
    ret
_strcpy endp

; void strcpyToFar(char far *dst, const char *src)
_strcpyToFar proc near
    push bp
    mov bp, sp
    push si
    push di
    push es
    les di, [bp+4]
    mov si, [bp+8]
strcpyToFarNext:
    lodsb
    stosb
    or al, al
    jne short strcpyToFarNext
    pop es
    pop di
    pop si
    pop bp
    ret
_strcpyToFar endp

; void strcpyFromFar(char *dst, const char far *src)
_strcpyFromFar proc near
    push bp
    mov bp, sp
    push si
    push di
    push es
    push ds
    push ds
    pop es
    lds si, [bp+6]
    mov di, [bp+4]
strcpyFromFarNext:
    lodsb
    stosb
    or al, al
    jne short strcpyFromFarNext
    pop ds
    pop es
    pop di
    pop si
    pop bp
    ret
_strcpyFromFar endp

; int strlen(const char *str)
_strlen proc near
    push bp
    mov bp, sp
    mov ax, [bp+4]
strlenNext:
    mov bx, [bp+4]
    inc word ptr [bp+4]
    cmp byte ptr [bx], 0
    jne short strlenNext
    mov bx, [bp+4]
    sub ax, bx
    not ax
    mov sp, bp
    pop bp
    ret
_strlen endp

; char *strcat(char *dst, const char *src), without the return value
_strcat proc near
    push bp
    mov bp,sp
    push si
strcatFindEnd:
    mov bx,word ptr [bp+4]
    cmp byte ptr [bx],0h
    jz strcatAtEnd
    inc word ptr [bp+4]
    jmp strcatFindEnd
strcatNextChar:
    inc word ptr [bp+4]
    mov bx,word ptr [bp+4]
strcatAtEnd:
    mov si,word ptr [bp+6]
    inc word ptr [bp+6]
    mov al,byte ptr [si]
    mov byte ptr [bx],al
    or al,al
    jnz strcatNextChar
    pop si
    pop bp
    ret
_strcat endp

; char *strchr(const char *str, char c)
_strchr proc near
    push bp
    mov bp, sp
    push si
    mov ax, [bp+6]
strchrNext:
    mov bx, [bp+4]
    cmp byte ptr [bx], 0
    je short strchrNone
    cmp byte ptr [bx], al
    je short strchrFound
    inc word ptr [bp+4]
    jmp short strchrNext
strchrNone:
    mov ax, 0
    jmp short strchrDone
    nop
strchrFound:
    mov ax, bx
strchrDone:
    pop si
    pop bp
    ret
_strchr endp

; void *memset(void *dst, char value, int count), without the return value
_memset proc near
    push bp
    mov bp, sp
    push di
    mov ax, ds
    mov es, ax
    mov al, [bp+6]
    mov di, [bp+4]
    mov cx, [bp+8]
    rep stosb
    pop di
    pop bp
    ret
_memset endp

; void farmemset(void far *dst, char value, int count)
; BUGFIX: saves SI but changes DI
_farmemset proc near
    push bp
    mov bp, sp
    push si
    push es
    mov al, [bp+8]
    les di, [bp+4]
    mov cx, [bp+0Ah]
    rep stosb
    pop es
    pop si
    mov sp, bp
    pop bp
    ret
_farmemset endp

; void *memcpy(void *dst, const void *src, int count), without the return value
_memcpy proc near
    push bp
    mov bp, sp
    push si
    mov cx, [bp+8]
memcpyNext:
    mov si, [bp+4]
    inc word ptr [bp+4]
    mov bx, [bp+6]
    inc word ptr [bp+6]
    mov dl, [bx]
    mov [si], dl
    loop memcpyNext
    pop si
    mov sp, bp
    pop bp
    ret
_memcpy endp

; void memcpyFromFar(void *dst, const void far *src, int count)
_memcpyFromFar proc near
    push bp
    mov bp, sp
    push si
    push di
    push es
    push ds
    push ds
    pop es
    mov cx, [bp+0Ah]
    mov di, [bp+4]
    lds si, [bp+6]
    rep movsb
    pop ds
    pop es
    pop di
    pop si
    mov sp, bp
    pop bp
    ret
_memcpyFromFar endp

; int memEqual(const void *a, const void *b, int count)
; BUGFIX: compares words but moves a byte at a time, so it looks one byte too
; far, and a difference in the last word counts as equal
_memEqual proc near
    push bp
    mov bp, sp
    push si
    mov cx, [bp+8]
memEqualNext:
    mov si, [bp+4]
    inc word ptr [bp+4]
    mov ax, [si]
    mov bx, [bp+6]
    inc word ptr [bp+6]
    cmp ax, [bx]
    loope memEqualNext
    or cx, cx
    je short memEqualYes
    mov ax, 0
    jmp short memEqualDone
    nop
memEqualYes:
    mov ax, 1
memEqualDone:
    pop si
    mov sp, bp
    pop bp
    ret
_memEqual endp

; int intDispatch(int intNo, int *inRegs, int *outRegs), registers in the order ax, bx, cx, dx
_intDispatch proc near
    push bp
    mov bp, sp
    push si
    push di
    push ax
    push bx
    push cx
    push dx
    mov di, [bp+6]
    mov ax, [di]
    mov bx, [di+2]
    mov cx, [di+4]
    mov dx, [di+6]
    cmp word ptr [bp+4], 10h
    jz short idispVideo
    cmp word ptr [bp+4], 21h
    jz short idispDos
    cmp word ptr [bp+4], 16h
    jz short idispKbd
    cmp word ptr [bp+4], 1Ah
    jz short idispTime
    jmp short idispBad
    nop
idispVideo:
    int 10h
    jmp short idispStore
    nop
idispDos:
    int 21h
    jmp short idispStore
    nop
idispKbd:
    int 16h
    jmp short idispStore
    nop
idispTime:
    int 1Ah
    jmp short idispStore
    nop
idispBad:
    sub ax, ax
    not ax
    jmp short idispDone
    nop
idispStore:
    mov di, [bp+8]
    mov [di], ax
    mov [di+2], bx
    mov [di+4], cx
    mov [di+6], dx
idispDone:
    pop dx
    pop cx
    pop bx
    pop ax
    pop di
    pop si
    mov sp, bp
    pop bp
    ret
_intDispatch endp

; char *itoa(int value, char *buf, int base), returns the length instead of buf
_itoa proc near
    push bp
    mov bp, sp
    push si
    mov bx, [bp+6]
    mov ax, [bp+8]
    cmp ax, word ptr 10
    je short itoaDecimal
    cmp ax, word ptr 2
    je short itoaBinary
    cmp ax, word ptr 16
    je short itoaHex
    jmp short itoaBadBase
    nop
itoaDecimal:
    call base10_itoa
    jmp short itoaDone
    nop
itoaHex:
    call base16_itoa
    jmp short itoaDone
    nop
itoaBinary:
    call base2_itoa
    jmp short itoaDone
    nop
itoaBadBase:
    mov bx, [bp+6]
    mov word ptr [bx], 0
    mov ax, 0
itoaDone:
    pop si
    mov sp, bp
    pop bp
    ret
_itoa endp

base10_itoa proc near
    sub cx, cx
    mov ax, [bp+4]
    mov si, 10
    or ax, ax
    jns short itoa10Digit
    mov byte ptr [bx], '-'
    inc bx
    neg ax
itoa10Digit:
    sub dx, dx
    div si
    add dx, '0'
    push dx
    inc cx
    or ax, ax
    jne short itoa10Digit
    mov ax, cx
itoa10Store:
    pop dx
    mov [bx], dl
    inc bx
    loop itoa10Store
    mov byte ptr [bx], 0
    ret
base10_itoa endp

; Digits above 9 come out as the characters after '9'
base16_itoa proc near
    mov cx, 4
    mov ax, [bp+4]
    and ah, 0F0h
    mov al, ah
    sub ah, ah
    shr ax, cl
    add ax, word ptr '0'
    mov [bx], al
    inc bx
    mov ax, [bp+4]
    and ah, 0Fh
    mov al, ah
    sub ah, ah
    add ax, word ptr '0'
    mov [bx], al
    inc bx
    mov ax, [bp+4]
    and al, 0F0h
    sub ah, ah
    shr ax, cl
    add ax, word ptr '0'
    mov [bx], al
    inc bx
    mov ax, [bp+4]
    and al, 0Fh
    sub ah, ah
    add ax, word ptr '0'
    mov [bx], al
    inc bx
    mov byte ptr [bx], 0
    mov ax, 4
    ret
base16_itoa endp

base2_itoa proc near
    mov dx, [bp+4]
    sub ax, ax
    mov ah, 80h
itoa2Next:
    test dx, ax
    jne short itoa2One
    mov byte ptr [bx], '0'
    inc bx
    jmp short itoa2Shift
    nop
itoa2One:
    mov byte ptr [bx], '1'
    inc bx
itoa2Shift:
    shr ax, 1
    jae short itoa2Next
    mov byte ptr [bx], 0
    mov ax, 16
    ret
base2_itoa endp

textAttr db 0Fh

; void printColored(char row, char col, const char *str)
; Print through the BIOS, at the cursor if row and col are -1. 0FFh in the string
; is followed by the color for the rest of it, and for later calls.
_printColored proc near
    push bp
    mov bp, sp
    push si
    mov ah, 2
    xor bh, bh
    mov dh, [bp+4]
    mov dl, [bp+6]
    cmp dx, 0FFFFh
    je short printColoredAttr
    int 10h
printColoredAttr:
    mov bl, cs:textAttr
    xor bh, bh
    mov cx, 1
    mov si, [bp+8]
printColoredNext:
    lodsb
    or al, al
    je short printColoredDone
    cmp al, 0FFh
    je short printColoredSet
    mov dl, al
    mov ah, 9
    mov al, ' '
    int 10h
    mov ah, 0Eh
    mov al, dl
    int 10h
    jmp short printColoredNext
printColoredSet:
    lodsb
    or al, al
    je short printColoredDone
    mov cs:textAttr, al
    mov bl, al
    jmp short printColoredNext
printColoredDone:
    pop si
    pop bp
    ret
_printColored endp

_dos_printstring proc near
    push bp
    mov bp, sp
    mov ah, 9
    mov dx, [bp+4]
    int 21h
    pop bp
    ret
_dos_printstring endp

END
