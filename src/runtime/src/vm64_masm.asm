option casemap:none

; Transitional VM64 single-frame stack interpreter. Context layout is checked
; by static_assert in vm64_masm_context.h. Windows x64 ABI, rcx=context.
; Supported opcodes are preflighted by C++; this does not implement calls,
; host calls or a production backend. The old execute.asm is unchanged.

CTX_CODE       equ 0
CTX_CODE_SIZE  equ 8
CTX_CONSTANTS  equ 16
CTX_CONST_SIZE equ 24
CTX_STACK      equ 32
CTX_STACK_MAX  equ 40
CTX_MAX_STEPS  equ 48
CTX_RESULT     equ 56
CTX_ERROR      equ 64
CTX_MEMORY     equ 72
CTX_MEMORY_SIZE equ 80
CTX_FRAME_BASE equ 88

ERR_INSTRUCTION equ 2
ERR_JUMP        equ 4
ERR_CONSTANT    equ 5
ERR_UNDERFLOW   equ 6
ERR_OVERFLOW    equ 7
ERR_MEMORY      equ 8
ERR_STEP        equ 13

.code
public vm64_masm_execute
vm64_masm_execute proc frame
    push rbx
    .pushreg rbx
    push r12
    .pushreg r12
    push r13
    .pushreg r13
    push r14
    .pushreg r14
    push r15
    .pushreg r15
    .endprolog
    mov r12, rcx
    mov r13, qword ptr [r12 + CTX_STACK]
    xor r14d, r14d             ; stack size
    xor r15d, r15d             ; instruction index
    xor ebx, ebx               ; steps

fetch:
    mov rax, qword ptr [r12 + CTX_MAX_STEPS]
    test rax, rax
    jz fetch_step
    cmp rbx, rax
    jae fail_step
fetch_step:
    inc rbx
    cmp r15, qword ptr [r12 + CTX_CODE_SIZE]
    jae fail_instruction
    mov rax, qword ptr [r12 + CTX_CODE]
    lea rax, [rax + r15*8]
    movzx r9d, byte ptr [rax]
    mov edx, dword ptr [rax + 4]
    inc r15

    cmp r9d, 0
    je push_i32
    cmp r9d, 1
    je push_u32
    cmp r9d, 2
    je push_pool
    cmp r9d, 3
    je pop_value
    cmp r9d, 4
    je dup_value
    cmp r9d, 5
    je swap_value
    cmp r9d, 6
    je binary
    cmp r9d, 7
    je binary
    cmp r9d, 8
    je binary
    cmp r9d, 16
    je binary
    cmp r9d, 17
    je binary
    cmp r9d, 18
    je binary
    cmp r9d, 23
    jb check_not
    cmp r9d, 28
    jbe binary
check_not:
    cmp r9d, 29
    je op_not
    cmp r9d, 30
    je op_jmp
    cmp r9d, 31
    je op_jmp_false
    cmp r9d, 32
    je op_jmp_true
    cmp r9d, 36
    je finish
    cmp r9d, 37
    je finish
    cmp r9d, 38
    je local_addr
    cmp r9d, 39
    jb fail_instruction
    cmp r9d, 45
    jbe load_value
    cmp r9d, 49
    jbe store_value
    jmp fail_instruction

; Decoding has already validated LOCAL_ADDR's nonnegative in-frame offset.
local_addr:
    mov eax, edx
    add rax, qword ptr [r12 + CTX_FRAME_BASE]
    jmp push_value

; All guest accesses reject null and use subtraction-based range checks.
; rax=address, rcx=width. r10 receives the host pointer.
load_value:
    test r14, r14
    jz fail_underflow
    mov rax, qword ptr [r13 + r14*8 - 8]
    mov ecx, 1
    cmp r9d, 41
    jb load_validate
    mov ecx, 2
    cmp r9d, 43
    jb load_validate
    mov ecx, 4
    cmp r9d, 45
    jb load_validate
    mov ecx, 8
load_validate:
    test rax, rax
    jz fail_memory
    mov r10, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r10
    ja fail_memory
    sub r10, rax
    cmp rcx, r10
    ja fail_memory
    mov r10, qword ptr [r12 + CTX_MEMORY]
    add r10, rax
    cmp r9d, 39
    je load_i8
    cmp r9d, 40
    je load_u8
    cmp r9d, 41
    je load_i16
    cmp r9d, 42
    je load_u16
    cmp r9d, 43
    je load_i32
    cmp r9d, 44
    je load_u32
    mov rax, qword ptr [r10]
    jmp load_done
load_i8:
    movsx rax, byte ptr [r10]
    jmp load_done
load_u8:
    movzx eax, byte ptr [r10]
    jmp load_done
load_i16:
    movsx rax, word ptr [r10]
    jmp load_done
load_u16:
    movzx eax, word ptr [r10]
    jmp load_done
load_i32:
    movsxd rax, dword ptr [r10]
    jmp load_done
load_u32:
    mov eax, dword ptr [r10]
load_done:
    mov qword ptr [r13 + r14*8 - 8], rax
    jmp fetch

store_value:
    cmp r14, 2
    jb fail_underflow
    mov rax, qword ptr [r13 + r14*8 - 16]
    mov r8, qword ptr [r13 + r14*8 - 8]
    sub r14, 2
    mov ecx, 1
    cmp r9d, 46
    je store_validate
    mov ecx, 2
    cmp r9d, 47
    je store_validate
    mov ecx, 4
    cmp r9d, 48
    je store_validate
    mov ecx, 8
