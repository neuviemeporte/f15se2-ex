; egscene.asm - sorts and draws the objects of the 3D view
.MODEL large

EXTRN _g_camTransXHi:word
EXTRN _g_camTransXLo:word
EXTRN _g_camTransYHi:word
EXTRN _g_camTransYLo:word
EXTRN _mapDetailLevel:word
EXTRN _g_dacSupported:byte
EXTRN _g_currentDetailValue:word
EXTRN _g_extraScaleShift:byte
EXTRN _g_halfScaleRender:byte
EXTRN _g_hudVisible:word
EXTRN _g_modelEdgeCount:word
EXTRN _g_modelStreamPtr:word
EXTRN _g_modelWideVtxFlag:word
EXTRN _g_objCamXHi:word
EXTRN _g_objCamXLo:word
EXTRN _g_objDirX:word
EXTRN _g_objDirY:word
EXTRN _g_objDirZ:word
EXTRN _g_objDistance:word
EXTRN _g_objHasRotation:word
EXTRN _g_objRelX:word
EXTRN _g_objRelY:word
EXTRN _g_objRenderMode:word
EXTRN _g_objTransform:word
EXTRN _g_drawBoundsX:word
EXTRN _g_viewLimitY:word
EXTRN _g_posVisibleFlag:word
EXTRN _g_rotInputX:word
EXTRN _g_sortedObjCount:word
EXTRN _g_spinAngle:word
EXTRN _g_viewPosX:word
EXTRN _g_viewPosY:word
EXTRN _g_viewPosZ:word
EXTRN _g_viewRotMatrix:word
EXTRN _g_vtxSignMaskHi:word
EXTRN _g_vtxSignMaskLo:word
EXTRN modelViewMatrix:word
EXTRN objRotMatrix:word
EXTRN sceneObjects:byte
EXTRN sortedObjList:word

PUBLIC advanceModelPointerLod
PUBLIC insertSortedObject
PUBLIC processSceneObject
PUBLIC projectSceneObject
PUBLIC renderSortedList
PUBLIC renderSortedListFar
PUBLIC rotatePoint3d
PUBLIC rotatePoint3dFar
PUBLIC skipDisplayListByLod
PUBLIC storeObjTransformByOpcode
PUBLIC transformAndCullObject
PUBLIC transformAndCullObjectFar
PUBLIC _advanceModelPointerLod
PUBLIC _insertSortedObject
PUBLIC _processSceneObject
PUBLIC _projectSceneObject
PUBLIC _renderSortedList
PUBLIC _renderSortedListFar
PUBLIC _rotatePoint3d
PUBLIC _rotatePoint3dFar
PUBLIC _skipDisplayListByLod
PUBLIC _storeObjTransformByOpcode
PUBLIC _transformAndCullObject
PUBLIC _transformAndCullObjectFar
PUBLIC _g_objShade
PUBLIC _colorLut
PUBLIC _g_lodDistances
PUBLIC _g_cullDistances
PUBLIC nearClipDistances

.DATA

_g_objShade db 0
    db 0 ; not used
_colorLut db 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
; Distances by level of detail. setupLodDistances in egkeys.c sets most of them.
_g_lodDistances dw 80h, 100h, 200h, 400h, 800h, 1000h, 2000h, 4000h
_g_cullDistances dw 8 dup(10000)
nearClipDistances dw -1, -23, -91, -182, -363, -725, -1450, -2900

seg001 segment word public 'CODE'
    assume cs:seg001

EXTRN buildInverseRotationMatrix:near
EXTRN drawModelDot:near
EXTRN drawModelDots:near
EXTRN installDivZeroHandler:near
EXTRN installDivZeroVector:near
EXTRN multiplyMatrix3x3:near
EXTRN projectModelEdges:near
EXTRN renderPrimitiveList:near
EXTRN transformVertexList:near
EXTRN transposeOrientationMatrix:near

