; Specialized BCJ decoder for the SFX's single full-output x86 stream.
; The caller always supplies ip=0, encoding=decode, and initial state=0.
; Algorithm is specialized from 7-Zip SDK Bra86.c (Igor Pavlov, public domain).
bits 32
section .text
global _x86_Decode

_x86_Decode:
    push ebp
    push ebx
    push esi
    push edi

    mov esi, [esp + 20]         ; data
    mov edx, [esp + 24]         ; size
    cmp edx, 5
    jb .done
    sub edx, 4                  ; candidate limit (exclusive)
    xor edi, edi                ; bufferPos
    xor ebx, ebx                ; prevMask (initial state is zero)
    mov ebp, -1                 ; prevPosT
    jmp .scan

.done:
    pop edi
    pop esi
    pop ebx
    pop ebp
    ret

.scan:
    cmp edi, edx
    jae .done
    mov al, [esi]
    and al, 0xfe
    cmp al, 0xe8
    je .candidate
    inc esi
    inc edi
    jmp .scan

.candidate:
    mov eax, edi
    sub eax, ebp
    cmp eax, 3
    ja .mask_zero
    dec eax
    mov ecx, eax
    shl ebx, cl
    and ebx, 7
    test ebx, ebx
    jz .check_target

    cmp ebx, 1
    je .check_prev_1
    cmp ebx, 2
    je .check_prev_2
    cmp ebx, 4
    jne .reject
    mov al, [esi + 1]           ; p[4 - bitNumber[4]]
    jmp .test_prev_byte
.check_prev_1:
    mov al, [esi + 3]           ; p[4 - bitNumber[1]]
    jmp .test_prev_byte
.check_prev_2:
    mov al, [esi + 2]           ; p[4 - bitNumber[2]]
.test_prev_byte:
    inc al
    cmp al, 1
    jbe .reject
    jmp .check_target

.mask_zero:
    xor ebx, ebx
.check_target:
    mov al, [esi + 4]
    inc al
    cmp al, 1
    jbe .convert
    jmp .reject

.convert:
    mov eax, [esi + 1]          ; src, little endian
.adjust:
    lea ecx, [edi + 5]
    sub eax, ecx                ; dest = src - (ip + pos + 5), ip=0
    test ebx, ebx
    jz .write_target
    mov ebp, eax
    bsr ecx, ebx
    neg ecx
    lea ecx, [ecx * 8 + 16]     ; 16, 8, 0 for masks 1, 2, 4
    shr ebp, cl
    mov ecx, ebp
    inc cl
    cmp cl, 1
    jbe .adjust_again
    jmp .write_target
.adjust_again:
    bsr ecx, ebx
    lea ecx, [ecx * 8 + 8]      ; 8, 16, 24 for masks 1, 2, 4
    mov ebp, -1
    shr ebp, cl
    xor eax, ebp
    jmp .adjust

.write_target:
    mov ecx, eax
    shl ecx, 7
    sar ecx, 31
    shl ecx, 24
    and eax, 0x00ffffff
    or eax, ecx
    mov [esi + 1], eax
    mov ebp, edi
    add esi, 5
    add edi, 5
    jmp .scan

.reject:
    lea ebx, [ebx * 2 + 1]
    and ebx, 7
    mov ebp, edi
    inc esi
    inc edi
    jmp .scan
