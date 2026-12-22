/**
 * @file ScriptRandom.h
 * @brief Random numbers with a seed for scripts. Included by SDK.h.
 */
#ifndef __QUARKENGINE_SCRIPT_RANDOM_H__
#define __QUARKENGINE_SCRIPT_RANDOM_H__

#include "QuarkEngine/ScriptMath.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

namespace quark::script
{
    /**
     * @brief Independent random number generator with its own seed.
     *
     * The same seed gives the same numbers on every run, platform and compiler. Use one for
     * everything that must repeat, such as level generation or replays, so other random calls
     * do not disturb it.
     *
     * @code
     * CRandomStream level(m_LevelSeed);
     * const int roomCount = level.Range(5, 9);
     * level.Shuffle(vRooms);
     * @endcode
     */
    class CRandomStream
    {
    public:
        /**
         * @brief Creates a generator.
         *
         * @param seed Seed of the sequence.
         */
        explicit CRandomStream(std::uint32_t seed = 0)
        {
            SetSeed(seed);
        }

        /**
         * @brief Restarts the sequence with a seed.
         *
         * @param seed Seed of the sequence.
         */
        void SetSeed(std::uint32_t seed)
        {
            m_Seed = seed;
            m_State = 0;
            NextUint();
            m_State += seed;
            NextUint();
        }

        /**
         * @brief Returns the seed the sequence started with.
         *
         * @return Seed.
         */
        std::uint32_t GetSeed() const
        {
            return m_Seed;
        }

        /**
         * @brief Returns 32 random bits.
         *
         * @return Any 32-bit number; all are equally likely.
         */
        std::uint32_t NextUint()
        {
            const std::uint64_t previous = m_State;
            m_State = previous * 6364136223846793005ull + 1442695040888963407ull;
            const std::uint32_t shifted = static_cast<std::uint32_t>(((previous >> 18u) ^ previous) >> 27u);
            const std::uint32_t rotation = static_cast<std::uint32_t>(previous >> 59u);
            return (shifted >> rotation) | (shifted << ((32u - rotation) & 31u));
        }

        /**
         * @brief Returns a random number between 0 and 1.
         *
         * @return Value in [0, 1], both ends included.
         */
        float Value()
        {
            return static_cast<float>(static_cast<double>(NextUint()) / 4294967295.0);
        }

        /**
         * @brief Returns a random float in a range.
         *
         * @param min Lower bound, included.
         * @param max Upper bound, included. When max is less than min the bounds are swapped.
         * @return Value in [min, max].
         */
        float Range(float min, float max)
        {
            if (max < min)
            {
                std::swap(min, max);
            }
            return Math::Clamp(min + (max - min) * Value(), min, max);
        }

        /**
         * @brief Returns a random integer in a range, like Random.Range(int, int) in Unity.
         *
         * @param min Lower bound, included.
         * @param max Upper bound, excluded.
         * @return Value in [min, max), or min when max is not greater than min.
         */
        int Range(int min, int max)
        {
            if (max <= min)
            {
                return min;
            }
            const std::uint32_t count = static_cast<std::uint32_t>(static_cast<std::int64_t>(max) - min);
            const std::uint32_t threshold = (0u - count) % count;
            std::uint32_t value = NextUint();
            while (value < threshold)
            {
                value = NextUint();
            }
            return static_cast<int>(static_cast<std::int64_t>(min) + value % count);
        }

        /**
         * @brief Decides at random whether something happens.
         *
         * @param probability Probability from 0 (never) to 1 (always).
         * @return True with the given probability.
         */
        bool Chance(float probability)
        {
            return static_cast<double>(NextUint()) < static_cast<double>(probability) * 4294967296.0;
        }

        /**
         * @brief Returns a random point inside a circle of radius 1.
         *
         * @return Point with length at most 1; the points are spread evenly over the area.
         */
        Vec2 InsideUnitCircle()
        {
            const float angle = Range(0.0f, 2.0f * Math::Pi);
            const float radius = std::sqrt(Value());
            return Vec2{ std::cos(angle) * radius, std::sin(angle) * radius };
        }

        /**
         * @brief Returns a random point on the surface of a sphere of radius 1.
         *
         * @return Unit vector; every direction is equally likely.
         */
        Vec3 OnUnitSphere()
        {
            const float z = Range(-1.0f, 1.0f);
            const float angle = Range(0.0f, 2.0f * Math::Pi);
            const float ring = std::sqrt(std::max(0.0f, 1.0f - z * z));
            return Vec3{ std::cos(angle) * ring, std::sin(angle) * ring, z };
        }

