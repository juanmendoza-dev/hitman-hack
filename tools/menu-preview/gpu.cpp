#include "gpu.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <wincodec.h>

#include <imgui_impl_dx12.h>

using Microsoft::WRL::ComPtr;

namespace {
    constexpr DXGI_FORMAT c_Format = DXGI_FORMAT_R8G8B8A8_UNORM;

    void Check(HRESULT p_Result, const char* p_What) {
        if (FAILED(p_Result)) {
            fprintf(stderr, "%s failed: 0x%08lx\n", p_What, p_Result);
            exit(1);
        }
    }

    UINT RowPitch(UINT p_Width) {
        return (p_Width * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    }

    ComPtr<IWICImagingFactory> ImagingFactory() {
        ComPtr<IWICImagingFactory> s_Factory;
        Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&s_Factory)), "WIC");
        return s_Factory;
    }
}

Image LoadImageFile(const std::wstring& p_Path) {
    const auto s_Factory = ImagingFactory();
    ComPtr<IWICBitmapDecoder> s_Decoder;
    ComPtr<IWICBitmapFrameDecode> s_Frame;
    ComPtr<IWICFormatConverter> s_Converter;
    Image s_Image;

    if (FAILED(s_Factory->CreateDecoderFromFilename(
            p_Path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &s_Decoder
        )) ||
        FAILED(s_Decoder->GetFrame(0, &s_Frame)) || FAILED(s_Factory->CreateFormatConverter(&s_Converter)) ||
        FAILED(s_Converter->Initialize(
            s_Frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0., WICBitmapPaletteTypeCustom
        )) ||
        FAILED(s_Converter->GetSize(&s_Image.m_Width, &s_Image.m_Height))) {
        return {};
    }

    const UINT s_Stride = s_Image.m_Width * 4;
    s_Image.m_Rgba.resize(static_cast<size_t>(s_Stride) * s_Image.m_Height);

    if (FAILED(s_Converter->CopyPixels(
        nullptr, s_Stride, static_cast<UINT>(s_Image.m_Rgba.size()), s_Image.m_Rgba.data()
    ))) {
        return {};
    }

    return s_Image;
}

