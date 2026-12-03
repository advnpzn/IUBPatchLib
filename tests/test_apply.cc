#include "iubpatch/create.h"
#include "iubpatch/crc32.h"
#include <gtest/gtest.h>
#include "iubpatch/apply.h"
#include "iubpatch/options.h"
#include <fstream>
#include <filesystem>

using namespace iubpatch;
namespace fs = std::filesystem;

class ApplyTest : public ::testing::Test {
protected:
    void SetUp() override {
        test_dir = fs::temp_directory_path() / (std::string("iubpatch_apply_") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::create_directories(test_dir);
    }

    void TearDown() override {
        if (fs::exists(test_dir)) {
            fs::remove_all(test_dir);
        }
    }

    void create_test_file(const fs::path& path, const std::string& content) {
        std::ofstream ofs(path, std::ios::binary);
        ofs.write(content.data(), content.size());
    }

    fs::path test_dir;
};

TEST_F(ApplyTest, CreateBackup) {
    auto source = test_dir / "source.bin";
    create_test_file(source, "test data");

    PatchOptions opts;
    opts.create_backup = true;
    
    auto backup_path = create_backup(source.string(), opts);
    ASSERT_TRUE(backup_path.is_ok());
    EXPECT_TRUE(fs::exists(backup_path.value()));
}

TEST_F(ApplyTest, VerifyExactFileContents) {
    const auto file = (test_dir / "target").string();
    const Bytes expected(65537, 0);
    ASSERT_TRUE(write_file(file, expected));
    EXPECT_TRUE(verify_output(file, expected));
    auto changed = expected;
    changed.back() = 1;
    EXPECT_EQ(verify_output(file, changed).error().code, ErrorCode::OutputMismatch);
    EXPECT_EQ(verify_output(file, std::span(expected).first(65536)).error().code, ErrorCode::OutputMismatch);
    ASSERT_TRUE(write_file(file, std::span(expected).first(65536)));
    EXPECT_EQ(verify_output(file, expected).error().code, ErrorCode::OutputMismatch);
    EXPECT_EQ(verify_output(file, {}).error().code, ErrorCode::OutputMismatch);
    ASSERT_TRUE(write_file(file, {}));
    EXPECT_TRUE(verify_output(file, {}));
    EXPECT_FALSE(verify_output(file + ".missing", {}));
    EXPECT_FALSE(verify_output(test_dir.string(), {}));
}

TEST_F(ApplyTest, VerifyPatchedOutputIsReadOnly) {
    const auto source = (test_dir / "source").string();
    const auto patch = (test_dir / "patch").string();
    const auto output = (test_dir / "output").string();
    const Bytes original{'A','B','C','D'}, expected{'A','X','C','D'};
    ASSERT_TRUE(write_file(source, original));
    for (auto format : {CreateOptions::Format::IPS, CreateOptions::Format::IPS32,
                        CreateOptions::Format::UPS, CreateOptions::Format::BPS}) {
        CreateOptions create;
        create.format = format;
        auto encoded = create_patch(original, expected, create);
        ASSERT_TRUE(encoded);
        ASSERT_TRUE(write_file(patch, encoded.value()));
        EXPECT_EQ(detect_format(patch).value(), detect_format_from_memory(encoded.value()).value());
        ASSERT_TRUE(write_file(output, expected));
        PatchOptions options;
        options.create_backup = true;
        EXPECT_TRUE(verify_output(patch, source, output, options));
        EXPECT_FALSE(fs::exists(source + ".bak"));
        options.max_output_size = 1;
        EXPECT_EQ(verify_output(patch, source, output, options).error().code, ErrorCode::PatchTooLarge);
        ASSERT_TRUE(write_file(output, original));
        EXPECT_EQ(verify_output(patch, source, output).error().code, ErrorCode::OutputMismatch);
        EXPECT_EQ(read_file(output).value(), original);
        EXPECT_EQ(read_file(source).value(), original);
        if (format == CreateOptions::Format::UPS || format == CreateOptions::Format::BPS) {
            encoded.value().back() ^= 1;
            ASSERT_TRUE(write_file(patch, encoded.value()));
            ASSERT_TRUE(write_file(output, expected));
            EXPECT_EQ(verify_output(patch, source, output).error().code, ErrorCode::ChecksumMismatch);
        }
    }
}

TEST_F(ApplyTest, ValidatePatchChecksumMismatch) {

    auto source_path = test_dir / "source.bin";
    std::string source_data = "wrong";
    create_test_file(source_path, source_data);
    
    auto patch_path = test_dir / "test.ups";
    
    std::vector<uint8_t> patch;
    patch.insert(patch.end(), {'U', 'P', 'S', '1'});
    patch.push_back(0x84);
    patch.push_back(0x84);
    patch.push_back(0x80);
    patch.push_back(0x16);
    patch.push_back(0x00);
    
    // SrcCRC - CRC32("test") = 0xD87F7E0C
    patch.insert(patch.end(), {0x0C, 0x7E, 0x7F, 0xD8});
    // DstCRC - CRC32("best") = 0xAD0D764F
    patch.insert(patch.end(), {0x4F, 0x76, 0x0D, 0xAD});
    
    auto calc_crc = [](const std::vector<uint8_t>& data) -> uint32_t {
        uint32_t c = 0xFFFFFFFF;
        for (uint8_t b : data) {
            c ^= b;
            for (int k = 0; k < 8; k++) {
                c = (c >> 1) ^ (0xEDB88320 & -(c & 1));
            }
        }
        return c ^ 0xFFFFFFFF;
    };
    
    uint32_t patch_crc = calc_crc(patch);
    patch.push_back(patch_crc & 0xFF);
    patch.push_back((patch_crc >> 8) & 0xFF);
    patch.push_back((patch_crc >> 16) & 0xFF);
    patch.push_back((patch_crc >> 24) & 0xFF);
    
    std::ofstream ofs(patch_path, std::ios::binary);
    ofs.write(reinterpret_cast<const char*>(patch.data()), patch.size());
    ofs.close();
    
    PatchOptions opts;
    auto result = validate_patch(patch_path.string(), source_path.string(), opts);
    
    ASSERT_FALSE(result.is_ok());
    
    bool is_expected_error = (result.error().code == ErrorCode::SourceSizeMismatch) || 
                             (result.error().code == ErrorCode::ChecksumMismatch);
    EXPECT_TRUE(is_expected_error) << "Error was: " << result.error().message;

    std::string wrong_content = "tost"; // "test" is correct
    create_test_file(source_path, wrong_content);
    
    result = validate_patch(patch_path.string(), source_path.string(), opts);
    ASSERT_FALSE(result.is_ok());
    EXPECT_EQ(result.error().code, ErrorCode::ChecksumMismatch);
    
    std::string correct_content = "test";
    create_test_file(source_path, correct_content);
    
    result = validate_patch(patch_path.string(), source_path.string(), opts);
    EXPECT_TRUE(result.is_ok()) << "Validation failed for correct file: " << (result.is_ok() ? "" : result.error().message);
}

TEST_F(ApplyTest, InPlaceBackupAndFailureCleanup) {
    auto path = (test_dir / "rom").string();
    auto patch = (test_dir / "edit.ips").string();
    create_test_file(path, "AB");
    create_test_file(path + ".tmp", "previous");
    ASSERT_TRUE(write_file(patch, Bytes{'P','A','T','C','H',0,0,1,0,1,'X','E','O','F'}));
    PatchOptions options;
    options.create_backup = true;
    ASSERT_TRUE(apply_patch(patch, path, path, options));
    EXPECT_EQ(read_file(path).value(), (Bytes{'A','X'}));
    EXPECT_EQ(read_file(path + ".bak").value(), (Bytes{'A','B'}));
    ASSERT_FALSE(apply_patch_inplace(patch + ".missing", path, options));
    EXPECT_EQ(read_file(path + ".tmp").value(), (Bytes{'p','r','e','v','i','o','u','s'}));
    EXPECT_FALSE(apply_patch(patch, path, path + ".bak", options));
    EXPECT_FALSE(validate_patch(patch, path + ".missing"));
}

TEST_F(ApplyTest, SeparateOutputBackupAndDryRun) {
    auto src = (test_dir / "src").string();
    auto patch = (test_dir / "edit.ips").string();
    auto out = (test_dir / "dst").string();
    create_test_file(src, "AB");
    ASSERT_TRUE(write_file(patch, Bytes{'P','A','T','C','H','E','O','F',0,0,0}));
    PatchOptions options;
    options.create_backup = true;
    EXPECT_TRUE(validate_patch(patch, src, options));
    EXPECT_FALSE(fs::exists(src + ".bak"));
    ASSERT_TRUE(apply_patch(patch, src, out, options));
    EXPECT_TRUE(verify_output(patch, src, out));
    EXPECT_TRUE(read_file(out).value().empty());
    EXPECT_EQ(read_file(src + ".bak").value(), (Bytes{'A','B'}));
}

TEST_F(ApplyTest, SparseStagingPreservesDestinationOnVerificationFailure) {
    const auto input = (test_dir / "source").string(), dest = (test_dir / "output").string();
    Bytes source(128*1024, 91);
    Bytes target = source;
    target.front() ^= 31;
    target.back() ^= 12;
    ASSERT_TRUE(write_file(input, source));
    for (auto fmt : {CreateOptions::Format::UPS, CreateOptions::Format::BPS, CreateOptions::Format::IPS32}) {
        CreateOptions create;
        create.format = fmt;
        auto bytes = create_patch(source, target, create).value();
        auto patch = load_patch_from_memory(bytes).value();
        for (bool map : {true, false}) {
            PatchOptions options;
            options.use_mmap = map;
            ASSERT_TRUE(patch->apply_to_file(input, dest, options));
            EXPECT_EQ(read_file(dest).value(), target);
            options.max_output_size = 10;
            EXPECT_FALSE(patch->apply_to_file(input, dest, options));
        }
        if (fmt == CreateOptions::Format::IPS32) continue;
        bytes[bytes.size()-8] ^= 1;
        auto sum = calc_crc32(std::span(bytes).first(bytes.size()-4));
        for (unsigned i = 0; i < 4; ++i) bytes[bytes.size()-4+i] = Byte(sum >> (8*i));
        patch = load_patch_from_memory(bytes).value();
        ASSERT_TRUE(write_file(dest, Bytes{42}));
        EXPECT_EQ(patch->apply_to_file(input, dest).error().code, ErrorCode::ChecksumMismatch);
        EXPECT_EQ(read_file(dest).value(), Bytes{42});
    }
}
