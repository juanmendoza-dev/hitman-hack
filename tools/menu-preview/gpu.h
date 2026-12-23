#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <imgui.h>

struct Image {
    UINT m_Width = 0;
    UINT m_Height = 0;
    std::vector<uint8_t> m_Rgba;
};

// WIC, needs COM. An empty image when the file can't be read.
Image LoadImageFile(const std::wstring& p_Path);
bool SavePng(const std::wstring& p_Path, const Image& p_Image);

// Direct3D 12 as the SDK uses it (same ImGui backend, same target format), drawing into a window or into a texture that
// can be read back.
class Gpu {
public:
    // p_Hwnd null = off screen.
    bool Init(HWND p_Hwnd, UINT p_Width, UINT p_Height);
    void Shutdown();
    void Resize(UINT p_Width, UINT p_Height);
    void Render(ImDrawData* p_DrawData);
    Image ReadBack(); // off screen only, what the last Render drew
    ImTextureID CreateTexture(const Image& p_Image);

private:
    template<typename T>
    using Ref = Microsoft::WRL::ComPtr<T>;

    static constexpr UINT c_Buffers = 3;
    static constexpr UINT c_Descriptors = 64;

    void CreateTargets(UINT p_Width, UINT p_Height);
    void Submit();
    void WaitForGpu();
    void Transition(ID3D12Resource* p_Resource, D3D12_RESOURCE_STATES p_From, D3D12_RESOURCE_STATES p_To);
    Ref<ID3D12Resource> CreateBuffer(UINT64 p_Size, D3D12_HEAP_TYPE p_Heap, D3D12_RESOURCE_STATES p_State);

    Ref<ID3D12Device> m_Device;
    Ref<ID3D12CommandQueue> m_Queue;
    Ref<IDXGISwapChain3> m_SwapChain;
    Ref<ID3D12DescriptorHeap> m_TargetHeap;
    Ref<ID3D12DescriptorHeap> m_TextureHeap;
    Ref<ID3D12CommandAllocator> m_Allocators[c_Buffers];
    Ref<ID3D12GraphicsCommandList> m_List;
    Ref<ID3D12Resource> m_Targets[c_Buffers];
    std::vector<Ref<ID3D12Resource>> m_Textures;
    Ref<ID3D12Fence> m_Fence;
    HANDLE m_FenceEvent = nullptr;
    UINT64 m_FenceValue = 0;
    UINT64 m_FrameFences[c_Buffers] = {};
    UINT m_Frame = 0;
    UINT m_Width = 0;
    UINT m_Height = 0;
    std::vector<UINT> m_FreeDescriptors;
};
