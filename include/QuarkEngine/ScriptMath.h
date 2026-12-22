/**
 * @file ScriptMath.h
 * @brief Math helpers and easing curves for scripts. Included by SDK.h.
 */
#ifndef __QUARKENGINE_SCRIPT_MATH_H__
#define __QUARKENGINE_SCRIPT_MATH_H__

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>

namespace quark::script
{
    /**
     * @brief Shape of the speed curve of a tween or of Math::Ease().
     *
     * IN curves start slowly, OUT curves end slowly and IN_OUT curves do both. BACK overshoots,
     * ELASTIC oscillates and BOUNCE bounces at the slow end.
     */
    enum class EEase
    {
        LINEAR,         ///< Constant speed.
        IN_SINE,        ///< Slow start, sine curve.
        OUT_SINE,       ///< Slow end, sine curve.
        IN_OUT_SINE,    ///< Slow start and end, sine curve.
        IN_QUAD,        ///< Slow start, t^2.
        OUT_QUAD,       ///< Slow end, t^2. The default of tweens.
        IN_OUT_QUAD,    ///< Slow start and end, t^2.
        IN_CUBIC,       ///< Slow start, t^3.
        OUT_CUBIC,      ///< Slow end, t^3.
        IN_OUT_CUBIC,   ///< Slow start and end, t^3.
        IN_QUART,       ///< Slow start, t^4.
        OUT_QUART,      ///< Slow end, t^4.
        IN_OUT_QUART,   ///< Slow start and end, t^4.
        IN_QUINT,       ///< Slow start, t^5.
        OUT_QUINT,      ///< Slow end, t^5.
        IN_OUT_QUINT,   ///< Slow start and end, t^5.
        IN_EXPO,        ///< Slow start, exponential.
        OUT_EXPO,       ///< Slow end, exponential.
        IN_OUT_EXPO,    ///< Slow start and end, exponential.
        IN_CIRC,        ///< Slow start, circular arc.
        OUT_CIRC,       ///< Slow end, circular arc.
        IN_OUT_CIRC,    ///< Slow start and end, circular arc.
        IN_BACK,        ///< Pulls back before it starts.
        OUT_BACK,       ///< Overshoots the end and returns.
        IN_OUT_BACK,    ///< Pulls back at the start and overshoots at the end.
        IN_ELASTIC,     ///< Oscillates at the start.
        OUT_ELASTIC,    ///< Oscillates at the end.
        IN_OUT_ELASTIC, ///< Oscillates at both ends.
        IN_BOUNCE,      ///< Bounces at the start.
        OUT_BOUNCE,     ///< Bounces at the end.
        IN_OUT_BOUNCE,  ///< Bounces at both ends.
    };

    /**
     * @brief Math helpers, like Mathf, Vector3 and Quaternion functions in Unity.
     *
     * Angles are in degrees. Euler angles follow the engine order: a Transform with rotation
     * (x, y, z) is turned by z, then by x, then by y, and its forward axis is -Z.
     *
     * Arguments always go in the order value or start, target or end, then speed, time or t.
     *
     * @code
     * SScriptTransform transform = m_Entity->GetTransform();
     * transform.position = Math::SmoothDamp(transform.position, m_Target, m_Velocity, 0.3f, deltaTime);
     * transform.rotation.y = Math::MoveTowardsAngle(transform.rotation.y, m_Heading, 180.0f * deltaTime);
     * @endcode
     */
    class Math
    {
    public:
        /** @brief The constant pi. */
        static constexpr float Pi = 3.14159265358979323846f;
        /** @brief Multiply an angle in degrees by this to get radians. */
        static constexpr float Deg2Rad = Pi / 180.0f;
        /** @brief Multiply an angle in radians by this to get degrees. */
        static constexpr float Rad2Deg = 180.0f / Pi;
        /** @brief Positive infinity. */
        static constexpr float Infinity = std::numeric_limits<float>::infinity();

        /**
         * @brief Limits a value to a range.
         *
         * @param value Value to limit.
         * @param min Lower bound.
         * @param max Upper bound; must not be less than min.
         * @return value limited to [min, max].
         */
        static float Clamp(float value, float min, float max)
        {
            return value < min ? min : (value > max ? max : value);
        }

