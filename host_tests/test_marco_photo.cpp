// Album photos on the SD: which names marco rotates, and whether a file is
// portrait so the dashboard and the daytime cycle pick the right orientation.

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

extern "C" {
#include "marco_photo.h"
}

namespace
{

using Bytes = std::vector<uint8_t>;

void append(Bytes &out, const Bytes &more)
{
    out.insert(out.end(), more.begin(), more.end());
}

Bytes segment(uint8_t marker, const Bytes &payload)
{
    size_t len = payload.size() + 2;
    Bytes out = {0xFF, marker, uint8_t(len >> 8), uint8_t(len & 0xFF)};
    append(out, payload);
    return out;
}

Bytes jpeg(int width, int height)
{
    Bytes file = {0xFF, 0xD8};
    append(file, segment(0xC0, {8, uint8_t(height >> 8), uint8_t(height & 0xFF),
                                uint8_t(width >> 8), uint8_t(width & 0xFF), 1, 1, 0x11, 0}));
    append(file, segment(0xDA, {1, 1, 0x00, 0, 63, 0}));
    return file;
}

Bytes png_header(int width, int height)
{
    Bytes data(24, 0);
    data[0] = 0x89;
    data[1] = 0x50;
    data[2] = 0x4E;
    data[3] = 0x47;
    data[16] = uint8_t(width >> 24);
    data[17] = uint8_t(width >> 16);
    data[18] = uint8_t(width >> 8);
    data[19] = uint8_t(width);
    data[20] = uint8_t(height >> 24);
    data[21] = uint8_t(height >> 16);
    data[22] = uint8_t(height >> 8);
    data[23] = uint8_t(height);
    return data;
}

void write_file(const std::string &path, const Bytes &data)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
}

}  // namespace

TEST(MarcoPhoto, PortraitWhenTallerThanWide)
{
    EXPECT_TRUE(marco_photo_is_portrait(480, 800));
    EXPECT_FALSE(marco_photo_is_portrait(800, 480));
    EXPECT_FALSE(marco_photo_is_portrait(800, 800));
    EXPECT_FALSE(marco_photo_is_portrait(0, 800));
}

TEST(MarcoPhoto, AlbumNamesSkipJpegThumbnails)
{
    EXPECT_TRUE(marco_photo_album_name("familia.png"));
    EXPECT_TRUE(marco_photo_album_name("familia.PNG"));
    EXPECT_TRUE(marco_photo_album_name("shot.epdgz"));
    EXPECT_TRUE(marco_photo_album_name("raw.jpeg"));
    EXPECT_FALSE(marco_photo_album_name("familia.jpg"));
    EXPECT_FALSE(marco_photo_album_name(".hidden.png"));
    EXPECT_FALSE(marco_photo_album_name("readme"));
    EXPECT_FALSE(marco_photo_album_name(nullptr));
}

TEST(MarcoPhoto, PngHeaderReportsSize)
{
    Bytes header = png_header(480, 800);
    int width = 0, height = 0;
    ASSERT_TRUE(marco_photo_png_size(header.data(), header.size(), &width, &height));
    EXPECT_EQ(width, 480);
    EXPECT_EQ(height, 800);
    EXPECT_FALSE(marco_photo_png_size(header.data(), 10, &width, &height));
    header[0] = 0;
    EXPECT_FALSE(marco_photo_png_size(header.data(), header.size(), &width, &height));
}

TEST(MarcoPhoto, FilePortraitReadsJpegPngAndEpdgz)
{
    const std::string jpeg_path = "marco_photo_land.jpg";
    const std::string png_path = "marco_photo_port.png";
    const std::string gz_path = "marco_photo_panel.epdgz";
    write_file(jpeg_path, jpeg(800, 480));
    write_file(png_path, png_header(480, 800));
    write_file(gz_path, Bytes{0x1F, 0x8B, 0x08, 0x00, 0, 0, 0, 0, 0, 0});

    bool portrait = true;
    ASSERT_TRUE(marco_photo_file_portrait(jpeg_path.c_str(), &portrait));
    EXPECT_FALSE(portrait);
    ASSERT_TRUE(marco_photo_file_portrait(png_path.c_str(), &portrait));
    EXPECT_TRUE(portrait);
    ASSERT_TRUE(marco_photo_file_portrait(gz_path.c_str(), &portrait));
    EXPECT_FALSE(portrait);
    EXPECT_FALSE(marco_photo_file_portrait("missing.jpg", &portrait));

    std::remove(jpeg_path.c_str());
    std::remove(png_path.c_str());
    std::remove(gz_path.c_str());
}
