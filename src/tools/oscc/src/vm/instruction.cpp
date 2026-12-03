#include <oscc/vm/instruction.h>

namespace oscc::vm {

    Instruction make_instruction(shared::vm::Opcode opcode) {
        return Instruction{ opcode, 0, "" };
    }

    Instruction make_instruction(shared::vm::Opcode opcode, int64_t operand) {
        return Instruction{ opcode, operand, "" };
    }

    const char* opcode_to_string(shared::vm::Opcode opcode) {
        switch (opcode) {
        case shared::vm::Opcode::PUSH_CONST:
            return "PUSH_CONST";

        case shared::vm::Opcode::POP:
            return "POP";

        case shared::vm::Opcode::DUP:
            return "DUP";

        case shared::vm::Opcode::LOAD_GLOBAL:
            return "LOAD_GLOBAL";

        case shared::vm::Opcode::STORE_GLOBAL:
            return "STORE_GLOBAL";

        case shared::vm::Opcode::ADD:
            return "ADD";

        case shared::vm::Opcode::SUB:
            return "SUB";

        case shared::vm::Opcode::MUL:
            return "MUL";

        case shared::vm::Opcode::DIV:
            return "DIV";

        case shared::vm::Opcode::MOD:
            return "MOD";

        case shared::vm::Opcode::NEG:
            return "NEG";

        case shared::vm::Opcode::CMP_EQ:
            return "CMP_EQ";

        case shared::vm::Opcode::CMP_NE:
            return "CMP_NE";

        case shared::vm::Opcode::CMP_LT:
            return "CMP_LT";

        case shared::vm::Opcode::CMP_GT:
            return "CMP_GT";

        case shared::vm::Opcode::CMP_LE:
            return "CMP_LE";

        case shared::vm::Opcode::CMP_GE:
            return "CMP_GE";

        case shared::vm::Opcode::NOT:
            return "NOT";

        case shared::vm::Opcode::JMP:
            return "JMP";

        case shared::vm::Opcode::JMP_IF_FALSE:
            return "JMP_IF_FALSE";

        case shared::vm::Opcode::JMP_IF_TRUE:
            return "JMP_IF_TRUE";

        case shared::vm::Opcode::CALL:
            return "CALL";

        case shared::vm::Opcode::RET:
            return "RET";

        case shared::vm::Opcode::SYSCALL:
            return "SYSCALL";

        case shared::vm::Opcode::HALT:
            return "HALT";

        case shared::vm::Opcode::LOAD_8:
            return "LOAD_8";

        case shared::vm::Opcode::LOAD_32:
            return "LOAD_32";

        case shared::vm::Opcode::STORE_8:
            return "STORE_8";

        case shared::vm::Opcode::STORE_32:
            return "STORE_32";

        case shared::vm::Opcode::ALLOCA:
            return "ALLOCA";

        case shared::vm::Opcode::LOAD_STRING:
            return "LOAD_STRING";

        case shared::vm::Opcode::LOAD_LOCAL_ADDR:
            return "LOAD_LOCAL_ADDR";

        case shared::vm::Opcode::SWAP:
            return "SWAP";

        case shared::vm::Opcode::UDIV:
            return "UDIV";

        case shared::vm::Opcode::UMOD:
            return "UMOD";

        case shared::vm::Opcode::UCMP_LT:
            return "UCMP_LT";

        case shared::vm::Opcode::UCMP_GT:
            return "UCMP_GT";

        case shared::vm::Opcode::UCMP_LE:
            return "UCMP_LE";

        case shared::vm::Opcode::UCMP_GE:
            return "UCMP_GE";

        case shared::vm::Opcode::LOAD_I8:
            return "LOAD_I8";

        case shared::vm::Opcode::LOAD_U8:
            return "LOAD_U8";

        case shared::vm::Opcode::LOAD_I16:
            return "LOAD_I16";

        case shared::vm::Opcode::LOAD_U16:
            return "LOAD_U16";

        case shared::vm::Opcode::STORE_16:
            return "STORE_16";

        case shared::vm::Opcode::FADD:
            return "FADD";

        case shared::vm::Opcode::FSUB:
            return "FSUB";

        case shared::vm::Opcode::FMUL:
            return "FMUL";

        case shared::vm::Opcode::FDIV:
            return "FDIV";

        case shared::vm::Opcode::FCMP_EQ:
            return "FCMP_EQ";

        case shared::vm::Opcode::FCMP_NE:
            return "FCMP_NE";

        case shared::vm::Opcode::FCMP_LT:
            return "FCMP_LT";

        case shared::vm::Opcode::FCMP_GT:
            return "FCMP_GT";

        case shared::vm::Opcode::FCMP_LE:
            return "FCMP_LE";

        case shared::vm::Opcode::FCMP_GE:
            return "FCMP_GE";

        case shared::vm::Opcode::I2F:
            return "I2F";

        case shared::vm::Opcode::F2I:
            return "F2I";

        case shared::vm::Opcode::FNEG:
            return "FNEG";

        case shared::vm::Opcode::CALL_INDIRECT:
            return "CALL_INDIRECT";

        case shared::vm::Opcode::LOAD_LOCAL_32:
            return "LOAD_LOCAL_32";

        case shared::vm::Opcode::STORE_LOCAL_32:
            return "STORE_LOCAL_32";

        case shared::vm::Opcode::INC_LOCAL:
            return "INC_LOCAL";

        case shared::vm::Opcode::ADD_I64:
            return "ADD_I64";

        case shared::vm::Opcode::SUB_I64:
            return "SUB_I64";

        case shared::vm::Opcode::MUL_I64:
            return "MUL_I64";

        case shared::vm::Opcode::CMP_LT_I64:
            return "CMP_LT_I64";

        case shared::vm::Opcode::LOAD_64:
            return "LOAD_64";

        case shared::vm::Opcode::STORE_64:
            return "STORE_64";

        case shared::vm::Opcode::DIV_I64:
            return "DIV_I64";

        case shared::vm::Opcode::MOD_I64:
            return "MOD_I64";

        case shared::vm::Opcode::UDIV_I64:
            return "UDIV_I64";

        case shared::vm::Opcode::UMOD_I64:
            return "UMOD_I64";

        case shared::vm::Opcode::NEG_I64:
            return "NEG_I64";

        case shared::vm::Opcode::CMP_EQ_I64:
            return "CMP_EQ_I64";

        case shared::vm::Opcode::CMP_NE_I64:
            return "CMP_NE_I64";

        case shared::vm::Opcode::CMP_GT_I64:
            return "CMP_GT_I64";

        case shared::vm::Opcode::CMP_LE_I64:
            return "CMP_LE_I64";

        case shared::vm::Opcode::CMP_GE_I64:
            return "CMP_GE_I64";

        case shared::vm::Opcode::UCMP_LT_I64:
            return "UCMP_LT_I64";

        case shared::vm::Opcode::UCMP_GT_I64:
            return "UCMP_GT_I64";

        case shared::vm::Opcode::UCMP_LE_I64:
            return "UCMP_LE_I64";

        case shared::vm::Opcode::UCMP_GE_I64:
            return "UCMP_GE_I64";

        case shared::vm::Opcode::I32_TO_I64:
            return "I32_TO_I64";

        case shared::vm::Opcode::U32_TO_I64:
            return "U32_TO_I64";

        case shared::vm::Opcode::F64_ADD:
            return "F64_ADD";

        case shared::vm::Opcode::F64_SUB:
            return "F64_SUB";

        case shared::vm::Opcode::F64_MUL:
            return "F64_MUL";

        case shared::vm::Opcode::F64_DIV:
            return "F64_DIV";

        case shared::vm::Opcode::F64_NEG:
            return "F64_NEG";

        case shared::vm::Opcode::F64_CMP_EQ:
            return "F64_CMP_EQ";

        case shared::vm::Opcode::F64_CMP_NE:
            return "F64_CMP_NE";

        case shared::vm::Opcode::F64_CMP_LT:
            return "F64_CMP_LT";

        case shared::vm::Opcode::F64_CMP_GT:
            return "F64_CMP_GT";

        case shared::vm::Opcode::F64_CMP_LE:
            return "F64_CMP_LE";

        case shared::vm::Opcode::F64_CMP_GE:
            return "F64_CMP_GE";

        case shared::vm::Opcode::I64_TO_F64:
            return "I64_TO_F64";

        case shared::vm::Opcode::F64_TO_I64:
            return "F64_TO_I64";

        case shared::vm::Opcode::F32_TO_F64:
            return "F32_TO_F64";

        case shared::vm::Opcode::F64_TO_F32:
            return "F64_TO_F32";

        case shared::vm::Opcode::ALLOCA_64:
            return "ALLOCA_64";

        case shared::vm::Opcode::U64_TO_F64:
            return "U64_TO_F64";

        case shared::vm::Opcode::F64_TO_U64:
            return "F64_TO_U64";

        case shared::vm::Opcode::I64_TO_F32:
            return "I64_TO_F32";

        case shared::vm::Opcode::F32_TO_I64:
            return "F32_TO_I64";

        case shared::vm::Opcode::U64_TO_F32:
            return "U64_TO_F32";

        case shared::vm::Opcode::F32_TO_U64:
            return "F32_TO_U64";
        case shared::vm::Opcode::LOAD_GLOBAL_ADDR:
            return "LOAD_GLOBAL_ADDR";

        default:
            return "UNKNOWN";
        }
    }

} // namespace oscc::vm