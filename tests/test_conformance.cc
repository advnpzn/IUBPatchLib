#include "iubpatch/create.h"
#include "iubpatch/apply.h"
#include <random>
#include "iubpatch/crc32.h"
#include "iubpatch/formats/bps.h"
#include "iubpatch/formats/ips.h"
#include "iubpatch/formats/ups.h"
#include <gtest/gtest.h>
#include <fstream>
#include <sstream>

using namespace iubpatch;

namespace {
Bytes hex(std::string_view text) {
    Bytes out;
    for (std::size_t i = 0; i < text.size(); i += 2)
        out.push_back(static_cast<Byte>(std::stoul(std::string(text.substr(i, 2)), nullptr, 16)));
    return out;
}

TEST(Conformance, IndependentEncoder) {
    std::ifstream file(IUB_FIXTURES);
    ASSERT_TRUE(file);
    const Bytes source{'A','B','C','D','E','F','G','H'};
    std::string line;
    unsigned count = 0;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream row(line);
        std::string name, format, target, patch;
        ASSERT_TRUE(row >> name >> format >> target >> patch);
        SCOPED_TRACE(name + " " + format);
        auto once = apply_patch(hex(patch), source);
        ASSERT_TRUE(once);
        EXPECT_EQ(once.value(), Bytes(target.begin(), target.end()));
        auto loaded = load_patch_from_memory(hex(patch));
        ASSERT_TRUE(loaded);
        auto out = loaded.value()->apply(source);
        ASSERT_TRUE(out);
        EXPECT_EQ(out.value(), Bytes(target.begin(), target.end()));
        ++count;
    }
    EXPECT_EQ(count, 18u);
}

TEST(Conformance, BpsIndependentCopyCursorsAndOverlap) {
    // SourceCopy +2, SourceRead at output 2, SourceCopy -3, overlapping TargetCopy.
    // Actions below spell CD CD B BBB. Independently calculated CRCs are covered by fixtures.
    Bytes data = hex("4250533186888086848482878b88");
    data.resize(data.size() + 12);
    auto patch = BPSPatch::load(data);
    ASSERT_TRUE(patch);
    PatchOptions options;
    options.verify_checksums = false;
    auto output = patch.value()->apply({'A','B','C','D','E','F'}, options);
    ASSERT_TRUE(output);
    EXPECT_EQ(output.value(), (Bytes{'C','D','C','D','B','B','B','B'}));
}

TEST(Conformance, CreationRoundTrip) {
    for (auto format : {CreateOptions::Format::IPS, CreateOptions::Format::IPS32,
                        CreateOptions::Format::UPS, CreateOptions::Format::BPS}) {
        for (int level = 0; level <= 2; ++level) {
            CreateOptions options;
            options.format = format;
            options.optimization_level = level;
            options.metadata = "fixture";
            for (auto [source, target] : std::vector<std::pair<Bytes,Bytes>>{
                    {{}, {}}, {{1}, {}}, {{}, {0,0,0}}, {{1,2,3}, {1,7,3,0}},
                    {{4,5,6}, Bytes(70000, 6)}, {Bytes(70000, 9), {3,4}}}) {
                auto encoded = create_patch(source, target, options);
                ASSERT_TRUE(encoded);
                auto patch = load_patch_from_memory(encoded.value());
                ASSERT_TRUE(patch);
                auto actual = patch.value()->apply_view(source);
                ASSERT_TRUE(actual);
                EXPECT_EQ(actual.value(), target);
                if (format == CreateOptions::Format::IPS32)
                    EXPECT_TRUE(dynamic_cast<IPSPatch&>(*patch.value()).is_ips32());
                if (format == CreateOptions::Format::BPS)
                    EXPECT_EQ(dynamic_cast<BPSPatch&>(*patch.value()).get_metadata_string().value(), "fixture");
            }
        }
    }
}

