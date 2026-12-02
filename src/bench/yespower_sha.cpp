// Copyright (c) 2026 The Sugarchain En developers
// Distributed under the MIT software license, see the accompanying file COPYING.
// Kernel-only comparison: STANDARD is scalar C within this prototype binary,
// not a timing measurement of an older executable or an end-to-end IBD result.

#include <crypto/sha256.h>
#include <crypto/yespower_sha256.h>
#include <hash.h>
#include <kernel/chainparams.h>
#include <pow.h>
#include <primitives/block.h>
#include <streams.h>
#include <util/translation.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

const std::function<std::string(const char*)> G_TRANSLATION_FUN{nullptr};

namespace {
constexpr size_t HEADER_BYTES{80};
constexpr unsigned MAX_HEADERS{6000};

unsigned Number(const char* text, unsigned low, unsigned high)
{
    unsigned value{};
    const std::string input{text};
    const auto [end, error]{std::from_chars(input.data(), input.data() + input.size(), value)};
    if (error != std::errc{} || end != input.data() + input.size() || value < low || value > high) {
        throw std::runtime_error("Numeric argument outside declared bounds");
    }
    return value;
}

struct RestoreSHA {
    ~RestoreSHA() { SHA256AutoDetect(); }
};

struct Backend {
    std::string cpp;
    std::string embedded;
};

Backend Select(bool accelerated)
{
    Backend backend{SHA256AutoDetect(accelerated ? sha256_implementation::USE_SSE4 :
                                                sha256_implementation::STANDARD),
                    WindowsYespowerSHA256Backend()};
    if (accelerated && (!backend.cpp.starts_with("sse4(1way)") || backend.embedded != "sse4")) {
        std::cerr << "WARNING: SSE4 embedded Yespower path unavailable; cpp=" << backend.cpp
                  << " embedded=" << backend.embedded << '\n';
        throw std::runtime_error("Cannot score an unavailable SSE4 path");
    }
    if (!accelerated && backend.embedded != "scalar_c") {
        throw std::runtime_error("STANDARD did not select legacy scalar C compression");
    }
    return backend;
}

std::vector<CBlockHeader> Load(const std::filesystem::path& path, unsigned requested)
{
    const auto bytes{std::filesystem::file_size(path)};
    if (!bytes || bytes % HEADER_BYTES) throw std::runtime_error("Expected complete serialized 80-byte headers");
    const size_t count{static_cast<size_t>(std::min<uintmax_t>(bytes / HEADER_BYTES, requested))};
    std::ifstream input{path, std::ios::binary};
    if (!input) throw std::runtime_error("Cannot open public header fixture");
    std::vector<CBlockHeader> headers(count);
    for (size_t i{0}; i < count; ++i) {
        std::array<char, HEADER_BYTES> raw;
        if (!input.read(raw.data(), raw.size())) throw std::runtime_error("Truncated header fixture");
        DataStream stream{std::as_bytes(std::span{raw})};
        stream >> headers[i];
        if (i && headers[i].hashPrevBlock != headers[i - 1].GetHash()) {
            throw std::runtime_error("Header fixture is not contiguous");
        }
    }
    if (std::filesystem::file_size(path) != bytes) throw std::runtime_error("Fixture changed while loading");
    return headers;
}

// Exactly one direct GetPoWHash per input: no verification-cache or batch-receipt API.
std::vector<uint256> Compute(const std::vector<CBlockHeader>& headers, unsigned workers)
{
    std::vector<uint256> hashes(headers.size());
    std::atomic<size_t> next{0};
    std::exception_ptr error;
    std::mutex error_mutex;
    const auto work = [&] {
        try {
            while (true) {
                const size_t index{next.fetch_add(1, std::memory_order_relaxed)};
                if (index >= headers.size()) return;
                hashes[index] = headers[index].GetPoWHash();
            }
        } catch (...) {
            next.store(headers.size(), std::memory_order_relaxed);
            std::lock_guard lock{error_mutex};
            if (!error) error = std::current_exception();
        }
    };
    std::vector<std::thread> threads;
    try {
        for (unsigned i{1}; i < workers; ++i) threads.emplace_back(work);
    } catch (...) {
        next.store(headers.size(), std::memory_order_relaxed);
        for (auto& thread : threads) thread.join();
        throw;
    }
    work();
    for (auto& thread : threads) thread.join();
    if (error) std::rethrow_exception(error);
    return hashes;
}

void Measure(const std::vector<CBlockHeader>& headers, const std::vector<uint256>& expected,
             unsigned workers, unsigned round, unsigned position, bool accelerated)
{
    const Backend backend{Select(accelerated)};
    // Thread creation and first per-worker scratch allocation are included symmetrically.
    const auto start{std::chrono::steady_clock::now()};
    const auto hashes{Compute(headers, workers)};
    const double seconds{std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()};
    HashWriter checksum;
    for (size_t i{0}; i < hashes.size(); ++i) {
        if (hashes[i] != expected[i]) throw std::runtime_error("Full 256-bit Yespower digest mismatch");
        checksum << hashes[i];
    }
    std::cout << round << ',' << position << ',' << (accelerated ? "sse4" : "scalar_c") << ','
              << backend.cpp << ',' << backend.embedded << ',' << workers << ',' << hashes.size() << ','
              << std::setprecision(12) << seconds << ',' << hashes.size() / seconds << ',' << hashes.size()
              << ',' << (workers > 1 ? 1 : 0) << ',' << headers.front().GetHash().ToString() << ','
              << headers.back().GetHash().ToString() << ',' << checksum.GetHash().ToString() << '\n';
    std::cout.flush();
}
} // namespace

int main(int argc, char** argv)
{
    try {
        if (argc < 2 || argc > 5) {
            throw std::runtime_error("Usage: bench_yespower_sha RAW_HEADERS [HEADERS<=6000] [ROUNDS=4] [WORKERS=1]");
        }
        const unsigned count{argc > 2 ? Number(argv[2], 1, MAX_HEADERS) : MAX_HEADERS};
        const unsigned rounds{argc > 3 ? Number(argv[3], 1, 20) : 4};
        const unsigned workers{argc > 4 ? Number(argv[4], 1, MAX_HEADER_POW_WORKERS) : 1};
        RestoreSHA restore;
        Select(false);
        const auto headers{Load(argv[1], count)};
        const auto expected{Compute(headers, workers)};
        const auto chain{CChainParams::Main()};
        for (size_t i{0}; i < headers.size(); ++i) {
            if (!CheckProofOfWork(expected[i], headers[i].nBits, chain->GetConsensus())) {
                throw std::runtime_error("Reference fixture contains an invalid Mainnet proof/target");
            }
        }
        Select(true); // Fail before recording timings if the requested embedded backend is unavailable.
        std::cout << "round,position,mode,cpp_sha_backend,yespower_sha_backend,workers,headers,seconds,proofs_per_second,matched_hashes,includes_thread_startup,first_hash,last_hash,proof_checksum\n";
        for (unsigned round{1}; round <= rounds; ++round) {
            const bool accelerated_first{round % 2 == 0};
            Measure(headers, expected, workers, round, 1, accelerated_first);
            Measure(headers, expected, workers, round, 2, !accelerated_first);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "bench_yespower_sha: " << error.what() << '\n';
        return 1;
    }
}
