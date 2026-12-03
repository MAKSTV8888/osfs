option casemap:none

; ============================================================
; void execute_internal(ExecContext* ctx)
;
; Windows x64 ABI: ctx pointer in RCX
;
; Full bytecode interpreter in x64 assembly.
; All opcodes supported.
; SYSCALL delegates to C++ bridge function.
; Float operations use SSE instructions.
; ============================================================

; ExecContext field offsets (x64, must match static_assert in vm.cpp)
CTX_STACK           equ 0
CTX_STACK_TOP       equ 8
CTX_FRAMES          equ 16
CTX_FRAME_COUNT     equ 24
CTX_GLOBALS         equ 32
CTX_MEMORY          equ 40
CTX_MEMORY_SIZE     equ 48
CTX_HEAP_TOP        equ 56
CTX_SP              equ 64
CTX_FUNCTIONS       equ 72
CTX_FUNCTION_COUNT  equ 80
CTX_STRING_ADDRS    equ 88
CTX_STRING_COUNT    equ 96
CTX_SYSCALL         equ 104
CTX_USER_DATA       equ 112
CTX_EXIT_CODE       equ 120
CTX_ERROR_CODE      equ 124
CTX_RETURN_VALUE    equ 128
CTX_MAX_STACK       equ 136
CTX_MAX_FRAMES      equ 140
CTX_GLOBAL_BASE     equ 144

; Frame layout (32 bytes)
FRAME_FUNC_INDEX    equ 0
FRAME_IP            equ 4
FRAME_BASE_PTR      equ 8
FRAME_SAVED_SP      equ 16
FRAME_STACK_BASE    equ 24
FRAME_SIZE          equ 32

; Function layout (24 bytes with padding)
FUNC_INSTRUCTIONS   equ 0
FUNC_INSTR_COUNT    equ 8
FUNC_PARAM_COUNT    equ 12
FUNC_FRAME_SIZE     equ 16
FUNC_SIZE           equ 24

; Instruction layout (packed, 5 bytes)
INSTR_OPCODE        equ 0
INSTR_OPERAND       equ 1
INSTR_SIZE          equ 9

; Limits
MAX_STACK           equ 65536
MAX_FRAMES          equ 1024
MAX_GLOBALS         equ 256

; Error codes
ERR_NONE            equ 0
ERR_INVALID_BC      equ 1
ERR_STACK_OVER      equ 2
ERR_STACK_UNDER     equ 3
ERR_INVALID_LOCAL   equ 4
ERR_INVALID_JUMP    equ 5
ERR_INVALID_FUNC    equ 6
ERR_DIV_ZERO        equ 7
ERR_INVALID_OP      equ 8
ERR_SYSCALL_FAIL    equ 9

; Opcode values
OP_PUSH_CONST       equ 0
OP_POP              equ 1
OP_DUP              equ 2
OP_LOAD_GLOBAL      equ 3
OP_STORE_GLOBAL     equ 4
OP_ADD              equ 5
OP_SUB              equ 6
OP_MUL              equ 7
OP_DIV              equ 8
OP_MOD              equ 9
OP_NEG              equ 10
OP_CMP_EQ           equ 11
OP_CMP_NE           equ 12
OP_CMP_LT           equ 13
OP_CMP_GT           equ 14
OP_CMP_LE           equ 15
OP_CMP_GE           equ 16
OP_NOT              equ 17
OP_JMP              equ 18
OP_JMP_IF_FALSE     equ 19
OP_JMP_IF_TRUE      equ 20
OP_CALL             equ 21
OP_RET              equ 22
OP_SYSCALL          equ 23
OP_HALT             equ 24
OP_LOAD_8           equ 25
OP_LOAD_32          equ 26
OP_STORE_8          equ 27
OP_STORE_32         equ 28
OP_ALLOCA           equ 29
OP_LOAD_STRING      equ 30
OP_LOAD_LOCAL_ADDR  equ 31
OP_SWAP             equ 32
OP_UDIV             equ 33
OP_UMOD             equ 34
OP_UCMP_LT          equ 35
OP_UCMP_GT          equ 36
OP_UCMP_LE          equ 37
OP_UCMP_GE          equ 38
OP_LOAD_I8          equ 39
OP_LOAD_U8          equ 40
OP_LOAD_I16         equ 41
OP_LOAD_U16         equ 42
OP_STORE_16         equ 43
OP_FADD             equ 44
OP_FSUB             equ 45
OP_FMUL             equ 46
OP_FDIV             equ 47
OP_FCMP_EQ          equ 48
OP_FCMP_NE          equ 49
OP_FCMP_LT          equ 50
OP_FCMP_GT          equ 51
OP_FCMP_LE          equ 52
OP_FCMP_GE          equ 53
OP_I2F              equ 54
OP_F2I              equ 55
OP_FNEG             equ 56
OP_CALL_INDIRECT    equ 57
OP_LOAD_LOCAL_32    equ 58
OP_STORE_LOCAL_32   equ 59
OP_INC_LOCAL        equ 60
OP_ADD_I64          equ 61
OP_SUB_I64          equ 62
OP_MUL_I64          equ 63
OP_CMP_LT_I64       equ 64
OP_LOAD_64          equ 65
OP_STORE_64         equ 66
OP_DIV_I64           equ 67
OP_MOD_I64           equ 68
OP_UDIV_I64          equ 69
OP_UMOD_I64          equ 70
OP_NEG_I64           equ 71
OP_CMP_EQ_I64        equ 72
OP_CMP_NE_I64        equ 73
OP_CMP_GT_I64        equ 74
OP_CMP_LE_I64        equ 75
OP_CMP_GE_I64        equ 76
OP_UCMP_LT_I64       equ 77
OP_UCMP_GT_I64       equ 78
OP_UCMP_LE_I64       equ 79
OP_UCMP_GE_I64       equ 80
OP_I32_TO_I64        equ 81
OP_U32_TO_I64        equ 82
OP_F64_ADD           equ 83
OP_F64_SUB           equ 84
OP_F64_MUL           equ 85
OP_F64_DIV           equ 86
OP_F64_NEG           equ 87
OP_F64_CMP_EQ        equ 88
OP_F64_CMP_NE        equ 89
OP_F64_CMP_LT        equ 90
OP_F64_CMP_GT        equ 91
OP_F64_CMP_LE        equ 92
OP_F64_CMP_GE        equ 93
OP_I64_TO_F64        equ 94
OP_F64_TO_I64        equ 95
OP_F32_TO_F64        equ 96
OP_F64_TO_F32        equ 97
OP_ALLOCA_64         equ 98
OP_U64_TO_F64        equ 99
OP_F64_TO_U64        equ 100
OP_I64_TO_F32        equ 101
OP_F32_TO_I64        equ 102
OP_U64_TO_F32        equ 103
OP_F32_TO_U64        equ 104
OP_LOAD_GLOBAL_ADDR equ 105