projectSceneObject proc far
    PUSH BP
    MOV BP,SP
    PUSH SI
    PUSH DI
    MOV AX,[BP+0Ah]
    MOV [_g_objTransform+2],AX
    MOV AX,[BP+0Ch]
    MOV [_g_objTransform+4],AX
    MOV AX,[BP+0Eh]
    MOV [_g_objTransform+6],AX
    LES SI,DWORD PTR [BP+6h]
    MOV [_g_modelStreamPtr],SI
    MOV [_g_modelStreamPtr+2],ES
    db 026h
    LODSB
MOV byte ptr [_g_objRenderMode], AL
    MOV BX,[BP+12h]
    SUB BX,[_g_viewPosY]
    MOV [_g_objRelY],BX
    MOV CX,[BP+14h]
    SUB CX,[_g_viewPosZ]
    MOV [_g_objTransform],CX
    MOV BP,[BP+10h]
    SUB BP,[_g_viewPosX]
    MOV [_g_objRelX],BP
    CALL transformAndCullObject
        JNZ short loc_0904
        CALL skipDisplayListByLod
    CMP SI,BYTE PTR +0x1
    JNZ short loc_08E0
    CMP WORD PTR [_g_currentDetailValue],BYTE PTR +0x2
    JNZ short loc_0904
loc_08E0:
    MOV CL,AL
    AND AL,60h
    CMP AL,60h
    JNZ short loc_08EB
    CALL storeObjTransformByOpcode
loc_08EB:
    TEST CL,40h
    JNZ short loc_08FB
    MOV AX,[_g_viewPosZ]
    NEG AX
    CMP AX,[_g_objTransform]
    JZ short loc_0901
loc_08FB:
    CALL insertSortedObject
    JMP short loc_0904
    NOP
loc_0901:
    CALL processSceneObject
loc_0904:
    POP DI
    POP SI
    POP BP
    RETF
projectSceneObject endp

transformAndCullObject proc near
    PUSH SI
    MOV AX,[_g_viewRotMatrix+0Ch]
    IMUL BX
    MOV DI,DX
    MOV SI,AX
    MOV AX,[_g_viewRotMatrix+6]
    IMUL CX
    ADD SI,AX
    ADC DI,DX
    MOV AX,[_g_viewRotMatrix]
    IMUL BP
    ADD SI,AX
    ADC DI,DX
    SHL SI,1
    RCL DI,1
    MOV [_g_objCamXLo],SI
    MOV [_g_objCamXHi],DI
    MOV AX,[_g_viewRotMatrix+0Eh]
    IMUL BX
    MOV DI,DX
    MOV SI,AX
    MOV AX,[_g_viewRotMatrix+8]
    IMUL CX
    ADD SI,AX
    ADC DI,DX
    MOV AX,[_g_viewRotMatrix+2]
    IMUL BP
    ADD SI,AX
    ADC DI,DX
    SHL SI,1
    RCL DI,1
    MOV [_g_camTransXLo],SI
    MOV [_g_camTransXHi],DI
    MOV AX,[_g_viewRotMatrix+10h]
    IMUL BX
    MOV DI,DX
    MOV SI,AX
    MOV AX,[_g_viewRotMatrix+0Ah]
    IMUL CX
    ADD SI,AX
    ADC DI,DX
    MOV AX,[_g_viewRotMatrix+4]
    IMUL BP
    ADD SI,AX
    ADC DI,DX
    SHL SI,1
    RCL DI,1
    MOV [_g_camTransYLo],SI
    MOV [_g_camTransYHi],DI
    CMP DI,[_g_cullDistances]
    JG short loc_0A02
    MOV BX,[_g_objRenderMode]
    SHL BX,1
    CMP DI,[BX+offset DGROUP:nearClipDistances]
    JL short loc_0A02
    MOV SI,[_g_drawBoundsX]
    MOV BP,[_g_viewLimitY]
    ADD SI,BX
    ADD BP,BX
    MOV CL,[_g_halfScaleRender]
    XOR CL,1h
    MOV AX,DI
    CWD
    XOR AX,DX
    SUB AX,DX
    MOV DI,AX
    ADD AX,[SI]
    SAR AX,CL
    MOV SI,AX
    SAR SI,1
    SAR SI,1
    ADD SI,AX
    MOV AX,[_g_objCamXHi]
    CWD
    XOR AX,DX
    SUB AX,DX
    CMP AX,SI
    JG short loc_0A02
    MOV SI,AX
    MOV AX,DI
    ADD AX,[BP+0h]
    SAR AX,CL
    MOV BX,AX
    CMP BYTE PTR [_g_hudVisible],0h
    JZ short loc_09E0
    SAR BX,1
    SAR BX,1
    SAR BX,1
    ADD BX,AX
    SAR BX,1