TEST(Conformance, PatchChecksumAndLimits) {
    for (auto format : {CreateOptions::Format::UPS, CreateOptions::Format::BPS}) {
        CreateOptions create;
        create.format = format;
        Bytes source{1,2}, target{1,3,4};
        auto data = create_patch(source, target, create).value();
        auto good = load_patch_from_memory(data).value();
        PatchOptions options;
        options.max_output_size = 2;
        EXPECT_FALSE(good->apply(source, options));
        options.max_output_size = 0;
        options.verify_checksums = false;
        source.push_back(0);
        EXPECT_FALSE(good->apply(source, options));
        options.allow_size_mismatch = true;
        EXPECT_EQ(good->apply(source, options).value(), target);
        options.allow_size_mismatch = false;
        options.validate_src_size = false;
        EXPECT_EQ(good->apply(source, options).value(), target);
        source.pop_back();
        data.back() ^= 1;
        auto bad = load_patch_from_memory(data).value();
        EXPECT_FALSE(bad->validate());
        EXPECT_FALSE(bad->apply(source));
        EXPECT_EQ(bad->apply(source, options).value(), target);
    }
}

TEST(Conformance, StructuralValidation) {
    EXPECT_FALSE(load_patch_from_memory(hex("5041544348000001000141"))); // missing EOF
    EXPECT_FALSE(load_patch_from_memory(hex("5041544348454f4600"))); // partial size trailer
    Bytes truncated = hex("4250533180818081"); // missing literal before footer
    truncated.resize(truncated.size() + 12);
    EXPECT_FALSE(load_patch_from_memory(truncated));
    Bytes ups = hex("5550533181818001"); // unterminated run
    ups.resize(ups.size() + 12);
    EXPECT_FALSE(load_patch_from_memory(ups));
}

TEST(Conformance, CrcGoldenVectors) {
    EXPECT_EQ(calc_crc32(Bytes{}), 0u);
    EXPECT_EQ(calc_crc32(Bytes{'1','2','3','4','5','6','7','8','9'}), 0xcbf43926u);
}
} // namespace

TEST(Conformance, IpsReservedOffsetAndWideOffsets) {
    CreateOptions options;
    options.format = CreateOptions::Format::IPS;
    Bytes source(0x454f48, 0), target = source;
    target[0x454f46] = 9;
    auto encoded = create_patch(source, target, options);
    ASSERT_TRUE(encoded);
    auto patch = load_patch_from_memory(encoded.value()).value();
    EXPECT_EQ(patch->apply(source).value(), target);

    // IPS32 can address changes beyond the largest classic IPS offset.
    source.resize(0x1000002);
    target = source;
    target.back() = 17;
    EXPECT_FALSE(create_patch(source, target, options));
    options.format = CreateOptions::Format::IPS32;
    encoded = create_patch(source, target, options);
    ASSERT_TRUE(encoded);
    EXPECT_EQ(load_patch_from_memory(encoded.value()).value()->apply(source).value(), target);
}

TEST(Conformance, SparseChecksumsAgreeWithFullPortableScan) {
    std::mt19937 random(7191);
    for (auto n : {63u, 64u, 65u, 65535u, 65536u, 65537u, (32u << 20) + 19}) {
        Bytes source(n);
        for (auto& b : source) b = static_cast<Byte>(random());
        auto target = source;
        for (std::size_t i : {std::size_t(0), source.size()/2, source.size()-1}) target[i] ^= 17;
        for (auto fmt : {CreateOptions::Format::UPS, CreateOptions::Format::BPS}) {
            CreateOptions options;
            options.format = fmt;
            auto patch = create_patch(source, target, options).value();
            auto put = [&](std::size_t end, std::uint32_t crc) {
                for (unsigned i = 0; i < 4; ++i) patch[patch.size()-end+i] = Byte(crc >> (8*i));
            };
            // Independent slicing-by-eight reference, including the unaligned trailing bytes.
            put(12, calc_crc32(source));
            put(8, calc_crc32(target));
            put(4, calc_crc32(std::span(patch).first(patch.size()-4)));
            auto result = apply_patch(patch, source);
            ASSERT_TRUE(result);
            EXPECT_EQ(result.value(), target);
            patch[patch.size()-8] ^= 1;
            put(4, calc_crc32(std::span(patch).first(patch.size()-4)));
            EXPECT_EQ(apply_patch(patch, source).error().code, ErrorCode::ChecksumMismatch);
        }
    }
}

