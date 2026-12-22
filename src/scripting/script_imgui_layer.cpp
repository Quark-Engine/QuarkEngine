#include "scripting/script_imgui_layer.h"

#include "dynamic_library.h"

#include "imgui.h"

#include <algorithm>
#include <cstring>
#include <iterator>

namespace quark::script
{
    namespace
    {
        struct SKeyMapping
        {
            int m_QuarkKey = 0;
            ImGuiKey m_ImGuiKey = ImGuiKey_None;
        };

        constexpr int MAX_CLIP_VERTICES = 8;

        constexpr SKeyMapping NAMED_KEYS[] = {
            { KEY_TAB, ImGuiKey_Tab },
            { KEY_LEFT, ImGuiKey_LeftArrow },
            { KEY_RIGHT, ImGuiKey_RightArrow },
            { KEY_UP, ImGuiKey_UpArrow },
            { KEY_DOWN, ImGuiKey_DownArrow },
            { KEY_PAGE_UP, ImGuiKey_PageUp },
            { KEY_PAGE_DOWN, ImGuiKey_PageDown },
            { KEY_HOME, ImGuiKey_Home },
            { KEY_END, ImGuiKey_End },
            { KEY_INSERT, ImGuiKey_Insert },
            { KEY_DELETE, ImGuiKey_Delete },
            { KEY_BACKSPACE, ImGuiKey_Backspace },
            { KEY_SPACE, ImGuiKey_Space },
            { KEY_ENTER, ImGuiKey_Enter },
            { KEY_ESCAPE, ImGuiKey_Escape },
            { KEY_APOSTROPHE, ImGuiKey_Apostrophe },
            { KEY_COMMA, ImGuiKey_Comma },
            { KEY_MINUS, ImGuiKey_Minus },
            { KEY_PERIOD, ImGuiKey_Period },
            { KEY_SLASH, ImGuiKey_Slash },
            { KEY_SEMICOLON, ImGuiKey_Semicolon },
            { KEY_EQUAL, ImGuiKey_Equal },
            { KEY_LEFT_BRACKET, ImGuiKey_LeftBracket },
            { KEY_BACKSLASH, ImGuiKey_Backslash },
            { KEY_RIGHT_BRACKET, ImGuiKey_RightBracket },
            { KEY_GRAVE, ImGuiKey_GraveAccent },
            { KEY_CAPS_LOCK, ImGuiKey_CapsLock },
            { KEY_SCROLL_LOCK, ImGuiKey_ScrollLock },
            { KEY_NUM_LOCK, ImGuiKey_NumLock },
            { KEY_PRINT_SCREEN, ImGuiKey_PrintScreen },
            { KEY_PAUSE, ImGuiKey_Pause },
            { KEY_KP_DECIMAL, ImGuiKey_KeypadDecimal },
            { KEY_KP_DIVIDE, ImGuiKey_KeypadDivide },
            { KEY_KP_MULTIPLY, ImGuiKey_KeypadMultiply },
            { KEY_KP_SUBTRACT, ImGuiKey_KeypadSubtract },
            { KEY_KP_ADD, ImGuiKey_KeypadAdd },
            { KEY_KP_ENTER, ImGuiKey_KeypadEnter },
            { KEY_KP_EQUAL, ImGuiKey_KeypadEqual },
            { KEY_LEFT_SHIFT, ImGuiKey_LeftShift },
            { KEY_LEFT_CONTROL, ImGuiKey_LeftCtrl },
            { KEY_LEFT_ALT, ImGuiKey_LeftAlt },
            { KEY_LEFT_SUPER, ImGuiKey_LeftSuper },
            { KEY_RIGHT_SHIFT, ImGuiKey_RightShift },
            { KEY_RIGHT_CONTROL, ImGuiKey_RightCtrl },
            { KEY_RIGHT_ALT, ImGuiKey_RightAlt },
            { KEY_RIGHT_SUPER, ImGuiKey_RightSuper },
            { KEY_KB_MENU, ImGuiKey_Menu },
        };