; External C++ bridge for syscall
extern syscall_bridge: proc

.data
    align 16
    float_sign_mask dq 8000000080000000h, 8000000080000000h
    f64_two63 dq 43E0000000000000h
    f64_two64 dq 43F0000000000000h

.code

public execute_internal

; ============================================================
; Helper: get current frame pointer in RSI
; Clobbers: EAX, ECX
; ============================================================
get_current_frame macro
    mov eax, dword ptr [r12 + CTX_FRAME_COUNT]
    dec eax
    imul ecx, eax, FRAME_SIZE
    mov rsi, qword ptr [r12 + CTX_FRAMES]
    lea rsi, [rsi + rcx]
endm

execute_internal proc
    push rbp
    mov rbp, rsp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 64             ; Shadow space + alignment

    jmp execute_start

align 8
jump_table:
    dq op_push_const
    dq op_pop
    dq op_dup
    dq op_load_global
    dq op_store_global
    dq op_add
    dq op_sub
    dq op_mul
    dq op_div
    dq op_mod
    dq op_neg
    dq op_cmp_eq
    dq op_cmp_ne
    dq op_cmp_lt
    dq op_cmp_gt
    dq op_cmp_le
    dq op_cmp_ge
    dq op_not
    dq op_jmp
    dq op_jmp_if_false
    dq op_jmp_if_true
    dq op_call
    dq op_ret
    dq op_syscall
    dq op_halt
    dq op_load_u8
    dq op_load_32
    dq op_store_8
    dq op_store_32
    dq op_alloca
    dq op_load_string
    dq op_load_local_addr
    dq op_swap
    dq op_udiv
    dq op_umod
    dq op_ucmp_lt
    dq op_ucmp_gt
    dq op_ucmp_le
    dq op_ucmp_ge
    dq op_load_i8
    dq op_load_u8
    dq op_load_i16
    dq op_load_u16
    dq op_store_16
    dq op_fadd
    dq op_fsub
    dq op_fmul
    dq op_fdiv
    dq op_fcmp_eq
    dq op_fcmp_ne
    dq op_fcmp_lt
    dq op_fcmp_gt
    dq op_fcmp_le
    dq op_fcmp_ge
    dq op_i2f
    dq op_f2i
    dq op_fneg
    dq op_call_indirect
    dq op_load_local_32
    dq op_store_local_32
    dq op_inc_local
    dq op_add_i64
    dq op_sub_i64
    dq op_mul_i64
    dq op_cmp_lt_i64
    dq op_load_64
    dq op_store_64
    dq op_div_i64
    dq op_mod_i64
    dq op_udiv_i64
    dq op_umod_i64
    dq op_neg_i64
    dq op_cmp_eq_i64
    dq op_cmp_ne_i64
    dq op_cmp_gt_i64
    dq op_cmp_le_i64
    dq op_cmp_ge_i64
    dq op_ucmp_lt_i64
    dq op_ucmp_gt_i64
    dq op_ucmp_le_i64
    dq op_ucmp_ge_i64
    dq op_i32_to_i64
    dq op_u32_to_i64
    dq op_f64_add
    dq op_f64_sub
    dq op_f64_mul
    dq op_f64_div
    dq op_f64_neg
    dq op_f64_cmp_eq
    dq op_f64_cmp_ne
    dq op_f64_cmp_lt
    dq op_f64_cmp_gt
    dq op_f64_cmp_le
    dq op_f64_cmp_ge
    dq op_i64_to_f64
    dq op_f64_to_i64
    dq op_f32_to_f64
    dq op_f64_to_f32
    dq op_alloca_64
    dq op_u64_to_f64
    dq op_f64_to_u64
    dq op_i64_to_f32
    dq op_f32_to_i64
    dq op_u64_to_f32
    dq op_f32_to_u64
    dq op_load_global_addr
    dq op_bit_and_32
    dq op_bit_or_32
    dq op_bit_xor_32
    dq op_bit_not_32
    dq op_shl_32
    dq op_shr_i32
    dq op_shr_u32
    dq op_bit_and_64
    dq op_bit_or_64
    dq op_bit_xor_64
    dq op_bit_not_64
    dq op_shl_64
    dq op_shr_i64
    dq op_shr_u64

