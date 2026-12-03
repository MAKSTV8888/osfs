#include <runtime/vm64_image.h>

#include <array>
#include <cstdint>
#include <iostream>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__)
#include <sys/mman.h>
#endif

using namespace runtime::vm64;

static Instruction ins(Opcode op, int32_t arg = 0) {
    return { op, arg };
}

int main() {
    int passed = 0, failed = 0;
    auto check = [&](const char* name, bool ok) {
        if (ok) {
            ++passed;
        }
        else {
            std::cerr << "FAIL " << name << '\n';
            ++failed;
        }
    };
    const std::array<Instruction, 3> entry = { ins(Opcode::PUSH_POOL64, 0),
                                               ins(Opcode::CALL, 1),
                                               ins(Opcode::RET) };
    const std::array<Instruction, 4> callee = {
        ins(Opcode::LOCAL_ADDR, 0), ins(Opcode::LOAD_64), ins(Opcode::PUSH_I32, 42), ins(Opcode::ADD_I64)
    };
    const std::array<Instruction, 5> body = { callee[0], callee[1], callee[2], callee[3], ins(Opcode::RET) };
    const std::array<Function, 2> functions = { { { entry, 0, 0 }, { body, 1, 8 } } };
    const std::array<Value, 1> constants = { 0x100000000ULL };
    const Program program{ functions, constants, 0 };
    std::vector<uint8_t> bytes;
    check("encode program", encode_test_image(program, bytes) == ImageError::None);
    check(
        "magic version and size",
        bytes.size() == 144 && bytes[0] == 'T' && bytes[1] == 'V' && bytes[2] == '6' && bytes[3] == '4' &&
            bytes[4] == 3 && bytes[8] == 2 && bytes[12] == 1 && bytes[24] == 8
    );
    OwnedProgram decoded;
    check("decode program", decode_test_image(bytes, decoded) == ImageError::None);
    std::vector<uint8_t> memory(256);
    Result result = decoded.execute(memory);
    check("execute decoded 64-bit program", result.success() && result.value == 0x10000002aULL);
    OwnedProgram moved = std::move(decoded);
    result = moved.execute(memory);
    check("moved program has no dangling views", result.success() && result.value == 0x10000002aULL);
    const std::array<Function, 2> views = { { { moved.functions[0].instructions,
                                                moved.functions[0].parameter_count,
                                                moved.functions[0].frame_size },
                                              { moved.functions[1].instructions,
                                                moved.functions[1].parameter_count,
                                                moved.functions[1].frame_size } } };
    std::vector<uint8_t> again;
    check(
        "canonical byte round trip",
        encode_test_image({ views, moved.constants, moved.entry_function }, again) == ImageError::None &&
            again == bytes
    );

    const std::array<Instruction, 2> negative_code = { ins(Opcode::PUSH_I32, -1), ins(Opcode::RET) };
    const std::array<Function, 1> negative_functions = { { { negative_code, 0, 0 } } };
    const std::vector<uint8_t> golden = { 'T', 'V', '6', '4', 1,   0,   0,   0,   1,  0, 0, 0, 0, 0, 0, 0,
                                          0,   0,   0,   0,   0,   0,   0,   0,   2,  0, 0, 0, 0, 0, 0, 0,
                                          0,   0,   0,   0,   0,   0,   0,   0,   0,  0, 0, 0, 2, 0, 0, 0,
                                          0,   0,   0,   0,   255, 255, 255, 255, 36, 0, 0, 0, 0, 0, 0, 0 };
    std::vector<uint8_t> encoded_negative;
    auto golden_v2 = golden;
    golden_v2[4] = 2;
    auto golden_v3 = golden_v2;
    golden_v3[4] = 3;
    golden_v3.insert(golden_v3.begin() + 32, { 8, 0, 0, 0, 0, 0, 0, 0 });
    check(
        "golden v3 little-endian encoding",
        encode_test_image({ negative_functions, {}, 0 }, encoded_negative) == ImageError::None &&
            encoded_negative == golden_v3
    );
    OwnedProgram v2_program;
    const bool v2_decoded = decode_test_image(golden_v2, v2_program) == ImageError::None;
    const Result v2_result = v2_decoded ? v2_program.execute(memory) : Result{ Error::InvalidProgram, 0 };
    check(
        "v2 decode remains supported",
        v2_result.success() && v2_result.value == UINT64_MAX && v2_program.required_heap_end == 8
    );
    ImageLimits exact_legacy{};
    exact_legacy.max_bytes = golden_v2.size();
    check(
        "legacy image byte budget uses its own header size",
        decode_test_image(golden_v2, v2_program, exact_legacy) == ImageError::None &&
            decode_test_image(golden, v2_program, exact_legacy) == ImageError::None
    );
    OwnedProgram negative;
    const bool negative_decoded = decode_test_image(golden, negative) == ImageError::None;
    const Result negative_result =
        negative_decoded ? negative.execute(memory) : Result{ Error::InvalidProgram, 0 };
    check(
        "negative immediate decoded and executed",
        negative_result.success() && negative_result.value == UINT64_MAX
    );
    bool upgrade_ok = false;
    if (negative_decoded) {
        const std::array<Function, 1> old_views = { { { negative.functions[0].instructions,
                                                        negative.functions[0].parameter_count,
                                                        negative.functions[0].frame_size } } };
        std::vector<uint8_t> upgraded;
        upgrade_ok =
            encode_test_image({ old_views, negative.constants, negative.entry_function }, upgraded) ==
                ImageError::None &&
            upgraded == golden_v3;
    }
    check("v1 decode reencodes canonically as v3", upgrade_ok);

    auto rejected = [&](const char* name, const std::vector<uint8_t>& bad, ImageError expected) {
        OwnedProgram output;
        output.entry_function = 42;
        output.required_heap_end = 32;
        output.constants.push_back(123);
        const ImageError error = decode_test_image(bad, output);
        check(
            name,
            error == expected && output.entry_function == 42 && output.required_heap_end == 32 &&
                output.constants.size() == 1 && output.constants[0] == 123
        );
    };
    auto mutate = [&](size_t offset, uint8_t value) {
        auto copy = bytes;
        copy[offset] = value;
        return copy;
    };
    rejected("wrong magic", mutate(0, 0), ImageError::InvalidFormat);
    rejected("unknown version", mutate(4, 4), ImageError::InvalidFormat);
    rejected("header reserved bits", mutate(20, 1), ImageError::InvalidFormat);
    rejected("invalid entry", mutate(16, 2), ImageError::InvalidProgram);
    rejected("invalid constant index", mutate(68, 1), ImageError::InvalidProgram);
    rejected("invalid function index", mutate(76, 2), ImageError::InvalidProgram);
    rejected("unknown opcode", mutate(64, 255), ImageError::InvalidProgram);
    rejected("instruction reserved bits", mutate(65, 1), ImageError::InvalidFormat);
    rejected("unused operand must be zero", mutate(84, 1), ImageError::InvalidProgram);
    rejected("bad frame alignment", mutate(88, 1), ImageError::InvalidProgram);
    rejected("too many frame parameters", mutate(96, 2), ImageError::InvalidProgram);
    rejected("zero required heap", mutate(32, 0), ImageError::InvalidProgram);
    rejected("unaligned required heap", mutate(32, 9), ImageError::InvalidProgram);
    rejected("wrong instruction count", mutate(24, 9), ImageError::InvalidFormat);
    auto extra = bytes;
    extra.push_back(0);
    rejected("trailing byte", extra, ImageError::InvalidFormat);
    bool truncations = true;
    for (size_t length = 0; length < bytes.size(); ++length) {
        OwnedProgram output;
        if (decode_test_image(std::span(bytes).first(length), output) == ImageError::None) {
            truncations = false;
            break;
        }
    }
    check("every truncation is rejected", truncations);
    ImageLimits limits{};
    limits.max_bytes = bytes.size() - 1;
    OwnedProgram untouched;
    untouched.entry_function = 42;
    check(
        "byte budget decode",
        decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded &&
            untouched.entry_function == 42
    );
    auto preserved = std::vector<uint8_t>{ 99 };
    check(
        "byte budget encode",
        encode_test_image(program, preserved, limits) == ImageError::LimitExceeded &&
            preserved == std::vector<uint8_t>{ 99 }
    );
    limits = {};
    limits.max_instructions = 7;
    check("instruction budget", decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded);
    limits = {};
    limits.max_functions = 1;
    check("function budget", decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded);
    limits = {};
    limits.max_constants = 0;
    check("constant budget", decode_test_image(bytes, untouched, limits) == ImageError::LimitExceeded);
    // The v3 header carries the minimum reserved region. In a tiny guest,
    // ignoring it would let the frame overwrite global storage at address 8.
    const std::array<Instruction, 6> global_code = { ins(Opcode::PUSH_I32, 8), ins(Opcode::PUSH_I32, 42),
                                                     ins(Opcode::STORE_64),    ins(Opcode::PUSH_I32, 8),
                                                     ins(Opcode::LOAD_64),     ins(Opcode::RET) };
    const std::array<Function, 1> global_functions = { { { global_code, 0, 8 } } };
    const Program global_source{ global_functions, {}, 0, 16 };
    std::vector<uint8_t> global_image;
    OwnedProgram global_program;
    const bool global_encoded = encode_test_image(global_source, global_image) == ImageError::None;
    const bool global_decoded =
        global_encoded && decode_test_image(global_image, global_program) == ImageError::None;
    check(
        "required heap serialized",
        global_decoded && global_image[32] == 16 && global_program.required_heap_end == 16
    );
    std::vector<uint8_t> tiny(16, 0xa5);
    const auto tiny_before = tiny;
    Result no_reservation = global_decoded ? global_program.execute(tiny) : Result{ Error::None, 0 };
    check(
        "missing heap reservation fails before writes",
        no_reservation.error == Error::InvalidProgram && tiny == tiny_before
    );
    Limits required{};
    required.heap_end = 16;
    Result no_frame_room = global_decoded ? global_program.execute(tiny, required) : Result{ Error::None, 0 };
    check(
        "frame cannot overlap reserved global data",
        no_frame_room.error == Error::StackOverflow && tiny == tiny_before
    );
    std::vector<uint8_t> global_memory(32, 0xa5);
    const Result global_result =
        global_decoded ? global_program.execute(global_memory, required) : Result{ Error::InvalidProgram, 0 };
    check(
        "reserved global and frame execute",
        global_result.success() && global_result.value == 42 && global_memory[8] == 42
    );
    required.heap_end = 24;
    check(
        "larger reservation accepted",
        global_decoded && global_program.execute(global_memory, required).success()
    );
    ImageLimits heap_budget{};
    heap_budget.max_required_heap_end = 15;
    auto heap_preserved = std::vector<uint8_t>{ 99 };
    check(
        "encode rejects excess required heap without altering output",
        encode_test_image(global_source, heap_preserved, heap_budget) == ImageError::LimitExceeded &&
            heap_preserved == std::vector<uint8_t>{ 99 }
    );
    OwnedProgram heap_untouched;
    heap_untouched.required_heap_end = 32;
    check(
        "decode rejects excess required heap without altering output",
        global_encoded &&
            decode_test_image(global_image, heap_untouched, heap_budget) == ImageError::LimitExceeded &&
            heap_untouched.required_heap_end == 32
    );
    heap_budget.max_required_heap_end = 16;
    check(
        "exact heap budget accepted",
        global_encoded && decode_test_image(global_image, heap_untouched, heap_budget) == ImageError::None
    );
    const Program unaligned_source{ global_functions, {}, 0, 9 };
    check(
        "encode rejects unaligned heap without altering output",
        encode_test_image(unaligned_source, heap_preserved) == ImageError::InvalidProgram &&
            heap_preserved == std::vector<uint8_t>{ 99 }
    );
    const Program high_source{ global_functions, {}, 0, 0x100000008ULL };
    std::vector<uint8_t> high_image;
    OwnedProgram high_program;
    const bool high_ok = encode_test_image(high_source, high_image) == ImageError::None &&
                         decode_test_image(high_image, high_program) == ImageError::None &&
                         high_program.required_heap_end == 0x100000008ULL;
    check("heap requirement preserves high 64-bit address", high_ok);
    Limits high_limits{};
    high_limits.heap_end = 0x100000008ULL;
    check(
        "insufficient guest memory rejects high requirement",
        high_ok && high_program.execute(global_memory, high_limits).error == Error::InvalidProgram
    );
    const std::array<uint64_t, 5> heap_edges = { 8, 16, 0xffffffff8ULL, 0x100000000ULL, UINT64_MAX - 7 };
    bool heap_edges_ok = true;
    for (uint64_t edge : heap_edges) {
        std::vector<uint8_t> edge_image;
        OwnedProgram edge_program;
        const Program edge_source{ global_functions, {}, 0, edge };
        if (encode_test_image(edge_source, edge_image) != ImageError::None ||
            decode_test_image(edge_image, edge_program) != ImageError::None ||
            edge_program.required_heap_end != edge) {
            heap_edges_ok = false;
            break;
        }
    }
    check("64-bit heap boundary round trips", heap_edges_ok);

    const std::array<Instruction, 2> invalid_jump = { ins(Opcode::JMP, 9), ins(Opcode::RET) };
    const std::array<Function, 1> invalid_functions = { { { invalid_jump, 0, 0 } } };
    check(
        "encoder validates jump",
        encode_test_image({ invalid_functions, {}, 0 }, preserved) == ImageError::InvalidProgram &&
            preserved == std::vector<uint8_t>{ 99 }
    );
    const std::array<Instruction, 4> bit_code = {
        ins(Opcode::PUSH_I32, -1), ins(Opcode::PUSH_I32, 1), ins(Opcode::SHR_U32), ins(Opcode::RET)
    };
    const std::array<Function, 1> bit_functions = { { { bit_code, 0, 0 } } };
    std::vector<uint8_t> bit_bytes;
    const bool bit_encoded = encode_test_image({ bit_functions, {}, 0 }, bit_bytes) == ImageError::None;
    OwnedProgram bit_program;
    const bool bit_decoded = bit_encoded && decode_test_image(bit_bytes, bit_program) == ImageError::None;
    const Result bit_result = bit_decoded ? bit_program.execute(memory) : Result{ Error::InvalidProgram, 0 };
    check("v2 bitwise round trip and execute", bit_result.success() && bit_result.value == 0x7fffffffULL);
    if (bit_encoded) {
        bit_bytes[4] = 1;
        bit_bytes.erase(bit_bytes.begin() + 32, bit_bytes.begin() + 40);
        rejected("v1 rejects v2 opcode", bit_bytes, ImageError::InvalidProgram);
    }
    else {
        check("v1 rejects v2 opcode", false);
    }

    const std::array<Opcode, 19> v2_ops = { { Opcode::BIT_AND_I32,
                                              Opcode::BIT_OR_I32,
                                              Opcode::BIT_XOR_I32,
                                              Opcode::BIT_AND_U32,
                                              Opcode::BIT_OR_U32,
                                              Opcode::BIT_XOR_U32,
                                              Opcode::BIT_AND_64,
                                              Opcode::BIT_OR_64,
                                              Opcode::BIT_XOR_64,
                                              Opcode::BIT_NOT_I32,
                                              Opcode::BIT_NOT_U32,
                                              Opcode::BIT_NOT_64,
                                              Opcode::SHL_I32,
                                              Opcode::SHL_U32,
                                              Opcode::SHR_I32,
                                              Opcode::SHR_U32,
                                              Opcode::SHL_64,
                                              Opcode::SHR_I64,
                                              Opcode::SHR_U64 } };
    bool versions_ok = true;
    for (Opcode op : v2_ops) {
        const std::array<Instruction, 2> code = { ins(op), ins(Opcode::RET) };
        const std::array<Function, 1> function = { { { code, 0, 0 } } };
        std::vector<uint8_t> image;
        OwnedProgram parsed;
        if (encode_test_image({ function, {}, 0 }, image) != ImageError::None ||
            decode_test_image(image, parsed) != ImageError::None ||
            parsed.functions[0].instructions[0].opcode != op) {
            versions_ok = false;
            break;
        }
        image[4] = 2;
        image.erase(image.begin() + 32, image.begin() + 40);
        if (decode_test_image(image, parsed) != ImageError::None ||
            parsed.functions[0].instructions[0].opcode != op) {
            versions_ok = false;
            break;
        }
        image[4] = 1;
        if (decode_test_image(image, parsed) != ImageError::InvalidProgram) {
            versions_ok = false;
            break;
        }
    }
    check("all 19 wire opcodes supported in v2/v3, rejected in v1", versions_ok);

    // Repeated byte mutations exercise the parser and canonical re-encoder.
    // A valid mutation may execute; all executions are explicitly bounded.
    uint64_t seed = 0x9e3779b97f4a7c15ULL;
    auto random = [&]() {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        return seed;
    };
    bool mutations_ok = true;
    for (int i = 0; i < 5000 && mutations_ok; ++i) {
        std::vector<uint8_t> mutated = bytes;
        for (int k = 0; k < 1 + i % 3; ++k) {
            mutated[random() % mutated.size()] = static_cast<uint8_t>(random());
        }
        OwnedProgram parsed;
        if (decode_test_image(mutated, parsed) != ImageError::None) {
            continue;
        }
        std::vector<Function> parsed_views;
        for (const auto& function : parsed.functions) {
            parsed_views.push_back({ function.instructions, function.parameter_count, function.frame_size });
        }
        std::vector<uint8_t> reencoded;
        // Legacy input gains the v3 header extension on re-encoding.
        if (mutated[4] != 3) {
            mutated.insert(mutated.begin() + 32, { 8, 0, 0, 0, 0, 0, 0, 0 });
        }
        mutated[4] = 3;
        mutations_ok =
            encode_test_image(
                { parsed_views, parsed.constants, parsed.entry_function, parsed.required_heap_end }, reencoded
            ) == ImageError::None &&
            reencoded == mutated;
        Limits bounded{};
        bounded.max_steps = 100;
        bounded.max_values = 32;
        bounded.max_frames = 4;
        (void)parsed.execute(memory, bounded);
    }
    check("5000 mutated images", mutations_ok);
    // An encoded program reserves storage above 4 GiB and also has a frame
    // above that boundary. Only the high 128 KiB are physically committed.
    constexpr uint64_t high = 0x100000000ULL;
    constexpr size_t committed = 131072;
    const size_t high_length = static_cast<size_t>(high + committed);
    uint8_t* region = nullptr;
#if defined(_WIN32)
    region = static_cast<uint8_t*>(VirtualAlloc(nullptr, high_length, MEM_RESERVE, PAGE_NOACCESS));
    if (region && !VirtualAlloc(region + high, committed, MEM_COMMIT, PAGE_READWRITE)) {
        VirtualFree(region, 0, MEM_RELEASE);
        region = nullptr;
    }
#elif defined(__linux__)
    void* mapping = mmap(nullptr, high_length, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping != MAP_FAILED) {
        region = static_cast<uint8_t*>(mapping);
        if (mprotect(region + high, committed, PROT_READ | PROT_WRITE) != 0) {
            munmap(region, high_length);
            region = nullptr;
        }
    }
#endif
    if (region) {
        const std::array<Instruction, 11> high_code = {
            ins(Opcode::LOCAL_ADDR, 0),  ins(Opcode::PUSH_I32, 7),  ins(Opcode::STORE_64),
            ins(Opcode::PUSH_POOL64, 0), ins(Opcode::PUSH_I32, 35), ins(Opcode::STORE_64),
            ins(Opcode::PUSH_POOL64, 0), ins(Opcode::LOAD_64),      ins(Opcode::LOCAL_ADDR, 0),
            ins(Opcode::LOAD_64),        ins(Opcode::ADD_I64)
        };
        std::vector<Instruction> code(high_code.begin(), high_code.end());
        code.push_back(ins(Opcode::RET));
        const std::array<Function, 1> high_functions = { { { code, 0, 8 } } };
        const std::array<Value, 1> high_constants = { high + 8 };
        std::vector<uint8_t> serialized;
        OwnedProgram high_decoded;
        const bool ready =
            encode_test_image({ high_functions, high_constants, 0, high + 65536 }, serialized) ==
                ImageError::None &&
            decode_test_image(serialized, high_decoded) == ImageError::None;
        Limits high_limits{};
        high_limits.heap_end = high_decoded.required_heap_end;
        const Result high_result = ready ? high_decoded.execute({ region, high_length }, high_limits)
                                         : Result{ Error::InvalidProgram, 0 };
        const bool high_ok = ready && high_decoded.required_heap_end == high + 65536 &&
                             high_result.success() && high_result.value == 42;
        if (high_ok) {
            std::cout << "TV64 sparse memory above 4 GiB: executed\n";
        }
        check("serialized high global and frame", high_ok);
#if defined(_WIN32)
        VirtualFree(region, 0, MEM_RELEASE);
#elif defined(__linux__)
        munmap(region, high_length);
#endif
    }
    else {
        std::cout << "SKIP: TV64 could not reserve sparse address space above 4 GiB\n";
    }

    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