        /**
         * @brief Limits an integer to a range.
         *
         * @param value Value to limit.
         * @param min Lower bound.
         * @param max Upper bound; must not be less than min.
         * @return value limited to [min, max].
         */
        template <std::same_as<int> TInteger> static TInteger Clamp(TInteger value, TInteger min, TInteger max)
        {
            return value < min ? min : (value > max ? max : value);
        }

        /**
         * @brief Limits a value to the range from 0 to 1.
         *
         * @param value Value to limit.
         * @return value limited to [0, 1].
         */
        static float Clamp01(float value)
        {
            return Clamp(value, 0.0f, 1.0f);
        }

        /**
         * @brief Returns the sign of a number.
         *
         * @param value Number to test.
         * @return -1 for negative numbers, otherwise 1.
         */
        static float Sign(float value)
        {
            return value < 0.0f ? -1.0f : 1.0f;
        }

        /**
         * @brief Compares two numbers, allowing for rounding errors.
         *
         * @param a First number.
         * @param b Second number.
         * @return True when the numbers are almost equal.
         */
        static bool Approximately(float a, float b)
        {
            return std::fabs(a - b) <= std::max(0.000001f * std::max(std::fabs(a), std::fabs(b)), 0.00001f);
        }

        /**
         * @brief Wraps a value so that it stays between 0 and a length.
         *
         * @param value Value to wrap; negative values work too.
         * @param length Length of the range; 0 and below return 0.
         * @return Value in [0, length).
         */
        static float Repeat(float value, float length)
        {
            if (length <= 0.0f)
            {
                return 0.0f;
            }
            const float result = value - std::floor(value / length) * length;
            return result < length ? result : 0.0f;
        }

        /**
         * @brief Moves a value back and forth between 0 and a length.
         *
         * @param value Growing value, usually time.
         * @param length Largest result.
         * @return Value in [0, length].
         */
        static float PingPong(float value, float length)
        {
            const float wrapped = Repeat(value, length * 2.0f);
            return length - std::fabs(wrapped - length);
        }

        /**
         * @brief Returns the shortest difference between two angles.
         *
         * @param current Start angle in degrees.
         * @param target End angle in degrees.
         * @return Difference in (-180, 180] degrees.
         */
        static float DeltaAngle(float current, float target)
        {
            const float delta = Repeat(target - current, 360.0f);
            return delta > 180.0f ? delta - 360.0f : delta;
        }

        /**
         * @brief Interpolates linearly between two numbers.
         *
         * @param a Value at t = 0.
         * @param b Value at t = 1.
         * @param t Interpolation factor; not clamped, so values outside [0, 1] extrapolate.
         * @return a + (b - a) * t.
         */
        static float Lerp(float a, float b, float t)
        {
            return a + (b - a) * t;
        }

        /**
         * @brief Interpolates linearly between two 2D vectors.
         *
         * @param a Value at t = 0.
         * @param b Value at t = 1.
         * @param t Interpolation factor; not clamped.
         * @return a + (b - a) * t.
         */
        static Vec2 Lerp(const Vec2& a, const Vec2& b, float t)
        {
            return a + (b - a) * t;
        }

        /**
         * @brief Interpolates linearly between two vectors.
         *
         * @param a Value at t = 0.
         * @param b Value at t = 1.
         * @param t Interpolation factor; not clamped.
         * @return a + (b - a) * t.
         */
        static Vec3 Lerp(const Vec3& a, const Vec3& b, float t)
        {
            return a + (b - a) * t;
        }

        /**
         * @brief Interpolates between two colors, including alpha.
         *
         * @param a Color at t = 0.
         * @param b Color at t = 1.
         * @param t Interpolation factor; clamped to [0, 1].
         * @return Mixed color.
         */
        static Color Lerp(const Color& a, const Color& b, float t)
        {
            const float amount = Clamp01(t);
            return Color{ LerpChannel(a.r, b.r, amount), LerpChannel(a.g, b.g, amount), LerpChannel(a.b, b.b, amount),
                          LerpChannel(a.a, b.a, amount) };
        }

        /**
         * @brief Interpolates between two angles along the shortest arc.
         *
         * @param a Angle in degrees at t = 0.
         * @param b Angle in degrees at t = 1.
         * @param t Interpolation factor; clamped to [0, 1].
         * @return Angle in degrees.
         */
        static float LerpAngle(float a, float b, float t)
        {
            return a + DeltaAngle(a, b) * Clamp01(t);
        }

