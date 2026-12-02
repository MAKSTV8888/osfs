#include <runtime/vm64_image.h>

#include <array>
#include <cstdint>
#include <iostream>
#include <utility>
#include <vector>

using namespace runtime::vm64;

static Instruction ins(Opcode op, int32_t arg = 0) { return { op, arg }; }

int main() {
    int passed = 0, failed = 0;
    auto check = [&](const char* name, bool ok) {
        if (ok) ++passed;
        else { std::cerr << "FAIL " << name << '\n'; ++failed; }
    };
    const std::array<Instruction, 3> entry = { ins(Opcode::PUSH_POOL64, 0), ins(Opcode::CALL, 1), ins(Opcode::RET) };
    const std::array<Instruction, 4> callee = { ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::PUSH_I32, 42), ins(Opcode::ADD_I64) };
    const std::array<Instruction, 5> body = { callee[0], callee[1], callee[2], callee[3], ins(Opcode::RET) };
    const std::array<Function, 2> functions = {{ { entry, 0, 0 }, { body, 1, 8 } }};
    const std::array<Value, 1> constants = { 0x100000000ULL };
    const Program program{ functions, constants, 0 };
    std::vector<uint8_t> bytes;
    check("encode program", encode_test_image(program, bytes) == ImageError::None);
    check("magic version and size", bytes.size() == 136 && bytes[0] == 'T' && bytes[1] == 'V' &&
        bytes[2] == '6' && bytes[3] == '4' && bytes[4] == 1 && bytes[8] == 2 && bytes[12] == 1 && bytes[24] == 8);
    OwnedProgram decoded;
    check("decode program", decode_test_image(bytes, decoded) == ImageError::None);
    std::vector<uint8_t> memory(256);
    Result result = decoded.execute(memory);
    check("execute decoded 64-bit program", result.success() && result.value == 0x10000002aULL);
    OwnedProgram moved = std::move(decoded);
    result = moved.execute(memory);
    check("moved program has no dangling views", result.success() && result.value == 0x10000002aULL);
    const std::array<Function, 2> views = {{
        { moved.functions[0].instructions, moved.functions[0].parameter_count, moved.functions[0].frame_size },
        { moved.functions[1].instructions, moved.functions[1].parameter_count, moved.functions[1].frame_size }
    }};
    std::vector<uint8_t> again;
    check("canonical byte round trip", encode_test_image({ views, moved.constants, moved.entry_function }, again) == ImageError::None && again == bytes);

    const std::array<Instruction, 2> negative_code = { ins(Opcode::PUSH_I32, -1), ins(Opcode::RET) };
    const std::array<Function, 1> negative_functions = {{ { negative_code, 0, 0 } }};
    const std::vector<uint8_t> golden = {
        'T','V','6','4', 1,0,0,0, 1,0,0,0, 0,0,0,0,
        0,0,0,0, 0,0,0,0, 2,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0, 0,0,0,0, 2,0,0,0,
        0,0,0,0, 255,255,255,255, 36,0,0,0, 0,0,0,0
    };
    std::vector<uint8_t> encoded_negative;
    check("golden little-endian encoding", encode_test_image({ negative_functions, {}, 0 }, encoded_negative) == ImageError::None && encoded_negative == golden);
    OwnedProgram negative;
    const bool negative_decoded = decode_test_image(golden, negative) == ImageError::None;
    const Result negative_result = negative_decoded ? negative.execute(memory) : Result{ Error::InvalidProgram, 0 };
    check("negative immediate decoded and executed", negative_result.success() && negative_result.value == UINT64_MAX);

    auto rejected = [&](const char* name, const std::vector<uint8_t>& bad, ImageError expected) {
        OwnedProgram output;
        output.entry_function = 42;
        output.constants.push_back(123);
        const ImageError error = decode_test_image(bad, output);
        check(name, error == expected && output.entry_function == 42 && output.constants.size() == 1 && output.constants[0] == 123);
    };
    auto mutate = [&](size_t offset, uint8_t value) {
        auto copy = bytes; copy[offset] = value; return copy;
    };
    rejected("wrong magic", mutate(0, 0), ImageError::InvalidFormat);
    rejected("unknown version", mutate(4, 2), ImageError::InvalidFormat);
    rejected("header reserved bits", mutate(20, 1), ImageError::InvalidFormat);
    rejected("invalid entry", mutate(16, 2), ImageError::InvalidProgram);
    rejected("invalid constant index", mutate(60, 1), ImageError::InvalidProgram);
    rejected("invalid function index", mutate(68, 2), ImageError::InvalidProgram);
    rejected("unknown opcode", mutate(56, 255), ImageError::InvalidProgram);
    rejected("instruction reserved bits", mutate(57, 1), ImageError::InvalidFormat);
    rejected("unused operand must be zero", mutate(76, 1), ImageError::InvalidProgram);
    rejected("bad frame alignment", mutate(80, 1), ImageError::InvalidProgram);
    rejected("too many frame parameters", mutate(88, 2), ImageError::InvalidProgram);
    rejected("wrong instruction count", mutate(24, 9), ImageError::InvalidFormat);
    auto extra = bytes; extra.push_back(0);
    rejected("trailing byte", extra, ImageError::InvalidFormat);
    bool truncations = true;
    for (size_t length = 0; length < bytes.size(); ++length) {
        OwnedProgram output;
        if (decode_test_image(std::span(bytes).first(length), output) == ImageError::None) { truncations = false; break; }
    }
    check("every truncation is rejected", truncations);
    ImageLimits limits{};
    limits.max_bytes = bytes.size() - 1;
    OwnedProgram untouched;
    untouched.entry_function = 42;
    check("byte budget decode", decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded && untouched.entry_function == 42);
    auto preserved = std::vector<uint8_t>{ 99 };
    check("byte budget encode", encode_test_image(program, preserved, limits) == ImageError::LimitExceeded && preserved == std::vector<uint8_t>{ 99 });
    limits = {}; limits.max_instructions = 7;
    check("instruction budget", decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded);
    limits = {}; limits.max_functions = 1;
    check("function budget", decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded);
    limits = {}; limits.max_constants = 0;
    check("constant budget", decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded);
    const std::array<Instruction, 2> invalid_jump = { ins(Opcode::JMP, 9), ins(Opcode::RET) };
    const std::array<Function, 1> invalid_functions = {{ { invalid_jump, 0, 0 } }};
    check("encoder validates jump", encode_test_image({ invalid_functions, {}, 0 }, preserved) == ImageError::InvalidProgram && preserved == std::vector<uint8_t>{ 99 });
    // Repeated byte mutations exercise the parser and canonical re-encoder.
    // A valid mutation may execute; all executions are explicitly bounded.
    uint64_t seed = 0x9e3779b97f4a7c15ULL;
    auto random = [&]() { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; };
    bool mutations_ok = true;
    for (int i = 0; i < 5000 && mutations_ok; ++i) {
        std::vector<uint8_t> mutated = bytes;
        for (int k = 0; k < 1 + i % 3; ++k) mutated[random() % mutated.size()] = static_cast<uint8_t>(random());
        OwnedProgram parsed;
        if (decode_test_image(mutated, parsed) != ImageError::None) continue;
        std::vector<Function> parsed_views;
        for (const auto& function : parsed.functions)
            parsed_views.push_back({ function.instructions, function.parameter_count, function.frame_size });
        std::vector<uint8_t> reencoded;
        mutations_ok = encode_test_image({ parsed_views, parsed.constants, parsed.entry_function }, reencoded) == ImageError::None && reencoded == mutated;
        Limits bounded{}; bounded.max_steps = 100; bounded.max_values = 32; bounded.max_frames = 4;
        (void)parsed.execute(memory, bounded);
    }
    check("5000 mutated images", mutations_ok);
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
