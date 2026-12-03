#include <gtest/gtest.h>
#include "iubpatch/io.h"
#include <fstream>
#include <filesystem>

using namespace iubpatch;
namespace fs = std::filesystem;

class IOTest : public ::testing::Test {
protected:
    void SetUp() override {
        test_dir = fs::temp_directory_path() / (std::string("iubpatch_io_") + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::create_directories(test_dir);
    }

    void TearDown() override {
        if (fs::exists(test_dir)) {
            fs::remove_all(test_dir);
        }
    }

    void create_test_file(const fs::path& path, const std::vector<Byte>& data) {
        std::ofstream ofs(path, std::ios::binary);
        ofs.write(reinterpret_cast<const char*>(data.data()), data.size());
    }

    fs::path test_dir;
};

TEST_F(IOTest, OpenFileReader) {
    auto test_file = test_dir / "test.bin";
    std::vector<Byte> data = {0x01, 0x02, 0x03, 0x04};
    create_test_file(test_file, data);

    auto reader_result = open_file_reader(test_file.string());
    ASSERT_TRUE(reader_result.is_ok());
    
    auto reader = std::move(reader_result.value());
    EXPECT_EQ(reader->size().value(), 4);
}

TEST_F(IOTest, CreateFileWriter) {
    auto test_file = test_dir / "output.bin";
    
    auto writer_result = create_file_writer(test_file.string());
    ASSERT_TRUE(writer_result.is_ok());
    
    auto writer = std::move(writer_result.value());
    std::vector<Byte> data = {0xAA, 0xBB, 0xCC};
    
    auto write_result = writer->write(data);
    EXPECT_TRUE(write_result.is_ok());
}

TEST_F(IOTest, ReaderOptionsAndEmptyFiles) {
    auto path = (test_dir / "reader").string();
    create_test_file(path, {1,2,3});
    PatchOptions options;
    options.max_mmap_size = 2;
    options.io_buffer_size = 1;
    auto reader = open_file_reader(path, options).value();
    EXPECT_FALSE(reader->is_mapped());
    EXPECT_EQ(reader->read_all().value(), (Bytes{1,2,3}));
    EXPECT_FALSE(reader->read_range(SIZE_MAX, 2));
    reader.reset();
    options.max_mmap_size = 0;
    options.use_mmap = false;
    EXPECT_FALSE(open_file_reader(path, options).value()->is_mapped());
    create_test_file(path, {});
    auto empty = open_file_reader(path).value();
    EXPECT_TRUE(empty->read_all().value().empty());
    EXPECT_TRUE(empty->read_range(0, 0).value().empty());
}

#ifdef __linux__
TEST(IOFailures, DeferredWriteError) {
    EXPECT_FALSE(write_file("/dev/full", Bytes{42}));
    auto writer = create_file_writer("/dev/full").value();
    auto wrote = writer->write(Bytes{42});
    if (wrote) EXPECT_FALSE(writer->flush());
}
#endif
