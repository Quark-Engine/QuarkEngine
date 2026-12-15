#ifndef __CAMERA_H__
#define __CAMERA_H__

#include "QuarkCore/QuarkCore.hpp"
#include "editor/editor_preferences.h"
#include "scene.h"

struct SDL_Cursor;

class CFlyCamera
{
public:
    Camera3D m_Cam;
    float m_Pitch = 0.0f;
    float m_Yaw = 0.0f;
    float m_Speed = 2;
    float m_Sensitivity = 0.003f;
    float m_ZoomSensitivity = 1.0f;
    bool m_Active = false;

    CFlyCamera();
    ~CFlyCamera();
    void InitializeCursors();
    void Update(CScene& scene, CPreferences& preferences);
    void ApplyActiveCursor();
    void ReleaseCapture();
    void FocusOn(const Vec3& point);
    bool UpdateFocusTransition(float deltaTime);
    bool IsFocusAnimating() const
    {
        return m_FocusAnimating;
    }
    Camera3D& GetCamera();
    void SetCursorWrapBounds(const Vec2& boundsMin, const Vec2& boundsMax)
    {
        m_CursorWrapMin = boundsMin;
        m_CursorWrapMax = boundsMax;
    }

private:
    enum class EMouseControl
    {
        NONE,
        ORBIT,
        PAN,
    };

    void UpdateOrbitCamera(float wheel);
    void SetImGuiCursorOverride(bool enabled);

    EMouseControl m_ActiveMouseControl = EMouseControl::NONE;
    float m_LastMouseX = 0.0f;
    float m_LastMouseY = 0.0f;
    Vec2 m_CursorWrapMin = { 0.0f, 0.0f };
    Vec2 m_CursorWrapMax = { 0.0f, 0.0f };
    bool m_ImGuiCursorOverride = false;
    bool m_PreviousImGuiCursorChangeDisabled = false;
    bool m_PreviousImGuiMouseDisabled = false;
    SDL_Cursor* m_pOrbitCursor = nullptr;
    SDL_Cursor* m_pPanCursor = nullptr;
    bool m_FocusAnimating = false;
    Vec3 m_FocusTargetPosition = { 0.0f, 0.0f, 0.0f };
    Vec3 m_FocusTargetLook = { 0.0f, 0.0f, 0.0f };
};

#endif // __CAMERA_H__