bool SavePng(const std::wstring& p_Path, const Image& p_Image) {
    const auto s_Factory = ImagingFactory();
    ComPtr<IWICStream> s_Stream;
    ComPtr<IWICBitmapEncoder> s_Encoder;
    ComPtr<IWICBitmapFrameEncode> s_Frame;
    ComPtr<IWICBitmap> s_Bitmap;
    // PNG in WIC takes BGRA, so the bitmap is converted on the way in.
    WICPixelFormatGUID s_PixelFormat = GUID_WICPixelFormat24bppBGR;

    return SUCCEEDED(s_Factory->CreateBitmapFromMemory(
            p_Image.m_Width, p_Image.m_Height, GUID_WICPixelFormat32bppRGBA, p_Image.m_Width * 4,
            static_cast<UINT>(p_Image.m_Rgba.size()), const_cast<BYTE*>(p_Image.m_Rgba.data()), &s_Bitmap
        )) &&
        SUCCEEDED(s_Factory->CreateStream(&s_Stream)) &&
        SUCCEEDED(s_Stream->InitializeFromFilename(p_Path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(s_Factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &s_Encoder)) &&
        SUCCEEDED(s_Encoder->Initialize(s_Stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(s_Encoder->CreateNewFrame(&s_Frame, nullptr)) && SUCCEEDED(s_Frame->Initialize(nullptr)) &&
        SUCCEEDED(s_Frame->SetSize(p_Image.m_Width, p_Image.m_Height)) &&
        SUCCEEDED(s_Frame->SetPixelFormat(&s_PixelFormat)) && SUCCEEDED(s_Frame->WriteSource(s_Bitmap.Get(), nullptr)) &&
        SUCCEEDED(s_Frame->Commit()) && SUCCEEDED(s_Encoder->Commit());
}

bool Gpu::Init(HWND p_Hwnd, UINT p_Width, UINT p_Height) {
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_Device)))) {
        return false;
    }

    D3D12_COMMAND_QUEUE_DESC s_QueueDesc {};
    Check(m_Device->CreateCommandQueue(&s_QueueDesc, IID_PPV_ARGS(&m_Queue)), "CreateCommandQueue");

    D3D12_DESCRIPTOR_HEAP_DESC s_TargetDesc { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, c_Buffers };
    Check(m_Device->CreateDescriptorHeap(&s_TargetDesc, IID_PPV_ARGS(&m_TargetHeap)), "RTV heap");
    D3D12_DESCRIPTOR_HEAP_DESC s_TextureDesc {
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, c_Descriptors, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
    };
    Check(m_Device->CreateDescriptorHeap(&s_TextureDesc, IID_PPV_ARGS(&m_TextureHeap)), "SRV heap");

    for (UINT i = c_Descriptors; i > 0; --i) {
        m_FreeDescriptors.push_back(i - 1);
    }

    for (auto& s_Allocator : m_Allocators) {
        Check(
            m_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s_Allocator)), "Command allocator"
        );
    }

    Check(m_Device->CreateCommandList(
        0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_Allocators[0].Get(), nullptr, IID_PPV_ARGS(&m_List)
    ), "CreateCommandList");
    m_List->Close();
    Check(m_Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Fence)), "CreateFence");
    m_FenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    if (p_Hwnd) {
        ComPtr<IDXGIFactory4> s_Factory;
        ComPtr<IDXGISwapChain1> s_SwapChain;
        Check(CreateDXGIFactory1(IID_PPV_ARGS(&s_Factory)), "CreateDXGIFactory1");
        DXGI_SWAP_CHAIN_DESC1 s_Desc {};
        s_Desc.BufferCount = c_Buffers;
        s_Desc.Format = c_Format;
        s_Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        s_Desc.SampleDesc.Count = 1;
        s_Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Check(
            s_Factory->CreateSwapChainForHwnd(m_Queue.Get(), p_Hwnd, &s_Desc, nullptr, nullptr, &s_SwapChain),
            "CreateSwapChainForHwnd"
        );
        Check(s_SwapChain.As(&m_SwapChain), "IDXGISwapChain3");
    }

    CreateTargets(p_Width, p_Height);

    ImGui_ImplDX12_InitInfo s_Info {};
    s_Info.Device = m_Device.Get();
    s_Info.CommandQueue = m_Queue.Get();
    s_Info.NumFramesInFlight = c_Buffers;
    s_Info.RTVFormat = c_Format;
    s_Info.SrvDescriptorHeap = m_TextureHeap.Get();
    s_Info.UserData = this;
    s_Info.SrvDescriptorAllocFn = [](
        ImGui_ImplDX12_InitInfo* p_Info, D3D12_CPU_DESCRIPTOR_HANDLE* p_Cpu, D3D12_GPU_DESCRIPTOR_HANDLE* p_Gpu
    ) {
        auto* s_This = static_cast<Gpu*>(p_Info->UserData);
        const UINT s_Size = s_This->m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        const UINT s_Index = s_This->m_FreeDescriptors.back();
        s_This->m_FreeDescriptors.pop_back();
        p_Cpu->ptr = s_This->m_TextureHeap->GetCPUDescriptorHandleForHeapStart().ptr + static_cast<SIZE_T>(s_Index) * s_Size;
        p_Gpu->ptr = s_This->m_TextureHeap->GetGPUDescriptorHandleForHeapStart().ptr + static_cast<UINT64>(s_Index) * s_Size;
    };
    s_Info.SrvDescriptorFreeFn = [](
        ImGui_ImplDX12_InitInfo* p_Info, D3D12_CPU_DESCRIPTOR_HANDLE p_Cpu, D3D12_GPU_DESCRIPTOR_HANDLE
    ) {
        auto* s_This = static_cast<Gpu*>(p_Info->UserData);
        const UINT s_Size = s_This->m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        s_This->m_FreeDescriptors.push_back(static_cast<UINT>(
            (p_Cpu.ptr - s_This->m_TextureHeap->GetCPUDescriptorHandleForHeapStart().ptr) / s_Size
        ));
    };

    return ImGui_ImplDX12_Init(&s_Info);
}

void Gpu::Shutdown() {
    WaitForGpu();
    ImGui_ImplDX12_Shutdown();
    CloseHandle(m_FenceEvent);
}

