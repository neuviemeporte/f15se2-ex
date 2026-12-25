; fileio.asm - DOS file access
;
; Any error ends the program with a message.
.8086
.MODEL SMALL

PUBLIC _openFile
PUBLIC _createFile
PUBLIC _closeFile
PUBLIC _readFile
PUBLIC _readFileFar
PUBLIC readMemorySector
PUBLIC readFileSector
PUBLIC _readFileSectorFrom
PUBLIC _writeFileFar
PUBLIC errorDescAndExit
PUBLIC errorAndExit
PUBLIC fileReadBuf
PUBLIC memReadSeg
PUBLIC memReadOffset
PUBLIC fileReadPos
PUBLIC fileHandle

.DATA

errorCodeStr db 2 dup(0)
fileReadBuf db 512 dup(0)
aFileNotFound db ':File not found$'
aNoFileBuffers db ':No file buffers available$'
aOpenError db ':Open error $'
aCloseError db 'File closing error$'
aReadError db 'Read error$'
aWriteError db 'Write error$'
memReadSeg dw 0
memReadOffset dw 0
    dw 0 ; not used
fileReadPos dw 0 ; in fileReadBuf, 512 if it is used up
fileHandle dw 0

.CODE

; int openFile(const char *name, int mode)
_openFile proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    mov ah, 3Dh
    mov al, byte ptr [bp+6]
    mov bx, ss
    mov ds, bx
    mov dx, [bp+4]
    int 21h
    jnc short openOpened
    cmp ax, word ptr 2
    jnz short openError
openNotFound:
    mov bx, [bp+4]
    mov ax, offset aFileNotFound
    mov cx, 0FFFFh
    jmp errorDescAndExit
openError:
    cmp ax, word ptr 3
    jz short openNotFound
    cmp ax, word ptr 4
    jnz short openOtherError
    mov cx, 0FFFFh
    mov bx, [bp+4]
    mov ax, offset aNoFileBuffers
    jmp errorDescAndExit
openOtherError:
    mov cx, ax
    mov ax, offset aOpenError
    mov bx, [bp+4]
    jmp errorDescAndExit
openOpened:
    mov fileReadPos, 200h
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_openFile endp

; int createFile(const char *name, int attributes)
_createFile proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    mov ah, 3Ch
    mov cx, [bp+6]
    mov bx, ss
    mov ds, bx
    mov dx, [bp+4]
    int 21h
    jnc short createOpened
    cmp ax, word ptr 2
    jnz short createError
createNotFound:
    mov bx, [bp+4]
    mov ax, offset aFileNotFound
    mov cx, 0FFFFh
    jmp errorDescAndExit
createError:
    cmp ax, word ptr 3
    jz short createNotFound
    cmp ax, word ptr 4
    jnz short createOtherError
    mov cx, 0FFFFh
    mov bx, [bp+4]
    mov ax, offset aNoFileBuffers
    jmp errorDescAndExit
createOtherError:
    mov cx, ax
    mov ax, offset aOpenError
    mov bx, [bp+4]
    jmp errorDescAndExit
createOpened:
    mov fileReadPos, 200h
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_createFile endp

; void closeFile(int handle)
_closeFile proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    mov ah, 3Eh
    mov bx, [bp+4]
    int 21h
    jnc short closeSuccess
    mov dx, offset aCloseError
    mov cx, 0FFFFh
    jmp errorAndExit
closeSuccess:
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_closeFile endp
    ret; not reached

; int readFile(int handle, unsigned count, void *buf)
_readFile proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    mov ah, 3Fh
    mov bx, ss
    mov ds, bx
    mov bx, [bp+4]
    mov cx, [bp+6]
    mov dx, [bp+8]
    int 21h
    jnc short readDone
    mov dx, offset aReadError
    mov cx, 0FFFFh
    jmp errorAndExit
readDone:
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_readFile endp

; int readFileFar(int handle, unsigned count, void far *buf)
_readFileFar proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    push ds
    mov ah, 3Fh
    mov bx, [bp+0Ah]
    mov ds, bx
    mov bx, [bp+4]
    mov cx, [bp+6]
    mov dx, [bp+8]
    int 21h
    pop ds
    jnc short readFarDone
    mov dx, offset aReadError
    mov cx, 0FFFFh
    jmp errorAndExit
readFarDone:
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_readFileFar endp

; Fill fileReadBuf from memory instead of from a file
readMemorySector proc near
    push ds
    push es
    push si
    push di
    mov ax, ds
    mov es, ax
    mov ds, ss:memReadSeg
    mov cx, 256
    mov si, ss:memReadOffset
    mov di, offset fileReadBuf
    rep movsw
    add ss:memReadOffset, 512
    mov ax, 512
    pop di
    pop si
    pop es
    pop ds
    ret
readMemorySector endp

; Fill fileReadBuf from the file
readFileSector proc near
    push ds
    mov ah,3Fh
    mov bx,DGROUP
    mov ds,bx
    mov bx,fileHandle
    mov cx,200h
    mov dx,offset fileReadBuf
    int 21h
    jnc short read512Success
    mov dx,offset aReadError
    mov cx,0FFFFh
    jmp short errorAndExit
    nop
read512Success:
    pop ds
    ret
readFileSector endp

; void readFileSectorFrom(int handle)
_readFileSectorFrom proc near
    push bp
    mov bp, sp
    push di
    push si
    push es
    push bp
    mov ax, [bp+4]
    mov fileHandle, ax
    call readFileSector
    pop bp
    pop es
    pop si
    pop di
    mov sp, bp
    pop bp
    ret
_readFileSectorFrom endp

; int writeFileFar(int handle, unsigned count, const void far *buf, int offset)
_writeFileFar proc near
    push bp
    mov bp,sp
    push di
    push si
    push es
    push bp
    push ds
    mov ah,40h
    mov bx,word ptr [bp+0Ah]
    mov ds,bx
    mov bx,word ptr [bp+4]
    mov cx,word ptr [bp+6]
    mov dx,word ptr [bp+8]
    add dx,word ptr [bp+0Ch]
    int 21h
    pop ds
    jnc short writeSuccess
    mov dx,offset aWriteError
    mov cx,0FFFFh
    jmp short errorAndExit
    nop
writeSuccess:
    pop bp
    pop es
    pop si
    pop di
    mov sp,bp
    pop bp
    ret
_writeFileFar endp

; Message ax for file name bx, with error code cx unless it is -1
errorDescAndExit:
    push ax
    mov ax, 3
    int 10h
    mov di, 0
findStringLength:
    cmp byte ptr [bx+di], 0
    jz short foundNull
    inc di
    jmp short findStringLength
foundNull:
    mov byte ptr [bx+di], 24h
    mov dx, bx
    mov ah, 9
    int 21h
    pop dx
errorAndExit:
    mov ah, 9
    int 21h
    cmp cx, 0FFFFh
    jz short exitToDos
    add cx, 30h
    mov errorCodeStr, cl
    mov errorCodeStr+1, 24h
    mov dx, offset errorCodeStr
    mov ah, 9
    int 21h
exitToDos:
    mov ax, 4C00h
    int 21h

END
