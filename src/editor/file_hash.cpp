#include "editor/file_hash.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr std::size_t BLOCK_SIZE = 64;

    std::uint32_t RotateLeft(std::uint32_t value, int count)
    {
        return (value << count) | (value >> (32 - count));
    }

    std::uint32_t RotateRight(std::uint32_t value, int count)
    {
        return (value >> count) | (value << (32 - count));
    }

    std::uint32_t ReadBigEndian(const unsigned char* pBytes)
    {
        return (static_cast<std::uint32_t>(pBytes[0]) << 24) | (static_cast<std::uint32_t>(pBytes[1]) << 16) |
            (static_cast<std::uint32_t>(pBytes[2]) << 8) | static_cast<std::uint32_t>(pBytes[3]);
    }

    struct SSha1
    {
        static constexpr std::size_t WORD_COUNT = 5;

        std::array<std::uint32_t, WORD_COUNT> m_aState = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u,
                                                           0xC3D2E1F0u };

        void Transform(const unsigned char* pBlock)
        {
            std::array<std::uint32_t, 80> aWords{};
            for (std::size_t index = 0; index < 16; ++index)
            {
                aWords[index] = ReadBigEndian(pBlock + index * 4);
            }
            for (std::size_t index = 16; index < aWords.size(); ++index)
            {
                aWords[index] =
                    RotateLeft(aWords[index - 3] ^ aWords[index - 8] ^ aWords[index - 14] ^ aWords[index - 16], 1);
            }
            std::uint32_t a = m_aState[0];
            std::uint32_t b = m_aState[1];
            std::uint32_t c = m_aState[2];
            std::uint32_t d = m_aState[3];
            std::uint32_t e = m_aState[4];
            for (std::size_t index = 0; index < aWords.size(); ++index)
            {
                std::uint32_t mix = 0;
                std::uint32_t constant = 0;
                if (index < 20)
                {
                    mix = (b & c) | (~b & d);
                    constant = 0x5A827999u;
                }
                else if (index < 40)
                {
                    mix = b ^ c ^ d;
                    constant = 0x6ED9EBA1u;
                }
                else if (index < 60)
                {
                    mix = (b & c) | (b & d) | (c & d);
                    constant = 0x8F1BBCDCu;
                }
                else
                {
                    mix = b ^ c ^ d;
                    constant = 0xCA62C1D6u;
                }
                const std::uint32_t next = RotateLeft(a, 5) + mix + e + constant + aWords[index];
                e = d;
                d = c;
                c = RotateLeft(b, 30);
                b = a;
                a = next;
            }
            m_aState[0] += a;
            m_aState[1] += b;
            m_aState[2] += c;
            m_aState[3] += d;
            m_aState[4] += e;
        }
    };

    struct SSha256
    {
        static constexpr std::size_t WORD_COUNT = 8;

        std::array<std::uint32_t, WORD_COUNT> m_aState = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                                           0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };

        void Transform(const unsigned char* pBlock)
        {
            static constexpr std::array<std::uint32_t, 64> aRoundConstants = {
                0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
                0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
                0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
                0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
                0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
                0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
                0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
                0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
            };
            std::array<std::uint32_t, 64> aWords{};
            for (std::size_t index = 0; index < 16; ++index)
            {
                aWords[index] = ReadBigEndian(pBlock + index * 4);
            }
            for (std::size_t index = 16; index < aWords.size(); ++index)
            {
                const std::uint32_t low = RotateRight(aWords[index - 15], 7) ^ RotateRight(aWords[index - 15], 18) ^
                    (aWords[index - 15] >> 3);
                const std::uint32_t high =
                    RotateRight(aWords[index - 2], 17) ^ RotateRight(aWords[index - 2], 19) ^ (aWords[index - 2] >> 10);
                aWords[index] = aWords[index - 16] + low + aWords[index - 7] + high;
            }
            std::array<std::uint32_t, WORD_COUNT> aWorking = m_aState;
            for (std::size_t index = 0; index < aWords.size(); ++index)
            {
                const std::uint32_t e = aWorking[4];
                const std::uint32_t a = aWorking[0];
                const std::uint32_t sumE = RotateRight(e, 6) ^ RotateRight(e, 11) ^ RotateRight(e, 25);
                const std::uint32_t choice = (e & aWorking[5]) ^ (~e & aWorking[6]);
                const std::uint32_t first = aWorking[7] + sumE + choice + aRoundConstants[index] + aWords[index];
                const std::uint32_t sumA = RotateRight(a, 2) ^ RotateRight(a, 13) ^ RotateRight(a, 22);
                const std::uint32_t majority = (a & aWorking[1]) ^ (a & aWorking[2]) ^ (aWorking[1] & aWorking[2]);
                const std::uint32_t second = sumA + majority;
                for (std::size_t word = WORD_COUNT - 1; word > 0; --word)
                {
                    aWorking[word] = aWorking[word - 1];
                }
                aWorking[4] += first;
                aWorking[0] = first + second;
            }
            for (std::size_t word = 0; word < WORD_COUNT; ++word)
            {
                m_aState[word] += aWorking[word];
            }
        }
    };

    template <typename THash> struct SHashStream
    {
        void Update(const unsigned char* pData, std::size_t size)
        {
            m_TotalBytes += size;
            while (size > 0)
            {
                const std::size_t count = std::min(size, BLOCK_SIZE - m_BufferSize);
                std::copy(pData, pData + count, m_aBuffer.begin() + static_cast<std::ptrdiff_t>(m_BufferSize));
                m_BufferSize += count;
                pData += count;
                size -= count;
                if (m_BufferSize == BLOCK_SIZE)
                {
                    m_Hash.Transform(m_aBuffer.data());
                    m_BufferSize = 0;
                }
            }
        }

        std::string Finish()
        {
            const std::uint64_t bitCount = static_cast<std::uint64_t>(m_TotalBytes) * 8u;
            const unsigned char marker = 0x80;
            Update(&marker, 1);
            const unsigned char zero = 0;
            while (m_BufferSize != BLOCK_SIZE - 8)
            {
                Update(&zero, 1);
            }
            std::array<unsigned char, 8> aLength{};
            for (std::size_t index = 0; index < aLength.size(); ++index)
            {
                aLength[index] = static_cast<unsigned char>(bitCount >> (56 - index * 8));
            }
            Update(aLength.data(), aLength.size());
            std::string hex;
            for (const std::uint32_t word : m_Hash.m_aState)
            {
                std::array<char, 9> aText{};
                std::snprintf(aText.data(), aText.size(), "%08x", static_cast<unsigned int>(word));
                hex += aText.data();
            }
            return hex;
        }

        THash m_Hash;
        std::array<unsigned char, BLOCK_SIZE> m_aBuffer{};
        std::size_t m_BufferSize = 0;
        std::uint64_t m_TotalBytes = 0;
    };

    template <typename THash> std::string HashText(const std::string& data)
    {
        SHashStream<THash> stream;
        stream.Update(reinterpret_cast<const unsigned char*>(data.data()), data.size());
        return stream.Finish();
    }

    template <typename THash> std::string HashFile(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return {};
        }
        SHashStream<THash> stream;
        std::vector<char> vBuffer(1 << 20);
        while (file)
        {
            file.read(vBuffer.data(), static_cast<std::streamsize>(vBuffer.size()));
            const std::streamsize count = file.gcount();
            if (count > 0)
            {
                stream.Update(reinterpret_cast<const unsigned char*>(vBuffer.data()), static_cast<std::size_t>(count));
            }
        }
        return file.bad() ? std::string{} : stream.Finish();
    }
} // anonymous

std::string CFileHash::ComputeSha1(const std::string& data)
{
    return HashText<SSha1>(data);
}

std::string CFileHash::ComputeSha256(const std::string& data)
{
    return HashText<SSha256>(data);
}

std::string CFileHash::ComputeFileSha1(const fs::path& path)
{
    return HashFile<SSha1>(path);
}

std::string CFileHash::ComputeFileSha256(const fs::path& path)
{
    return HashFile<SSha256>(path);
}
