#include "test_harness.h"

#include "Renderer/QuarkMipChain.hpp"

#include <cstdint>
#include <vector>

namespace
{
    std::vector<uint8_t> SolidPixels(int width, int height, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
    {
        std::vector<uint8_t> vPixels;
        for (int i = 0; i < width * height; ++i)
        {
            vPixels.push_back(r);
            vPixels.push_back(g);
            vPixels.push_back(b);
            vPixels.push_back(a);
        }
        return vPixels;
    }
} // anonymous

TEST(MipChain, BuildsEveryLevelDownToOnePixel)
{
    const std::vector<uint8_t> vPixels = SolidPixels(8, 4, 10, 20, 30, 40);
    const std::vector<qci::SMipLevel> vLevels = qci::BuildMipChain(vPixels.data(), 8, 4);

    CHECK(vLevels.size() == 3);
    CHECK(vLevels[0].m_Width == 4 && vLevels[0].m_Height == 2);
    CHECK(vLevels[1].m_Width == 2 && vLevels[1].m_Height == 1);
    CHECK(vLevels[2].m_Width == 1 && vLevels[2].m_Height == 1);
    for (const qci::SMipLevel& level : vLevels)
    {
        CHECK(level.m_vPixels.size() == static_cast<size_t>(level.m_Width) * level.m_Height * 4u);
    }
}

TEST(MipChain, KeepsSolidColorExact)
{
    const std::vector<uint8_t> vPixels = SolidPixels(4, 4, 200, 100, 50, 255);
    const std::vector<qci::SMipLevel> vLevels = qci::BuildMipChain(vPixels.data(), 4, 4);

    CHECK(vLevels.size() == 2);
    const std::vector<uint8_t>& vLast = vLevels.back().m_vPixels;
    CHECK(vLast[0] == 200);
    CHECK(vLast[1] == 100);
    CHECK(vLast[2] == 50);
    CHECK(vLast[3] == 255);
}

TEST(MipChain, AveragesTwoByTwoBlocksWithRounding)
{
    const std::vector<uint8_t> vPixels = {
        0, 0, 0, 0,     1, 10, 255, 255,
        2, 20, 255, 0,  3, 31, 0, 255
    };
    const std::vector<qci::SMipLevel> vLevels = qci::BuildMipChain(vPixels.data(), 2, 2);

    CHECK(vLevels.size() == 1);
    const std::vector<uint8_t>& vResult = vLevels[0].m_vPixels;
    CHECK(vResult[0] == 2);
    CHECK(vResult[1] == 15);
    CHECK(vResult[2] == 128);
    CHECK(vResult[3] == 128);
}

TEST(MipChain, ClampsOddSizesToTheLastRowAndColumn)
{
    std::vector<uint8_t> vPixels = SolidPixels(3, 3, 0, 0, 0, 0);
    vPixels[(2 * 3 + 2) * 4] = 255;
    const std::vector<qci::SMipLevel> vLevels = qci::BuildMipChain(vPixels.data(), 3, 3);

    CHECK(vLevels.size() == 1);
    CHECK(vLevels[0].m_Width == 1 && vLevels[0].m_Height == 1);
    CHECK(vLevels[0].m_vPixels[0] == 0);
}

TEST(MipChain, ReturnsNothingForEmptyOrSinglePixelInput)
{
    const std::vector<uint8_t> vPixel = SolidPixels(1, 1, 1, 2, 3, 4);

    CHECK(qci::BuildMipChain(nullptr, 4, 4).empty());
    CHECK(qci::BuildMipChain(vPixel.data(), 0, 4).empty());
    CHECK(qci::BuildMipChain(vPixel.data(), 4, -1).empty());
    CHECK(qci::BuildMipChain(vPixel.data(), 1, 1).empty());
}
