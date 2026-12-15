#include "camera.h"
#include <algorithm>
#include <cmath>
#include "imgui.h"
#include "ImGuizmo.h"
#include "editor/editor_gizmo.h"
#include "editor/editor_preferences.h"
#include "SDL3/SDL_mouse.h"
#include "SDL3/SDL_surface.h"

namespace
{
    constexpr int CAMERA_CURSOR_SIZE = 32;
    constexpr float MIN_FLY_SPEED = 0.1f;
    constexpr float MAX_FLY_SPEED = 20.0f;
    constexpr float FLY_SPEED_WHEEL_STEP = 1.2f;
    constexpr float FAST_FLY_MULTIPLIER = 2.0f;
    constexpr float CURSOR_WRAP_MARGIN = 2.0f;

    bool WrapCursor(float& mouseX, float& mouseY, Vec2 boundsMin, Vec2 boundsMax)
    {
        SDL_Window* pWindow = GetNativeWindow();
        if (!pWindow)
        {
            return false;
        }
        if (boundsMax.x - boundsMin.x <= 16.0f || boundsMax.y - boundsMin.y <= 16.0f)
        {
            int width = 0;
            int height = 0;
            if (!SDL_GetWindowSize(pWindow, &width, &height) || width <= 16 || height <= 16)
            {
                return false;
            }
            boundsMin = { 0.0f, 0.0f };
            boundsMax = { static_cast<float>(width), static_cast<float>(height) };
        }
        const float minX = boundsMin.x + CURSOR_WRAP_MARGIN;
        const float minY = boundsMin.y + CURSOR_WRAP_MARGIN;
        const float maxX = boundsMax.x - CURSOR_WRAP_MARGIN - 1.0f;
        const float maxY = boundsMax.y - CURSOR_WRAP_MARGIN - 1.0f;
        float wrappedX = mouseX;
        float wrappedY = mouseY;
        if (mouseX <= minX)
        {
            wrappedX = maxX - 1.0f;
        }
        else if (mouseX >= maxX)
        {
            wrappedX = minX + 1.0f;
        }
        if (mouseY <= minY)
        {
            wrappedY = maxY - 1.0f;
        }
        else if (mouseY >= maxY)
        {
            wrappedY = minY + 1.0f;
        }
        if (wrappedX == mouseX && wrappedY == mouseY)
        {
            return false;
        }
        SDL_WarpMouseInWindow(pWindow, wrappedX, wrappedY);
        mouseX = wrappedX;
        mouseY = wrappedY;
        return true;
    }

    void SetCameraCapture(bool enabled)
    {
        if (SDL_Window* pWindow = GetNativeWindow())
        {
            SDL_SetWindowRelativeMouseMode(pWindow, enabled);
        }

        if (enabled)
        {
            DisableCursor();
        }
        else
        {
            EnableCursor();
        }
    }

    void SetOrbitCursor(SDL_Cursor* pCursor)
    {
        if (SDL_Window* pWindow = GetNativeWindow())
        {
            if (!SDL_SetWindowRelativeMouseMode(pWindow, false))
            {
                TraceLog(LogLevel::Error, "CAMERA",
                         TextFormat("Failed to disable relative mouse mode: %s", SDL_GetError()));
            }
        }

        EnableCursor();
        if (pCursor != nullptr && !SDL_SetCursor(pCursor))
        {
            TraceLog(LogLevel::Error, "CAMERA", TextFormat("Failed to set camera cursor: %s", SDL_GetError()));
        }
    }
} // anonymous

CFlyCamera::CFlyCamera()
{
    m_Cam.position = { 5.0f, 5.0f, 5.0f };
    m_Cam.target = { 0.0f, 0.0f, 0.0f };
    m_Cam.up = { 0.0f, 1.0f, 0.0f };
    m_Cam.fovy = 45.0f;
    m_Cam.projection = CAMERA_PERSPECTIVE;

    Vec3 direction = m_Cam.target - m_Cam.position;
    m_Yaw = atan2f(direction.x, direction.z);
    m_Pitch =
        asinf(direction.y / sqrtf(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z));
}