        constexpr MouseCursor MOUSE_CURSORS[] = {
            MOUSE_CURSOR_ARROW,     MOUSE_CURSOR_IBEAM,       MOUSE_CURSOR_RESIZE_ALL,  MOUSE_CURSOR_RESIZE_NS,
            MOUSE_CURSOR_RESIZE_EW, MOUSE_CURSOR_RESIZE_NESW, MOUSE_CURSOR_RESIZE_NWSE, MOUSE_CURSOR_POINTING_HAND,
            MOUSE_CURSOR_DEFAULT,   MOUSE_CURSOR_DEFAULT,     MOUSE_CURSOR_NOT_ALLOWED,
        };

        const std::vector<SKeyMapping>& GetKeyMappings()
        {
            static const std::vector<SKeyMapping> s_vMappings = []()
            {
                std::vector<SKeyMapping> vMappings(std::begin(NAMED_KEYS), std::end(NAMED_KEYS));
                for (int offset = 0; offset < 26; ++offset)
                {
                    vMappings.push_back({ KEY_A + offset, static_cast<ImGuiKey>(ImGuiKey_A + offset) });
                }
                for (int offset = 0; offset < 10; ++offset)
                {
                    vMappings.push_back({ KEY_ZERO + offset, static_cast<ImGuiKey>(ImGuiKey_0 + offset) });
                    vMappings.push_back({ KEY_KP_0 + offset, static_cast<ImGuiKey>(ImGuiKey_Keypad0 + offset) });
                }
                for (int offset = 0; offset < 12; ++offset)
                {
                    vMappings.push_back({ KEY_F1 + offset, static_cast<ImGuiKey>(ImGuiKey_F1 + offset) });
                }
                return vMappings;
            }();
            return s_vMappings;
        }

        bool IsAnyKeyDown(KeyboardKey first, KeyboardKey second)
        {
            return IsKeyDown(first) || IsKeyDown(second);
        }

        std::vector<unsigned char> ToRgbaPixels(ImTextureData& texture)
        {
            const int pixelCount = texture.Width * texture.Height;
            std::vector<unsigned char> vPixels(static_cast<size_t>(pixelCount) * 4u);
            const unsigned char* pSource = static_cast<const unsigned char*>(texture.GetPixels());
            if (texture.Format == ImTextureFormat_RGBA32)
            {
                std::memcpy(vPixels.data(), pSource, vPixels.size());
                return vPixels;
            }
            for (int index = 0; index < pixelCount; ++index)
            {
                vPixels[static_cast<size_t>(index) * 4u] = 255;
                vPixels[static_cast<size_t>(index) * 4u + 1u] = 255;
                vPixels[static_cast<size_t>(index) * 4u + 2u] = 255;
                vPixels[static_cast<size_t>(index) * 4u + 3u] = pSource[index];
            }
            return vPixels;
        }

        struct SClipVertex
        {
            float m_X;
            float m_Y;
            float m_U;
            float m_V;
            float m_aColor[4];
        };

        struct SClipPolygon
        {
            SClipVertex m_aVertices[MAX_CLIP_VERTICES];
            int m_Count = 0;
        };

        SClipVertex ToClipVertex(const ImDrawVert& vertex, const ImVec2& displayPos)
        {
            return { vertex.pos.x - displayPos.x,
                     vertex.pos.y - displayPos.y,
                     vertex.uv.x,
                     vertex.uv.y,
                     { static_cast<float>((vertex.col >> IM_COL32_R_SHIFT) & 0xFFu),
                       static_cast<float>((vertex.col >> IM_COL32_G_SHIFT) & 0xFFu),
                       static_cast<float>((vertex.col >> IM_COL32_B_SHIFT) & 0xFFu),
                       static_cast<float>((vertex.col >> IM_COL32_A_SHIFT) & 0xFFu) } };
        }

        SColoredVertex2D ToColoredVertex(const SClipVertex& vertex)
        {
            return { { vertex.m_X, vertex.m_Y },
                     { vertex.m_U, vertex.m_V },
                     Color{ static_cast<unsigned char>(vertex.m_aColor[0] + 0.5f),
                            static_cast<unsigned char>(vertex.m_aColor[1] + 0.5f),
                            static_cast<unsigned char>(vertex.m_aColor[2] + 0.5f),
                            static_cast<unsigned char>(vertex.m_aColor[3] + 0.5f) } };
        }