loc_09E0:
    MOV AX,[_g_camTransXHi]
    CWD
    XOR AX,DX
    SUB AX,DX
    CMP AX,BX
    JG short loc_0A02
    ADD SI,AX
    SAR SI,1
    SAR SI,1
    ADD SI,DI
    MOV [_g_objDistance],SI
    CMP SI,[_g_cullDistances]
    JG short loc_0A02
    SUB AX,AX
    POP SI
    RET
loc_0A02:
    MOV AX,1h
    OR AX,AX
    POP SI
    RET
transformAndCullObject endp

skipDisplayListByLod proc near
    MOV AL,[ES:SI]
    TEST AL,80h
    JZ short loc_0A31
    db 025h, 007h, 000h
    SHL AX,1
    MOV BX,AX
    MOV AX,[_g_objDistance]
    MOV CL,[_g_extraScaleShift]
    SAR AX,CL
    CMP AX,[BX+offset DGROUP:_g_lodDistances]
    JNG short loc_0A2C
    ADD SI,[ES:SI+1h]
    JMP short skipDisplayListByLod
loc_0A2C:
    ADD SI,BYTE PTR +0x3
    JMP short skipDisplayListByLod
loc_0A31:
    RET
skipDisplayListByLod endp

sub_202B2:
    LES SI,DWORD PTR [_g_modelStreamPtr]     ; far entry: load model far ptr, fall through into storeObjTransformByOpcode
storeObjTransformByOpcode proc near
    db 026h
    LODSB
    db 025h, 003h, 000h
    SHL AX,1
    MOV BX,AX
    MOV AX,[_g_spinAngle]
    MOV [BX+offset _g_objTransform],AX
    RET
storeObjTransformByOpcode endp

transformAndCullObjectFar proc far
    PUSH BP
    MOV BP,SP
    PUSH DI
    MOV CX,[BP+0Ah]
    MOV BX,[BP+8h]
    MOV BP,[BP+6h]
    CALL transformAndCullObject
    POP DI
    POP BP
    RETF
transformAndCullObjectFar endp

advanceModelPointerLod proc far
    PUSH SI
    LES SI,DWORD PTR [_g_modelStreamPtr]
    CALL skipDisplayListByLod
    MOV [_g_modelStreamPtr],SI
    POP SI
    RETF
advanceModelPointerLod endp

insertSortedObjectThunk proc near
    PUSH BP
    PUSH SI
    PUSH DI
    LES SI,DWORD PTR [_g_modelStreamPtr]
    CALL insertSortedObject
    POP DI
    POP SI
    POP BP
    RET
insertSortedObjectThunk endp

renderSortedListFar proc far
    PUSH BP
    PUSH SI
    PUSH DI
    CALL renderSortedList
    POP DI
    POP SI
    POP BP
    RETF
renderSortedListFar endp

insertSortedObject proc near
    MOV [_g_modelStreamPtr],SI
    MOV [_g_modelStreamPtr+2],ES
    MOV AX,DS
    MOV ES,AX
    MOV AX,[_g_sortedObjCount]
    db 03Dh, 023h, 000h
    JL short loc_0AAC
    MOV BX,[sortedObjList]
    MOV CX,22h
    MOV SI,offset sortedObjList+2
    MOV DI,offset sortedObjList
    REP movsw
    MOV DI,BX
    DEC AX
    MOV [_g_sortedObjCount],AX
    JMP short loc_0AB5
    NOP
loc_0AAC:
    MOV DI,offset sceneObjects
    MOV CL,5h
    SHL AX,CL
    ADD DI,AX
loc_0AB5:
    MOV AX,[_g_camTransYLo]
    MOV DX,[_g_camTransYHi]
    MOV CX,[_mapDetailLevel]
    MOV BX,CX
    SHL CX,1
    NEG CX
    ADD CX,BYTE PTR +0x8
    JZ short loc_0AD1