        /**
         * @brief Finds where a value lies between two others; the opposite of Lerp().
         *
         * @param a Start of the range.
         * @param b End of the range.
         * @param value Value inside the range.
         * @return Factor in [0, 1]; 0 when a equals b.
         */
        static float InverseLerp(float a, float b, float value)
        {
            return a == b ? 0.0f : Clamp01((value - a) / (b - a));
        }

        /**
         * @brief Converts a value from one range to another.
         *
         * @param value Value in the first range; clamped to it.
         * @param fromMin Start of the first range.
         * @param fromMax End of the first range.
         * @param toMin Start of the second range.
         * @param toMax End of the second range.
         * @return Matching value in the second range.
         */
        static float Remap(float value, float fromMin, float fromMax, float toMin, float toMax)
        {
            return Lerp(toMin, toMax, InverseLerp(fromMin, fromMax, value));
        }

        /**
         * @brief Interpolates between two numbers with a slow start and end.
         *
         * @param a Value at t = 0.
         * @param b Value at t = 1.
         * @param t Interpolation factor; clamped to [0, 1].
         * @return Interpolated value.
         */
        static float SmoothStep(float a, float b, float t)
        {
            const float amount = Clamp01(t);
            return Lerp(a, b, amount * amount * (3.0f - 2.0f * amount));
        }

        /**
         * @brief Applies an easing curve to a factor.
         *
         * @param ease Curve.
         * @param t Factor; clamped to [0, 1].
         * @return Eased factor: 0 at t = 0 and 1 at t = 1. BACK and ELASTIC curves leave [0, 1]
         *         in between.
         */
        static float Ease(EEase ease, float t)
        {
            const float x = Clamp01(t);
            if (ease == EEase::LINEAR || x == 0.0f || x == 1.0f)
            {
                return x;
            }
            const int index = static_cast<int>(ease) - 1;
            const int family = index / 3;
            switch (index % 3)
            {
                case 0:
                    return EaseIn(family, x);
                case 1:
                    return 1.0f - EaseIn(family, 1.0f - x);
                default:
                    return x < 0.5f ? EaseIn(family, x * 2.0f) * 0.5f : 1.0f - EaseIn(family, 2.0f - x * 2.0f) * 0.5f;
            }
        }

        /**
         * @brief Moves a number towards a target without passing it.
         *
         * @param current Current value.
         * @param target Target value.
         * @param maxDelta Largest change, usually speed * deltaTime.
         * @return New value.
         */
        static float MoveTowards(float current, float target, float maxDelta)
        {
            const float delta = target - current;
            return std::fabs(delta) <= maxDelta ? target : current + Sign(delta) * maxDelta;
        }

        /**
         * @brief Moves a 2D point towards a target without passing it.
         *
         * @param current Current point.
         * @param target Target point.
         * @param maxDelta Largest distance, usually speed * deltaTime.
         * @return New point.
         */
        static Vec2 MoveTowards(const Vec2& current, const Vec2& target, float maxDelta)
        {
            const Vec2 delta = target - current;
            const float distance = std::hypot(delta.x, delta.y);
            return distance <= maxDelta || distance == 0.0f ? target : current + delta * (maxDelta / distance);
        }

        /**
         * @brief Moves a point towards a target without passing it.
         *
         * @param current Current point.
         * @param target Target point.
         * @param maxDelta Largest distance, usually speed * deltaTime.
         * @return New point.
         */
        static Vec3 MoveTowards(const Vec3& current, const Vec3& target, float maxDelta)
        {
            const Vec3 delta = target - current;
            const float distance = delta.length();
            return distance <= maxDelta || distance == 0.0f ? target : current + delta * (maxDelta / distance);
        }

        /**
         * @brief Turns an angle towards another one along the shortest arc.
         *
         * @param current Current angle in degrees.
         * @param target Target angle in degrees.
         * @param maxDelta Largest turn in degrees, usually speed * deltaTime.
         * @return New angle in degrees.
         */
        static float MoveTowardsAngle(float current, float target, float maxDelta)
        {
            return MoveTowards(current, current + DeltaAngle(current, target), maxDelta);
        }

