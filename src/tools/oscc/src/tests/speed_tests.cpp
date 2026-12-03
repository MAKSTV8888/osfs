#include "test_helpers.h"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>

using namespace test;

namespace {

    const int BENCH_RUNS = 15;

    std::vector<uint8_t> compile_to_image(const std::string& code) {
        oscc::frontend::Lexer lexer(code, "<bench>");

        std::vector<oscc::frontend::Token> tokens;
        while (true) {
            oscc::frontend::Token token = lexer.get_next_token();
            tokens.push_back(token);
            if (token.type == oscc::frontend::TokenType::END_OF_FILE) {
                break;
            }
        }

        oscc::frontend::Parser parser(std::move(tokens));
        auto program = parser.parse_program();

        if (parser.has_errors()) {
            return {};
        }

        oscc::semantic::SemanticAnalyzer semantic(false);
        if (!semantic.analyze(*program, "<bench>")) {
            return {};
        }

        oscc::codegen::BytecodeGenerator generator;
        auto module = generator.generate(*program);

        oscc::codegen::ImageWriter writer;
        return writer.write_runtime_image(module, generator.get_string_table());
    }

    double median(std::vector<double>& times) {
        std::sort(times.begin(), times.end());
        size_t n = times.size();

        if (n % 2 == 0) {
            return (times[n / 2 - 1] + times[n / 2]) / 2.0;
        }

        return times[n / 2];
    }

    // ==================== NATIVE BENCHMARKS ====================

    int native_sieve() {
        int total = 0;

        for (int round = 0; round < 100; ++round) {
            bool is_prime[10000];

            for (int i = 0; i < 10000; ++i) {
                is_prime[i] = true;
            }

            is_prime[0] = false;
            is_prime[1] = false;

            for (int p = 2; p * p < 10000; ++p) {
                if (is_prime[p]) {
                    for (int j = p * p; j < 10000; j += p) {
                        is_prime[j] = false;
                    }
                }
            }

            for (int i = 2; i < 10000; ++i) {
                if (is_prime[i]) {
                    total += i;
                }
            }
        }

        return total;
    }

    // ==================== VM BENCHMARKS ====================

    const char* SIEVE_CODE = R"(
        int main() {
            int total = 0;
            int round = 0;

            while (round < 100) {
                bool is_prime[10000];
                int i = 0;

                while (i < 10000) {
                    is_prime[i] = true;
                    i++;
                }

                is_prime[0] = false;
                is_prime[1] = false;

                int p = 2;
                while (p * p < 10000) {
                    if (is_prime[p]) {
                        int j = p * p;
                        while (j < 10000) {
                            is_prime[j] = false;
                            j = j + p;
                        }
                    }
                    p++;
                }

                i = 2;
                while (i < 10000) {
                    if (is_prime[i]) {
                        total = total + i;
                    }
                    i++;
                }

                round++;
            }

            return total;
        }
    )";

    // ==================== HISTORICAL RESULTS ====================

    struct HistoricalResult {
        const char* version;
        double sieve_ms;
    };

    // Hardcoded milestones (Release x64, 100 rounds, median of 15 runs)
    const HistoricalResult history[] = {
        { "v0.8 std::vector VM",       403.46 },
        { "v0.9 raw stack VM",         392.59 },
        { "v1.0 asm (cmp/je)",         378.25 },
        { "v1.1 asm + jump table",     199.29 },
        { "v1.2 local hot opcodes",    130.23 },
    };

} // namespace

int run_speed_tests() {
    std::cout << "\n=== Speed Tests ===\n\n";

    const int expected_sieve = 573639600;

    std::cout << "  Benchmark: Sieve of Eratosthenes (N=10000, 100 rounds)\n";
    std::cout << "  Runs: " << BENCH_RUNS << " (Median selected)\n\n";

    // ---- Measure native ----
    std::vector<double> native_times;
    native_times.reserve(BENCH_RUNS);

    for (int i = 0; i < BENCH_RUNS; ++i) {
        std::cout << "  C++ native: " << (i + 1) << " / " << BENCH_RUNS << "\r" << std::flush;

        auto start = std::chrono::high_resolution_clock::now();
        int result = native_sieve();
        auto end = std::chrono::high_resolution_clock::now();

        double ms = std::chrono::duration<double, std::milli>(end - start).count();
        native_times.push_back(ms);

        if (result != expected_sieve) {
            std::cout << "  [ERROR] native sieve result: " << result
                << " (expected " << expected_sieve << ")\n";
            return 1;
        }
    }
    std::cout << "                                        \r" << std::flush;

    double native_median = median(native_times);

    // ---- Measure current VM ----
    std::vector<double> vm_times;
    vm_times.reserve(BENCH_RUNS);

    {
        auto image = compile_to_image(SIEVE_CODE);

        if (image.empty()) {
            std::cout << "  [ERROR] sieve compilation failed\n";
            return 1;
        }

        for (int i = 0; i < BENCH_RUNS; ++i) {
            std::cout << "  C+ VM: " << (i + 1) << " / " << BENCH_RUNS << "\r" << std::flush;

            test_output().clear();

            auto start = std::chrono::high_resolution_clock::now();
            const RunResult result = run_image(image);
            auto end = std::chrono::high_resolution_clock::now();

            double ms = std::chrono::duration<double, std::milli>(end - start).count();
            vm_times.push_back(ms);

            if (result != expected_sieve) {
                std::cout << "  [ERROR] VM sieve result: " << result.value
                    << ", error=" << result.error_code
                    << " (expected " << expected_sieve << ")\n";
                return 1;
            }
        }
        std::cout << "                                        \r" << std::flush;
    }

    double vm_median = median(vm_times);

    // ---- Print table ----
    std::cout << "  " << std::left << std::setw(30) << "Version"
        << std::right << std::setw(14) << "Median (ms)"
        << std::setw(12) << "vs Native"
        << "\n";

    std::cout << "  " << std::string(56, '-') << "\n";

    // Native
    std::cout << "  " << std::left << std::setw(30) << "C++ native"
        << std::right << std::fixed << std::setprecision(2)
        << std::setw(14) << native_median
        << std::setw(11) << "1.0" << "x"
        << "\n";

    // Current
    {
        double ratio = (native_median > 0.0) ? (vm_median / native_median) : 0.0;

        std::cout << "  " << std::left << std::setw(30) << ">>> CURRENT <<<"
            << std::right << std::fixed << std::setprecision(2)
            << std::setw(14) << vm_median
            << std::setw(11) << std::setprecision(1) << ratio << "x"
            << "\n";
    }

    std::cout << "\n  Historical values (hardcoded; conditions unknown, not current measurements):\n";
    for (const auto& h : history) {
        std::cout << "  " << std::left << std::setw(30) << h.version
            << std::right << std::fixed << std::setprecision(2)
            << std::setw(14) << h.sieve_ms << " ms\n";
    }
    std::cout << "\n";

    return 0;
}