loc_0ACB:
    SAR DX,1
    RCR AX,1
    LOOP short loc_0ACB
loc_0AD1:
    CMP BX,BYTE PTR +0x2
    JNZ short loc_0AE0
    CMP WORD PTR [_g_objRenderMode],BYTE PTR +0x5
    JNZ short loc_0AE0
    ADD DX,BYTE PTR +0x20
loc_0AE0:
    MOV BP,DI
    PUSH AX
    PUSH DX
    STOSW
    MOV AX,DX
    STOSW
    MOV AX,[_g_modelStreamPtr]
    STOSW
    MOV AX,[_g_modelStreamPtr+2]
    STOSW
    MOV AX,[_g_objRelX]
    STOSW
    MOV AX,[_g_objRelY]
    STOSW
    MOV AX,[_g_objTransform]
    STOSW
    MOV AX,[_g_objTransform+2]
    STOSW
    MOV AX,[_g_objTransform+4]
    STOSW
    MOV AX,[_g_objTransform+6]
    STOSW
    MOV AX,[_g_objCamXLo]
    STOSW
    MOV AX,[_g_objCamXHi]
    STOSW
    MOV AX,[_g_camTransXLo]
    STOSW
    MOV AX,[_g_camTransXHi]
    STOSW
    MOV AX,[_g_camTransYLo]
    STOSW
    MOV AX,[_g_camTransYHi]
    STOSW
    POP DX
    POP AX
    MOV BX,[_g_sortedObjCount]
    SHL BX,1
    MOV CX,BX
loc_0B2A:
    SUB BX,BYTE PTR +0x2
    JS short loc_0B3E
    MOV DI,[BX+offset sortedObjList]
    CMP DX,[DI+2h]
    JG short loc_0B2A
    JL short loc_0B3E
    CMP AX,[DI]
    JA short loc_0B2A
loc_0B3E:
    SUB CX,BYTE PTR +0x2
    MOV DI,CX
    ADD DI, offset sortedObjList+2
    MOV SI,CX
    ADD SI, offset sortedObjList
    SUB CX,BX
    JNG short loc_0B59
    SHR CX,1
    CLI
    STD
    REP movsw
    CLD
    STI
loc_0B59:
    MOV [DI],BP
    INC WORD PTR [_g_sortedObjCount]
    RET
insertSortedObject endp

renderSortedList proc near
    CMP WORD PTR [_g_sortedObjCount],BYTE PTR +0x0
    JZ short loc_0BBB
    MOV SI,offset sortedObjList-2
loc_0B6A:
    ADD SI,BYTE PTR +0x2
    PUSH SI
    MOV SI,[SI]
    ADD SI,BYTE PTR +0x4
    LODSW
    MOV [_g_modelStreamPtr],AX
    LODSW
    MOV [_g_modelStreamPtr+2],AX
    LODSW
    MOV [_g_objRelX],AX
    LODSW
    MOV [_g_objRelY],AX
    LODSW
    MOV [_g_objTransform],AX
    LODSW
    MOV [_g_objTransform+2],AX
    LODSW
    MOV [_g_objTransform+4],AX
    LODSW
    MOV [_g_objTransform+6],AX
    LODSW
    MOV [_g_objCamXLo],AX
    LODSW
    MOV [_g_objCamXHi],AX
    LODSW
    MOV [_g_camTransXLo],AX
    LODSW
    MOV [_g_camTransXHi],AX
    LODSW
    MOV [_g_camTransYLo],AX
    LODSW
    MOV [_g_camTransYHi],AX
    LES SI,DWORD PTR [_g_modelStreamPtr]
    CALL processSceneObject
    POP SI
    DEC WORD PTR [_g_sortedObjCount]
    JZ short loc_0BBB
    JMP short loc_0B6A
loc_0BBB:
    RET
renderSortedList endp

processSceneObjectThunk proc near
    PUSH BP
    PUSH SI
    PUSH DI
    LES SI,DWORD PTR [_g_modelStreamPtr]
    CALL processSceneObject
    POP DI
    POP SI
    POP BP
    RET
processSceneObjectThunk endp