        /**
         * @brief Moves a value to a target like a spring that never overshoots.
         *
         * @param current Current value.
         * @param target Target value.
         * @param velocity Speed of the movement. Keep it in a field that starts at 0 and pass
         *                 the same one every frame.
         * @param smoothTime Approximate time in seconds to reach the target.
         * @param deltaTime Seconds since the last call.
         * @param maxSpeed Largest speed.
         * @return New value.
         */
        static float SmoothDamp(float current, float target, float& velocity, float smoothTime, float deltaTime,
                                float maxSpeed = Infinity)
        {
            if (deltaTime <= 0.0f)
            {
                return current;
            }
            const float time = std::max(0.0001f, smoothTime);
            const float omega = 2.0f / time;
            const float x = omega * deltaTime;
            const float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
            const float maxChange = maxSpeed * time;
            const float change = Clamp(current - target, -maxChange, maxChange);
            const float limitedTarget = current - change;
            const float step = (velocity + omega * change) * deltaTime;
            velocity = (velocity - omega * step) * decay;
            const float result = limitedTarget + (change + step) * decay;
            if ((target > current) == (result > target))
            {
                velocity = 0.0f;
                return target;
            }
            return result;
        }

        /**
         * @brief Moves a 2D point to a target like a spring that never overshoots.
         *
         * @param current Current point.
         * @param target Target point.
         * @param velocity Velocity kept between the calls; start with zero.
         * @param smoothTime Approximate time in seconds to reach the target.
         * @param deltaTime Seconds since the last call.
         * @param maxSpeed Largest speed along each axis.
         * @return New point.
         */
        static Vec2 SmoothDamp(const Vec2& current, const Vec2& target, Vec2& velocity, float smoothTime,
                               float deltaTime, float maxSpeed = Infinity)
        {
            return Vec2{ SmoothDamp(current.x, target.x, velocity.x, smoothTime, deltaTime, maxSpeed),
                         SmoothDamp(current.y, target.y, velocity.y, smoothTime, deltaTime, maxSpeed) };
        }

        /**
         * @brief Moves a point to a target like a spring that never overshoots.
         *
         * @code
         * transform.position = Math::SmoothDamp(transform.position, target, m_Velocity, 0.25f, deltaTime);
         * @endcode
         *
         * @param current Current point.
         * @param target Target point.
         * @param velocity Velocity kept between the calls; start with zero.
         * @param smoothTime Approximate time in seconds to reach the target.
         * @param deltaTime Seconds since the last call.
         * @param maxSpeed Largest speed along each axis.
         * @return New point.
         */
        static Vec3 SmoothDamp(const Vec3& current, const Vec3& target, Vec3& velocity, float smoothTime,
                               float deltaTime, float maxSpeed = Infinity)
        {
            return Vec3{ SmoothDamp(current.x, target.x, velocity.x, smoothTime, deltaTime, maxSpeed),
                         SmoothDamp(current.y, target.y, velocity.y, smoothTime, deltaTime, maxSpeed),
                         SmoothDamp(current.z, target.z, velocity.z, smoothTime, deltaTime, maxSpeed) };
        }

        /**
         * @brief Turns an angle to a target like a spring, along the shortest arc.
         *
         * @param current Current angle in degrees.
         * @param target Target angle in degrees.
         * @param velocity Angular speed kept between the calls; start with 0.
         * @param smoothTime Approximate time in seconds to reach the target.
         * @param deltaTime Seconds since the last call.
         * @param maxSpeed Largest speed in degrees per second.
         * @return New angle in degrees.
         */
        static float SmoothDampAngle(float current, float target, float& velocity, float smoothTime, float deltaTime,
                                     float maxSpeed = Infinity)
        {
            return SmoothDamp(current, current + DeltaAngle(current, target), velocity, smoothTime, deltaTime,
                              maxSpeed);
        }

        /**
         * @brief Returns the distance between two points.
         *
         * @param a First point.
         * @param b Second point.
         * @return Distance.
         */
        static float Distance(const Vec3& a, const Vec3& b)
        {
            return (b - a).length();
        }

        /**
         * @brief Returns the distance between two 2D points.
         *
         * @param a First point.
         * @param b Second point.
         * @return Distance.
         */
        static float Distance(const Vec2& a, const Vec2& b)
        {
            return std::hypot(b.x - a.x, b.y - a.y);
        }

        /**
         * @brief Returns the squared distance between two points.
         *
         * Cheaper than Distance(); compare it with a squared radius.
         *
         * @param a First point.
         * @param b Second point.
         * @return Squared distance.
         */
        static float DistanceSquared(const Vec3& a, const Vec3& b)
        {
            return (b - a).lengthSquared();
        }