execute_start:
    ; R12 = ctx*
    ; R13 = stack base (int64_t*)
    ; R14D = stack_top
    ; R15 = globals (int64_t*)
    ; RBX = memory (uint8_t*)
    mov r12, rcx
    mov r13, qword ptr [r12 + CTX_STACK]
    mov r14d, dword ptr [r12 + CTX_STACK_TOP]
    mov r15, qword ptr [r12 + CTX_GLOBALS]
    mov rbx, qword ptr [r12 + CTX_MEMORY]

dispatch:
    mov eax, dword ptr [r12 + CTX_FRAME_COUNT]
    test eax, eax
    jle exit_success

    ; Get current frame -> RSI
    get_current_frame

    ; Validate function index
    mov eax, dword ptr [rsi + FRAME_FUNC_INDEX]
    cmp eax, dword ptr [r12 + CTX_FUNCTION_COUNT]
    jae err_invalid_func

    ; Get function* -> RDI
    mov ecx, eax
    imul rcx, FUNC_SIZE
    mov rdi, qword ptr [r12 + CTX_FUNCTIONS]
    lea rdi, [rdi + rcx]

    ; Validate instructions
    mov r8, qword ptr [rdi + FUNC_INSTRUCTIONS]
    test r8, r8
    jz err_invalid_bc

    ; Validate IP
    mov eax, dword ptr [rsi + FRAME_IP]
    cmp eax, dword ptr [rdi + FUNC_INSTR_COUNT]
    jae err_invalid_bc

    ; Get instruction* -> R9
    mov ecx, eax
    imul rcx, INSTR_SIZE
    lea r9, [r8 + rcx]

    ; IP++
    inc dword ptr [rsi + FRAME_IP]

    ; Decode
    movzx eax, byte ptr [r9 + INSTR_OPCODE]
    mov rdx, qword ptr [r9 + INSTR_OPERAND]

    ; ==================== DISPATCH (jump table) ====================

    cmp eax, 119
    ja err_invalid_op
    lea r10, [jump_table]
    jmp qword ptr [r10 + rax*8]

    ; ==================== STACK ====================

op_push_const:
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    movsxd rcx, r14d
    mov qword ptr [r13 + rcx*8], rdx
    inc r14d
    jmp dispatch

op_pop:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    jmp dispatch

op_dup:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

op_swap:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r13 + rcx*8 - 16]
    mov qword ptr [r13 + rcx*8 - 8], r8
    mov qword ptr [r13 + rcx*8 - 16], rax
    jmp dispatch

    ; ==================== GLOBALS ====================

op_load_global:
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    cmp rdx, MAX_GLOBALS
    jae err_invalid_local
    movsxd rcx, edx
    mov rax, qword ptr [r15 + rcx*8]
    movsxd rcx, r14d
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

op_load_global_addr:
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    cmp rdx, MAX_GLOBALS
    jae err_invalid_local
    mov rax, qword ptr [r12 + CTX_GLOBAL_BASE]
    cmp rax, -1
    je err_invalid_local
    lea rax, [rax + rdx*8]
    movsxd rcx, r14d
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

op_store_global:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8]
    cmp rdx, MAX_GLOBALS
    jae err_invalid_local
    movsxd rcx, edx
    mov qword ptr [r15 + rcx*8], rax
    jmp dispatch

    ; ==================== ARITHMETIC ====================

; These operate on complete 64-bit values rather than the legacy low word.
op_bit_and_32:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    and eax, dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_bit_or_32:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    or eax, dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_bit_xor_32:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    xor eax, dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_bit_not_32:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    not eax
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_shl_32:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r8, r14d
    mov rcx, qword ptr [r13 + r8*8]
    cmp rcx, 32
    jae err_invalid_bc
    mov eax, dword ptr [r13 + r8*8 - 8]
    shl eax, cl
    movsxd rax, eax
    mov qword ptr [r13 + r8*8 - 8], rax
    jmp dispatch

op_shr_i32:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r8, r14d
    mov rcx, qword ptr [r13 + r8*8]
    cmp rcx, 32
    jae err_invalid_bc
    mov eax, dword ptr [r13 + r8*8 - 8]
    sar eax, cl
    movsxd rax, eax
    mov qword ptr [r13 + r8*8 - 8], rax
    jmp dispatch

op_shr_u32:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r8, r14d
    mov rcx, qword ptr [r13 + r8*8]
    cmp rcx, 32
    jae err_invalid_bc
    mov eax, dword ptr [r13 + r8*8 - 8]
    shr eax, cl
    movsxd rax, eax
    mov qword ptr [r13 + r8*8 - 8], rax
    jmp dispatch

