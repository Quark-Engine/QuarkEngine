#include "engine/directional_shadow.h"
#include "test_harness.h"

#include <cmath>
#include <vector>

namespace
{
    constexpr int MAP_SIZE = 1024;

    BoundingBox MakeBox(const Vec3& center, float size)
    {
        const Vec3 half = { size * 0.5f, size * 0.5f, size * 0.5f };
        return { center - half, center + half };
    }

    std::vector<BoundingBox> MakeField(int count, float step)
    {
        std::vector<BoundingBox> vBoxes;
        for (int x = -count; x <= count; ++x)
        {
            for (int z = -count; z <= count; ++z)
            {
                vBoxes.push_back(MakeBox({ static_cast<float>(x) * step, 0.5f, static_cast<float>(z) * step }, 1.0f));
            }
        }
        return vBoxes;
    }

    Camera3D MakeViewer(const Vec3& position)
    {
        Camera3D camera = {};
        camera.position = position;
        camera.target = position + Vec3{ 0.0f, -0.3f, -1.0f };
        camera.up = { 0.0f, 1.0f, 0.0f };
        camera.fovy = 60.0f;
        camera.projection = CAMERA_PERSPECTIVE;
        return camera;
    }

    bool Covers(const Camera3D& shadowCamera, const Vec3& point)
    {
        const Vec3 forward = (shadowCamera.target - shadowCamera.position).normalized();
        const Vec3 right = forward.cross(shadowCamera.up).normalized();
        const Vec3 up = right.cross(forward).normalized();
        const Vec3 offset = point - shadowCamera.position;
        const float half = shadowCamera.fovy * 0.5f;
        return std::fabs(offset.dot(right)) <= half && std::fabs(offset.dot(up)) <= half && offset.dot(forward) > 0.1f;
    }
} // anonymous

TEST(DirectionalShadow, CoversWholeSmallScene)
{
    const std::vector<BoundingBox> vCasters = MakeField(3, 3.0f);
    const Camera3D camera = quark::FitDirectionalShadowCamera({ 3.0f, -4.0f, -2.0f }, MakeViewer({ 0.0f, 5.0f, 12.0f }),
                                                              1.6f, vCasters, MAP_SIZE);
    CHECK(camera.projection == CAMERA_ORTHOGRAPHIC);
    CHECK(camera.fovy < 45.0f);
    for (const BoundingBox& bounds : vCasters)
    {
        CHECK(Covers(camera, bounds.min));
        CHECK(Covers(camera, bounds.max));
    }
}

TEST(DirectionalShadow, FollowsViewerInLargeScene)
{
    const std::vector<BoundingBox> vCasters = MakeField(50, 20.0f);
    const Vec3 direction = { 0.4f, -1.0f, 0.2f };
    const Camera3D first =
        quark::FitDirectionalShadowCamera(direction, MakeViewer({ 0.0f, 5.0f, 0.0f }), 1.6f, vCasters, MAP_SIZE);
    const Camera3D second =
        quark::FitDirectionalShadowCamera(direction, MakeViewer({ 600.0f, 5.0f, 0.0f }), 1.6f, vCasters, MAP_SIZE);
    CHECK(Covers(first, { 0.0f, 0.0f, -20.0f }));
    CHECK(Covers(second, { 600.0f, 0.0f, -20.0f }));
    CHECK(!Covers(second, { 0.0f, 0.0f, -20.0f }));
    CHECK_NEAR(first.fovy, second.fovy, 0.001f);
}

TEST(DirectionalShadow, MovesByWholeTexels)
{
    const std::vector<BoundingBox> vCasters = MakeField(50, 20.0f);
    const Vec3 direction = { 0.4f, -1.0f, 0.2f };
    const Camera3D first =
        quark::FitDirectionalShadowCamera(direction, MakeViewer({ 0.0f, 5.0f, 0.0f }), 1.6f, vCasters, MAP_SIZE);
    const Camera3D second =
        quark::FitDirectionalShadowCamera(direction, MakeViewer({ 1.37f, 5.0f, -0.61f }), 1.6f, vCasters, MAP_SIZE);
    const Vec3 forward = direction.normalized();
    const Vec3 right = forward.cross(first.up).normalized();
    const float texels = (second.position - first.position).dot(right) / (first.fovy / static_cast<float>(MAP_SIZE));
    CHECK(std::fabs(texels) > 1.0f);
    CHECK_NEAR(texels, std::round(texels), 0.02f);
}

TEST(DirectionalShadow, IncludesCastersOutsideTheView)
{
    std::vector<BoundingBox> vCasters = MakeField(2, 3.0f);
    vCasters.push_back(MakeBox({ 0.0f, 120.0f, 0.0f }, 2.0f));
    const Camera3D camera = quark::FitDirectionalShadowCamera({ 0.0f, -1.0f, 0.0f }, MakeViewer({ 0.0f, 5.0f, 12.0f }),
                                                              1.6f, vCasters, MAP_SIZE);
    CHECK(camera.position.y > 121.0f);
    CHECK(Covers(camera, { 0.0f, 120.0f, 0.0f }));
    CHECK(Covers(camera, { 0.0f, 0.0f, 0.0f }));
}

TEST(DirectionalShadow, IgnoresGroundButKeepsRoof)
{
    const BoundingBox ground = { { -50.0f, -0.2f, -50.0f }, { 50.0f, 0.0f, 50.0f } };
    const BoundingBox roof = { { -10.0f, 4.0f, -10.0f }, { 10.0f, 4.2f, 10.0f } };
    const std::vector<BoundingBox> vCasters =
        quark::SelectShadowCasters({ ground, roof, MakeBox({ 0.0f, 0.5f, 0.0f }, 1.0f) });
    CHECK(vCasters.size() == 2);
    CHECK_NEAR(vCasters[0].min.y, 4.0f, 0.001f);
}

TEST(DirectionalShadow, HandlesEmptySceneAndZeroDirection)
{
    const Camera3D camera =
        quark::FitDirectionalShadowCamera({ 0.0f, 0.0f, 0.0f }, MakeViewer({ 0.0f, 0.0f, 0.0f }), 0.0f, {}, 0);
    CHECK(std::isfinite(camera.fovy) && camera.fovy > 0.0f);
    CHECK((camera.target - camera.position).length() > 0.5f);
}