        /**
         * @brief Returns the dot product of two vectors.
         *
         * @param a First vector.
         * @param b Second vector.
         * @return Dot product.
         */
        static float Dot(const Vec3& a, const Vec3& b)
        {
            return a.dot(b);
        }

        /**
         * @brief Returns the cross product of two vectors.
         *
         * @param a First vector.
         * @param b Second vector.
         * @return Vector perpendicular to both.
         */
        static Vec3 Cross(const Vec3& a, const Vec3& b)
        {
            return a.cross(b);
        }

        /**
         * @brief Returns a vector scaled to unit length.
         *
         * @param v Vector to normalize.
         * @return Unit vector with the direction of v.
         */
        static Vec3 Normalize(const Vec3& v)
        {
            return v.normalized();
        }

        /**
         * @brief Returns the angle between two directions.
         *
         * @param a First direction; any length.
         * @param b Second direction; any length.
         * @return Angle in [0, 180] degrees; 0 when a direction is zero.
         */
        static float Angle(const Vec3& a, const Vec3& b)
        {
            const float lengths = a.length() * b.length();
            return lengths > 0.0f ? std::acos(Clamp(a.dot(b) / lengths, -1.0f, 1.0f)) * Rad2Deg : 0.0f;
        }

        /**
         * @brief Projects a vector onto a plane through the origin.
         *
         * @param v Vector to project.
         * @param normal Plane normal; any length.
         * @return Part of v that lies in the plane.
         */
        static Vec3 ProjectOnPlane(const Vec3& v, const Vec3& normal)
        {
            const float lengthSquared = normal.lengthSquared();
            return lengthSquared > 0.0f ? v - normal * (v.dot(normal) / lengthSquared) : v;
        }

        /**
         * @brief Mirrors a direction from a surface.
         *
         * @param direction Incoming direction.
         * @param normal Unit surface normal.
         * @return Reflected direction.
         */
        static Vec3 Reflect(const Vec3& direction, const Vec3& normal)
        {
            return direction - normal * (2.0f * direction.dot(normal));
        }

        /**
         * @brief Converts Euler angles, such as SScriptTransform::rotation, to a quaternion.
         *
         * @param degrees Angles around x, y and z in degrees.
         * @return Unit quaternion with the same rotation.
         */
        static Quaternion Euler(const Vec3& degrees)
        {
            const Quaternion yaw = QuaternionFromAxisAngle({ 0.0f, 1.0f, 0.0f }, degrees.y * Deg2Rad);
            const Quaternion pitch = QuaternionFromAxisAngle({ 1.0f, 0.0f, 0.0f }, degrees.x * Deg2Rad);
            const Quaternion roll = QuaternionFromAxisAngle({ 0.0f, 0.0f, 1.0f }, degrees.z * Deg2Rad);
            return QuaternionMultiply(QuaternionMultiply(yaw, pitch), roll);
        }

        /**
         * @brief Converts a quaternion to Euler angles for SScriptTransform::rotation.
         *
         * @code
         * transform.rotation = Math::ToEuler(Math::Slerp(from, to, t));
         * @endcode
         *
         * @param rotation Unit quaternion.
         * @return Angles around x, y and z in degrees.
         */
        static Vec3 ToEuler(const Quaternion& rotation)
        {
            const Vec3 right = Rotate(rotation, { 1.0f, 0.0f, 0.0f });
            const Vec3 up = Rotate(rotation, { 0.0f, 1.0f, 0.0f });
            const Vec3 back = Rotate(rotation, { 0.0f, 0.0f, 1.0f });
            const float pitch = std::asin(Clamp(-back.y, -1.0f, 1.0f));
            if (std::fabs(back.y) > 0.99999f)
            {
                return Vec3{ pitch, std::atan2(-right.z, right.x), 0.0f } * Rad2Deg;
            }
            return Vec3{ pitch, std::atan2(back.x, back.z), std::atan2(right.y, up.y) } * Rad2Deg;
        }

        /**
         * @brief Creates a rotation around an axis.
         *
         * @param degrees Angle in degrees.
         * @param axis Axis; any length. A zero axis gives no rotation.
         * @return Unit quaternion.
         */
        static Quaternion AngleAxis(float degrees, const Vec3& axis)
        {
            const float length = axis.length();
            return length > 0.0f ? QuaternionFromAxisAngle(axis * (1.0f / length), degrees * Deg2Rad)
                                 : Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f };
        }

