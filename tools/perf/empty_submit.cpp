// What the SDK's ImGui renderer costs per present when it has nothing to draw: the same D3D12 calls as
// ImGuiRenderer::OnPresent (reset, two barriers, bind, close, execute), timed on the CPU, plus the GPU's own time.
// A frame here also has one "game" list with a clear, so the queue isn't idle. No swap chain: a texture stands in for
// the back buffer.
#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <vector>
using Microsoft::WRL::ComPtr;
#define OK(x) do { HRESULT h = (x); if (FAILED(h)) { printf("line %d: 0x%08lx\n", __LINE__, h); return 1; } } while (0)

int main() {
    ComPtr<IDXGIFactory4> s_Factory; OK(CreateDXGIFactory1(IID_PPV_ARGS(&s_Factory)));
    ComPtr<IDXGIAdapter1> s_Adapter; OK(s_Factory->EnumAdapters1(0, &s_Adapter));
    DXGI_ADAPTER_DESC1 s_Desc; s_Adapter->GetDesc1(&s_Desc);
    printf("%ls\n", s_Desc.Description);
    ComPtr<ID3D12Device> s_Device; OK(D3D12CreateDevice(s_Adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&s_Device)));
    D3D12_COMMAND_QUEUE_DESC s_QueueDesc {};
    ComPtr<ID3D12CommandQueue> s_Queue; OK(s_Device->CreateCommandQueue(&s_QueueDesc, IID_PPV_ARGS(&s_Queue)));
    D3D12_DESCRIPTOR_HEAP_DESC s_RtvDesc { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
    D3D12_DESCRIPTOR_HEAP_DESC s_SrvDesc { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
    ComPtr<ID3D12DescriptorHeap> s_Rtv, s_Srv;
    OK(s_Device->CreateDescriptorHeap(&s_RtvDesc, IID_PPV_ARGS(&s_Rtv)));
    OK(s_Device->CreateDescriptorHeap(&s_SrvDesc, IID_PPV_ARGS(&s_Srv)));
    D3D12_HEAP_PROPERTIES s_Heap { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC s_Texture { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 1920, 1080, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET };
    ComPtr<ID3D12Resource> s_Back;
    OK(s_Device->CreateCommittedResource(&s_Heap, D3D12_HEAP_FLAG_NONE, &s_Texture, D3D12_RESOURCE_STATE_PRESENT, nullptr, IID_PPV_ARGS(&s_Back)));
    const auto s_View = s_Rtv->GetCPUDescriptorHandleForHeapStart();
    s_Device->CreateRenderTargetView(s_Back.Get(), nullptr, s_View);

    constexpr int c_InFlight = 4;
    ComPtr<ID3D12CommandAllocator> s_GameAllocators[c_InFlight], s_UiAllocators[c_InFlight];
    UINT64 s_Fences[c_InFlight] = {};
    for (int i = 0; i < c_InFlight; ++i) {
        OK(s_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s_GameAllocators[i])));
        OK(s_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s_UiAllocators[i])));
    }
    ComPtr<ID3D12GraphicsCommandList> s_Game, s_Ui;
    OK(s_Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s_GameAllocators[0].Get(), nullptr, IID_PPV_ARGS(&s_Game)));
    OK(s_Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s_UiAllocators[0].Get(), nullptr, IID_PPV_ARGS(&s_Ui)));
    s_Game->Close(); s_Ui->Close();
    ComPtr<ID3D12Fence> s_Fence; OK(s_Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&s_Fence)));
    HANDLE s_Event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT64 s_Value = 0;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    LARGE_INTEGER s_Rate; QueryPerformanceFrequency(&s_Rate);
    const auto Barrier = [&](ID3D12GraphicsCommandList* p_List, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
        D3D12_RESOURCE_BARRIER s {}; s.Transition = { s_Back.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b };
        p_List->ResourceBarrier(1, &s);
    };

    for (int s_Round = 0; s_Round < 3; ++s_Round) {
        std::vector<double> s_Submit, s_Whole[2];
        for (int f = 0; f < 6000; ++f) {
            const int i = f % c_InFlight;
            const bool s_WithUi = f / 500 % 2 == 0;
            if (s_Fence->GetCompletedValue() < s_Fences[i]) { s_Fence->SetEventOnCompletion(s_Fences[i], s_Event); WaitForSingleObject(s_Event, INFINITE); }
            const float s_Color[4] = {};
            s_GameAllocators[i]->Reset(); s_Game->Reset(s_GameAllocators[i].Get(), nullptr);
            Barrier(s_Game.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
            s_Game->ClearRenderTargetView(s_View, s_Color, 0, nullptr);
            Barrier(s_Game.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
            s_Game->Close();
            ID3D12CommandList* s_GameLists[] = { s_Game.Get() }; s_Queue->ExecuteCommandLists(1, s_GameLists);
            if (s_WithUi) {
                LARGE_INTEGER a, b; QueryPerformanceCounter(&a);
                s_UiAllocators[i]->Reset(); s_Ui->Reset(s_UiAllocators[i].Get(), nullptr);
                Barrier(s_Ui.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
                s_Ui->OMSetRenderTargets(1, &s_View, FALSE, nullptr);
                ID3D12DescriptorHeap* s_Heaps[] = { s_Srv.Get() }; s_Ui->SetDescriptorHeaps(1, s_Heaps);
                Barrier(s_Ui.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
                s_Ui->Close();
                ID3D12CommandList* s_UiLists[] = { s_Ui.Get() }; s_Queue->ExecuteCommandLists(1, s_UiLists);
                QueryPerformanceCounter(&b);
                if (f % 500 > 50) s_Submit.push_back((b.QuadPart - a.QuadPart) * 1e6 / s_Rate.QuadPart);
            }
            s_Queue->Signal(s_Fence.Get(), s_Fences[i] = ++s_Value);
            static LARGE_INTEGER s_Last {}; LARGE_INTEGER s_Now; QueryPerformanceCounter(&s_Now);
            if (f % 500 > 50) s_Whole[s_WithUi].push_back((s_Now.QuadPart - s_Last.QuadPart) * 1e6 / s_Rate.QuadPart);
            s_Last = s_Now;
        }
        const auto At = [](std::vector<double>& v, double q) { std::sort(v.begin(), v.end()); return v[size_t(v.size() * q)]; };
        const auto Mean = [](const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return s / v.size(); };
        printf("empty UI submit, CPU: median %.1f us, p99 %.1f. Whole frame, GPU limited: %.1f us with it, %.1f without\n",
            At(s_Submit, 0.5), At(s_Submit, 0.99), Mean(s_Whole[1]), Mean(s_Whole[0]));
    }
}