        /**
         * @brief Returns a random point inside a sphere of radius 1.
         *
         * @return Point with length at most 1; the points are spread evenly over the volume.
         */
        Vec3 InsideUnitSphere()
        {
            const Vec3 direction = OnUnitSphere();
            return direction * std::cbrt(Value());
        }

        /**
         * @brief Returns a random element of a list.
         *
         * @param vItems List with at least one element.
         * @return Reference to the element.
         * @throws std::out_of_range when the list is empty.
         */
        template <typename TItem> const TItem& Pick(const std::vector<TItem>& vItems)
        {
            return vItems.at(static_cast<size_t>(Range(0, static_cast<int>(vItems.size()))));
        }

        /**
         * @brief Puts the elements of a list in random order.
         *
         * @param vItems List to shuffle.
         */
        template <typename TItem> void Shuffle(std::vector<TItem>& vItems)
        {
            for (size_t i = vItems.size(); i > 1; --i)
            {
                std::swap(vItems[i - 1], vItems[static_cast<size_t>(Range(0, static_cast<int>(i)))]);
            }
        }

    private:
        std::uint64_t m_State = 0;
        std::uint32_t m_Seed = 0;
    };

    /**
     * @brief Random numbers, like Random in Unity.
     *
     * All scripts share one generator, seeded from the system at the first call. Call
     * InitState() with a fixed seed to get the same sequence on every run, or use CRandomStream
     * for a sequence that other scripts cannot disturb.
     *
     * @code
     * const Vec3 spawn = m_Center + Random::InsideUnitSphere() * m_Radius;
     * const int lootIndex = Random::Range(0, lootCount);
     * @endcode
     */
    class Random
    {
    public:
        /**
         * @brief Restarts the generator with a seed.
         *
         * @param seed Seed; the same seed gives the same sequence.
         */
        static void InitState(std::uint32_t seed)
        {
            GetStream().SetSeed(seed);
        }

        /**
         * @brief Returns a random number between 0 and 1.
         *
         * @return Value in [0, 1], both ends included.
         */
        static float Value()
        {
            return GetStream().Value();
        }

        /**
         * @brief Returns a random float in a range.
         *
         * @param min Lower bound, included.
         * @param max Upper bound, included. When max is less than min the bounds are swapped.
         * @return Value in [min, max].
         */
        static float Range(float min, float max)
        {
            return GetStream().Range(min, max);
        }

        /**
         * @brief Returns a random integer in a range, like Random.Range(int, int) in Unity.
         *
         * @param min Lower bound, included.
         * @param max Upper bound, excluded.
         * @return Value in [min, max), or min when max is not greater than min.
         */
        static int Range(int min, int max)
        {
            return GetStream().Range(min, max);
        }

        /**
         * @brief Decides at random whether something happens.
         *
         * @code
         * if (Random::Chance(0.25f))
         * {
         *     DropLoot();
         * }
         * @endcode
         *
         * @param probability Probability from 0 (never) to 1 (always).
         * @return True with the given probability.
         */
        static bool Chance(float probability)
        {
            return GetStream().Chance(probability);
        }

        /**
         * @brief Returns a random point inside a circle of radius 1.
         *
         * @return Point with length at most 1; the points are spread evenly over the area.
         */
        static Vec2 InsideUnitCircle()
        {
            return GetStream().InsideUnitCircle();
        }

        /**
         * @brief Returns a random point on the surface of a sphere of radius 1.
         *
         * @return Unit vector; every direction is equally likely.
         */
        static Vec3 OnUnitSphere()
        {
            return GetStream().OnUnitSphere();
        }

        /**
         * @brief Returns a random point inside a sphere of radius 1.
         *
         * @return Point with length at most 1; the points are spread evenly over the volume.
         */
        static Vec3 InsideUnitSphere()
        {
            return GetStream().InsideUnitSphere();
        }

        /**
         * @brief Returns a random element of a list.
         *
         * @param vItems List with at least one element.
         * @return Reference to the element.
         * @throws std::out_of_range when the list is empty.
         */
        template <typename TItem> static const TItem& Pick(const std::vector<TItem>& vItems)
        {
            return GetStream().Pick(vItems);
        }

        /**
         * @brief Puts the elements of a list in random order.
         *
         * @param vItems List to shuffle.
         */
        template <typename TItem> static void Shuffle(std::vector<TItem>& vItems)
        {
            GetStream().Shuffle(vItems);
        }

    private:
        static CRandomStream& GetStream()
        {
            static CRandomStream s_Stream(std::random_device{}());
            return s_Stream;
        }
    };
} // quark::script

#endif // __QUARKENGINE_SCRIPT_RANDOM_H__