op_bit_and_64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    and rax, qword ptr [r13 + rcx*8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_bit_or_64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    or rax, qword ptr [r13 + rcx*8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_bit_xor_64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    xor rax, qword ptr [r13 + rcx*8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_bit_not_64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    not rax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_shl_64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r8, r14d
    mov rcx, qword ptr [r13 + r8*8]
    cmp rcx, 64
    jae err_invalid_bc
    mov rax, qword ptr [r13 + r8*8 - 8]
    shl rax, cl
    mov qword ptr [r13 + r8*8 - 8], rax
    jmp dispatch

op_shr_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r8, r14d
    mov rcx, qword ptr [r13 + r8*8]
    cmp rcx, 64
    jae err_invalid_bc
    mov rax, qword ptr [r13 + r8*8 - 8]
    sar rax, cl
    mov qword ptr [r13 + r8*8 - 8], rax
    jmp dispatch

op_shr_u64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r8, r14d
    mov rcx, qword ptr [r13 + r8*8]
    cmp rcx, 64
    jae err_invalid_bc
    mov rax, qword ptr [r13 + r8*8 - 8]
    shr rax, cl
    mov qword ptr [r13 + r8*8 - 8], rax
    jmp dispatch

op_add_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    add rax, qword ptr [r13 + rcx*8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_sub_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    sub rax, qword ptr [r13 + rcx*8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_mul_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    imul rax, qword ptr [r13 + rcx*8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_lt_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setl al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch


; Additional full-width scalar operations.
op_div_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov r8, qword ptr [r13 + rcx*8]
    test r8, r8
    jz err_div_zero
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp r8, -1
    jne @F
    mov rdx, 8000000000000000h
    cmp rax, rdx
    je err_invalid_bc
@@:
    cqo
    idiv r8
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_mod_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov r8, qword ptr [r13 + rcx*8]
    test r8, r8
    jz err_div_zero
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp r8, -1
    jne @F
    mov rdx, 8000000000000000h
    cmp rax, rdx
    je err_invalid_bc
@@:
    cqo
    idiv r8
    mov qword ptr [r13 + rcx*8 - 8], rdx
    jmp dispatch

op_udiv_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov r8, qword ptr [r13 + rcx*8]
    test r8, r8
    jz err_div_zero
    mov rax, qword ptr [r13 + rcx*8 - 8]
    xor edx, edx
    div r8
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_umod_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov r8, qword ptr [r13 + rcx*8]
    test r8, r8
    jz err_div_zero
    mov rax, qword ptr [r13 + rcx*8 - 8]
    xor edx, edx
    div r8
    mov qword ptr [r13 + rcx*8 - 8], rdx
    jmp dispatch

op_neg_i64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    neg rax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_i32_to_i64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_u32_to_i64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov eax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_eq_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    sete al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_ne_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setne al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_gt_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setg al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_le_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setle al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_ge_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setge al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_ucmp_lt_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setb al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_ucmp_gt_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    seta al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_ucmp_le_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setbe al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_ucmp_ge_i64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    cmp rax, qword ptr [r13 + rcx*8]
    setae al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f64_add:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    addsd xmm0, qword ptr [r13 + rcx*8]
    movsd qword ptr [r13 + rcx*8 - 8], xmm0
    jmp dispatch

op_f64_sub:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    subsd xmm0, qword ptr [r13 + rcx*8]
    movsd qword ptr [r13 + rcx*8 - 8], xmm0
    jmp dispatch

op_f64_mul:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    mulsd xmm0, qword ptr [r13 + rcx*8]
    movsd qword ptr [r13 + rcx*8 - 8], xmm0
    jmp dispatch

op_f64_div:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    divsd xmm0, qword ptr [r13 + rcx*8]
    movsd qword ptr [r13 + rcx*8 - 8], xmm0
    jmp dispatch

op_f64_cmp_eq:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    ucomisd xmm0, qword ptr [r13 + rcx*8]
    sete al
    setnp dl
    and al, dl
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f64_cmp_ne:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    ucomisd xmm0, qword ptr [r13 + rcx*8]
    setne al
    setp dl
    or al, dl
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f64_cmp_lt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    ucomisd xmm0, qword ptr [r13 + rcx*8]
    setb al
    setnp dl
    and al, dl
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f64_cmp_gt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    ucomisd xmm0, qword ptr [r13 + rcx*8]
    seta al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f64_cmp_le:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    ucomisd xmm0, qword ptr [r13 + rcx*8]
    setbe al
    setnp dl
    and al, dl
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f64_cmp_ge:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
    ucomisd xmm0, qword ptr [r13 + rcx*8]
    setae al
    movzx eax, al
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f64_neg:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov rax, 8000000000000000h
    xor qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_i64_to_f64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvtsi2sd xmm0, qword ptr [r13 + rcx*8 - 8]
    movsd qword ptr [r13 + rcx*8 - 8], xmm0
    jmp dispatch

op_f64_to_i64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvttsd2si rax, qword ptr [r13 + rcx*8 - 8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f32_to_f64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvtss2sd xmm0, dword ptr [r13 + rcx*8 - 8]
    movsd qword ptr [r13 + rcx*8 - 8], xmm0
    jmp dispatch

op_f64_to_f32:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvtsd2ss xmm0, qword ptr [r13 + rcx*8 - 8]
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_u64_to_f64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    test rax, rax
    js u64_to_f64_large
    cvtsi2sd xmm0, rax
    jmp u64_to_f64_done
u64_to_f64_large:
    mov rdx, rax
    and eax, 1
    shr rdx, 1
    or rdx, rax
    cvtsi2sd xmm0, rdx
    addsd xmm0, xmm0
u64_to_f64_done:
    movsd qword ptr [r13 + rcx*8 - 8], xmm0
    jmp dispatch

; Out of range, negative and NaN conversion inputs produce zero.
op_f64_to_u64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    movsd xmm0, qword ptr [r13 + rcx*8 - 8]
f64_to_u64_value:
    xorpd xmm1, xmm1
    ucomisd xmm0, xmm1
    jp f64_to_u64_invalid
    jb f64_to_u64_invalid
    ucomisd xmm0, qword ptr [f64_two64]
    jae f64_to_u64_invalid
    ucomisd xmm0, qword ptr [f64_two63]
    jb f64_to_u64_small
    subsd xmm0, qword ptr [f64_two63]
    cvttsd2si rax, xmm0
    bts rax, 63
    jmp f64_to_u64_done
f64_to_u64_small:
    cvttsd2si rax, xmm0
    jmp f64_to_u64_done
f64_to_u64_invalid:
    xor eax, eax
f64_to_u64_done:
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_i64_to_f32:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvtsi2ss xmm0, qword ptr [r13 + rcx*8 - 8]
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f32_to_i64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvttss2si rax, dword ptr [r13 + rcx*8 - 8]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_u64_to_f32:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    test rax, rax
    js u64_to_f32_large
    cvtsi2ss xmm0, rax
    jmp u64_to_f32_done
u64_to_f32_large:
    mov rdx, rax
    and eax, 1
    shr rdx, 1
    or rdx, rax
    cvtsi2ss xmm0, rdx
    addss xmm0, xmm0
u64_to_f32_done:
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f32_to_u64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvtss2sd xmm0, dword ptr [r13 + rcx*8 - 8]
    jmp f64_to_u64_value

op_add:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    add eax, dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_sub:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    sub eax, dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_mul:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    imul eax, dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_div:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    movsxd rcx, r14d
    mov ecx, dword ptr [r13 + rcx*8 - 8]   ; divisor (top)
    test ecx, ecx
    jz err_div_zero
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]   ; dividend
    cmp eax, 80000000h
    jne @F
    cmp dword ptr [r13 + rcx*8], -1
    je err_invalid_bc
@@:
    cdq
    idiv dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_mod:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    movsxd rcx, r14d
    mov ecx, dword ptr [r13 + rcx*8 - 8]
    test ecx, ecx
    jz err_div_zero
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, 80000000h
    jne @F
    cmp dword ptr [r13 + rcx*8], -1
    je err_invalid_bc
@@:
    cdq
    idiv dword ptr [r13 + rcx*8]
    movsxd rax, edx
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_neg:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    neg eax
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== UNSIGNED ====================

op_udiv:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    movsxd rcx, r14d
    mov ecx, dword ptr [r13 + rcx*8 - 8]
    test ecx, ecx
    jz err_div_zero
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    xor edx, edx
    div dword ptr [r13 + rcx*8]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_umod:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    movsxd rcx, r14d
    mov ecx, dword ptr [r13 + rcx*8 - 8]
    test ecx, ecx
    jz err_div_zero
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    xor edx, edx
    div dword ptr [r13 + rcx*8]
    movsxd rax, edx
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== SIGNED COMPARISON ====================

op_cmp_eq:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    sete al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_ne:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setne al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_lt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setl al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_gt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setg al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_le:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setle al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_cmp_ge:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setge al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== UNSIGNED COMPARISON ====================

op_ucmp_lt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setb al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_ucmp_gt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    seta al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_ucmp_le:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setbe al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_ucmp_ge:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8 - 8]
    cmp eax, dword ptr [r13 + rcx*8]
    setae al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_not:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cmp qword ptr [r13 + rcx*8 - 8], 0
    sete al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== JUMPS ====================

op_jmp:
    mov ecx, dword ptr [rdi + FUNC_INSTR_COUNT]
    cmp rdx, rcx
    jae err_invalid_bc
    mov dword ptr [rsi + FRAME_IP], edx
    jmp dispatch

op_jmp_if_false:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    movsxd rcx, r14d
    cmp qword ptr [r13 + rcx*8], 0
    jne dispatch
    mov ecx, dword ptr [rdi + FUNC_INSTR_COUNT]
    cmp rdx, rcx
    jae err_invalid_bc
    mov dword ptr [rsi + FRAME_IP], edx
    jmp dispatch

op_jmp_if_true:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    movsxd rcx, r14d
    cmp qword ptr [r13 + rcx*8], 0
    je dispatch
    mov ecx, dword ptr [rdi + FUNC_INSTR_COUNT]
    cmp rdx, rcx
    jae err_invalid_bc
    mov dword ptr [rsi + FRAME_IP], edx
    jmp dispatch

    ; ==================== CALL ====================

op_call:
    mov rax, rdx
    jmp do_call

op_call_indirect:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8]
    test rax, rax
    jz err_invalid_func
    dec rax
    mov ecx, dword ptr [r12 + CTX_FUNCTION_COUNT]
    cmp rax, rcx
    jae err_invalid_func

do_call:
    ; RAX = target function index
    mov ecx, dword ptr [r12 + CTX_FUNCTION_COUNT]
    cmp rax, rcx
    jae err_invalid_func

    ; target function* -> R8
    mov ecx, eax
    imul rcx, FUNC_SIZE
    mov r8, qword ptr [r12 + CTX_FUNCTIONS]
    lea r8, [r8 + rcx]

    ; Parameter slots must fit the frame before touching guest memory.
    mov ecx, dword ptr [r8 + FUNC_PARAM_COUNT]
    mov edx, ecx
    shl rdx, 3
    mov r10, qword ptr [r8 + FUNC_FRAME_SIZE]
    cmp rdx, r10
    ja err_invalid_bc

    ; Pop params from stack
    mov edx, r14d
    sub edx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp edx, ecx
    jb err_stack_under
    sub r14d, ecx

    ; Check frame limit
    mov ecx, dword ptr [r12 + CTX_FRAME_COUNT]
    cmp ecx, dword ptr [r12 + CTX_MAX_FRAMES]
    jge err_stack_over

    ; New frame = frames + frame_count * FRAME_SIZE
    imul edx, ecx, FRAME_SIZE
    mov r9, qword ptr [r12 + CTX_FRAMES]
    lea r9, [r9 + rdx]

    ; Fill frame
    mov dword ptr [r9 + FRAME_FUNC_INDEX], eax
    mov dword ptr [r9 + FRAME_IP], 0
    mov dword ptr [r9 + FRAME_STACK_BASE], r14d
    mov rdx, qword ptr [r12 + CTX_SP]
    mov qword ptr [r9 + FRAME_SAVED_SP], rdx

    ; Allocate frame memory
    mov rcx, qword ptr [r8 + FUNC_FRAME_SIZE]
    test rcx, rcx
    jz call_no_frame_mem

    ; Validate and allocate the frame.
    test rbx, rbx
    jz err_stack_over
    cmp rdx, rcx
    jb err_stack_over
    sub rdx, rcx
    cmp rdx, qword ptr [r12 + CTX_HEAP_TOP]
    jb err_stack_over
    mov qword ptr [r9 + FRAME_BASE_PTR], rdx
    mov qword ptr [r12 + CTX_SP], rdx

    ; memset(memory + base_ptr, 0, frame_size)
    push rax
    push r8
    mov rdi, rdx                        ; dest = memory + base_ptr
    add rdi, rbx
    xor eax, eax
    mov rcx, qword ptr [r8 + FUNC_FRAME_SIZE]
    rep stosb
    pop r8
    pop rax
    jmp call_copy_params

call_no_frame_mem:
    mov qword ptr [r9 + FRAME_BASE_PTR], rdx

call_copy_params:
    ; Copy complete eight-byte argument slots into the frame.
    mov ecx, dword ptr [r8 + FUNC_PARAM_COUNT]
    test ecx, ecx
    jz call_done

    mov rdx, qword ptr [r9 + FRAME_BASE_PTR]
    xor eax, eax

call_copy_loop:
    movsxd r10, r14d
    add r10d, eax
    mov r10, qword ptr [r13 + r10*8]

    lea r11, [rbx + rdx]
    movsxd rdi, eax
    mov qword ptr [r11 + rdi*8], r10

    inc eax
    cmp eax, ecx
    jl call_copy_loop

call_done:
    ; frame_count++
    mov ecx, dword ptr [r12 + CTX_FRAME_COUNT]
    inc ecx
    mov dword ptr [r12 + CTX_FRAME_COUNT], ecx
    jmp dispatch

    ; ==================== RET ====================

op_ret:
    xor eax, eax
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle op_ret_no_value
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8]

op_ret_no_value:
    ; Discard all values left in this frame, preserving the caller's stack.
    mov r14d, dword ptr [rsi + FRAME_STACK_BASE]
    ; Restore sp
    mov ecx, dword ptr [r12 + CTX_FRAME_COUNT]
    dec ecx
    imul edx, ecx, FRAME_SIZE
    mov r8, qword ptr [r12 + CTX_FRAMES]
    mov rdx, qword ptr [r8 + rdx + FRAME_SAVED_SP]
    mov qword ptr [r12 + CTX_SP], rdx

    ; frame_count--
    mov dword ptr [r12 + CTX_FRAME_COUNT], ecx

    test ecx, ecx
    jle op_ret_exit

    ; Push return value
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    movsxd rcx, r14d
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

op_ret_exit:
    mov qword ptr [r12 + CTX_RETURN_VALUE], rax
    mov dword ptr [r12 + CTX_EXIT_CODE], eax
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_NONE
    jmp done

    ; ==================== SYSCALL ====================

op_syscall:
    ; Save stack_top to ctx before calling bridge
    mov dword ptr [r12 + CTX_STACK_TOP], r14d

    ; Call C++ bridge: syscall_bridge(ctx*, syscall_id)
    mov rcx, r12
    mov edx, dword ptr [r9 + INSTR_OPERAND]
    call syscall_bridge

    ; Reload stack_top (bridge may have modified it)
    mov r14d, dword ptr [r12 + CTX_STACK_TOP]

    ; Check if bridge set error
    cmp dword ptr [r12 + CTX_ERROR_CODE], ERR_NONE
    jne done
    jmp dispatch

    ; ==================== HALT ====================

op_halt:
    xor eax, eax
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle op_halt_no_val
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
op_halt_no_val:
    mov qword ptr [r12 + CTX_RETURN_VALUE], rax
    mov dword ptr [r12 + CTX_EXIT_CODE], eax
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_NONE
    jmp done

    ; ==================== MEMORY LOAD ====================

; 64-bit values use complete guest addresses and checked eight-byte accesses.
op_load_64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    test rbx, rbx
    jz err_invalid_local
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r8
    ja err_invalid_local
    sub r8, rax
    cmp r8, 8
    jb err_invalid_local
    mov rax, qword ptr [rbx + rax]
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_load_u8:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r8
    ja err_invalid_local
    sub r8, rax
    cmp r8, 1
    jb err_invalid_local
    movzx eax, byte ptr [rbx + rax]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_load_i8:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r8
    ja err_invalid_local
    sub r8, rax
    cmp r8, 1
    jb err_invalid_local
    movsx eax, byte ptr [rbx + rax]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_load_32:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r8
    ja err_invalid_local
    sub r8, rax
    cmp r8, 4
    jb err_invalid_local
    mov eax, dword ptr [rbx + rax]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_load_i16:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r8
    ja err_invalid_local
    sub r8, rax
    cmp r8, 2
    jb err_invalid_local
    movsx eax, word ptr [rbx + rax]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_load_u16:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r8
    ja err_invalid_local
    sub r8, rax
    cmp r8, 2
    jb err_invalid_local
    movzx eax, word ptr [rbx + rax]
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== MEMORY STORE ====================

op_store_64:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    test rbx, rbx
    jz err_invalid_local
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 16]
    mov rdx, qword ptr [r13 + rcx*8 - 8]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r8
    ja err_invalid_local
    sub r8, rax
    cmp r8, 8
    jb err_invalid_local
    mov qword ptr [rbx + rax], rdx
    sub r14d, 2
    jmp dispatch

op_store_8:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8]       ; value
    dec r14d
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rdx, qword ptr [r13 + rcx*8]       ; addr
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rdx, r8
    ja err_invalid_local
    sub r8, rdx
    cmp r8, 1
    jb err_invalid_local
    mov byte ptr [rbx + rdx], al
    jmp dispatch

op_store_32:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8]       ; value
    dec r14d
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rdx, qword ptr [r13 + rcx*8]       ; addr
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rdx, r8
    ja err_invalid_local
    sub r8, rdx
    cmp r8, 4
    jb err_invalid_local
    mov dword ptr [rbx + rdx], eax
    jmp dispatch

