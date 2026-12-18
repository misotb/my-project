#include "test_framework.hpp"
#include "lablog/lablog.hpp"

TEST(crc32_vectors) {
    EQ_NUM(lablog::crc32("", 0), 0x00000000u);
    const std::string s1 = "123456789";
    EQ_NUM(lablog::crc32(s1.data(), s1.size()), 0xCBF43926u);
    const std::string s2 = "The quick brown fox jumps over the lazy dog";
    EQ_NUM(lablog::crc32(s2.data(), s2.size()), 0x414FA339u);
}
