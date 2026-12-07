#include "graphics/d3d.h"

#include <cassert>

#include "graphics/d3dutils.h"
#include "system/log.h"

#include <d3d12.h>
#include <dxgi1_6.h>

static void onDebugLayerMessage(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID,
                                LPCSTR description, void*)
{
    if (severity == D3D12_MESSAGE_SEVERITY_CORRUPTION || severity == D3D12_MESSAGE_SEVERITY_ERROR)
    {
        logError("[D3D12] {}", description);
    }
    else if (severity == D3D12_MESSAGE_SEVERITY_WARNING)
    {
        logWarning("[D3D12] {}", description);
    }
    else
    {
        logInfo("[D3D12] {}", description);
    }
}

static void waitForFenceValue(Device& device, uint64_t value)
{
    if (device.m_fence->GetCompletedValue() < value)
    {
        CHECK_HR(device.m_fence->SetEventOnCompletion(value, device.m_fenceEvent));
        WaitForSingleObject(device.m_fenceEvent, INFINITE);
    }
}

static void createBackBuffers(Device& device)
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = device.m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    for (int i = 0; i < BACK_BUFFER_COUNT; i++)
    {
        CHECK_HR(device.m_swapChain->GetBuffer(i, IID_PPV_ARGS(&device.m_backBuffers[i])));
        device.m_device->CreateRenderTargetView(device.m_backBuffers[i].Get(), nullptr, rtvHandle);
        setName(device.m_backBuffers[i].Get(), std::format("Back Buffer {}", i));
        rtvHandle.ptr += device.m_rtvHandleIncrementSize;
    }
}

Device::~Device()
{
    CloseHandle(m_fenceEvent);
    if (m_debugCallbackCookie != 0)
    {
        m_infoQueue->UnregisterMessageCallback(m_debugCallbackCookie);
    }
}

void createDevice(HWND windowHandle, int width, int height, Device& outDevice)
{
    UINT factoryFlags = 0;
    SPONZA_DEBUG_ONLY(factoryFlags |= DXGI_CREATE_FACTORY_DEBUG);
    CHECK_HR(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&outDevice.m_factory)));

    ComPtr<IDXGIAdapter1> adapter;
    CHECK_HR(outDevice.m_factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                             IID_PPV_ARGS(&adapter)));

    DXGI_ADAPTER_DESC1 adapterDesc = {};
    CHECK_HR(adapter->GetDesc1(&adapterDesc));
    logInfo("GPU: {} ({} MB video memory)", toUtf8(adapterDesc.Description),
            adapterDesc.DedicatedVideoMemory / (1024 * 1024));

#if defined(SPONZA_DEBUG)
    ComPtr<ID3D12Debug1> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
    {
        debug->EnableDebugLayer();
        // debug->SetEnableGPUBasedValidation(TRUE); // NOTE(sbalse): Commenting this out since it increases startup time a bit
        logInfo("D3D12 debug layer has been enabled");
    }
    else
    {
        logWarning("D3D12 debug layer is not available");
    }
#endif // SPONZA_DEBUG

    // NOTE(sbalse): The Device is a virtual representation of the GPU
    CHECK_HR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&outDevice.m_device)));
    setName(outDevice.m_device.Get(), "Device");

#if defined(SPONZA_DEBUG)
    DWORD debugCallbackCookie = 0;

    // NOTE(sbalse): Route debug layer messages to our logs and break in the debugger on errors
    if (SUCCEEDED(outDevice.m_device.As(&outDevice.m_infoQueue)))
    {
        outDevice.m_infoQueue->RegisterMessageCallback(
            onDebugLayerMessage,
            D3D12_MESSAGE_CALLBACK_FLAG_NONE,
            nullptr,
            &debugCallbackCookie);

        if (IsDebuggerPresent())
        {
            outDevice.m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
            outDevice.m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
        }
    }
    else
    {
        logInfo("ID3D12InfoQueue1 is not available; debug layer messages will only appear in the VS output window");
    }