op_store_16:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8]       ; value
    dec r14d
    movsxd rcx, r14d
    test rbx, rbx
    jz err_invalid_local
    mov rdx, qword ptr [r13 + rcx*8]       ; addr
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rdx, r8
    ja err_invalid_local
    sub r8, rdx
    cmp r8, 2
    jb err_invalid_local
    mov word ptr [rbx + rdx], ax
    jmp dispatch

    ; ==================== MEMORY MISC ====================

op_alloca_64:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8]
    test rax, rax
    jz err_invalid_local
    add rax, 7
    jc err_stack_over
    and rax, -8
    mov rdx, qword ptr [r12 + CTX_HEAP_TOP]
    add rdx, 7
    jc err_stack_over
    and rdx, -8
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rdx, r8
    ja err_stack_over
    sub r8, rdx
    cmp rax, r8
    ja err_stack_over
    mov r8, qword ptr [r12 + CTX_SP]
    cmp rdx, r8
    ja err_stack_over
    sub r8, rdx
    cmp rax, r8
    ja err_stack_over
    add rax, rdx
    mov qword ptr [r12 + CTX_HEAP_TOP], rax
    mov qword ptr [r13 + rcx*8], rdx
    inc r14d
    jmp dispatch

op_alloca:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov eax, dword ptr [r13 + rcx*8]       ; size
    test eax, eax
    jle err_invalid_local

    ; Align the positive 32-bit size to 4, then check without overflow.
    add rax, 3
    and rax, -4
    mov rdx, qword ptr [r12 + CTX_HEAP_TOP]
    mov r8, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rdx, r8
    ja err_stack_over
    sub r8, rdx
    cmp rax, r8
    ja err_stack_over
    mov r8, qword ptr [r12 + CTX_SP]
    cmp rdx, r8
    ja err_stack_over
    sub r8, rdx
    cmp rax, r8
    ja err_stack_over
    add rax, rdx
    mov qword ptr [r12 + CTX_HEAP_TOP], rax

    ; Push address
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    movsxd rcx, r14d
    mov qword ptr [r13 + rcx*8], rdx
    inc r14d
    jmp dispatch

