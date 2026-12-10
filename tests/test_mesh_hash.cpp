#include "test_harness.h"

#include "Renderer/QuarkMeshHash.hpp"

#include <cstdint>
#include <cstring>
#include <vector>

TEST(MeshHash, EmptyInputKeepsTheSeed)
{
    CHECK(qci::HashMeshBytes(qci::MESH_HASH_SEED, nullptr, 0) == qci::MESH_HASH_SEED);
}

TEST(MeshHash, MatchesFnv1aReferenceValues)
{
    CHECK(qci::HashMeshBytes(qci::MESH_HASH_SEED, "a", 1) == 0xaf63dc4c8601ec8cull);
    CHECK(qci::HashMeshBytes(qci::MESH_HASH_SEED, "foobar", 6) == 0x85944171f73967e8ull);
}

TEST(MeshHash, ChainedHashEqualsHashOfConcatenation)
{
    const float aVertices[] = { 0.0f, 1.0f, 2.0f };
    const unsigned short aIndices[] = { 0, 1, 2 };
    std::vector<unsigned char> vJoined(sizeof(aVertices) + sizeof(aIndices));
    std::memcpy(vJoined.data(), aVertices, sizeof(aVertices));
    std::memcpy(vJoined.data() + sizeof(aVertices), aIndices, sizeof(aIndices));

    const uint64_t chained = qci::HashMeshBytes(qci::HashMeshBytes(qci::MESH_HASH_SEED, aVertices, sizeof(aVertices)),
                                                aIndices, sizeof(aIndices));
    CHECK(chained == qci::HashMeshBytes(qci::MESH_HASH_SEED, vJoined.data(), vJoined.size()));
}

TEST(MeshHash, DifferentDataGivesDifferentHashes)
{
    const float aFirst[] = { 0.0f, 1.0f, 2.0f };
    const float aSecond[] = { 0.0f, 1.0f, 2.5f };
    const float aSwapped[] = { 1.0f, 0.0f, 2.0f };

    const uint64_t first = qci::HashMeshBytes(qci::MESH_HASH_SEED, aFirst, sizeof(aFirst));
    CHECK(first != qci::HashMeshBytes(qci::MESH_HASH_SEED, aSecond, sizeof(aSecond)));
    CHECK(first != qci::HashMeshBytes(qci::MESH_HASH_SEED, aSwapped, sizeof(aSwapped)));
    CHECK(first == qci::HashMeshBytes(qci::MESH_HASH_SEED, aFirst, sizeof(aFirst)));
}