#endif // SPONZA_DEBUG

    // NOTE(sbalse): The command queue decides which order the command lists should execute in
    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    CHECK_HR(outDevice.m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&outDevice.m_commandQueue)));
    setName(outDevice.m_commandQueue.Get(), "Direct Command Queue");

    // Command allocators for each frame context
    for (int i = 0; i < FRAMES_IN_FLIGHT; i++)
    {
        Frame_Context& currentFrameContext = outDevice.m_frames[i];
        CHECK_HR(outDevice.m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                IID_PPV_ARGS(&currentFrameContext.m_commandAllocator)));
        setName(currentFrameContext.m_commandAllocator.Get(), std::format("Command Allocator {}", i));
    }

    // NOTE(sbalse): Command list is used to store a list of commands that we want to execute on the GPU
    CHECK_HR(outDevice.m_device->CreateCommandList(
        0,
        D3D12_COMMAND_LIST_TYPE_DIRECT,
        outDevice.m_frames[0].m_commandAllocator.Get(),
        nullptr,
        IID_PPV_ARGS(&outDevice.m_commandList)));
    setName(outDevice.m_commandList.Get(), "Direct Command List");
    CHECK_HR(outDevice.m_commandList->Close()); // Start out closed

    // Swap chain
    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};
    swapChainDesc.Width = width;
    swapChainDesc.Height = height;
    swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDesc.Stereo = FALSE;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.SampleDesc.Quality = 0;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.BufferCount = BACK_BUFFER_COUNT;
    swapChainDesc.Scaling = DXGI_SCALING_NONE;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.Flags = 0;

    ComPtr<IDXGISwapChain1> swapChain1 = nullptr;
    CHECK_HR(outDevice.m_factory->CreateSwapChainForHwnd(outDevice.m_commandQueue.Get(),
                                                         windowHandle, &swapChainDesc,
                                                         nullptr, nullptr, &swapChain1));

    CHECK_HR(outDevice.m_factory->MakeWindowAssociation(windowHandle, DXGI_MWA_NO_ALT_ENTER));

    // Upgrade to IDXGISwapChain3
    CHECK_HR(swapChain1.As(&outDevice.m_swapChain));
    setName(outDevice.m_swapChain.Get(), "SwapChain");

    // NOTE(sbalse): Fence is used to synchronize the CPU with the GPU, so they don't touch the same memory at
    // the same time.
    CHECK_HR(outDevice.m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&outDevice.m_fence)));
    setName(outDevice.m_fence.Get(), "Fence");

    // NOTE(sbalse): Win32 Events are used as the link between CPU fence and GPU fence
    outDevice.m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    assert(outDevice.m_fenceEvent && "Failed to create a Win32 Event for fence");

    // Heap for RTV
    // NOTE(sbalse): Descriptor Heap to store Render Target Views.
    // A descriptor is a block of data that tells the GPU how to interpret resource memory. A descriptor heap
    // is an array of descriptors.
    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = {};
    // NOTE(sbalse): We have the same no. of RTVs as the number of back buffers in our swapchain.
    rtvHeapDesc.NumDescriptors = BACK_BUFFER_COUNT;
    rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    CHECK_HR(outDevice.m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&outDevice.m_rtvHeap)));
    setName(outDevice.m_rtvHeap.Get(), "Render Target View Heap");

    outDevice.m_rtvHandleIncrementSize = outDevice.m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    createBackBuffers(outDevice);
}

ID3D12GraphicsCommandList* beginFrame(Device& device)
{
    Frame_Context& frame = device.m_frames[device.m_currentFrameIndex];

    waitForFenceValue(device, frame.m_fenceValue);

    CHECK_HR(frame.m_commandAllocator->Reset());
    CHECK_HR(device.m_commandList->Reset(frame.m_commandAllocator.Get(), nullptr));

    device.m_currentBackBufferIndex = device.m_swapChain->GetCurrentBackBufferIndex();

    return device.m_commandList.Get();
}

void endFrame(Device& device)
{
    CHECK_HR(device.m_commandList->Close());
    ID3D12CommandList* lists[] = { device.m_commandList.Get() };
    device.m_commandQueue->ExecuteCommandLists(1, lists);

    const HRESULT presentResult = device.m_swapChain->Present(1, 0);
    if (presentResult == DXGI_ERROR_DEVICE_REMOVED || presentResult == DXGI_ERROR_DEVICE_RESET)
    {
        logError("Device removed, reason: 0x{:08X}", static_cast<uint32_t>(device.m_device->GetDeviceRemovedReason()));
    }

    CHECK_HR(presentResult);

    const uint64_t fenceValue = device.m_nextFenceValue;
    device.m_nextFenceValue += 1;

    CHECK_HR(device.m_commandQueue->Signal(device.m_fence.Get(), fenceValue));

    device.m_frames[device.m_currentFrameIndex].m_fenceValue = fenceValue;
    device.m_currentFrameIndex = (device.m_currentFrameIndex + 1) % FRAMES_IN_FLIGHT;
}

void resizeBackBuffers(Device& device, int newWidth, int newHeight)
{
    // Release back buffers before resizing
    for (int i = 0; i < BACK_BUFFER_COUNT; i++)
    {
        device.m_backBuffers[i].Reset();
    }

    CHECK_HR(device.m_swapChain->ResizeBuffers(BACK_BUFFER_COUNT, newWidth, newHeight, DXGI_FORMAT_UNKNOWN, 0));

    createBackBuffers(device);
}

D3D12_CPU_DESCRIPTOR_HANDLE getCurrentBackBufferHandle(const Device& device)
{
    D3D12_CPU_DESCRIPTOR_HANDLE result = device.m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    result.ptr += static_cast<SIZE_T>(device.m_currentBackBufferIndex) * device.m_rtvHandleIncrementSize;
    return result;
}

void waitForGpuIdle(Device& device)
{
    const uint64_t fenceValue = device.m_nextFenceValue;
    device.m_nextFenceValue++;
    CHECK_HR(device.m_commandQueue->Signal(device.m_fence.Get(), fenceValue));
    waitForFenceValue(device, fenceValue);
}
