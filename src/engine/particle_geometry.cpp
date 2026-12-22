#include "engine/particle_geometry.h"

#include "engine/transform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace quark::particles
{
    namespace
    {
        constexpr float MIN_LENGTH = 0.00001f;
        constexpr int CIRCLE_SEGMENTS = 32;

        struct SCameraAxes
        {
            Vec3 m_Position;
            Vec3 m_Forward;
            Vec3 m_Right;
            Vec3 m_Up;
        };

        struct SQuad
        {
            Vec3 m_Center;
            Vec3 m_Right;
            Vec3 m_Up;
        };

        struct SDrawEntry
        {
            size_t m_Index = 0;
            float m_Key = 0.0f;
        };

        Vec3 NormalizedOr(const Vec3& vector, const Vec3& fallback)
        {
            return vector.length() > MIN_LENGTH ? vector.normalized() : fallback;
        }

        SCameraAxes MakeCameraAxes(const Camera3D& camera)
        {
            SCameraAxes axes;
            axes.m_Position = camera.position;
            axes.m_Forward = NormalizedOr(camera.target - camera.position, { 0.0f, 0.0f, -1.0f });
            axes.m_Right = NormalizedOr(axes.m_Forward.cross(camera.up), { 1.0f, 0.0f, 0.0f });
            axes.m_Up = axes.m_Right.cross(axes.m_Forward);
            return axes;
        }

        SQuad MakeRotatedQuad(const Vec3& center, const Vec3& right, const Vec3& up, float size, float degrees)
        {
            const float cosine = std::cos(degrees * DEG2RAD) * size * 0.5f;
            const float sine = std::sin(degrees * DEG2RAD) * size * 0.5f;
            return { center, right * cosine - up * sine, right * sine + up * cosine };
        }

        SQuad MakeQuad(const SParticleRendererModule& renderer, const SCameraAxes& axes, const Vec3& center,
                       const Vec3& velocity, float size, float degrees)
        {
            switch (renderer.m_RenderMode)
            {
                case EParticleRenderMode::STRETCHED_BILLBOARD:
                {
                    const float speed = velocity.length();
                    const Vec3 toCamera = axes.m_Position - center;
                    const Vec3 side = velocity.cross(toCamera);
                    if (speed <= MIN_LENGTH || side.length() <= MIN_LENGTH)
                    {
                        break;
                    }
                    const Vec3 direction = velocity * (1.0f / speed);
                    const float length = size * renderer.m_LengthScale + speed * renderer.m_SpeedScale;
                    return { center - direction * (std::max(0.0f, length - size) * 0.5f),
                             side.normalized() * (size * 0.5f), direction * (length * 0.5f) };
                }
                case EParticleRenderMode::HORIZONTAL_BILLBOARD:
                    return MakeRotatedQuad(center, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, size, degrees);
                case EParticleRenderMode::VERTICAL_BILLBOARD:
                {
                    const Vec3 worldUp = { 0.0f, 1.0f, 0.0f };
                    const Vec3 right = NormalizedOr(axes.m_Forward.cross(worldUp), axes.m_Right);
                    return MakeRotatedQuad(center, right, worldUp, size, degrees);
                }
                case EParticleRenderMode::BILLBOARD:
                    break;
            }
            return MakeRotatedQuad(center, axes.m_Right, axes.m_Up, size, degrees);
        }

        Rectangle SheetRectangle(const SParticleSheetModule& sheet, const SParticle& particle, float lifeFraction)
        {
            if (!sheet.m_Enabled)
            {
                return { 0.0f, 0.0f, 1.0f, 1.0f };
            }
            const int frameCount = sheet.m_TilesX * sheet.m_TilesY;
            const float start =
                sheet.m_RandomStartFrame ? particle.m_StartFrame * static_cast<float>(frameCount) : 0.0f;
            const float frames = std::floor(start) + lifeFraction * sheet.m_Cycles * static_cast<float>(frameCount);
            const int frame = static_cast<int>(std::fmod(frames, static_cast<float>(frameCount)));
            const float width = 1.0f / static_cast<float>(sheet.m_TilesX);
            const float height = 1.0f / static_cast<float>(sheet.m_TilesY);
            return { static_cast<float>(frame % sheet.m_TilesX) * width,
                     static_cast<float>(frame / sheet.m_TilesX) * height, width, height };
        }

        void AppendQuad(const SQuad& quad, const Rectangle& uv, const Color& color,
                        std::vector<ColoredVertex3D>& vOutVertices)
        {
            const ColoredVertex3D topLeft = { quad.m_Center - quad.m_Right + quad.m_Up, { uv.x, uv.y }, color };
            const ColoredVertex3D topRight = { quad.m_Center + quad.m_Right + quad.m_Up,
                                               { uv.x + uv.width, uv.y },
                                               color };
            const ColoredVertex3D bottomRight = { quad.m_Center + quad.m_Right - quad.m_Up,
                                                  { uv.x + uv.width, uv.y + uv.height },
                                                  color };
            const ColoredVertex3D bottomLeft = { quad.m_Center - quad.m_Right - quad.m_Up,
                                                 { uv.x, uv.y + uv.height },
                                                 color };
            vOutVertices.insert(vOutVertices.end(),
                                { topLeft, bottomLeft, bottomRight, topLeft, bottomRight, topRight });
        }

        void AppendSegment(const Mat4& matrix, const Vec3& from, const Vec3& to, std::vector<Vec3>& vOutPoints)
        {
            vOutPoints.push_back(TransformPoint(matrix, from));
            vOutPoints.push_back(TransformPoint(matrix, to));
        }

        void AppendArc(const Mat4& matrix, const Vec3& center, const Vec3& first, const Vec3& second, float degrees,
                       std::vector<Vec3>& vOutPoints)
        {
            const auto pointAt = [&](int segment)
            {
                const float angle =
                    degrees * DEG2RAD * static_cast<float>(segment) / static_cast<float>(CIRCLE_SEGMENTS);
                return center + first * std::cos(angle) + second * std::sin(angle);
            };
            for (int segment = 0; segment < CIRCLE_SEGMENTS; ++segment)
            {
                AppendSegment(matrix, pointAt(segment), pointAt(segment + 1), vOutPoints);
            }
        }

        void AppendCone(const Mat4& matrix, const SParticleShapeModule& shape, std::vector<Vec3>& vOutPoints)
        {
            constexpr float CONE_LENGTH = 5.0f;
            constexpr int SIDE_COUNT = 4;
            const float tilt = std::min(shape.m_Angle, 89.0f) * DEG2RAD;
            const float height = CONE_LENGTH * std::cos(tilt);
            const float topRadius = shape.m_Radius + CONE_LENGTH * std::sin(tilt);
            const Vec3 top = { 0.0f, 0.0f, height };
            AppendArc(matrix, {}, { shape.m_Radius, 0.0f, 0.0f }, { 0.0f, shape.m_Radius, 0.0f }, shape.m_Arc,
                      vOutPoints);
            AppendArc(matrix, top, { topRadius, 0.0f, 0.0f }, { 0.0f, topRadius, 0.0f }, shape.m_Arc, vOutPoints);
            for (int side = 0; side < SIDE_COUNT; ++side)
            {
                const float angle = shape.m_Arc * DEG2RAD * static_cast<float>(side) / static_cast<float>(SIDE_COUNT);
                const Vec3 radial = { std::cos(angle), std::sin(angle), 0.0f };
                AppendSegment(matrix, radial * shape.m_Radius, radial * topRadius + top, vOutPoints);
            }
        }

        void AppendBox(const Mat4& matrix, std::vector<Vec3>& vOutPoints)
        {
            const std::array<Vec2, 4> aCorners = { Vec2{ -0.5f, -0.5f }, Vec2{ 0.5f, -0.5f }, Vec2{ 0.5f, 0.5f },
                                                   Vec2{ -0.5f, 0.5f } };
            for (size_t i = 0; i < aCorners.size(); ++i)
            {
                const Vec2& corner = aCorners[i];
                const Vec2& next = aCorners[(i + 1) % aCorners.size()];
                AppendSegment(matrix, { corner.x, corner.y, -0.5f }, { next.x, next.y, -0.5f }, vOutPoints);
                AppendSegment(matrix, { corner.x, corner.y, 0.5f }, { next.x, next.y, 0.5f }, vOutPoints);
                AppendSegment(matrix, { corner.x, corner.y, -0.5f }, { corner.x, corner.y, 0.5f }, vOutPoints);
            }
        }
    } // anonymous

    Vec3 MatrixOrigin(const Mat4& matrix)
    {
        return { matrix.m[12], matrix.m[13], matrix.m[14] };
    }

    Vec3 TransformPoint(const Mat4& matrix, const Vec3& point)
    {
        return TransformVector(matrix, point) + MatrixOrigin(matrix);
    }

    Vec3 TransformVector(const Mat4& matrix, const Vec3& vector)
    {
        return { matrix.m[0] * vector.x + matrix.m[4] * vector.y + matrix.m[8] * vector.z,
                 matrix.m[1] * vector.x + matrix.m[5] * vector.y + matrix.m[9] * vector.z,
                 matrix.m[2] * vector.x + matrix.m[6] * vector.y + matrix.m[10] * vector.z };
    }

    Vec3 WorldToLocalVector(const Mat4& world, const Vec3& vector)
    {
        Mat4 inverse;
        return TryInvertAffine(world, inverse) ? TransformVector(inverse, vector) : Vec3{ 0.0f, 0.0f, 0.0f };
    }

    float AverageScale(const Mat4& matrix)
    {
        const float scaleX = TransformVector(matrix, { 1.0f, 0.0f, 0.0f }).length();
        const float scaleY = TransformVector(matrix, { 0.0f, 1.0f, 0.0f }).length();
        const float scaleZ = TransformVector(matrix, { 0.0f, 0.0f, 1.0f }).length();
        return (scaleX + scaleY + scaleZ) / 3.0f;
    }

    Mat4 ShapeRotation(const SParticleShapeModule& shape)
    {
        return Mat4::rotationY(shape.m_Rotation.y * DEG2RAD) * Mat4::rotationX(shape.m_Rotation.x * DEG2RAD) *
            Mat4::rotationZ(shape.m_Rotation.z * DEG2RAD);
    }

    Mat4 ShapeMatrix(const SParticleShapeModule& shape)
    {
        return Mat4::translation(shape.m_Position.x, shape.m_Position.y, shape.m_Position.z) * ShapeRotation(shape) *
            Mat4::scale(shape.m_Scale.x, shape.m_Scale.y, shape.m_Scale.z);
    }

    Vec3 ResolveDrift(const SParticleSettings& settings, const Mat4& world)
    {
        const SParticleVelocityModule& velocity = settings.m_Velocity;
        if (!velocity.m_Enabled)
        {
            return { 0.0f, 0.0f, 0.0f };
        }
        if (velocity.m_Space == settings.m_Main.m_SimulationSpace)
        {
            return velocity.m_Linear;
        }
        return velocity.m_Space == EParticleSimulationSpace::LOCAL ? TransformVector(world, velocity.m_Linear)
                                                                   : WorldToLocalVector(world, velocity.m_Linear);
    }

    float ResolveSpeedModifier(const SParticleSettings& settings, float lifeFraction)
    {
        return settings.m_Velocity.m_Enabled ? settings.m_Velocity.m_SpeedModifier.Evaluate(lifeFraction) : 1.0f;
    }

    void BuildQuads(const SParticleSettings& settings, const std::vector<SParticle>& vParticles, const Mat4& world,
                    const Camera3D& camera, std::vector<ColoredVertex3D>& vOutVertices)
    {
        const SCameraAxes axes = MakeCameraAxes(camera);
        const bool localSpace = settings.m_Main.m_SimulationSpace == EParticleSimulationSpace::LOCAL;
        const float scale = localSpace ? AverageScale(world) : 1.0f;
        const Vec3 drift = ResolveDrift(settings, world);
        const float maxSize =
            scale * (settings.m_SizeOverLifetime.m_Enabled ? settings.m_SizeOverLifetime.m_Curve.m_Multiplier : 1.0f);
        const float maxSpeedModifier =
            settings.m_Velocity.m_Enabled ? settings.m_Velocity.m_SpeedModifier.m_Multiplier : 1.0f;
        const EParticleSortMode sortMode = settings.m_Renderer.m_SortMode;

        std::vector<SDrawEntry> vOrder;
        vOrder.reserve(vParticles.size());
        for (size_t i = 0; i < vParticles.size(); ++i)
        {
            const SParticle& particle = vParticles[i];
            const Vec3 position = localSpace ? TransformPoint(world, particle.m_Position) : particle.m_Position;
            const float depth = (position - axes.m_Position).dot(axes.m_Forward);
            const float reach = particle.m_Size * maxSize +
                (settings.m_Renderer.m_RenderMode == EParticleRenderMode::STRETCHED_BILLBOARD
                     ? particle.m_Size * maxSize * settings.m_Renderer.m_LengthScale +
                         (particle.m_Velocity + drift).length() * maxSpeedModifier * scale *
                             settings.m_Renderer.m_SpeedScale
                     : 0.0f);
            if (depth < -reach)
            {
                continue;
            }
            const float key = sortMode == EParticleSortMode::BY_DISTANCE ? -depth
                : sortMode == EParticleSortMode::OLDEST_IN_FRONT         ? particle.m_Age
                : sortMode == EParticleSortMode::YOUNGEST_IN_FRONT       ? -particle.m_Age
                                                                         : 0.0f;
            vOrder.push_back({ i, key });
        }
        if (sortMode != EParticleSortMode::NONE)
        {
            std::stable_sort(vOrder.begin(), vOrder.end(),
                             [](const SDrawEntry& left, const SDrawEntry& right)
                             {
                                 return left.m_Key < right.m_Key;
                             });
        }

        vOutVertices.reserve(vOutVertices.size() + vOrder.size() * 6);
        for (const SDrawEntry& entry : vOrder)
        {
            const SParticle& particle = vParticles[entry.m_Index];
            const float lifeFraction = std::clamp(particle.m_Age / particle.m_Lifetime, 0.0f, 1.0f);
            float size = particle.m_Size * scale;
            if (settings.m_SizeOverLifetime.m_Enabled)
            {
                size *= settings.m_SizeOverLifetime.m_Curve.Evaluate(lifeFraction);
            }
            Color color = particle.m_Color;
            if (settings.m_ColorOverLifetime.m_Enabled)
            {
                color = MultiplyColor(color, EvaluateGradient(settings.m_ColorOverLifetime.m_vKeys, lifeFraction));
            }
            if (size <= 0.0f || color.a == 0)
            {
                continue;
            }
            const Vec3 velocity = (particle.m_Velocity + drift) * ResolveSpeedModifier(settings, lifeFraction);
            const SQuad quad =
                MakeQuad(settings.m_Renderer, axes,
                         localSpace ? TransformPoint(world, particle.m_Position) : particle.m_Position,
                         localSpace ? TransformVector(world, velocity) : velocity, size, particle.m_Rotation);
            AppendQuad(quad, SheetRectangle(settings.m_TextureSheet, particle, lifeFraction), color, vOutVertices);
        }
    }

    void BuildShapeLines(const SParticleShapeModule& shape, const Mat4& world, std::vector<Vec3>& vOutPoints)
    {
        const Mat4 matrix = world * ShapeMatrix(shape);
        const float radius = shape.m_Radius;
        const Vec3 axisX = { radius, 0.0f, 0.0f };
        const Vec3 axisY = { 0.0f, radius, 0.0f };
        const Vec3 axisZ = { 0.0f, 0.0f, radius };
        switch (shape.m_Shape)
        {
            case EParticleShape::SPHERE:
                AppendArc(matrix, {}, axisX, axisY, 360.0f, vOutPoints);
                AppendArc(matrix, {}, axisX, axisZ, 360.0f, vOutPoints);
                AppendArc(matrix, {}, axisY, axisZ, 360.0f, vOutPoints);
                break;
            case EParticleShape::HEMISPHERE:
                AppendArc(matrix, {}, axisX, axisY, 360.0f, vOutPoints);
                AppendArc(matrix, {}, axisX, axisZ, 180.0f, vOutPoints);
                AppendArc(matrix, {}, axisY, axisZ, 180.0f, vOutPoints);
                break;
            case EParticleShape::CONE:
                AppendCone(matrix, shape, vOutPoints);
                break;
            case EParticleShape::BOX:
                AppendBox(matrix, vOutPoints);
                break;
            case EParticleShape::CIRCLE:
                AppendArc(matrix, {}, axisX, axisY, shape.m_Arc, vOutPoints);
                break;
            case EParticleShape::EDGE:
                AppendSegment(matrix, axisX * -1.0f, axisX, vOutPoints);
                break;
        }
    }
} // quark::particles