        SClipVertex InterpolateClipVertex(const SClipVertex& from, const SClipVertex& to, float amount)
        {
            SClipVertex result;
            result.m_X = from.m_X + (to.m_X - from.m_X) * amount;
            result.m_Y = from.m_Y + (to.m_Y - from.m_Y) * amount;
            result.m_U = from.m_U + (to.m_U - from.m_U) * amount;
            result.m_V = from.m_V + (to.m_V - from.m_V) * amount;
            for (int channel = 0; channel < 4; ++channel)
            {
                result.m_aColor[channel] =
                    from.m_aColor[channel] + (to.m_aColor[channel] - from.m_aColor[channel]) * amount;
            }
            return result;
        }

        SClipPolygon ClipAgainstEdge(const SClipPolygon& polygon, float SClipVertex::* pSClipVertexAxis, float limit,
                                     float sign)
        {
            SClipPolygon result;
            for (int index = 0; index < polygon.m_Count; ++index)
            {
                const SClipVertex& current = polygon.m_aVertices[index];
                const SClipVertex& next = polygon.m_aVertices[(index + 1) % polygon.m_Count];
                const float currentDistance = (current.*pSClipVertexAxis - limit) * sign;
                const float nextDistance = (next.*pSClipVertexAxis - limit) * sign;
                if (currentDistance >= 0.0f)
                {
                    result.m_aVertices[result.m_Count++] = current;
                }
                if ((currentDistance >= 0.0f) != (nextDistance >= 0.0f))
                {
                    result.m_aVertices[result.m_Count++] =
                        InterpolateClipVertex(current, next, currentDistance / (currentDistance - nextDistance));
                }
            }
            return result;
        }

        void AppendClippedTriangle(std::vector<SColoredVertex2D>& vVertices, const SClipVertex (&aTriangle)[3],
                                   const ImVec4& clip)
        {
            const float minX = std::min({ aTriangle[0].m_X, aTriangle[1].m_X, aTriangle[2].m_X });
            const float minY = std::min({ aTriangle[0].m_Y, aTriangle[1].m_Y, aTriangle[2].m_Y });
            const float maxX = std::max({ aTriangle[0].m_X, aTriangle[1].m_X, aTriangle[2].m_X });
            const float maxY = std::max({ aTriangle[0].m_Y, aTriangle[1].m_Y, aTriangle[2].m_Y });
            if (maxX <= clip.x || maxY <= clip.y || minX >= clip.z || minY >= clip.w)
            {
                return;
            }

            SClipPolygon polygon;
            polygon.m_Count = 3;
            std::copy(std::begin(aTriangle), std::end(aTriangle), polygon.m_aVertices);
            if (minX < clip.x)
            {
                polygon = ClipAgainstEdge(polygon, &SClipVertex::m_X, clip.x, 1.0f);
            }
            if (minY < clip.y)
            {
                polygon = ClipAgainstEdge(polygon, &SClipVertex::m_Y, clip.y, 1.0f);
            }
            if (maxX > clip.z)
            {
                polygon = ClipAgainstEdge(polygon, &SClipVertex::m_X, clip.z, -1.0f);
            }
            if (maxY > clip.w)
            {
                polygon = ClipAgainstEdge(polygon, &SClipVertex::m_Y, clip.w, -1.0f);
            }
            for (int index = 2; index < polygon.m_Count; ++index)
            {
                vVertices.push_back(ToColoredVertex(polygon.m_aVertices[0]));
                vVertices.push_back(ToColoredVertex(polygon.m_aVertices[index - 1]));
                vVertices.push_back(ToColoredVertex(polygon.m_aVertices[index]));
            }
        }
    } // anonymous

    CScriptImGuiLayer::~CScriptImGuiLayer()
    {
        Unbind();
    }