void Gpu::CreateTargets(UINT p_Width, UINT p_Height) {
    m_Width = p_Width;
    m_Height = p_Height;
    const UINT s_Size = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    for (UINT i = 0; i < c_Buffers; ++i) {
        if (m_SwapChain) {
            Check(m_SwapChain->GetBuffer(i, IID_PPV_ARGS(&m_Targets[i])), "GetBuffer");
        }
        else {
            const D3D12_HEAP_PROPERTIES s_Heap { D3D12_HEAP_TYPE_DEFAULT };
            D3D12_RESOURCE_DESC s_Desc {};
            s_Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            s_Desc.Width = p_Width;
            s_Desc.Height = p_Height;
            s_Desc.DepthOrArraySize = 1;
            s_Desc.MipLevels = 1;
            s_Desc.Format = c_Format;
            s_Desc.SampleDesc.Count = 1;
            s_Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            const D3D12_CLEAR_VALUE s_Clear { c_Format, { 0.f, 0.f, 0.f, 1.f } };
            Check(m_Device->CreateCommittedResource(
                &s_Heap, D3D12_HEAP_FLAG_NONE, &s_Desc, D3D12_RESOURCE_STATE_PRESENT, &s_Clear, IID_PPV_ARGS(&m_Targets[i])
            ), "Off-screen target");
        }

        const D3D12_CPU_DESCRIPTOR_HANDLE s_Handle {
            m_TargetHeap->GetCPUDescriptorHandleForHeapStart().ptr + static_cast<SIZE_T>(i) * s_Size
        };
        m_Device->CreateRenderTargetView(m_Targets[i].Get(), nullptr, s_Handle);
    }
}

void Gpu::Resize(UINT p_Width, UINT p_Height) {
    WaitForGpu();

    for (auto& s_Target : m_Targets) {
        s_Target.Reset();
    }

    if (m_SwapChain) {
        Check(m_SwapChain->ResizeBuffers(0, p_Width, p_Height, DXGI_FORMAT_UNKNOWN, 0), "ResizeBuffers");
    }

    CreateTargets(p_Width, p_Height);
}

void Gpu::Transition(ID3D12Resource* p_Resource, D3D12_RESOURCE_STATES p_From, D3D12_RESOURCE_STATES p_To) {
    D3D12_RESOURCE_BARRIER s_Barrier {};
    s_Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    s_Barrier.Transition = { p_Resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, p_From, p_To };
    m_List->ResourceBarrier(1, &s_Barrier);
}

void Gpu::Submit() {
    Check(m_List->Close(), "Close");
    ID3D12CommandList* s_Lists[] = { m_List.Get() };
    m_Queue->ExecuteCommandLists(1, s_Lists);
    m_Queue->Signal(m_Fence.Get(), ++m_FenceValue);
}

void Gpu::WaitForGpu() {
    m_Queue->Signal(m_Fence.Get(), ++m_FenceValue);
    m_Fence->SetEventOnCompletion(m_FenceValue, m_FenceEvent);
    WaitForSingleObject(m_FenceEvent, INFINITE);
}