        /**
         * @brief Creates a rotation whose forward axis (-Z) points along a direction.
         *
         * @param forward Direction to look along; any length. A zero direction gives no rotation.
         * @param up Direction the up axis leans to.
         * @return Unit quaternion.
         */
        static Quaternion LookRotation(const Vec3& forward, const Vec3& up = { 0.0f, 1.0f, 0.0f })
        {
            const float length = forward.length();
            if (length <= 0.0f)
            {
                return Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f };
            }
            const Vec3 direction = forward * (1.0f / length);
            const float pitch = std::asin(Clamp(direction.y, -1.0f, 1.0f)) * Rad2Deg;
            const float yaw = std::atan2(-direction.x, -direction.z) * Rad2Deg;
            const Quaternion level = Euler({ pitch, yaw, 0.0f });
            const Vec3 localUp = Rotate(Inverse(level), up);
            const float roll = std::atan2(-localUp.x, localUp.y) * Rad2Deg;
            return QuaternionMultiply(level, AngleAxis(roll, { 0.0f, 0.0f, 1.0f }));
        }

        /**
         * @brief Rotates a vector.
         *
         * @param rotation Unit quaternion.
         * @param v Vector to rotate.
         * @return Rotated vector.
         */
        static Vec3 Rotate(const Quaternion& rotation, const Vec3& v)
        {
            return v.rotatedByQuaternion(rotation);
        }

        /**
         * @brief Returns the opposite rotation.
         *
         * @param rotation Unit quaternion.
         * @return Rotation that undoes the given one.
         */
        static Quaternion Inverse(const Quaternion& rotation)
        {
            return QuaternionInvert(rotation);
        }

        /**
         * @brief Interpolates between two rotations with constant speed along the shortest arc.
         *
         * @param a Rotation at t = 0.
         * @param b Rotation at t = 1.
         * @param t Interpolation factor; clamped to [0, 1].
         * @return Unit quaternion.
         */
        static Quaternion Slerp(const Quaternion& a, const Quaternion& b, float t)
        {
            return QuaternionNormalize(QuaternionSlerp(a, b, Clamp01(t)));
        }

        /**
         * @brief Returns the angle between two rotations.
         *
         * @param a First rotation.
         * @param b Second rotation.
         * @return Angle in [0, 180] degrees.
         */
        static float Angle(const Quaternion& a, const Quaternion& b)
        {
            const float dot = std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
            return dot > 0.999999f ? 0.0f : std::acos(std::min(dot, 1.0f)) * 2.0f * Rad2Deg;
        }

        /**
         * @brief Turns a rotation towards another one without passing it.
         *
         * @param current Current rotation.
         * @param target Target rotation.
         * @param maxDegrees Largest turn in degrees, usually speed * deltaTime.
         * @return New rotation.
         */
        static Quaternion RotateTowards(const Quaternion& current, const Quaternion& target, float maxDegrees)
        {
            const float angle = Angle(current, target);
            return angle <= maxDegrees || angle == 0.0f ? target : Slerp(current, target, maxDegrees / angle);
        }

        /**
         * @brief Returns smooth noise along a line.
         *
         * The same input always gives the same value. Whole numbers give 0.5; sample with a
         * step below 1, such as time * 0.5f.
         *
         * @param x Coordinate.
         * @return Value in [0, 1].
         */
        static float PerlinNoise(float x)
        {
            return PerlinNoise(x, 0.0f, 0.0f);
        }

        /**
         * @brief Returns smooth noise on a plane, such as a terrain height.
         *
         * @param x First coordinate.
         * @param y Second coordinate.
         * @return Value in [0, 1].
         */
        static float PerlinNoise(float x, float y)
        {
            return PerlinNoise(x, y, 0.0f);
        }

        /**
         * @brief Returns smooth noise in space.
         *
         * @param x First coordinate.
         * @param y Second coordinate.
         * @param z Third coordinate; use time to animate 2D noise.
         * @return Value in [0, 1].
         */
        static float PerlinNoise(float x, float y, float z)
        {
            const float floorX = std::floor(x);
            const float floorY = std::floor(y);
            const float floorZ = std::floor(z);
            const float localX = x - floorX;
            const float localY = y - floorY;
            const float localZ = z - floorZ;
            float result = 0.0f;
            for (int corner = 0; corner < 8; ++corner)
            {
                const int stepX = corner & 1;
                const int stepY = (corner >> 1) & 1;
                const int stepZ = (corner >> 2) & 1;
                const std::uint32_t hash =
                    HashCell(static_cast<std::int64_t>(floorX) + stepX, static_cast<std::int64_t>(floorY) + stepY,
                             static_cast<std::int64_t>(floorZ) + stepZ);
                const float weightX = stepX != 0 ? NoiseFade(localX) : 1.0f - NoiseFade(localX);
                const float weightY = stepY != 0 ? NoiseFade(localY) : 1.0f - NoiseFade(localY);
                const float weightZ = stepZ != 0 ? NoiseFade(localZ) : 1.0f - NoiseFade(localZ);
                result += weightX * weightY * weightZ *
                    NoiseGradient(hash, localX - static_cast<float>(stepX), localY - static_cast<float>(stepY),
                                  localZ - static_cast<float>(stepZ));
            }
            return Clamp01(result * 0.5f + 0.5f);
        }

    private:
        static std::uint8_t LerpChannel(std::uint8_t a, std::uint8_t b, float t)
        {
            return static_cast<std::uint8_t>(std::lround(Lerp(static_cast<float>(a), static_cast<float>(b), t)));
        }

        static float BounceOut(float x)
        {
            constexpr float SCALE = 7.5625f;
            constexpr float DIVISOR = 2.75f;
            if (x < 1.0f / DIVISOR)
            {
                return SCALE * x * x;
            }
            if (x < 2.0f / DIVISOR)
            {
                const float shifted = x - 1.5f / DIVISOR;
                return SCALE * shifted * shifted + 0.75f;
            }
            if (x < 2.5f / DIVISOR)
            {
                const float shifted = x - 2.25f / DIVISOR;
                return SCALE * shifted * shifted + 0.9375f;
            }
            const float shifted = x - 2.625f / DIVISOR;
            return SCALE * shifted * shifted + 0.984375f;
        }

        static float EaseIn(int family, float x)
        {
            constexpr float BACK_OVERSHOOT = 1.70158f;
            switch (family)
            {
                case 0:
                    return 1.0f - std::cos(x * Pi * 0.5f);
                case 1:
                    return x * x;
                case 2:
                    return x * x * x;
                case 3:
                    return x * x * x * x;
                case 4:
                    return x * x * x * x * x;
                case 5:
                    return x <= 0.0f ? 0.0f : std::pow(2.0f, 10.0f * x - 10.0f);
                case 6:
                    return 1.0f - std::sqrt(std::max(0.0f, 1.0f - x * x));
                case 7:
                    return (BACK_OVERSHOOT + 1.0f) * x * x * x - BACK_OVERSHOOT * x * x;
                case 8:
                    if (x <= 0.0f || x >= 1.0f)
                    {
                        return x;
                    }
                    return -std::pow(2.0f, 10.0f * x - 10.0f) * std::sin((x * 10.0f - 10.75f) * (2.0f * Pi / 3.0f));
                default:
                    return 1.0f - BounceOut(1.0f - x);
            }
        }

        static float NoiseFade(float t)
        {
            return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
        }

        static std::uint32_t HashCell(std::int64_t x, std::int64_t y, std::int64_t z)
        {
            std::uint64_t hash = static_cast<std::uint64_t>(x) * 0x9e3779b97f4a7c15ull;
            hash ^= static_cast<std::uint64_t>(y) * 0xc2b2ae3d27d4eb4full;
            hash ^= static_cast<std::uint64_t>(z) * 0x165667b19e3779f9ull;
            hash ^= hash >> 29;
            hash *= 0xbf58476d1ce4e5b9ull;
            hash ^= hash >> 32;
            return static_cast<std::uint32_t>(hash);
        }

        static float NoiseGradient(std::uint32_t hash, float x, float y, float z)
        {
            const std::uint32_t side = hash & 15u;
            const float first = side < 8u ? x : y;
            const float second = side < 4u ? y : (side == 12u || side == 14u ? x : z);
            return ((side & 1u) == 0u ? first : -first) + ((side & 2u) == 0u ? second : -second);
        }
    };
} // quark::script

#endif // __QUARKENGINE_SCRIPT_MATH_H__
