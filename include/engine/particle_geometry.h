#ifndef __ENGINE_PARTICLE_GEOMETRY_H__
#define __ENGINE_PARTICLE_GEOMETRY_H__

#include "QuarkCore/QuarkCore.hpp"
#include "particle_emitter.h"
#include "particle_settings.h"

#include <vector>

namespace quark::particles
{
    Vec3 MatrixOrigin(const Mat4& matrix);
    Vec3 TransformPoint(const Mat4& matrix, const Vec3& point);
    Vec3 TransformVector(const Mat4& matrix, const Vec3& vector);
    Vec3 WorldToLocalVector(const Mat4& world, const Vec3& vector);
    float AverageScale(const Mat4& matrix);

    Mat4 ShapeRotation(const SParticleShapeModule& shape);
    Mat4 ShapeMatrix(const SParticleShapeModule& shape);
    Vec3 ResolveDrift(const SParticleSettings& settings, const Mat4& world);
    float ResolveSpeedModifier(const SParticleSettings& settings, float lifeFraction);

    void BuildQuads(const SParticleSettings& settings, const std::vector<SParticle>& vParticles, const Mat4& world,
                    const Camera3D& camera, std::vector<ColoredVertex3D>& vOutVertices);
    void BuildShapeLines(const SParticleShapeModule& shape, const Mat4& world, std::vector<Vec3>& vOutPoints);
} // quark::particles

#endif // __ENGINE_PARTICLE_GEOMETRY_H__