void Gpu::Render(ImDrawData* p_DrawData) {
    m_Frame = m_SwapChain ? m_SwapChain->GetCurrentBackBufferIndex() : (m_Frame + 1) % c_Buffers;

    if (m_Fence->GetCompletedValue() < m_FrameFences[m_Frame]) {
        m_Fence->SetEventOnCompletion(m_FrameFences[m_Frame], m_FenceEvent);
        WaitForSingleObject(m_FenceEvent, INFINITE);
    }

    m_Allocators[m_Frame]->Reset();
    m_List->Reset(m_Allocators[m_Frame].Get(), nullptr);

    ID3D12Resource* s_Target = m_Targets[m_Frame].Get();
    const D3D12_CPU_DESCRIPTOR_HANDLE s_Handle {
        m_TargetHeap->GetCPUDescriptorHandleForHeapStart().ptr +
        static_cast<SIZE_T>(m_Frame) * m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)
    };
    constexpr float c_Black[4] = { 0.f, 0.f, 0.f, 1.f };

    Transition(s_Target, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    m_List->OMSetRenderTargets(1, &s_Handle, FALSE, nullptr);
    m_List->ClearRenderTargetView(s_Handle, c_Black, 0, nullptr);
    m_List->SetDescriptorHeaps(1, m_TextureHeap.GetAddressOf());
    ImGui_ImplDX12_RenderDrawData(p_DrawData, m_List.Get());
    Transition(s_Target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    Submit();
    m_FrameFences[m_Frame] = m_FenceValue;

    if (m_SwapChain) {
        m_SwapChain->Present(1, 0);
    }
}

Microsoft::WRL::ComPtr<ID3D12Resource> Gpu::CreateBuffer(
    UINT64 p_Size, D3D12_HEAP_TYPE p_Heap, D3D12_RESOURCE_STATES p_State
) {
    const D3D12_HEAP_PROPERTIES s_Heap { p_Heap };
    D3D12_RESOURCE_DESC s_Desc {};
    s_Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    s_Desc.Width = p_Size;
    s_Desc.Height = 1;
    s_Desc.DepthOrArraySize = 1;
    s_Desc.MipLevels = 1;
    s_Desc.SampleDesc.Count = 1;
    s_Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> s_Buffer;
    Check(m_Device->CreateCommittedResource(
        &s_Heap, D3D12_HEAP_FLAG_NONE, &s_Desc, p_State, nullptr, IID_PPV_ARGS(&s_Buffer)
    ), "Buffer");
    return s_Buffer;
}

Image Gpu::ReadBack() {
    const UINT s_Pitch = RowPitch(m_Width);
    const auto s_Buffer = CreateBuffer(
        static_cast<UINT64>(s_Pitch) * m_Height, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST
    );
    WaitForGpu();
    m_Allocators[m_Frame]->Reset();
    m_List->Reset(m_Allocators[m_Frame].Get(), nullptr);

    ID3D12Resource* s_Target = m_Targets[m_Frame].Get();
    D3D12_TEXTURE_COPY_LOCATION s_From { s_Target, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_TEXTURE_COPY_LOCATION s_To { s_Buffer.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    s_To.PlacedFootprint.Footprint = { c_Format, m_Width, m_Height, 1, s_Pitch };
    Transition(s_Target, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    m_List->CopyTextureRegion(&s_To, 0, 0, 0, &s_From, nullptr);
    Transition(s_Target, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    Submit();
    WaitForGpu();

    Image s_Image { m_Width, m_Height };
    s_Image.m_Rgba.resize(static_cast<size_t>(m_Width) * m_Height * 4);
    uint8_t* s_Data = nullptr;
    Check(s_Buffer->Map(0, nullptr, reinterpret_cast<void**>(&s_Data)), "Map");

    for (UINT y = 0; y < m_Height; ++y) {
        memcpy(&s_Image.m_Rgba[static_cast<size_t>(y) * m_Width * 4], s_Data + static_cast<size_t>(y) * s_Pitch, m_Width * 4);
    }

    s_Buffer->Unmap(0, nullptr);
    return s_Image;
}

ImTextureID Gpu::CreateTexture(const Image& p_Image) {
    const D3D12_HEAP_PROPERTIES s_Heap { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC s_Desc {};
    s_Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    s_Desc.Width = p_Image.m_Width;
    s_Desc.Height = p_Image.m_Height;
    s_Desc.DepthOrArraySize = 1;
    s_Desc.MipLevels = 1;
    s_Desc.Format = c_Format;
    s_Desc.SampleDesc.Count = 1;
    ComPtr<ID3D12Resource> s_Texture;
    Check(m_Device->CreateCommittedResource(
        &s_Heap, D3D12_HEAP_FLAG_NONE, &s_Desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&s_Texture)
    ), "Texture");

    const UINT s_Pitch = RowPitch(p_Image.m_Width);
    const auto s_Upload = CreateBuffer(
        static_cast<UINT64>(s_Pitch) * p_Image.m_Height, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ
    );
    uint8_t* s_Data = nullptr;
    Check(s_Upload->Map(0, nullptr, reinterpret_cast<void**>(&s_Data)), "Map");

    for (UINT y = 0; y < p_Image.m_Height; ++y) {
        memcpy(
            s_Data + static_cast<size_t>(y) * s_Pitch, &p_Image.m_Rgba[static_cast<size_t>(y) * p_Image.m_Width * 4],
            p_Image.m_Width * 4
        );
    }

    s_Upload->Unmap(0, nullptr);
    WaitForGpu();
    m_Allocators[0]->Reset();
    m_List->Reset(m_Allocators[0].Get(), nullptr);

    D3D12_TEXTURE_COPY_LOCATION s_From { s_Upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    s_From.PlacedFootprint.Footprint = { c_Format, p_Image.m_Width, p_Image.m_Height, 1, s_Pitch };
    D3D12_TEXTURE_COPY_LOCATION s_To { s_Texture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    m_List->CopyTextureRegion(&s_To, 0, 0, 0, &s_From, nullptr);
    Transition(s_Texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Submit();
    WaitForGpu();

    const UINT s_Size = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const UINT s_Index = m_FreeDescriptors.back();
    m_FreeDescriptors.pop_back();
    m_Device->CreateShaderResourceView(s_Texture.Get(), nullptr, {
        m_TextureHeap->GetCPUDescriptorHandleForHeapStart().ptr + static_cast<SIZE_T>(s_Index) * s_Size
    });
    m_Textures.push_back(s_Texture);

    return m_TextureHeap->GetGPUDescriptorHandleForHeapStart().ptr + static_cast<UINT64>(s_Index) * s_Size;
}
