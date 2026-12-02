// Copyright (c) 2026 The Sugarchain En developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <chainparams.h>
#include <crypto/sha256.h>
#include <crypto/yespower_sha256.h>
#include <crypto/yespower-1.0.1/sha256.h>
#include <pow.h>
#include <primitives/block.h>
#include <streams.h>
#include <test/util/setup_common.h>
#include <util/chaintype.h>
#include <util/strencodings.h>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>

namespace {
struct RestoreSHA {
    ~RestoreSHA() { SHA256AutoDetect(); }
};

std::array<uint8_t, 32> CHash(const uint8_t* data, size_t length)
{
    std::array<uint8_t, 32> digest{};
    SHA256_Buf(data, length, digest.data());
    return digest;
}

std::string SelectSHA(sha256_implementation::UseImplementation mode)
{
    const auto actual{SHA256AutoDetect(mode)};
    const std::string embedded{WindowsYespowerSHA256Backend()};
    if (mode == sha256_implementation::STANDARD) BOOST_CHECK_EQUAL(embedded, "scalar_c");
    if (mode == sha256_implementation::USE_SSE4 && actual.starts_with("sse4(1way)")) {
        BOOST_TEST_MESSAGE("Embedded Yespower backend=" << embedded);
    }
    if (mode == sha256_implementation::USE_SSE4 && !actual.starts_with("sse4(1way)")) {
        BOOST_TEST_MESSAGE("SSE4 unavailable: scalar fallback tested, accelerated path not qualified");
    }
    return actual;
}
} // namespace

BOOST_FIXTURE_TEST_SUITE(windows_yespower_sha_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(c_sha_vectors_boundaries_unaligned_and_copies)
{
    RestoreSHA restore;
    std::array<uint8_t, 4112> bytes{};
    for (size_t i{0}; i < bytes.size(); ++i) bytes[i] = static_cast<uint8_t>(7 * i + 3);
    for (const auto mode : {sha256_implementation::STANDARD, sha256_implementation::USE_SSE4,
                            sha256_implementation::USE_ALL}) {
        const auto actual{SelectSHA(mode)};
        BOOST_TEST_CONTEXT("backend=" << actual) {
            BOOST_CHECK_EQUAL(HexStr(CHash(bytes.data(), 0)),
                "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
            const std::array<uint8_t, 3> abc{'a', 'b', 'c'};
            BOOST_CHECK_EQUAL(HexStr(CHash(abc.data(), abc.size())),
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
            for (const size_t length : {0U, 1U, 55U, 56U, 63U, 64U, 65U, 127U, 128U, 257U, 1024U, 4096U}) {
                for (size_t offset{0}; offset < 16; ++offset) {
                    const auto* input{bytes.data() + offset};
                    std::array<uint8_t, 32> expected{};
                    CSHA256().Write(input, length).Finalize(expected.data());
                    BOOST_CHECK(CHash(input, length) == expected);
                    SHA256_CTX context;
                    SHA256_Init(&context);
                    const size_t prefix{std::min(length, size_t{37})};
                    SHA256_Update(&context, input, prefix);
                    SHA256_CTX copied{context};
                    SHA256_Update(&context, input + prefix, length - prefix);
                    SHA256_Update(&copied, input + prefix, length - prefix);
                    std::array<uint8_t, 32> digest{}, copy_digest{};
                    SHA256_Final(digest.data(), &context);
                    SHA256_Final(copy_digest.data(), &copied);
                    BOOST_CHECK(digest == expected);
                    BOOST_CHECK(copy_digest == expected);
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(c_sha_and_hmac_contexts_survive_backend_switches)
{
    RestoreSHA restore;
    std::array<uint8_t, 137> input{};
    std::array<uint8_t, 20> key{};
    for (size_t i{0}; i < input.size(); ++i) input[i] = static_cast<uint8_t>(i);
    key.fill(0x0b);
    SelectSHA(sha256_implementation::STANDARD);
    const auto expected{CHash(input.data(), input.size())};
    std::array<uint8_t, 32> expected_hmac{};
    HMAC_SHA256_Buf(key.data(), key.size(), input.data(), input.size(), expected_hmac.data());
    SHA256_CTX context;
    SHA256_Init(&context);
    SHA256_Update(&context, input.data(), 49);
    SHA256_CTX copied{context};
    HMAC_SHA256_CTX hmac;
    HMAC_SHA256_Init(&hmac, key.data(), key.size());
    HMAC_SHA256_Update(&hmac, input.data(), 49);
    HMAC_SHA256_CTX copied_hmac{hmac};
    for (const bool accelerated : {true, false}) {
        SelectSHA(accelerated ? sha256_implementation::USE_SSE4 : sha256_implementation::STANDARD);
        auto* sha{accelerated ? &context : &copied};
        auto* mac{accelerated ? &hmac : &copied_hmac};
        std::array<uint8_t, 32> digest{}, hmac_digest{};
        SHA256_Update(sha, input.data() + 49, input.size() - 49);
        SHA256_Final(digest.data(), sha);
        HMAC_SHA256_Update(mac, input.data() + 49, input.size() - 49);
        HMAC_SHA256_Final(hmac_digest.data(), mac);
        BOOST_CHECK(digest == expected);
        BOOST_CHECK(hmac_digest == expected_hmac);
    }
}

BOOST_AUTO_TEST_CASE(c_hmac_and_pbkdf2_known_outputs_all_backends)
{
    RestoreSHA restore;
    std::array<uint8_t, 20> key{};
    key.fill(0x0b);
    for (const auto mode : {sha256_implementation::STANDARD, sha256_implementation::USE_SSE4,
                            sha256_implementation::USE_ALL}) {
        SelectSHA(mode);
        std::array<uint8_t, 32> digest{};
        HMAC_SHA256_Buf(key.data(), key.size(), "Hi There", 8, digest.data());
        BOOST_CHECK_EQUAL(HexStr(digest),
            "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
        PBKDF2_SHA256(reinterpret_cast<const uint8_t*>("password"), 8,
                      reinterpret_cast<const uint8_t*>("salt"), 4, 1, digest.data(), digest.size());
        BOOST_CHECK_EQUAL(HexStr(digest), "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
        PBKDF2_SHA256(reinterpret_cast<const uint8_t*>("password"), 8,
                      reinterpret_cast<const uint8_t*>("salt"), 4, 2, digest.data(), digest.size());
        BOOST_CHECK_EQUAL(HexStr(digest), "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
    }
}

BOOST_AUTO_TEST_CASE(authentic_mainnet_header_yespower_digest_matches_all_backends)
{
    RestoreSHA restore;
    DataStream stream{ParseHex("00000020dc0a1b811b38833a4f9df704828c1dbccab7784c52faadfe995fb7dbc2ae5e7d79ec153afd87d19a5bf3d4b58737e26afe991832d7da6c45dfeb2f3343917541fc4e615dffff3f1f4d070000")};
    CBlockHeader header;
    stream >> header;
    BOOST_REQUIRE(stream.empty());
    const auto params{CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus()};
    SelectSHA(sha256_implementation::STANDARD);
    const uint256 expected{header.GetPoWHash()};
    BOOST_REQUIRE(CheckProofOfWork(expected, header.nBits, params));
    for (const auto mode : {sha256_implementation::USE_SSE4, sha256_implementation::USE_ALL,
                            sha256_implementation::STANDARD}) {
        const auto actual{SelectSHA(mode)};
        BOOST_TEST_CONTEXT("backend=" << actual) {
            BOOST_CHECK(header.GetPoWHash() == expected);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