store_validate:
    test rax, rax
    jz fail_memory
    mov r10, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r10
    ja fail_memory
    sub r10, rax
    cmp rcx, r10
    ja fail_memory
    mov r10, qword ptr [r12 + CTX_MEMORY]
    add r10, rax
    cmp r9d, 46
    je store_8
    cmp r9d, 47
    je store_16
    cmp r9d, 48
    je store_32
    mov qword ptr [r10], r8
    jmp fetch
store_8:
    mov byte ptr [r10], r8b
    jmp fetch
store_16:
    mov word ptr [r10], r8w
    jmp fetch
store_32:
    mov dword ptr [r10], r8d
    jmp fetch

push_i32:
    movsxd rax, edx
    jmp push_value
push_u32:
    mov eax, edx
    jmp push_value
push_pool:
    movsxd rax, edx
    cmp rax, qword ptr [r12 + CTX_CONST_SIZE]
    jae fail_constant
    mov rcx, qword ptr [r12 + CTX_CONSTANTS]
    mov rax, qword ptr [rcx + rax*8]
push_value:
    cmp r14, qword ptr [r12 + CTX_STACK_MAX]
    jae fail_overflow
    mov qword ptr [r13 + r14*8], rax
    inc r14
    jmp fetch
pop_value:
    test r14, r14
    jz fail_underflow
    dec r14
    jmp fetch
dup_value:
    test r14, r14
    jz fail_underflow
    mov rax, qword ptr [r13 + r14*8 - 8]
    jmp push_value
swap_value:
    cmp r14, 2
    jb fail_underflow
    mov rax, qword ptr [r13 + r14*8 - 8]
    mov rcx, qword ptr [r13 + r14*8 - 16]
    mov qword ptr [r13 + r14*8 - 8], rcx
    mov qword ptr [r13 + r14*8 - 16], rax
    jmp fetch
op_not:
    test r14, r14
    jz fail_underflow
    cmp qword ptr [r13 + r14*8 - 8], 0
    sete al
    movzx eax, al
    mov qword ptr [r13 + r14*8 - 8], rax
    jmp fetch

binary:
    cmp r14, 2
    jb fail_underflow
    mov rax, qword ptr [r13 + r14*8 - 16]
    mov r8, qword ptr [r13 + r14*8 - 8]
    dec r14
    cmp r9d, 6
    je add32
    cmp r9d, 7
    je sub32
    cmp r9d, 8
    je mul32
    cmp r9d, 16
    je add64
    cmp r9d, 17
    je sub64
    cmp r9d, 18
    je mul64
    cmp r9d, 23
    je equal64
    cmp r9d, 24
    je unequal64
    cmp r9d, 25
    je less_i32
    cmp r9d, 26
    je less_u32
    cmp r9d, 27
    je less_i64
    cmp r9d, 28
    je less_u64
    jmp fail_instruction
add32:
    add eax, r8d
    movsxd rax, eax
    jmp binary_done
sub32:
    sub eax, r8d
    movsxd rax, eax
    jmp binary_done
mul32:
    imul eax, r8d
    movsxd rax, eax
    jmp binary_done
add64:
    add rax, r8
    jmp binary_done
sub64:
    sub rax, r8
    jmp binary_done
mul64:
    imul rax, r8
    jmp binary_done
equal64:
    cmp rax, r8
    sete al
    jmp normalize_bool
unequal64:
    cmp rax, r8
    setne al
    jmp normalize_bool
less_i32:
    cmp eax, r8d
    setl al
    jmp normalize_bool
less_u32:
    cmp eax, r8d
    setb al
    jmp normalize_bool
less_i64:
    cmp rax, r8
    setl al
    jmp normalize_bool
less_u64:
    cmp rax, r8
    setb al
normalize_bool:
    movzx eax, al
binary_done:
    mov qword ptr [r13 + r14*8 - 8], rax
    jmp fetch

op_jmp_false:
    test r14, r14
    jz fail_underflow
    dec r14
    cmp qword ptr [r13 + r14*8], 0
    jne fetch
    jmp op_jmp
op_jmp_true:
    test r14, r14
    jz fail_underflow
    dec r14
    cmp qword ptr [r13 + r14*8], 0
    je fetch
op_jmp:
    movsxd rax, edx
    cmp rax, qword ptr [r12 + CTX_CODE_SIZE]
    jae fail_jump
    mov r15, rax
    jmp fetch
finish:
    test r14, r14
    jz fail_underflow
    mov rax, qword ptr [r13 + r14*8 - 8]
    mov qword ptr [r12 + CTX_RESULT], rax
    mov dword ptr [r12 + CTX_ERROR], 0
    jmp done
fail_instruction:
    mov eax, ERR_INSTRUCTION
    jmp fail
fail_jump:
    mov eax, ERR_JUMP
    jmp fail
fail_constant:
    mov eax, ERR_CONSTANT
    jmp fail
fail_underflow:
    mov eax, ERR_UNDERFLOW
    jmp fail
fail_overflow:
    mov eax, ERR_OVERFLOW
    jmp fail
fail_memory:
    mov eax, ERR_MEMORY
    jmp fail
fail_step:
    mov eax, ERR_STEP
fail:
    mov dword ptr [r12 + CTX_ERROR], eax
done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret
vm64_masm_execute endp
end