op_load_string:
    mov ecx, dword ptr [r12 + CTX_STRING_COUNT]
    cmp rdx, rcx
    jae err_invalid_local
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over

    mov rax, qword ptr [r12 + CTX_STRING_ADDRS]
    movsxd rcx, edx
    mov rax, qword ptr [rax + rcx*8]
    movsxd rcx, r14d
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

op_load_local_addr:
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    get_current_frame
    mov rax, qword ptr [rsi + FRAME_BASE_PTR]
    add rax, rdx
    jc err_invalid_local
    movsxd rcx, r14d
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

    ; ==================== FLOAT ARITHMETIC ====================

op_fadd:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    addss xmm0, dword ptr [r13 + rcx*8]
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_fsub:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    subss xmm0, dword ptr [r13 + rcx*8]
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_fmul:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    mulss xmm0, dword ptr [r13 + rcx*8]
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_fdiv:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    divss xmm0, dword ptr [r13 + rcx*8]
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== FLOAT COMPARISON ====================

op_fcmp_eq:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r10, r14d
    movss xmm0, dword ptr [r13 + r10*8 - 8]
    comiss xmm0, dword ptr [r13 + r10*8]
    sete al
    setnp dl
    and al, dl
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + r10*8 - 8], rax
    jmp dispatch