TEST(Conformance, DirectIpsGrowthTruncationAndAmbiguousEof) {
    const Bytes source{1, 2};
    // Growth with no trailer. The later record overwrites a byte in the extension.
    auto growth = hex("504154434800000300020809000004000107454f46");
    ASSERT_EQ(apply_patch(growth, source).value(), (Bytes{1,2,0,8,7}));
    PatchOptions small;
    small.max_output_size = 4;
    EXPECT_EQ(apply_patch(growth, source, small).error().code, ErrorCode::PatchTooLarge);
    // A record above the explicit final size is discarded before returning the result.
    auto truncated = hex("5041544348fffffe000109454f46000001");
    EXPECT_EQ(apply_patch(truncated, source, small).value(), Bytes{1});
    // The final-size field can have the exact bytes of the end marker.
    auto ambiguous = hex("5041544348454f46454f46");
    EXPECT_EQ(apply_patch(ambiguous, source, small).error().code, ErrorCode::PatchTooLarge);
    EXPECT_EQ(apply_patch(ambiguous, source).value().size(), 0x454f46u);
}

TEST(Conformance, IpsMetadataExactAndMinimumSizes) {
    for (bool wide : {false, true}) {
        SCOPED_TRACE(wide);
        const auto format = wide ? Format::IPS32 : Format::IPS;
        // The first record ends at byte 5 and the last ends at byte 2.
        auto patch = wide ? hex("4950533332000000040001610000000100016245454f46")
                          : hex("5041544348000004000161000001000162454f46");
        EXPECT_EQ(detect_format_from_memory(patch).value(), format);
        auto parsed = load_patch_from_memory(patch).value();
        EXPECT_EQ(parsed->get_format(), format);
        EXPECT_STREQ(parsed->format_name(), wide ? "IPS32" : "IPS");
        auto info = parsed->get_metadata().value();
        EXPECT_EQ(info.format, format);
        EXPECT_FALSE(info.src_size.has_value());
        EXPECT_FALSE(info.target_size.has_value());
        EXPECT_EQ(info.minimum_target_size, 5u);
        EXPECT_EQ(parsed->apply(Bytes(12)).value().size(), 12u);
        EXPECT_EQ(parsed->apply({}).value().size(), 5u);

        // A size trailer is authoritative even when it truncates records.
        patch.resize(patch.size() + (wide ? 4 : 3), 0);
        for (Byte size : {0, 3, 8}) {
            patch.back() = size;
            parsed = load_patch_from_memory(patch).value();
            info = parsed->get_metadata().value();
            ASSERT_TRUE(info.target_size.has_value());
            EXPECT_EQ(*info.target_size, size);
            EXPECT_EQ(info.minimum_target_size, size);
            EXPECT_EQ(parsed->apply(Bytes(12)).value().size(), size);
        }
    }
}

template<class PatchType>
void check_checksum_metadata(CreateOptions::Format format) {
    CreateOptions options;
    options.format = format;
    const Bytes source{1}, target{};
    auto bytes = create_patch(source, target, options).value();
    auto patch = PatchType::load(bytes).value();
    const auto info = patch->get_metadata().value();
    EXPECT_EQ(info.src_size, source.size());
    EXPECT_EQ(info.target_size, target.size());
    EXPECT_EQ(info.minimum_target_size, target.size());
    EXPECT_TRUE(patch->verify_checksums(source, target));
    EXPECT_EQ(patch->verify_checksums({}, target).error().code, ErrorCode::SourceSizeMismatch);
    EXPECT_EQ(patch->verify_checksums(source, {0}).error().code, ErrorCode::OutputMismatch);
    bytes.back() ^= 1;
    patch = PatchType::load(bytes).value();
    EXPECT_EQ(patch->verify_checksums(source, target).error().code, ErrorCode::ChecksumMismatch);
}

TEST(Conformance, VerifyAllThreeStoredChecksums) {
    check_checksum_metadata<UPSPatch>(CreateOptions::Format::UPS);
    check_checksum_metadata<BPSPatch>(CreateOptions::Format::BPS);
}
