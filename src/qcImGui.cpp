#include "qcImGui.h"

#include "editor/editor_theme.h"
#include "imgui.h"
#if defined(_WIN32)
#include "imgui_impl_dx11.h"
#include "imgui_impl_dx12.h"
#endif
#include "imgui_impl_opengl3.h"
#include "imgui_impl_vulkan.h"
#include "imgui_impl_sdl3.h"

#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>
namespace
{
    class CImGuiHost
    {
    public:
        enum class EBackend
        {
            NONE,
            OPENGL,
            VULKAN,
            D3D11,
            D3D12
        };

        bool Setup(bool darkTheme);

        void Shutdown();

        void Begin();
        void End();
        void ProcessEvent(const SDL_Event* pEvent);

        bool IsUsable() const
        {
            return m_IsInitialized;
        }

        bool IsOpenGL() const
        {
            return m_IsInitialized && m_Backend == EBackend::OPENGL;
        }

        bool IsVulkan() const
        {
            return m_IsInitialized && m_Backend == EBackend::VULKAN;
        }

        bool IsD3D11() const
        {
            return m_IsInitialized && m_Backend == EBackend::D3D11;
        }

        bool IsD3D12() const
        {
            return m_IsInitialized && m_Backend == EBackend::D3D12;
        }

        ImTextureID ResolveVulkanTexture(uint32_t textureId);

    private:
        struct SVulkanTexture
        {
            VkImageView m_View = VK_NULL_HANDLE;
            VkDescriptorSet m_DescriptorSet = VK_NULL_HANDLE;
        };

        struct SRetiredVulkanTexture
        {
            VkDescriptorSet m_DescriptorSet = VK_NULL_HANDLE;
            uint64_t m_ReleaseFrame = 0;
        };

        void RetireVulkanTexture(VkDescriptorSet descriptorSet);
        void CollectVulkanTextures();
        void ReleaseVulkanTextures();

        bool m_IsInitialized = false;
        EBackend m_Backend = EBackend::NONE;
        std::unordered_map<uint32_t, SVulkanTexture> m_VulkanTextures;
        std::vector<SRetiredVulkanTexture> m_vRetiredVulkanTextures;
        uint64_t m_FrameIndex = 0;
    };

    CImGuiHost s_Host;

    void QcImGuiEventBridge(const SDL_Event* pEvent)
    {
        QcImGuiProcessEvent(pEvent);
    }

    void QcImGuiVulkanRenderCallback(VkCommandBuffer pCommandBuffer)
    {
        if (!s_Host.IsVulkan())
        {
            return;
        }

        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), pCommandBuffer);
    }

#if defined(_WIN32)
    void QcImGuiD3D11RenderCallback(ID3D11DeviceContext* pDeviceContext)
    {
        if (!s_Host.IsD3D11() || pDeviceContext == nullptr)
        {
            return;
        }

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    void QcImGuiD3D12RenderCallback(ID3D12GraphicsCommandList* pCommandList)
    {
        if (!s_Host.IsD3D12() || pCommandList == nullptr)
        {
            return;
        }

        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), pCommandList);
    }

    void QcImGuiD3D12AllocateDescriptor(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* pCpuHandle,
                                        D3D12_GPU_DESCRIPTOR_HANDLE* pGpuHandle)
    {
        uint64_t cpu = 0;
        uint64_t gpu = 0;
        AllocateD3D12ShaderResourceDescriptor(&cpu, &gpu);
        pCpuHandle->ptr = static_cast<SIZE_T>(cpu);
        pGpuHandle->ptr = gpu;
    }

    void QcImGuiD3D12FreeDescriptor(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle,
                                    D3D12_GPU_DESCRIPTOR_HANDLE)
    {
        FreeD3D12ShaderResourceDescriptor(static_cast<uint64_t>(cpuHandle.ptr));
    }

    void WaitForD3D12QueueIdle()
    {
        ID3D12Device* pDevice = GetD3D12Device();
        ID3D12CommandQueue* pQueue = GetD3D12CommandQueue();
        if (pDevice == nullptr || pQueue == nullptr)
        {
            return;
        }
        ID3D12Fence* pFence = nullptr;
        if (FAILED(pDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&pFence))))
        {
            return;
        }
        HANDLE pEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (pEvent != nullptr)
        {
            if (SUCCEEDED(pQueue->Signal(pFence, 1)) && SUCCEEDED(pFence->SetEventOnCompletion(1, pEvent)))
            {
                WaitForSingleObject(pEvent, INFINITE);
            }
            CloseHandle(pEvent);
        }
        pFence->Release();
    }