op_fcmp_ne:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd r10, r14d
    movss xmm0, dword ptr [r13 + r10*8 - 8]
    comiss xmm0, dword ptr [r13 + r10*8]
    setne al
    setp dl
    or al, dl
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + r10*8 - 8], rax
    jmp dispatch

op_fcmp_lt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    comiss xmm0, dword ptr [r13 + rcx*8]
    setb al
    setnp dl
    and al, dl
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_fcmp_gt:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    comiss xmm0, dword ptr [r13 + rcx*8]
    seta al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_fcmp_le:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    comiss xmm0, dword ptr [r13 + rcx*8]
    setbe al
    setnp dl
    and al, dl
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_fcmp_ge:
    mov ecx, r14d
    sub ecx, dword ptr [rsi + FRAME_STACK_BASE]
    cmp ecx, 2
    jl err_stack_under
    dec r14d
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    comiss xmm0, dword ptr [r13 + rcx*8]
    setae al
    movzx eax, al
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== FLOAT CONVERSION ====================

op_i2f:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    cvtsi2ss xmm0, dword ptr [r13 + rcx*8 - 8]
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_f2i:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    cvttss2si eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

op_fneg:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    movsxd rcx, r14d
    movss xmm0, dword ptr [r13 + rcx*8 - 8]
    movaps xmm1, xmmword ptr [float_sign_mask]
    xorps xmm0, xmm1
    movd eax, xmm0
    movsxd rax, eax
    mov qword ptr [r13 + rcx*8 - 8], rax
    jmp dispatch

    ; ==================== LOCAL FAST PATH ====================