rotatePoint3dFar proc far
    PUSH BP
    PUSH SI
    PUSH DI
    MOV CX,[_g_objTransform]
    MOV AX,[_g_objRelY]
    MOV BP,[_g_objRelX]
    LES SI,DWORD PTR [_g_modelStreamPtr]
    CALL rotatePoint3d
    MOV [_g_modelStreamPtr],SI
    POP DI
    POP SI
    POP BP
    RETF
rotatePoint3dFar endp

processSceneObject proc near
    MOV AH,[_g_dacSupported]
    OR AH,AH
    JZ short loc_0C16
MOV AL, byte ptr [_g_camTransYHi + 1]
    CBW
    NOT AH
    AND AL,AH
    SUB AH,AH
    SHR AX,1
    MOV AH,AL
    SUB AH,0h
    JNS short loc_0C04
    SUB AH,AH
loc_0C04:
    CMP AH,7h
    JNG short loc_0C0B
    MOV AH,7h
loc_0C0B:
    SHL AH,1
    SHL AH,1
    SHL AH,1
    SHL AH,1
    ADD AH,80h
loc_0C16:
    MOV [_g_objShade],AH
    MOV AL,[ES:SI]
    AND AL,3Fh
    CMP AL,3Eh
    JL short loc_0C2B
    JZ short loc_0C28
    JMP near ptr drawModelDot
loc_0C28:
    JMP near ptr drawModelDots
loc_0C2B:
    MOV AX,[_g_objTransform+2]
    OR AX,[_g_objTransform+4]
    OR AX,[_g_objTransform+6]
    OR AL,AH
MOV byte ptr [_g_objHasRotation], AL
    JZ short loc_0C60
    PUSH SI
    MOV DI,offset objRotMatrix
    MOV CX,[_g_objTransform+2]
    MOV SI,[_g_objTransform+4]
    MOV BP,[_g_objTransform+6]
    CALL buildInverseRotationMatrix
    MOV BX,offset objRotMatrix
    MOV SI,offset _g_viewRotMatrix
    MOV DI,offset modelViewMatrix
    CALL multiplyMatrix3x3
    POP SI
    JMP short loc_0C96
    NOP
loc_0C60:
    MOV AX,[_g_viewRotMatrix]
    MOV [modelViewMatrix],AX
    MOV AX,[_g_viewRotMatrix+2]
    MOV [modelViewMatrix+2],AX
    MOV AX,[_g_viewRotMatrix+4]
    MOV [modelViewMatrix+4],AX
    MOV AX,[_g_viewRotMatrix+6]
    MOV [modelViewMatrix+6],AX
    MOV AX,[_g_viewRotMatrix+8]
    MOV [modelViewMatrix+8],AX
    MOV AX,[_g_viewRotMatrix+0Ah]
    MOV [modelViewMatrix+10],AX
    MOV AX,[_g_viewRotMatrix+0Ch]
    MOV [modelViewMatrix+12],AX
    MOV AX,[_g_viewRotMatrix+0Eh]
    MOV [modelViewMatrix+14],AX
    MOV AX,[_g_viewRotMatrix+10h]
    MOV [modelViewMatrix+16],AX
loc_0C96:
    MOV CX,[_g_objTransform]
    MOV AX,[_g_objRelY]
    MOV BP,[_g_objRelX]
    CALL rotatePoint3d
    CALL installDivZeroHandler
    CALL transformVertexList
    CALL projectModelEdges
    CALL renderPrimitiveList
    CALL installDivZeroVector
    RET
processSceneObject endp

rotatePoint3d proc near
    NEG BP
    NEG AX
    NEG CX
    CMP BYTE PTR [_g_objHasRotation],0h
    JNZ short loc_0CCF
    MOV [_g_objDirX],BP
    MOV [_g_objDirY],CX
    MOV [_g_objDirZ],AX
    JMP near ptr loc_0D5E