void CFlyCamera::InitializeCursors()
{
    if (m_pOrbitCursor != nullptr || m_pPanCursor != nullptr)
    {
        return;
    }

    Image eyeImage = LoadImage("assets/img/eye_icon.png");
    if (eyeImage.data != nullptr)
    {
        ImageFormat(&eyeImage, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        ImageResize(&eyeImage, CAMERA_CURSOR_SIZE, CAMERA_CURSOR_SIZE);
        SDL_Surface* pSurface = SDL_CreateSurfaceFrom(eyeImage.width, eyeImage.height, SDL_PIXELFORMAT_RGBA32,
                                                      eyeImage.data, eyeImage.width * 4);
        if (pSurface != nullptr)
        {
            m_pOrbitCursor = SDL_CreateColorCursor(pSurface, CAMERA_CURSOR_SIZE / 2, CAMERA_CURSOR_SIZE / 2);
            SDL_DestroySurface(pSurface);
        }
        UnloadImage(eyeImage);
    }

    if (m_pOrbitCursor == nullptr)
    {
        TraceLog(LogLevel::Error, "CAMERA",
                 TextFormat("Failed to create orbit cursor from assets/img/eye_icon.png: %s", SDL_GetError()));
    }

    m_pPanCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
    if (m_pPanCursor == nullptr)
    {
        TraceLog(LogLevel::Warn, "CAMERA",
                 TextFormat("System pan cursor is unavailable; using the default cursor: %s", SDL_GetError()));
        m_pPanCursor = SDL_GetDefaultCursor();
    }
}

CFlyCamera::~CFlyCamera()
{
    if (m_ImGuiCursorOverride && ImGui::GetCurrentContext() != nullptr)
    {
        SetImGuiCursorOverride(false);
    }

    const SDL_Cursor* pCurrentCursor = SDL_GetCursor();
    if ((m_pOrbitCursor != nullptr && pCurrentCursor == m_pOrbitCursor) ||
        (m_pPanCursor != nullptr && pCurrentCursor == m_pPanCursor))
    {
        SDL_SetCursor(SDL_GetDefaultCursor());
    }

    if (m_pOrbitCursor != nullptr)
    {
        SDL_DestroyCursor(m_pOrbitCursor);
    }
    if (m_pPanCursor != nullptr && m_pPanCursor != SDL_GetDefaultCursor())
    {
        SDL_DestroyCursor(m_pPanCursor);
    }
}

void CFlyCamera::Update(CScene& scene, CPreferences& preferences)
{
    if (!m_Active && (ImGuizmo::IsUsing() || CGizmoController::IsCustomGizmoUsing()))
    {
        return;
    }

    CEntity* pSelected = scene.GetSelected();
    CMeshComponent* pSelectedMesh = pSelected ? pSelected->GetMeshComponent() : nullptr;
    if (pSelectedMesh && pSelectedMesh->m_VertexGizmo)
    {
        return;
    }

    const bool imguiBlockingCamera = ImGui::IsAnyItemHovered() ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

    const bool orbitCamera = preferences.m_OrbitCamera;
    const float wheel = imguiBlockingCamera ? 0.0f : GetMouseWheelMove();
    if (fabsf(wheel) > 0.001f)
    {
        m_FocusAnimating = false;
    }
    if (orbitCamera)
    {
        UpdateOrbitCamera(wheel);
    }
    else if (fabsf(wheel) > 0.001f && m_Active)
    {
        m_Speed = std::clamp(m_Speed * powf(FLY_SPEED_WHEEL_STEP, wheel), MIN_FLY_SPEED, MAX_FLY_SPEED);
        preferences.m_CameraSpeed = m_Speed;
    }
    else if (fabsf(wheel) > 0.001f)
    {
        m_Cam.fovy -= wheel * m_ZoomSensitivity;
        m_Cam.fovy = std::clamp(m_Cam.fovy, 20.0f, 120.0f);
        preferences.m_CameraFov = m_Cam.fovy;
    }

    if (orbitCamera)
    {
        if (!m_Active && !ImGuizmo::IsOver() && !CGizmoController::IsCustomGizmoOver() && !imguiBlockingCamera)
        {
            if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
            {
                m_Active = true;
                m_ActiveMouseControl = EMouseControl::ORBIT;
                SetImGuiCursorOverride(true);
                SetOrbitCursor(m_pOrbitCursor);
            }
            else if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            {
                m_Active = true;
                m_ActiveMouseControl = EMouseControl::PAN;
                SetImGuiCursorOverride(true);
                SetOrbitCursor(m_pPanCursor);
            }

            if (m_Active)
            {
                SDL_GetMouseState(&m_LastMouseX, &m_LastMouseY);
            }
        }

        const bool activeButtonDown =
            (m_ActiveMouseControl == EMouseControl::ORBIT && IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) ||
            (m_ActiveMouseControl == EMouseControl::PAN && IsMouseButtonDown(MOUSE_BUTTON_LEFT));
        if (IsKeyPressed(KEY_ESCAPE) || !IsWindowFocused() || (m_Active && !activeButtonDown))
        {
            SetImGuiCursorOverride(false);
            SetCameraCapture(false);
            if (!SDL_SetCursor(SDL_GetDefaultCursor()))
            {
                TraceLog(LogLevel::Error, "CAMERA", TextFormat("Failed to restore default cursor: %s", SDL_GetError()));
            }
            m_Active = false;
            m_ActiveMouseControl = EMouseControl::NONE;
        }
    }
    else
    {
        const MouseButton cameraButton = MOUSE_BUTTON_LEFT;
        if (!m_Active && IsMouseButtonPressed(cameraButton) && !ImGuizmo::IsOver() &&
            !CGizmoController::IsCustomGizmoOver() && !imguiBlockingCamera)
        {
            SetImGuiCursorOverride(true);
            SetCameraCapture(true);
            float flushX = 0.0f;
            float flushY = 0.0f;
            SDL_GetRelativeMouseState(&flushX, &flushY);
            m_Active = true;
            return;
        }

        if (IsKeyPressed(KEY_ESCAPE) || !IsWindowFocused())
        {
            SetImGuiCursorOverride(false);
            SetCameraCapture(false);
            m_Active = false;
            m_ActiveMouseControl = EMouseControl::NONE;
        }
    }

    if (m_Active)
    {
        m_FocusAnimating = false;
    }

    float relativeX = 0.0f;
    float relativeY = 0.0f;
    if (orbitCamera && m_Active)
    {
        SDL_GetMouseState(&relativeX, &relativeY);
        const float mouseX = relativeX;
        const float mouseY = relativeY;
        relativeX = mouseX - m_LastMouseX;
        relativeY = mouseY - m_LastMouseY;
        float nextX = mouseX;
        float nextY = mouseY;
        WrapCursor(nextX, nextY, m_CursorWrapMin, m_CursorWrapMax);
        m_LastMouseX = nextX;
        m_LastMouseY = nextY;
    }
    else if (m_Active)
    {
        SDL_GetRelativeMouseState(&relativeX, &relativeY);
    }
    else
    {
        return;
    }

    Vec2 mouseDelta = { relativeX, relativeY };
    if (fabs(mouseDelta.x) > 100 || fabs(mouseDelta.y) > 100)
    {
        mouseDelta = { 0, 0 };
    }

    const float deltaTime = GetDeltaTime();
    Vec3 forward = {
        cosf(m_Pitch) * sinf(m_Yaw),
        sinf(m_Pitch),
        cosf(m_Pitch) * cosf(m_Yaw),
    };

    forward.normalized();
    if (orbitCamera)
    {
        if (m_ActiveMouseControl == EMouseControl::ORBIT)
        {
            m_Yaw -= mouseDelta.x * m_Sensitivity;
            m_Pitch = std::clamp(m_Pitch - mouseDelta.y * m_Sensitivity, -1.5f, 1.5f);

            forward = {
                cosf(m_Pitch) * sinf(m_Yaw),
                sinf(m_Pitch),
                cosf(m_Pitch) * cosf(m_Yaw),
            };
            forward.normalized();

            const float distance = (m_Cam.target - m_Cam.position).length();
            m_Cam.position = m_Cam.target - (forward * distance);
        }
        else if (m_ActiveMouseControl == EMouseControl::PAN)
        {
            Vec3 right = forward.cross(m_Cam.up).normalized();
            Vec3 cameraUp = right.cross(forward).normalized();
            const float panScale = (m_Cam.target - m_Cam.position).length() * m_Sensitivity;
            const Vec3 panOffset = (right * (-mouseDelta.x * panScale)) + (cameraUp * (mouseDelta.y * panScale));
            m_Cam.position = m_Cam.position + panOffset;
            m_Cam.target = m_Cam.target + panOffset;
        }
    }
    else
    {
        m_Yaw -= mouseDelta.x * m_Sensitivity;
        m_Pitch = std::clamp(m_Pitch - mouseDelta.y * m_Sensitivity, -1.5f, 1.5f);

        forward = {
            cosf(m_Pitch) * sinf(m_Yaw),
            sinf(m_Pitch),
            cosf(m_Pitch) * cosf(m_Yaw),
        };
        forward.normalized();

        const Vec3 right = { sinf(m_Yaw - PI / 2), 0, cosf(m_Yaw - PI / 2) };
        const Vec3 worldUp = { 0.0f, 1.0f, 0.0f };
        const bool fast = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        const float step = m_Speed * (fast ? FAST_FLY_MULTIPLIER : 1.0f) * deltaTime;
        if (IsKeyDown(KEY_W))
        {
            m_Cam.position = m_Cam.position + (forward * step);
        }
        if (IsKeyDown(KEY_S))
        {
            m_Cam.position = m_Cam.position - (forward * step);
        }
        if (IsKeyDown(KEY_A))
        {
            m_Cam.position = m_Cam.position - (right * step);
        }
        if (IsKeyDown(KEY_D))
        {
            m_Cam.position = m_Cam.position + (right * step);
        }
        if (IsKeyDown(KEY_E))
        {
            m_Cam.position = m_Cam.position + (worldUp * step);
        }
        if (IsKeyDown(KEY_Q))
        {
            m_Cam.position = m_Cam.position - (worldUp * step);
        }

        m_Cam.target = m_Cam.position + forward;
    }
}

void CFlyCamera::ApplyActiveCursor()
{
    if (!m_Active || m_ActiveMouseControl == EMouseControl::NONE)
    {
        return;
    }

    SDL_Cursor* pCursor = m_ActiveMouseControl == EMouseControl::ORBIT ? m_pOrbitCursor : m_pPanCursor;
    if (pCursor == nullptr)
    {
        return;
    }

    EnableCursor();
    if (!SDL_SetCursor(pCursor))
    {
        TraceLog(LogLevel::Error, "CAMERA", TextFormat("Failed to reapply camera cursor: %s", SDL_GetError()));
    }
}

void CFlyCamera::ReleaseCapture()
{
    SetImGuiCursorOverride(false);
    SetCameraCapture(false);
    if (SDL_Window* pWindow = GetNativeWindow())
    {
        SDL_SetWindowMouseRect(pWindow, nullptr);
    }
    if (!SDL_SetCursor(SDL_GetDefaultCursor()))
    {
        TraceLog(LogLevel::Error, "CAMERA", TextFormat("Failed to restore default cursor: %s", SDL_GetError()));
    }
    m_Active = false;
    m_ActiveMouseControl = EMouseControl::NONE;
}

void CFlyCamera::UpdateOrbitCamera(float wheel)
{
    if (fabsf(wheel) <= 0.001f)
    {
        return;
    }

    Vec3 offset = m_Cam.position - m_Cam.target;
    const float distance = offset.length();
    if (distance <= 0.001f)
    {
        return;
    }

    const float zoomFactor = expf(-wheel * m_ZoomSensitivity * 0.1f);
    const float newDistance = std::clamp(distance * zoomFactor, 0.1f, 10000.0f);
    m_Cam.position = m_Cam.target + (offset * (newDistance / distance));
}

void CFlyCamera::SetImGuiCursorOverride(bool enabled)
{
    if (enabled == m_ImGuiCursorOverride)
    {
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    if (enabled)
    {
        m_PreviousImGuiCursorChangeDisabled = (io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange) != 0;
        m_PreviousImGuiMouseDisabled = (io.ConfigFlags & ImGuiConfigFlags_NoMouse) != 0;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
    }
    else
    {
        if (m_PreviousImGuiCursorChangeDisabled)
        {
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        }
        else
        {
            io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        }

        if (m_PreviousImGuiMouseDisabled)
        {
            io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
        }
        else
        {
            io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        }
    }

    m_ImGuiCursorOverride = enabled;
}

void CFlyCamera::FocusOn(const Vec3& point)
{
    Vec3 offset = m_Cam.position - m_Cam.target;
    const float currentDistance = offset.length();
    if (currentDistance > 0.05f)
    {
        const float targetDistance = std::clamp(currentDistance, 4.0f, 12.0f);
        offset = offset.normalized() * targetDistance;
    }
    else
    {
        offset = Vec3{ 5.0f, 5.0f, 5.0f };
    }

    m_FocusTargetLook = point;
    m_FocusTargetPosition = point + offset;
    m_FocusAnimating = true;
}

bool CFlyCamera::UpdateFocusTransition(float deltaTime)
{
    if (!m_FocusAnimating)
    {
        return false;
    }

    const float clampedDt = std::clamp(deltaTime, 0.0001f, 0.1f);
    const float alpha = 1.0f - expf(-10.0f * clampedDt);

    m_Cam.position = m_Cam.position + (m_FocusTargetPosition - m_Cam.position) * alpha;
    m_Cam.target = m_Cam.target + (m_FocusTargetLook - m_Cam.target) * alpha;

    const float posDist = (m_FocusTargetPosition - m_Cam.position).length();
    const float lookDist = (m_FocusTargetLook - m_Cam.target).length();
    if (posDist < 0.01f && lookDist < 0.01f)
    {
        m_Cam.position = m_FocusTargetPosition;
        m_Cam.target = m_FocusTargetLook;
        m_FocusAnimating = false;
    }

    const Vec3 direction = m_Cam.target - m_Cam.position;
    const float dirLen = direction.length();
    if (dirLen > 0.0001f)
    {
        m_Yaw = atan2f(direction.x, direction.z);
        m_Pitch = asinf(std::clamp(direction.y / dirLen, -0.999f, 0.999f));
    }

    return true;
}

Camera3D& CFlyCamera::GetCamera()
{
    return m_Cam;
}
