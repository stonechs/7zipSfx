; 7-Zip BCJ2 x86 decoder, 32-bit cdecl, release-valid-input path.
; This is a direct assembler port of Bcj2_Decode with SFX_DEBUG checks omitted.
bits 32
section .text
global _Bcj2_Decode

; Args: buf0,size0,buf1,size1,buf2,size2,buf3,size3,outBuf,outSize
; Locals: mainEnd,outEnd,callPtr,jumpPtr,rangeCoderPtr,probPtr,bound,
;         prevByte,outBase,decodedBranch, followed by 258 UInt16 models.
_Bcj2_Decode:
    push ebp
    mov ebp, esp
    push ebx
    push esi
    push edi
    sub esp, 556

    ; Initialize all 258 probability models to 1024.
    lea edi, [ebp - 568]
    mov ecx, 258
    mov eax, 1024
    rep stosw

    ; Establish stream/output limits and cursors.
    mov esi, [ebp + 8]
    mov ecx, [ebp + 12]
    add ecx, esi
    mov [ebp - 16], ecx         ; mainEnd
    mov edi, [ebp + 40]
    mov [ebp - 48], edi         ; outBase
    mov ecx, [ebp + 44]
    add ecx, edi
    mov [ebp - 20], ecx         ; outEnd
    mov ecx, [ebp + 16]
    mov [ebp - 24], ecx         ; callPtr
    mov ecx, [ebp + 24]
    mov [ebp - 28], ecx         ; jumpPtr

    ; Initialize range decoder: range=FFFFFFFF, code=first five bytes.
    mov esi, [ebp + 32]
    xor edx, edx
    mov eax, -1
    mov ebx, 5
.init_range:
    shl edx, 8
    mov dl, [esi]
    inc esi
    dec ebx
    jnz .init_range
    mov [ebp - 32], esi         ; rangeCoderPtr
    mov esi, [ebp + 8]
    mov edi, [ebp + 40]
    mov dword [ebp - 44], 0     ; prevByte
    jmp .scan_main

.success:
    xor eax, eax                ; SZ_OK
    add esp, 556
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

.scan_main:
    cmp esi, [ebp - 16]
    jae .success
    cmp edi, [ebp - 20]
    jae .success
    ; Keep EAX intact: it holds the arithmetic range across the main-stream scan.
    mov bl, [esi]
    mov [edi], bl
    inc edi

    ; IsJ(prevByte, b): E8/E9 or the second byte of 0F 8x.
    mov cl, bl
    and cl, 0xfe
    cmp cl, 0xe8
    je .branch_opcode
    cmp byte [ebp - 44], 0x0f
    jne .copy_plain
    mov cl, bl
    and cl, 0xf0
    cmp cl, 0x80
    je .branch_opcode

.copy_plain:
    mov [ebp - 44], bl
    inc esi
    jmp .scan_main

.branch_opcode:
    ; The C decoder stops before decoding if this opcode filled the output.
    cmp edi, [ebp - 20]
    jae .success

    ; Select context model: E8=>p[prevByte], E9=>p[256], Jcc=>p[257].
    cmp byte [esi], 0xe8
    jne .not_call
    movzx ecx, byte [ebp - 44]
    lea ecx, [ebp + ecx * 2 - 568]
    jmp .model_selected
.not_call:
    cmp byte [esi], 0xe9
    jne .jcc_model
    lea ecx, [ebp - 56]         ; p[256]
    jmp .model_selected
.jcc_model:
    lea ecx, [ebp - 54]         ; p[257]
.model_selected:
    mov [ebp - 36], ecx         ; probPtr
    inc esi                     ; consume opcode from buf0

    movzx ebx, word [ecx]       ; ttt
    mov ecx, eax                ; range >> 11
    shr ecx, 11
    imul ecx, ebx               ; bound = (range >> 11) * ttt
    mov [ebp - 40], ecx         ; bound
    cmp edx, ecx                ; code < bound => bit 0
    jae .bit_one

.bit_zero:
    ; range=bound; p += (2048-p)>>5; prevByte=opcode.
    mov ecx, 2048
    sub ecx, ebx
    shr ecx, 5
    add ecx, ebx
    mov ebx, ecx
    mov ecx, [ebp - 36]
    mov [ecx], bx
    mov eax, [ebp - 40]
    xor ecx, ecx
    jmp .normalize

.bit_one:
    ; range-=bound; code-=bound; p -= p>>5.
    sub eax, ecx
    sub edx, ecx
    mov ecx, ebx
    shr ecx, 5
    sub ebx, ecx
    mov ecx, [ebp - 36]
    mov [ecx], bx
    mov ecx, 1

.normalize:
    cmp eax, 0x01000000
    jae .decoded
    shl eax, 8
    shl edx, 8
    mov ebx, [ebp - 32]
    inc dword [ebp - 32]
    movzx ebx, byte [ebx]
    or edx, ebx

.decoded:
    test ecx, ecx
    jne .merge_branch
    mov cl, [esi - 1]
    mov [ebp - 44], cl
    jmp .scan_main

.merge_branch:
    ; E8 uses CALL stream; E9 and Jcc use JUMP stream. Values are big-endian.
    cmp byte [esi - 1], 0xe8
    jne .read_jump
    mov ecx, [ebp - 24]
    add dword [ebp - 24], 4
    mov ecx, [ecx]
    bswap ecx
    jmp .make_relative
.read_jump:
    mov ecx, [ebp - 28]
    add dword [ebp - 28], 4
    mov ecx, [ecx]
    bswap ecx

.make_relative:
    ; dest = source - (outPos + 4), where outPos is relative to outBase.
    mov ebx, edi
    sub ebx, [ebp - 48]
    add ebx, 4
    sub ecx, ebx
    mov [edi], ecx
    add edi, 4
    mov ebx, ecx
    shr ebx, 24
    mov [ebp - 44], bl
    jmp .scan_main