    void CScriptImGuiLayer::Bind(const CDynamicLibrary& library)
    {
        Unbind();
        if (!library.IsOpen())
        {
            return;
        }
        m_pfnCreate = reinterpret_cast<FImGuiCreate>(library.GetSymbol("QuarkImGuiCreate"));
        m_pfnDestroy = reinterpret_cast<FImGuiDestroy>(library.GetSymbol("QuarkImGuiDestroy"));
        m_pfnNewFrame = reinterpret_cast<FImGuiNewFrame>(library.GetSymbol("QuarkImGuiNewFrame"));
        m_pfnEndFrame = reinterpret_cast<FImGuiEndFrame>(library.GetSymbol("QuarkImGuiEndFrame"));
        m_pfnRender = reinterpret_cast<FImGuiRender>(library.GetSymbol("QuarkImGuiRender"));
        if (!m_pfnCreate || !m_pfnDestroy || !m_pfnNewFrame || !m_pfnEndFrame || !m_pfnRender)
        {
            Unbind();
            return;
        }
        m_pContext = m_pfnCreate();
        if (!m_pContext)
        {
            Unbind();
            return;
        }
        m_vKeyDown.assign(GetKeyMappings().size() + 4u, false);
    }

    void CScriptImGuiLayer::Unbind()
    {
        if (m_pContext)
        {
            if (m_FrameOpen)
            {
                m_pfnEndFrame(m_pContext);
            }
            ReleaseTextures();
            m_pfnDestroy(m_pContext);
        }
        if (m_TextInputStarted)
        {
            StopTextInput();
            m_TextInputStarted = false;
        }
        if (m_AppliedCursor >= 0)
        {
            SetMouseCursor(m_DefaultCursor);
            m_AppliedCursor = -1;
        }
        m_pContext = nullptr;
        m_FrameOpen = false;
        m_pfnCreate = nullptr;
        m_pfnDestroy = nullptr;
        m_pfnNewFrame = nullptr;
        m_pfnEndFrame = nullptr;
        m_pfnRender = nullptr;
        m_Output = SImGuiFrameOutput{};
        m_vKeyEvents.clear();
        m_vCharacters.clear();
        m_vKeyDown.clear();
        m_vVertices.clear();
    }

    void CScriptImGuiLayer::BeginFrame(const SScriptImGuiFrame& frame, float deltaTime)
    {
        if (!m_pContext)
        {
            return;
        }
        if (m_FrameOpen)
        {
            m_pfnEndFrame(m_pContext);
            m_FrameOpen = false;
        }

        m_Standalone = frame.m_Standalone;
        m_DisplaySize = frame.m_DisplaySize;
        CollectKeyboard(frame.m_InputEnabled);

        SImGuiFrameInput input;
        input.m_DisplayWidth = frame.m_DisplaySize.x;
        input.m_DisplayHeight = frame.m_DisplaySize.y;
        input.m_DeltaTime = deltaTime;
        input.m_Focused = frame.m_InputEnabled;
        input.m_MouseValid = frame.m_InputEnabled;
        input.m_MouseX = frame.m_MousePosition.x;
        input.m_MouseY = frame.m_MousePosition.y;
        if (frame.m_InputEnabled)
        {
            for (int button = 0; button < 5; ++button)
            {
                input.m_aMouseDown[button] = IsMouseButtonDown(static_cast<MouseButton>(button));
            }
            const Vec2 wheel = GetMouseWheelMoveV();
            input.m_WheelX = wheel.x;
            input.m_WheelY = wheel.y;
        }
        input.m_pKeyEvents = m_vKeyEvents.data();
        input.m_KeyEventCount = static_cast<int>(m_vKeyEvents.size());
        input.m_pCharacters = m_vCharacters.data();
        input.m_CharacterCount = static_cast<int>(m_vCharacters.size());

        m_pfnNewFrame(m_pContext, &input, &m_Output);
        m_FrameOpen = true;
        UpdateTextInput(frame.m_InputEnabled);
        UpdateMouseCursor(frame.m_InputEnabled);
    }

    void CScriptImGuiLayer::EndFrame()
    {
        if (m_pContext && m_FrameOpen)
        {
            m_pfnEndFrame(m_pContext);
        }
        m_FrameOpen = false;
    }

    void CScriptImGuiLayer::Render()
    {
        if (!m_pContext || !m_FrameOpen)
        {
            return;
        }
        m_FrameOpen = false;
        ImDrawData* pDrawData = static_cast<ImDrawData*>(m_pfnRender(m_pContext));
        if (!pDrawData)
        {
            return;
        }
        UpdateTextures(*pDrawData);
        if (pDrawData->Valid && pDrawData->CmdLists.Size > 0 && m_DisplaySize.x >= 1.0f && m_DisplaySize.y >= 1.0f)
        {
            DrawLists(*pDrawData);
        }
    }

