// FAT on ESP-IDF often reports d_type DT_UNKNOWN. The helpers fall back to
// stat() so album and photo scans still see directories and files.

#include <gtest/gtest.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#else
#include <unistd.h>
#endif

extern "C" {
#include "fs_dirent.h"
}

namespace
{

class FsDirent : public ::testing::Test
{
   protected:
    std::string root;

    void SetUp() override
    {
        const testing::TestInfo *info = testing::UnitTest::GetInstance()->current_test_info();
        root = std::string("fs_dirent_") + info->name();
        mkdir(root.c_str(), 0775);
        mkdir((root + "/album").c_str(), 0775);
        std::ofstream file(root + "/photo.jpg");
        file << "jpeg";
    }

    void TearDown() override
    {
        std::remove((root + "/photo.jpg").c_str());
#ifdef _WIN32
        _rmdir((root + "/album").c_str());
        _rmdir(root.c_str());
#else
        rmdir((root + "/album").c_str());
        rmdir(root.c_str());
#endif
    }

    dirent Named(const char *name, unsigned char type)
    {
        dirent entry{};
        std::snprintf(entry.d_name, sizeof(entry.d_name), "%s", name);
#ifdef DT_UNKNOWN
        entry.d_type = type;
#else
        (void) type;
#endif
        return entry;
    }
};

}  // namespace

TEST_F(FsDirent, KnownTypesDoNotNeedStat)
{
#ifdef DT_DIR
    dirent dir = Named("album", DT_DIR);
    dirent file = Named("photo.jpg", DT_REG);
    EXPECT_TRUE(fs_dirent_is_dir(root.c_str(), &dir));
    EXPECT_FALSE(fs_dirent_is_reg(root.c_str(), &dir));
    EXPECT_TRUE(fs_dirent_is_reg(root.c_str(), &file));
    EXPECT_FALSE(fs_dirent_is_dir(root.c_str(), &file));
#endif
}

TEST_F(FsDirent, UnknownTypeFallsBackToStat)
{
#ifdef DT_UNKNOWN
    dirent dir = Named("album", DT_UNKNOWN);
    dirent file = Named("photo.jpg", DT_UNKNOWN);
    dirent missing = Named("gone.jpg", DT_UNKNOWN);
    EXPECT_TRUE(fs_dirent_is_dir(root.c_str(), &dir));
    EXPECT_FALSE(fs_dirent_is_reg(root.c_str(), &dir));
    EXPECT_TRUE(fs_dirent_is_reg(root.c_str(), &file));
    EXPECT_FALSE(fs_dirent_is_dir(root.c_str(), &file));
    EXPECT_FALSE(fs_dirent_is_dir(root.c_str(), &missing));
    EXPECT_FALSE(fs_dirent_is_reg(root.c_str(), &missing));
#endif
}

TEST_F(FsDirent, DotNamesAreSkipped)
{
    dirent dot = Named(".", DT_DIR);
    dirent hidden = Named(".trash", DT_REG);
    EXPECT_FALSE(fs_dirent_is_dir(root.c_str(), &dot));
    EXPECT_FALSE(fs_dirent_is_reg(root.c_str(), &hidden));
    EXPECT_FALSE(fs_dirent_is_dir(root.c_str(), nullptr));
    EXPECT_FALSE(fs_dirent_is_reg(root.c_str(), nullptr));
}