op_load_local_32:
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    get_current_frame
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [rsi + FRAME_BASE_PTR]
    add rax, rdx
    jc err_invalid_local
    mov r10, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r10
    ja err_invalid_local
    sub r10, rax
    cmp r10, 4
    jb err_invalid_local
    mov r8d, dword ptr [rbx + rax]
    movsxd rcx, r14d
    movsxd rax, r8d
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

op_store_local_32:
    cmp r14d, dword ptr [rsi + FRAME_STACK_BASE]
    jle err_stack_under
    dec r14d
    movsxd rcx, r14d
    mov r8d, dword ptr [r13 + rcx*8]
    get_current_frame
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [rsi + FRAME_BASE_PTR]
    add rax, rdx
    jc err_invalid_local
    mov r10, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r10
    ja err_invalid_local
    sub r10, rax
    cmp r10, 4
    jb err_invalid_local
    mov dword ptr [rbx + rax], r8d
    jmp dispatch

op_inc_local:
    cmp r14d, dword ptr [r12 + CTX_MAX_STACK]
    jge err_stack_over
    get_current_frame
    test rbx, rbx
    jz err_invalid_local
    mov rax, qword ptr [rsi + FRAME_BASE_PTR]
    add rax, rdx
    jc err_invalid_local
    mov r10, qword ptr [r12 + CTX_MEMORY_SIZE]
    cmp rax, r10
    ja err_invalid_local
    sub r10, rax
    cmp r10, 4
    jb err_invalid_local
    mov r8d, dword ptr [rbx + rax]
    inc r8d
    mov dword ptr [rbx + rax], r8d
    movsxd rcx, r14d
    movsxd rax, r8d
    mov qword ptr [r13 + rcx*8], rax
    inc r14d
    jmp dispatch

    ; ==================== EXIT / ERROR ====================

exit_success:
    xor eax, eax
    test r14d, r14d
    jle exit_no_val
    movsxd rcx, r14d
    mov rax, qword ptr [r13 + rcx*8 - 8]
exit_no_val:
    mov qword ptr [r12 + CTX_RETURN_VALUE], rax
    mov dword ptr [r12 + CTX_EXIT_CODE], eax
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_NONE
    jmp done

err_invalid_bc:
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_INVALID_BC
    jmp done

err_stack_over:
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_STACK_OVER
    jmp done

err_stack_under:
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_STACK_UNDER
    jmp done

err_invalid_local:
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_INVALID_LOCAL
    jmp done

err_invalid_func:
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_INVALID_FUNC
    jmp done

err_div_zero:
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_DIV_ZERO
    jmp done

err_invalid_op:
    mov dword ptr [r12 + CTX_ERROR_CODE], ERR_INVALID_OP
    jmp done

done:
    mov dword ptr [r12 + CTX_STACK_TOP], r14d

    add rsp, 64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

execute_internal endp

end