loc_0CCF:
    MOV [_g_rotInputX],AX
    CALL transposeOrientationMatrix
    PUSH SI
    MOV AX,[_g_rotInputX]
    IMUL WORD PTR [objRotMatrix+12]
    MOV DI,DX
    MOV SI,AX
    MOV AX,CX
    IMUL WORD PTR [objRotMatrix+6]
    ADD SI,AX
    ADC DI,DX
    MOV AX,BP
    IMUL WORD PTR [objRotMatrix]
    ADD SI,AX
    ADC DI,DX
    SHL SI,1
    RCL DI,1
    SHL SI,1
    ADC DI,BYTE PTR +0x0
    MOV [_g_objDirX],DI
    MOV AX,[_g_rotInputX]
    IMUL WORD PTR [objRotMatrix+14]
    MOV DI,DX
    MOV SI,AX
    MOV AX,CX
    IMUL WORD PTR [objRotMatrix+8]
    ADD SI,AX
    ADC DI,DX
    MOV AX,BP
    IMUL WORD PTR [objRotMatrix+2]
    ADD SI,AX
    ADC DI,DX
    SHL SI,1
    RCL DI,1
    SHL SI,1
    ADC DI,BYTE PTR +0x0
    MOV [_g_objDirY],DI
    MOV AX,[_g_rotInputX]
    IMUL WORD PTR [objRotMatrix+16]
    MOV DI,DX
    MOV SI,AX
    MOV AX,CX
    IMUL WORD PTR [objRotMatrix+10]
    ADD SI,AX
    ADC DI,DX
    MOV AX,BP
    IMUL WORD PTR [objRotMatrix+4]
    ADD SI,AX
    ADC DI,DX
    SHL SI,1
    RCL DI,1
    SHL SI,1
    ADC DI,BYTE PTR +0x0
    MOV [_g_objDirZ],DI
    POP SI
    CALL transposeOrientationMatrix
loc_0D5E:
    db 026h
    LODSB
    db 025h, 01Fh, 000h
    MOV [_g_modelEdgeCount],AX
    MOV CX,AX
    SUB AX,AX
    CMP CX,BYTE PTR +0x10
    JNG short loc_0D70
    INC AX
loc_0D70:
MOV byte ptr [_g_modelWideVtxFlag], AL
    MOV WORD PTR [_g_vtxSignMaskLo],0FFFFh
    MOV WORD PTR [_g_vtxSignMaskHi],0FFFFh
    OR CX,CX
    JZ short loc_0DC7
    MOV BX,1h
    SUB DI,DI
loc_0D88:
    PUSH BX
    db 026h
    LODSW
    IMUL WORD PTR [_g_objDirX]
    MOV BP,AX
    MOV BX,DX
    db 026h
    LODSW
    IMUL WORD PTR [_g_objDirZ]
    ADD BP,AX
    ADC BX,DX
    db 026h
    LODSW
    IMUL WORD PTR [_g_objDirY]
    ADD BP,AX
    ADC BX,DX
    db 026h
    LODSW
    CWD
    CMP BX,DX
    POP BX
    JG short loc_0DBF
    JL short loc_0DB5
    CMP BP,AX
    JNC short loc_0DBF
loc_0DB5:
    XOR [_g_vtxSignMaskLo],BX
    XOR [_g_vtxSignMaskHi],DI
    INC CH
loc_0DBF:
    SHL BX,1
    RCL DI,1
    DEC CL
    JNZ short loc_0D88
loc_0DC7:
MOV AL, byte ptr [_g_modelEdgeCount]
    CMP AL,4h
    JL short loc_0DD6
    CMP AL,CH
    JNZ short loc_0DD6
    INC WORD PTR [_g_posVisibleFlag]
loc_0DD6:
    RET
rotatePoint3d endp

    db 0C3h

seg001 ends

_advanceModelPointerLod equ advanceModelPointerLod
_insertSortedObject equ insertSortedObject
_processSceneObject equ processSceneObject
_projectSceneObject equ projectSceneObject
_renderSortedList equ renderSortedList
_renderSortedListFar equ renderSortedListFar
_rotatePoint3d equ rotatePoint3d
_rotatePoint3dFar equ rotatePoint3dFar
_skipDisplayListByLod equ skipDisplayListByLod
_storeObjTransformByOpcode equ storeObjTransformByOpcode
_transformAndCullObject equ transformAndCullObject
_transformAndCullObjectFar equ transformAndCullObjectFar

end