#endif

    ImTextureID QcImGuiTextureIdFor(const Texture2D* pTexture)
    {
        if (pTexture == nullptr || pTexture->id == 0)
        {
            return 0;
        }

        if (GetCurrentBackend() == RendererType::Vulkan)
        {
            return s_Host.ResolveVulkanTexture(pTexture->id);
        }

#if defined(_WIN32)
        if (GetCurrentBackend() == RendererType::D3D11)
        {
            ID3D11ShaderResourceView* pShaderResourceView = GetD3D11TextureShaderResourceView(pTexture->id);
            return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(pShaderResourceView));
        }
        if (GetCurrentBackend() == RendererType::D3D12)
        {
            return static_cast<ImTextureID>(GetD3D12TextureGpuDescriptor(pTexture->id));
        }
#endif

        return static_cast<ImTextureID>(static_cast<uintptr_t>(pTexture->id));
    }

    bool CImGuiHost::Setup(bool darkTheme)
    {
        if (m_IsInitialized)
        {
            return true;
        }

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();

        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

        if (darkTheme)
        {
            ImGui::StyleColorsDark();
        }
        else
        {
            ImGui::StyleColorsClassic();
        }

        SDL_Window* pWindow = GetNativeWindow();
        if (pWindow == nullptr)
        {
            ImGui::DestroyContext();
            return false;
        }

        m_Backend = EBackend::NONE;

        const RendererType backend = GetCurrentBackend();
        bool initOk = false;

        if (backend == RendererType::OpenGL)
        {
            SDL_GLContext pContext = GetNativeContext();
            if (pContext == nullptr)
            {
                ImGui::DestroyContext();
                return false;
            }

            if (!ImGui_ImplSDL3_InitForOpenGL(pWindow, pContext))
            {
                ImGui::DestroyContext();
                return false;
            }
            if (!ImGui_ImplOpenGL3_Init("#version 330 core"))
            {
                ImGui_ImplSDL3_Shutdown();
                ImGui::DestroyContext();
                return false;
            }

            m_Backend = EBackend::OPENGL;
            initOk = true;
        }
        else if (backend == RendererType::Vulkan)
        {
            const VkInstance pInstance = GetVulkanInstance();
            const VkPhysicalDevice pPhysicalDevice = GetVulkanPhysicalDevice();
            const VkDevice pDevice = GetVulkanDevice();
            const VkQueue pQueue = GetVulkanGraphicsQueue();
            const uint32_t queueFamily = GetVulkanGraphicsQueueFamily();
            const VkDescriptorPool pDescriptorPool = GetVulkanDescriptorPool();
            const VkRenderPass pRenderPass = GetVulkanMainRenderPass();
            const uint32_t minImageCount = GetVulkanMinImageCount();
            const uint32_t imageCount = GetVulkanImageCount();

            if (pInstance == VK_NULL_HANDLE || pPhysicalDevice == VK_NULL_HANDLE || pDevice == VK_NULL_HANDLE ||
                pQueue == VK_NULL_HANDLE || queueFamily == UINT32_MAX || pDescriptorPool == VK_NULL_HANDLE ||
                pRenderPass == VK_NULL_HANDLE || minImageCount == 0 || imageCount == 0)
            {
                ImGui::DestroyContext();
                return false;
            }

            if (!ImGui_ImplSDL3_InitForVulkan(pWindow))
            {
                ImGui::DestroyContext();
                return false;
            }

            ImGui_ImplVulkan_InitInfo initInfo{};
            initInfo.ApiVersion = VK_API_VERSION_1_2;
            initInfo.Instance = pInstance;
            initInfo.PhysicalDevice = pPhysicalDevice;
            initInfo.Device = pDevice;
            initInfo.QueueFamily = queueFamily;
            initInfo.Queue = pQueue;
            initInfo.DescriptorPool = pDescriptorPool;
            initInfo.DescriptorPoolSize = 0;
            initInfo.MinImageCount = minImageCount;
            initInfo.ImageCount = imageCount;
            initInfo.PipelineInfoMain.RenderPass = pRenderPass;
            initInfo.PipelineInfoMain.Subpass = 0;
            initInfo.PipelineInfoMain.MSAASamples = GetVulkanMSAASamples();
            initInfo.UseDynamicRendering = false;
            initInfo.MinAllocationSize = 1024 * 1024;

            initOk = ImGui_ImplVulkan_Init(&initInfo);
            if (initOk)
            {
                SetVulkanRenderCallback(QcImGuiVulkanRenderCallback);
                m_Backend = EBackend::VULKAN;
            }
            else
            {
                ImGui_ImplSDL3_Shutdown();
            }
#if defined(_WIN32)
        }
        else if (backend == RendererType::D3D11)
        {
            ID3D11Device* pDevice = GetD3D11Device();
            ID3D11DeviceContext* pDeviceContext = GetD3D11ImmediateContext();
            if (!ImGui_ImplSDL3_InitForD3D(pWindow))
            {
                ImGui::DestroyContext();
                return false;
            }
            if (pDevice == nullptr || pDeviceContext == nullptr || !ImGui_ImplDX11_Init(pDevice, pDeviceContext))
            {
                ImGui_ImplSDL3_Shutdown();
                ImGui::DestroyContext();
                return false;
            }

            SetD3D11RenderCallback(QcImGuiD3D11RenderCallback);
            m_Backend = EBackend::D3D11;
            initOk = true;
        }
        else if (backend == RendererType::D3D12)
        {
            if (!ImGui_ImplSDL3_InitForD3D(pWindow))
            {
                ImGui::DestroyContext();
                return false;
            }

            ImGui_ImplDX12_InitInfo initInfo;
            initInfo.Device = GetD3D12Device();
            initInfo.CommandQueue = GetD3D12CommandQueue();
            initInfo.NumFramesInFlight = GetD3D12FramesInFlight();
            initInfo.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
            initInfo.DSVFormat = DXGI_FORMAT_UNKNOWN;
            initInfo.SrvDescriptorHeap = GetD3D12ShaderResourceHeap();
            initInfo.SrvDescriptorAllocFn = QcImGuiD3D12AllocateDescriptor;
            initInfo.SrvDescriptorFreeFn = QcImGuiD3D12FreeDescriptor;
            if (initInfo.Device == nullptr || initInfo.CommandQueue == nullptr ||
                initInfo.SrvDescriptorHeap == nullptr || !ImGui_ImplDX12_Init(&initInfo))
            {
                ImGui_ImplSDL3_Shutdown();
                ImGui::DestroyContext();
                return false;
            }

            SetD3D12RenderCallback(QcImGuiD3D12RenderCallback);
            m_Backend = EBackend::D3D12;
            initOk = true;
#endif
        }

        if (!initOk)
        {
            ImGui::DestroyContext();
            return false;
        }

        SetNativeEventCallback(QcImGuiEventBridge);
        m_IsInitialized = true;
        return true;
    }

    void CImGuiHost::Shutdown()
    {
        if (!m_IsInitialized)
        {
            return;
        }

        SetNativeEventCallback(nullptr);
        SetVulkanRenderCallback(nullptr);
#if defined(_WIN32)
        SetD3D11RenderCallback(nullptr);
        SetD3D12RenderCallback(nullptr);
#endif

        if (m_Backend == EBackend::OPENGL)
        {
            ImGui_ImplOpenGL3_Shutdown();
            ImGui_ImplSDL3_Shutdown();
        }
        else if (m_Backend == EBackend::VULKAN)
        {
            ReleaseVulkanTextures();
            ImGui_ImplVulkan_Shutdown();
            ImGui_ImplSDL3_Shutdown();
#if defined(_WIN32)
        }
        else if (m_Backend == EBackend::D3D11)
        {
            ImGui_ImplDX11_Shutdown();
            ImGui_ImplSDL3_Shutdown();
        }
        else if (m_Backend == EBackend::D3D12)
        {
            WaitForD3D12QueueIdle();
            ImGui_ImplDX12_Shutdown();
            ImGui_ImplSDL3_Shutdown();
#endif
        }
        ImGui::DestroyContext();
        m_IsInitialized = false;
        m_Backend = EBackend::NONE;
    }

    void CImGuiHost::Begin()
    {
        if (!m_IsInitialized)
        {
            return;
        }

        CThemeManager::ProcessPendingFonts();
        ImGui_ImplSDL3_NewFrame();
        if (m_Backend == EBackend::OPENGL)
        {
            ImGui_ImplOpenGL3_NewFrame();
        }
        else if (m_Backend == EBackend::VULKAN)
        {
            CollectVulkanTextures();
            ImGui_ImplVulkan_NewFrame();
#if defined(_WIN32)
        }
        else if (m_Backend == EBackend::D3D11)
        {
            ImGui_ImplDX11_NewFrame();
        }
        else if (m_Backend == EBackend::D3D12)
        {
            ImGui_ImplDX12_NewFrame();
#endif
        }
        ImGui::NewFrame();
    }

    void CImGuiHost::End()
    {
        if (!m_IsInitialized)
        {
            return;
        }

        ImGui::Render();
        if (m_Backend == EBackend::OPENGL)
        {
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        }
    }

    void CImGuiHost::ProcessEvent(const SDL_Event* pEvent)
    {
        if (!m_IsInitialized || pEvent == nullptr)
        {
            return;
        }

        ImGui_ImplSDL3_ProcessEvent(pEvent);
    }

    ImTextureID CImGuiHost::ResolveVulkanTexture(uint32_t textureId)
    {
        if (!IsVulkan())
        {
            return 0;
        }
        const VkImageView view = GetVulkanTextureImageView(textureId);
        const auto it = m_VulkanTextures.find(textureId);
        if (it != m_VulkanTextures.end())
        {
            if (it->second.m_View == view)
            {
                return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(it->second.m_DescriptorSet));
            }
            RetireVulkanTexture(it->second.m_DescriptorSet);
            m_VulkanTextures.erase(it);
        }
        if (view == VK_NULL_HANDLE)
        {
            return 0;
        }
        const VkDescriptorSet descriptorSet =
            ImGui_ImplVulkan_AddTexture(view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (descriptorSet == VK_NULL_HANDLE)
        {
            return 0;
        }
        m_VulkanTextures[textureId] = { view, descriptorSet };
        return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(descriptorSet));
    }

    void CImGuiHost::RetireVulkanTexture(VkDescriptorSet descriptorSet)
    {
        if (descriptorSet == VK_NULL_HANDLE)
        {
            return;
        }
        const uint64_t framesInFlight = static_cast<uint64_t>(GetVulkanImageCount()) + 1u;
        m_vRetiredVulkanTextures.push_back({ descriptorSet, m_FrameIndex + framesInFlight });
    }

    void CImGuiHost::CollectVulkanTextures()
    {
        ++m_FrameIndex;
        for (auto it = m_VulkanTextures.begin(); it != m_VulkanTextures.end();)
        {
            if (GetVulkanTextureImageView(it->first) != it->second.m_View)
            {
                RetireVulkanTexture(it->second.m_DescriptorSet);
                it = m_VulkanTextures.erase(it);
            }
            else
            {
                ++it;
            }
        }
        for (auto it = m_vRetiredVulkanTextures.begin(); it != m_vRetiredVulkanTextures.end();)
        {
            if (it->m_ReleaseFrame <= m_FrameIndex)
            {
                ImGui_ImplVulkan_RemoveTexture(it->m_DescriptorSet);
                it = m_vRetiredVulkanTextures.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    void CImGuiHost::ReleaseVulkanTextures()
    {
        if (m_VulkanTextures.empty() && m_vRetiredVulkanTextures.empty())
        {
            return;
        }
        if (const VkDevice device = GetVulkanDevice())
        {
            vkDeviceWaitIdle(device);
        }
        for (const auto& [textureId, texture] : m_VulkanTextures)
        {
            ImGui_ImplVulkan_RemoveTexture(texture.m_DescriptorSet);
        }
        for (const SRetiredVulkanTexture& retired : m_vRetiredVulkanTextures)
        {
            ImGui_ImplVulkan_RemoveTexture(retired.m_DescriptorSet);
        }
        m_VulkanTextures.clear();
        m_vRetiredVulkanTextures.clear();
    }
} // anonymous

bool QcImGuiSetup(bool darkTheme)
{
    return s_Host.Setup(darkTheme);
}

void QcImGuiShutdown()
{
    s_Host.Shutdown();
}

void QcImGuiBegin()
{
    s_Host.Begin();
}

void QcImGuiEnd()
{
    s_Host.End();
}

void QcImGuiProcessEvent(const SDL_Event* pEvent)
{
    s_Host.ProcessEvent(pEvent);
}

ImTextureID QcImGuiGetTextureId(const Texture2D* pTexture)
{
    return QcImGuiTextureIdFor(pTexture);
}

void QcImGuiImage(const Texture2D* pTexture, const ImVec2& size, const ImVec2& uv0, const ImVec2& uv1)
{
    const ImTextureID textureId = QcImGuiTextureIdFor(pTexture);
    if (textureId == 0)
    {
        return;
    }
    ImGui::Image(textureId, size, uv0, uv1);
}

void QcImGuiAddImage(ImDrawList* pDrawList, const Texture2D* pTexture, const ImVec2& min, const ImVec2& max,
                     const ImVec2& uv0, const ImVec2& uv1, ImU32 color)
{
    if (pDrawList == nullptr)
    {
        return;
    }

    const ImTextureID textureId = QcImGuiTextureIdFor(pTexture);
    if (textureId == 0)
    {
        return;
    }

    pDrawList->AddImage(textureId, min, max, uv0, uv1, color);
}

void QcImGuiImageRect(const Texture2D* pTexture, int width, int height, Rectangle sourceRect)
{
    const ImTextureID textureId = QcImGuiTextureIdFor(pTexture);
    if (textureId == 0)
    {
        return;
    }

    const float texWidth = static_cast<float>(pTexture->width);
    const float texHeight = static_cast<float>(pTexture->height);

    const float srcW = fabsf(sourceRect.width);
    const float srcH = fabsf(sourceRect.height);

    float u0 = sourceRect.x / texWidth;
    float v0 = sourceRect.y / texHeight;
    float u1 = (sourceRect.x + srcW) / texWidth;
    float v1 = (sourceRect.y + srcH) / texHeight;

    if (sourceRect.width < 0.0f)
    {
        std::swap(u0, u1);
    }
    const RendererType backend = GetCurrentBackend();
    const bool topLeftTextureBackend =
        backend == RendererType::D3D11 || backend == RendererType::D3D12 || backend == RendererType::Vulkan;
    if (sourceRect.height < 0.0f && !topLeftTextureBackend)
    {
        std::swap(v0, v1);
    }

    ImGui::Image(textureId, ImVec2(static_cast<float>(width), static_cast<float>(height)), ImVec2(u0, v0),
                 ImVec2(u1, v1));
}