    void CScriptImGuiLayer::CollectKeyboard(bool inputEnabled)
    {
        m_vKeyEvents.clear();
        m_vCharacters.clear();
        const std::vector<SKeyMapping>& vMappings = GetKeyMappings();
        for (size_t index = 0; index < vMappings.size(); ++index)
        {
            const bool down = inputEnabled && IsKeyDown(static_cast<KeyboardKey>(vMappings[index].m_QuarkKey));
            if (down != m_vKeyDown[index])
            {
                m_vKeyDown[index] = down;
                m_vKeyEvents.push_back({ static_cast<int>(vMappings[index].m_ImGuiKey), down });
            }
        }

        const bool aModifiers[] = {
            inputEnabled && IsAnyKeyDown(KEY_LEFT_CONTROL, KEY_RIGHT_CONTROL),
            inputEnabled && IsAnyKeyDown(KEY_LEFT_SHIFT, KEY_RIGHT_SHIFT),
            inputEnabled && IsAnyKeyDown(KEY_LEFT_ALT, KEY_RIGHT_ALT),
            inputEnabled && IsAnyKeyDown(KEY_LEFT_SUPER, KEY_RIGHT_SUPER),
        };
        const ImGuiKey aModifierKeys[] = { ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt, ImGuiMod_Super };
        for (size_t index = 0; index < 4; ++index)
        {
            const size_t slot = vMappings.size() + index;
            if (aModifiers[index] != m_vKeyDown[slot])
            {
                m_vKeyDown[slot] = aModifiers[index];
                m_vKeyEvents.push_back({ static_cast<int>(aModifierKeys[index]), aModifiers[index] });
            }
        }

        if (!inputEnabled)
        {
            return;
        }
        for (int codepoint = GetCharPressed(); codepoint > 0; codepoint = GetCharPressed())
        {
            m_vCharacters.push_back(static_cast<unsigned int>(codepoint));
        }
    }

    void CScriptImGuiLayer::UpdateTextInput(bool inputEnabled)
    {
        const bool wantTextInput = inputEnabled && m_Output.m_WantTextInput;
        if (wantTextInput && !m_TextInputStarted)
        {
            m_TextInputStarted = StartTextInput();
        }
        else if (!wantTextInput && m_TextInputStarted)
        {
            StopTextInput();
            m_TextInputStarted = false;
        }
    }

    void CScriptImGuiLayer::SetDefaultCursor(MouseCursor cursor)
    {
        m_DefaultCursor = cursor;
        if (m_AppliedCursor < 0)
        {
            SetMouseCursor(cursor);
        }
    }

    void CScriptImGuiLayer::UpdateMouseCursor(bool inputEnabled)
    {
        if (!m_Standalone)
        {
            return;
        }
        int cursor = static_cast<int>(m_DefaultCursor);
        if (inputEnabled && m_Output.m_WantCaptureMouse && m_Output.m_MouseCursor >= 0 &&
            m_Output.m_MouseCursor < static_cast<int>(std::size(MOUSE_CURSORS)))
        {
            cursor = static_cast<int>(MOUSE_CURSORS[m_Output.m_MouseCursor]);
        }
        if (cursor == m_AppliedCursor || (m_AppliedCursor < 0 && cursor == static_cast<int>(m_DefaultCursor)))
        {
            return;
        }
        SetMouseCursor(static_cast<MouseCursor>(cursor));
        m_AppliedCursor = cursor == static_cast<int>(m_DefaultCursor) ? -1 : cursor;
    }

    void CScriptImGuiLayer::UpdateTextures(ImDrawData& drawData)
    {
        if (!drawData.Textures)
        {
            return;
        }
        for (ImTextureData* pTexture : *drawData.Textures)
        {
            if (!pTexture)
            {
                continue;
            }
            if (pTexture->Status == ImTextureStatus_WantCreate)
            {
                std::vector<unsigned char> vPixels = ToRgbaPixels(*pTexture);
                Image image;
                image.data = vPixels.data();
                image.width = pTexture->Width;
                image.height = pTexture->Height;
                image.mipmaps = 1;
                image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
                const Texture2D texture = LoadTextureFromImage(image);
                if (!texture.valid || texture.id == 0)
                {
                    continue;
                }
                SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
                m_Textures[texture.id] = texture;
                pTexture->SetTexID(static_cast<ImTextureID>(texture.id));
                pTexture->SetStatus(ImTextureStatus_OK);
            }
            else if (pTexture->Status == ImTextureStatus_WantUpdates)
            {
                const auto it = m_Textures.find(static_cast<unsigned long long>(pTexture->GetTexID()));
                if (it != m_Textures.end())
                {
                    const std::vector<unsigned char> vPixels = ToRgbaPixels(*pTexture);
                    UpdateTexture(it->second, vPixels.data());
                }
                pTexture->SetStatus(ImTextureStatus_OK);
            }
            else if (pTexture->Status == ImTextureStatus_WantDestroy && pTexture->UnusedFrames > 0)
            {
                const auto it = m_Textures.find(static_cast<unsigned long long>(pTexture->GetTexID()));
                if (it != m_Textures.end())
                {
                    UnloadTexture(it->second);
                    m_Textures.erase(it);
                }
                pTexture->SetTexID(ImTextureID_Invalid);
                pTexture->SetStatus(ImTextureStatus_Destroyed);
            }
        }
    }

    void CScriptImGuiLayer::DrawLists(const ImDrawData& drawData)
    {
        const float width = m_DisplaySize.x;
        const float height = m_DisplaySize.y;
        const ImVec2 displayPos = drawData.DisplayPos;
        unsigned long long batchTextureId = 0;
        m_vVertices.clear();
        for (int listIndex = 0; listIndex < drawData.CmdLists.Size; ++listIndex)
        {
            const ImDrawList* pList = drawData.CmdLists[listIndex];
            for (int commandIndex = 0; commandIndex < pList->CmdBuffer.Size; ++commandIndex)
            {
                const ImDrawCmd& command = pList->CmdBuffer[commandIndex];
                if (command.UserCallback)
                {
                    FlushVertices(batchTextureId);
                    command.UserCallback(pList, &command);
                    continue;
                }

                const ImVec4 clip(std::max(command.ClipRect.x - displayPos.x, 0.0f),
                                  std::max(command.ClipRect.y - displayPos.y, 0.0f),
                                  std::min(command.ClipRect.z - displayPos.x, width),
                                  std::min(command.ClipRect.w - displayPos.y, height));
                if (clip.z <= clip.x || clip.w <= clip.y)
                {
                    continue;
                }

                const unsigned long long textureId = static_cast<unsigned long long>(command.GetTexID());
                if (textureId != batchTextureId)
                {
                    FlushVertices(batchTextureId);
                    batchTextureId = textureId;
                }
                for (unsigned int element = 0; element + 2 < command.ElemCount; element += 3)
                {
                    SClipVertex aTriangle[3];
                    for (unsigned int corner = 0; corner < 3; ++corner)
                    {
                        const unsigned int vertexIndex =
                            pList->IdxBuffer[static_cast<int>(command.IdxOffset + element + corner)] +
                            command.VtxOffset;
                        aTriangle[corner] = ToClipVertex(pList->VtxBuffer[static_cast<int>(vertexIndex)], displayPos);
                    }
                    AppendClippedTriangle(m_vVertices, aTriangle, clip);
                }
            }
        }
        FlushVertices(batchTextureId);
    }

    void CScriptImGuiLayer::FlushVertices(unsigned long long textureId)
    {
        if (!m_vVertices.empty())
        {
            DrawTexturedTriangles(ResolveTexture(textureId), m_vVertices.data(), static_cast<int>(m_vVertices.size()));
            m_vVertices.clear();
        }
    }

    Texture2D CScriptImGuiLayer::ResolveTexture(unsigned long long textureId) const
    {
        const auto it = m_Textures.find(textureId);
        if (it != m_Textures.end())
        {
            return it->second;
        }
        Texture2D texture;
        texture.id = static_cast<unsigned int>(textureId);
        texture.width = 1;
        texture.height = 1;
        texture.mipmaps = 1;
        texture.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        texture.valid = textureId != 0;
        return texture;
    }

    void CScriptImGuiLayer::ReleaseTextures()
    {
        for (const auto& entry : m_Textures)
        {
            UnloadTexture(entry.second);
        }
        m_Textures.clear();
    }
} // quark::script
