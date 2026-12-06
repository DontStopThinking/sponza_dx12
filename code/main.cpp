#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <print>
#include <string_view>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <windows.h>

#include "camera.h"
#include "system/d3dutils.h"
#include "system/log.h"
#include "system/mathutils.h"

struct Window_Context
{
    UINT m_width{0};
    UINT m_height{0};
    float m_aspectRatio{0.0f};
    bool resizePending{false};
    bool m_minimized{false};
    HWND m_handle{nullptr};

    inline void updateAspectRatio()
    {
        m_aspectRatio = static_cast<float>(m_width) / m_height;
    }
};

// NOTE(sbalse): This must match `cbuffer cb0` in shader.hlsl
struct Draw_Constants
{
    Mat4 m_mvp{};
};

struct App
{
    Window_Context m_window{};
};

static App g_app = {};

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

static void createRenderTargetViews(ID3D12Device* device, IDXGISwapChain3* swapChain,
                                    ID3D12DescriptorHeap* rtvHeap, UINT rtvHandleIncrementSize,
                                    ComPtr<ID3D12Resource>* renderTargets, UINT backBufferCount)
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < backBufferCount; i++)
    {
        CHECK_HR(swapChain->GetBuffer(i, IID_PPV_ARGS(&renderTargets[i])));
        device->CreateRenderTargetView(renderTargets[i].Get(), nullptr, rtvHandle);
        setName(renderTargets[i].Get(), std::format("Back Buffer {}", i));
        rtvHandle.ptr += rtvHandleIncrementSize;
    }
}

static void setBlendState(D3D12_BLEND_DESC& blendDesc)
{
    blendDesc = {};

    blendDesc.AlphaToCoverageEnable = FALSE;
    blendDesc.IndependentBlendEnable = FALSE;

    D3D12_RENDER_TARGET_BLEND_DESC defaultRenderTargetBlendDesc = {};
    defaultRenderTargetBlendDesc.BlendEnable = FALSE;
    defaultRenderTargetBlendDesc.LogicOpEnable = FALSE;
    defaultRenderTargetBlendDesc.SrcBlend = D3D12_BLEND_ONE;
    defaultRenderTargetBlendDesc.DestBlend = D3D12_BLEND_ZERO;
    defaultRenderTargetBlendDesc.BlendOp = D3D12_BLEND_OP_ADD;
    defaultRenderTargetBlendDesc.SrcBlendAlpha = D3D12_BLEND_ONE;
    defaultRenderTargetBlendDesc.DestBlendAlpha = D3D12_BLEND_ZERO;
    defaultRenderTargetBlendDesc.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    defaultRenderTargetBlendDesc.LogicOp = D3D12_LOGIC_OP_NOOP;
    defaultRenderTargetBlendDesc.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; i++)
    {
        blendDesc.RenderTarget[i] = defaultRenderTargetBlendDesc;
    }
}

static void setRasterizerState(D3D12_RASTERIZER_DESC& rasterizerDesc)
{
    rasterizerDesc = {};

    rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;
    rasterizerDesc.CullMode = D3D12_CULL_MODE_BACK;
    rasterizerDesc.FrontCounterClockwise = FALSE;
    rasterizerDesc.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
    rasterizerDesc.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
    rasterizerDesc.DepthClipEnable = TRUE;
    rasterizerDesc.MultisampleEnable = FALSE;
    rasterizerDesc.AntialiasedLineEnable = FALSE;
    rasterizerDesc.ForcedSampleCount = 0;
    rasterizerDesc.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
}

static void setDepthStencilState(D3D12_DEPTH_STENCIL_DESC& depthStencilDesc)
{
    depthStencilDesc = {};

    depthStencilDesc.DepthEnable = FALSE;
    depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_GREATER;

    depthStencilDesc.StencilEnable = FALSE;
    depthStencilDesc.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
    depthStencilDesc.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;

    depthStencilDesc.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
    depthStencilDesc.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
    depthStencilDesc.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
    depthStencilDesc.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;

    depthStencilDesc.BackFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
    depthStencilDesc.BackFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
    depthStencilDesc.BackFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
    depthStencilDesc.BackFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
}

static UINT64 signalGpu(ID3D12CommandQueue* commandQueue, ID3D12Fence* fence, UINT64& fenceValue)
{
    const UINT64 valueToWaitFor = ++fenceValue;
    // NOTE(sbalse): Add one more command to the end of the queue to write `currentFenceValue` into the fence
    CHECK_HR(commandQueue->Signal(fence, valueToWaitFor));
    return valueToWaitFor;
}

// NOTE(sbalse): Wait on the CPU for the GPU frame to finish
static void waitForFenceValue(ID3D12Fence* fence, UINT64 fenceValue, HANDLE fenceEvent)
{
    if (fence->GetCompletedValue() < fenceValue)
    {
        CHECK_HR(fence->SetEventOnCompletion(fenceValue, fenceEvent));
        WaitForSingleObject(fenceEvent, INFINITE);
    }
}

static void signalGpuAndWaitForFenceValue(ID3D12CommandQueue* commandQueue, ID3D12Fence* fence,
                                          UINT64& fenceValue, HANDLE fenceEvent)
{
    const UINT64 valueToWaitFor = signalGpu(commandQueue, fence, fenceValue);
    waitForFenceValue(fence, valueToWaitFor, fenceEvent);
}

static void createDebugConsole()
{
    // Reuse the console if launched from cmd, otherwise create a new one
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
    {
        AllocConsole();
    }

    FILE* fp = nullptr;
    freopen_s(&fp, "CONOUT$", "w", stdout);
    freopen_s(&fp, "CONOUT$", "w", stderr);
    // freopen_s(&fp, "CONIN$", "r", stderr); // NOTE(sbalse): Probably not ever using the debug console for input

    SetConsoleTitle(TEXT("Debug Console"));
}

static Input_State g_inputState = {};
static POINT g_savedCursorPos = {};

static LRESULT CALLBACK windowProc(HWND windowHandle, UINT message, WPARAM wParam, LPARAM lParam)
{
    LRESULT result = 0;

    switch (message)
    {
        case WM_KEYDOWN:
        {
            // ESCAPE to exit
            if (wParam == VK_ESCAPE)
            {
                PostQuitMessage(0);
                result = 0;
            }

            g_inputState.m_keysDown[wParam & 0xFF] = true;

        } break;

        case WM_KEYUP:
        {
            g_inputState.m_keysDown[wParam & 0xFF] = false;
        } break;

        case WM_RBUTTONDOWN:
        {
            g_inputState.m_rightMouseDown = true;
            GetCursorPos(&g_savedCursorPos);
            SetCapture(windowHandle);
            ShowCursor(FALSE);
        } break;

        case WM_RBUTTONUP:
        case WM_KILLFOCUS: // NOTE(sbalse): Can happen during alt+tab
        {
            if (g_inputState.m_rightMouseDown)
            {
                g_inputState.m_rightMouseDown = false;
                ReleaseCapture();
                SetCursorPos(g_savedCursorPos.x, g_savedCursorPos.y);
                ShowCursor(TRUE);
            }
            if (message == WM_KILLFOCUS)
            {
                std::memset(g_inputState.m_keysDown, 0, sizeof(g_inputState.m_keysDown));
            }
        } break;

        case WM_MOUSEWHEEL:
        {
            g_inputState.m_mouseWheelNotches += (static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA);
        } break;

        case WM_INPUT:
        {
            RAWINPUT raw = {};
            UINT size = sizeof(raw);
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));

            if (raw.header.dwType == RIM_TYPEMOUSE && !(raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
            {
                g_inputState.m_mouseDeltaX += static_cast<float>(raw.data.mouse.lLastX);
                g_inputState.m_mouseDeltaY += static_cast<float>(raw.data.mouse.lLastY);
            }

            result = DefWindowProc(windowHandle, message, wParam, lParam);
        } break;

        case WM_SIZE:
        {
            // NOTE(sbalse): We need to resize the D3D backbuffers, so we don't immediately resize here. We
            // set some flags and do the resizing before rendering.
            g_app.m_window.m_minimized = (wParam == SIZE_MINIMIZED);
            if (!g_app.m_window.m_minimized)
            {
                const UINT width = LOWORD(lParam);
                const UINT height = HIWORD(lParam);
                if (width != g_app.m_window.m_width || height != g_app.m_window.m_height)
                {
                    g_app.m_window.m_width = width;
                    g_app.m_window.m_height = height;
                    g_app.m_window.updateAspectRatio();
                    g_app.m_window.resizePending = true;
                }
            }
        } break;

        case WM_DESTROY:
        {
            PostQuitMessage(0);
            result = 0;
        } break;

        default:
        {
            result = DefWindowProc(windowHandle, message, wParam, lParam);
        } break;
    }

    return result;
}

static Window_Context createWindow(int width, int height)
{
    Window_Context result = {};

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const HINSTANCE instance = GetModuleHandleW(nullptr);

    WNDCLASSEX windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.lpszClassName = TEXT("SponzaD3D12Window");
    RegisterClassEx(&windowClass);

    RECT rect{0, 0, width, height};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    result.m_handle = CreateWindowEx(
        0,
        windowClass.lpszClassName,
        TEXT("Sponza DX12"),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rect.right - rect.left,
        rect.bottom - rect.top,
        nullptr,
        nullptr,
        instance,
        nullptr);

    assert(result.m_handle != nullptr && "CreateWindow failed");

    return result;
}

constexpr int INITIAL_WINDOW_WIDTH = 1600;
constexpr int INITIAL_WINDOW_HEIGHT = 900;
constexpr int FRAMES_IN_FLIGHT = 2;
constexpr int BACK_BUFFER_COUNT = 2;

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    createDebugConsole();

    g_app.m_window = createWindow(INITIAL_WINDOW_WIDTH, INITIAL_WINDOW_HEIGHT);

    // NOTE(sbalse): Register for raw mouse input
    RAWINPUTDEVICE mouseDevice = {};
    mouseDevice.usUsagePage = 0x01;
    mouseDevice.usUsage = 0x02;
    mouseDevice.hwndTarget = g_app.m_window.m_handle;
    const BOOL registered = RegisterRawInputDevices(&mouseDevice, 1, sizeof(mouseDevice));

    assert(registered && "RegisterRawInputDevices failed");

    ShowWindow(g_app.m_window.m_handle, showCommand);

    RECT clientRect = {};
    GetClientRect(g_app.m_window.m_handle, &clientRect);
    g_app.m_window.m_width = static_cast<UINT>(clientRect.right - clientRect.left);
    g_app.m_window.m_height = static_cast<UINT>(clientRect.bottom - clientRect.top);
    g_app.m_window.updateAspectRatio();

    ComPtr<IDXGIFactory6> factory;
    UINT factoryFlags = 0;
    SPONZA_DEBUG_ONLY(factoryFlags |= DXGI_CREATE_FACTORY_DEBUG);
    CHECK_HR(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&factory)));

    ComPtr<IDXGIAdapter1> adapter;
    CHECK_HR(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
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
    ComPtr<ID3D12Device> device;
    CHECK_HR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)));
    setName(device.Get(), "Device");

#if defined(SPONZA_DEBUG)
    DWORD debugCallbackCookie = 0;

    // NOTE(sbalse): Route debug layer messages to our logs and break in the debugger on errors
    ComPtr<ID3D12InfoQueue1> infoQueue;
    if (SUCCEEDED(device.As(&infoQueue)))
    {
        infoQueue->RegisterMessageCallback(
            onDebugLayerMessage,
            D3D12_MESSAGE_CALLBACK_FLAG_NONE,
            nullptr,
            &debugCallbackCookie);

        if (IsDebuggerPresent())
        {
            infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE);
            infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE);
        }
    }
    else
    {
        logInfo("ID3D12InfoQueue1 is not available; debug layer messages will only appear in the VS output window");
    }
#endif // SPONZA_DEBUG

    // NOTE(sbalse): The command queue decides which order the command lists should execute in
    ComPtr<ID3D12CommandQueue> commandQueue;
    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    CHECK_HR(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&commandQueue)));
    setName(commandQueue.Get(), "Direct Command Queue");

    Frame_Context frameContexts[FRAMES_IN_FLIGHT] = {};
    for (int i = 0; i < FRAMES_IN_FLIGHT; i++)
    {
        Frame_Context& currentFrameContext = frameContexts[i];
        CHECK_HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                IID_PPV_ARGS(&currentFrameContext.m_commandAllocator)));
        setName(currentFrameContext.m_commandAllocator.Get(), std::format("Command Allocator {}", i));
    }

    // NOTE(sbalse): Command list is used to store a list of commands that we want to execute on the GPU
    ComPtr<ID3D12GraphicsCommandList> commandList;
    CHECK_HR(device->CreateCommandList(
        0,
        D3D12_COMMAND_LIST_TYPE_DIRECT,
        frameContexts[0].m_commandAllocator.Get(),
        nullptr,
        IID_PPV_ARGS(&commandList)));
    setName(commandList.Get(), "Direct Command List");
    CHECK_HR(commandList->Close()); // Start out closed



    // Create swap chain
    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};
    swapChainDesc.Width = INITIAL_WINDOW_WIDTH;
    swapChainDesc.Height = INITIAL_WINDOW_HEIGHT;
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
    CHECK_HR(factory->CreateSwapChainForHwnd(
        commandQueue.Get(), g_app.m_window.m_handle, &swapChainDesc, nullptr, nullptr, &swapChain1));

    CHECK_HR(factory->MakeWindowAssociation(g_app.m_window.m_handle, DXGI_MWA_NO_ALT_ENTER));

    // Upgrade to IDXGISwapChain3
    ComPtr<IDXGISwapChain3> swapChain;
    CHECK_HR(swapChain1.As(&swapChain));
    setName(swapChain.Get(), "SwapChain");

    // NOTE(sbalse): Descriptor Heap to store Render Target Views.
    // A descriptor is a block of data that tells the GPU how to interpret resource memory. A descriptor heap
    // is an array of descriptors.
    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = {};
    // NOTE(sbalse): We have the same no. of RTVs as the number of back buffers in our swapchain.
    rtvHeapDesc.NumDescriptors = BACK_BUFFER_COUNT;
    rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    CHECK_HR(device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeap)));
    setName(rtvHeap.Get(), "Render Target View Heap");

    ComPtr<ID3D12Resource> renderTargets[BACK_BUFFER_COUNT];

    const UINT rtvHandleIncrementSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    createRenderTargetViews(device.Get(), swapChain.Get(), rtvHeap.Get(), rtvHandleIncrementSize,
                            renderTargets, BACK_BUFFER_COUNT);

    // NOTE(sbalse): Fence is used to synchronize the CPU with the GPU, so they don't touch the same memory at
    // the same time.
    ComPtr<ID3D12Fence> fence;
    UINT64 sharedFenceValue = 0; // NOTE(sbalse): This is the last number we asked the GPU to write into the fence
    CHECK_HR(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    setName(fence.Get(), "Fence");

    // NOTE(sbalse): Win32 Events are used as the link between CPU fence and GPU fence
    HANDLE fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    assert(fenceEvent && "Failed to create a Win32 Event for fence");

    // NOTE(sbalse): A root signature determines the type of data shaders should expect. A root parameter is
    // one entry in the root signature.
    // For our rotating triangle, we need only a single root parameter constant for our angle.
    D3D12_ROOT_PARAMETER1 rootParameters[1] = {};
    rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    // TODO(sbalse): I could create a "Draw_Constants" struct so that all constant buffer values are in a struct
    // and their size can be easily calculated.
    rootParameters[0].Constants.Num32BitValues = num32BitValues<Draw_Constants>();
    rootParameters[0].Constants.ShaderRegister = 0;
    rootParameters[0].Constants.RegisterSpace = 0;
    rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

    D3D12_VERSIONED_ROOT_SIGNATURE_DESC rootSignatureDesc = {};
    rootSignatureDesc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    rootSignatureDesc.Desc_1_1.NumParameters = ARRAY_COUNT(rootParameters);
    rootSignatureDesc.Desc_1_1.pParameters = rootParameters;
    rootSignatureDesc.Desc_1_1.NumStaticSamplers = 0;
    rootSignatureDesc.Desc_1_1.pStaticSamplers = nullptr;

    ComPtr<ID3DBlob> signatureBlob;
    {
        ComPtr<ID3DBlob> errorBlob;
        const HRESULT hr = D3D12SerializeVersionedRootSignature(&rootSignatureDesc, &signatureBlob, &errorBlob);
        if (FAILED(hr))
        {
            const std::string message = errorBlob
                ? std::string(static_cast<const char*>(errorBlob->GetBufferPointer()), errorBlob->GetBufferSize())
                : "";
            FATAL_ERROR(std::format("Root signature serialization failed: {}", message));
        }
    }

    ComPtr<ID3D12RootSignature> rootSignature;
    CHECK_HR(device->CreateRootSignature(
        0,
        signatureBlob->GetBufferPointer(),
        signatureBlob->GetBufferSize(),
        IID_PPV_ARGS(&rootSignature)));
    setName(rootSignature.Get(), "Root Signature");

    // Compile shaders
    logInfo("Compiling shaders...");
    ComPtr<ID3DBlob> vertexShader = compileShader("shaders/shader.hlsl", "VSMain", "vs_5_0");
    ComPtr<ID3DBlob> pixelShader = compileShader("shaders/shader.hlsl", "PSMain", "ps_5_0");

    logInfo("Shaders compiled successfully!");

    // Pipline state
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineStateDesc = {};
    pipelineStateDesc.pRootSignature = rootSignature.Get();
    pipelineStateDesc.VS.pShaderBytecode = vertexShader->GetBufferPointer();
    pipelineStateDesc.VS.BytecodeLength = vertexShader->GetBufferSize();
    pipelineStateDesc.PS.pShaderBytecode = pixelShader->GetBufferPointer();
    pipelineStateDesc.PS.BytecodeLength = pixelShader->GetBufferSize();
    pipelineStateDesc.SampleMask = UINT_MAX;
    pipelineStateDesc.InputLayout.pInputElementDescs = nullptr;
    pipelineStateDesc.InputLayout.NumElements = 0;
    pipelineStateDesc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    pipelineStateDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipelineStateDesc.NumRenderTargets = 1;
    pipelineStateDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pipelineStateDesc.SampleDesc.Count = 1;
    pipelineStateDesc.SampleDesc.Quality = 0;
    setBlendState(pipelineStateDesc.BlendState);
    setRasterizerState(pipelineStateDesc.RasterizerState);
    setDepthStencilState(pipelineStateDesc.DepthStencilState);

    ComPtr<ID3D12PipelineState> pipelineState;
    CHECK_HR(device->CreateGraphicsPipelineState(&pipelineStateDesc, IID_PPV_ARGS(&pipelineState)));
    setName(pipelineState.Get(), "Pipeline State");

    bool running = true;

    constexpr float ROTATION_SPEED = 1.0;
    float triangleAngle = 0;

    Camera camera = {};

    int frameIndex = 0;
    auto previousTime = std::chrono::steady_clock::now();

    // NOTE(sbalse): The main loop
    while (running)
    {
        g_inputState.m_mouseDeltaX = 0.0f;
        g_inputState.m_mouseDeltaY = 0.0f;
        g_inputState.m_mouseWheelNotches = 0.0f;

        MSG message = {};
        while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                running = false;
            }
            TranslateMessage(&message);
            DispatchMessage(&message);
        }

        if (!running)
        {
            break;
        }

        const auto now = std::chrono::steady_clock::now();
        const float frameSeconds = std::chrono::duration<float>(now - previousTime).count();
        const float deltaSeconds = std::min(frameSeconds, 0.1f);
        previousTime = now;

        cameraUpdate(camera, g_inputState, deltaSeconds);

        // NOTE(sbalse): Camera movement
        if (g_inputState.m_rightMouseDown)
        {
            // NOTE(sbalse): Lock mouse cursor
            SetCursorPos(g_savedCursorPos.x, g_savedCursorPos.y);
        }

        triangleAngle += ROTATION_SPEED * deltaSeconds;
        triangleAngle = std::fmod(triangleAngle, 2.0f * std::numbers::pi_v<float>);

        if (g_app.m_window.m_minimized)
        {
            WaitMessage();
            continue;
        }

        // NOTE(sbalse): Handle window resizing
        if (g_app.m_window.resizePending)
        {
            g_app.m_window.resizePending = false;

            // NOTE(sbalse): We must wait for the GPU to be done before resizing the backbuffers.
            signalGpuAndWaitForFenceValue(commandQueue.Get(), fence.Get(), sharedFenceValue, fenceEvent);

            // Release back buffers before resizing
            for (UINT i = 0; i < BACK_BUFFER_COUNT; i++)
            {
                renderTargets[i].Reset();
            }

            CHECK_HR(swapChain->ResizeBuffers(BACK_BUFFER_COUNT, g_app.m_window.m_width,
                                             g_app.m_window.m_height, DXGI_FORMAT_UNKNOWN,
                                             swapChainDesc.Flags));

            // Recreate the RTVs
            createRenderTargetViews(device.Get(), swapChain.Get(), rtvHeap.Get(), rtvHandleIncrementSize,
                                    renderTargets, BACK_BUFFER_COUNT);
        }

        Frame_Context& currentFrame = frameContexts[frameIndex];
        // NOTE(sbalse): Wait for the GPU to have reached this frame's fence value
        waitForFenceValue(fence.Get(), currentFrame.m_fenceValue, fenceEvent);

        // Record commands to draw a triangle
        CHECK_HR(currentFrame.m_commandAllocator->Reset());
        CHECK_HR(commandList->Reset(currentFrame.m_commandAllocator.Get(), nullptr));

        UINT backBufferIndex = swapChain->GetCurrentBackBufferIndex();

        {
            D3D12_RESOURCE_BARRIER barrier = {};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = renderTargets[backBufferIndex].Get();
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            commandList->ResourceBarrier(1, &barrier);
        }

        D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtvHandle.ptr += backBufferIndex * rtvHandleIncrementSize;

        // Clear the render target
        constexpr float CLEAR_COLOR[] = { 0.0f, 0.2f, 0.4f, 1.0f };
        commandList->ClearRenderTargetView(rtvHandle, CLEAR_COLOR, 0, nullptr);

        // Set viewport and scissor
        const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>(g_app.m_window.m_width),
                                          static_cast<float>(g_app.m_window.m_height), 0.0f, 1.0f };
        const D3D12_RECT scissorRect = { 0, 0, static_cast<LONG>(g_app.m_window.m_width),
                                         static_cast<LONG>(g_app.m_window.m_height) };
        commandList->RSSetViewports(1, &viewport);
        commandList->RSSetScissorRects(1, &scissorRect);

        commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);
        commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commandList->SetGraphicsRootSignature(rootSignature.Get());
        commandList->SetPipelineState(pipelineState.Get());

        const Mat4 model = mat4RotationZ(triangleAngle);

        const Draw_Constants drawConstants
        {
            .m_mvp = model * cameraViewProjectionMat(camera, g_app.m_window.m_aspectRatio)
        };

        const Mat4 mvp = model * cameraViewProjectionMat(camera, g_app.m_window.m_aspectRatio);

        commandList->SetGraphicsRoot32BitConstants(0, num32BitValues<Draw_Constants>(), &drawConstants, 0);

        // NOTE(sbalse): Draw Call
        commandList->DrawInstanced(3, 1, 0, 0);

        {
            D3D12_RESOURCE_BARRIER barrier = {};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = renderTargets[backBufferIndex].Get();
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            commandList->ResourceBarrier(1, &barrier);
        }

        CHECK_HR(commandList->Close());

        ID3D12CommandList* commandLists[] = { commandList.Get() };

        // NOTE(sbalse): This line is what sends the current frame's commands to the GPU queue
        commandQueue->ExecuteCommandLists(1, commandLists);

        CHECK_HR(swapChain->Present(1, 0));

        currentFrame.m_fenceValue = signalGpu(commandQueue.Get(), fence.Get(), sharedFenceValue);

        frameIndex = (frameIndex + 1) % FRAMES_IN_FLIGHT;
    }

    signalGpuAndWaitForFenceValue(commandQueue.Get(), fence.Get(), sharedFenceValue, fenceEvent);

    CloseHandle(fenceEvent);

    DestroyWindow(g_app.m_window.m_handle);

#if defined(SPONZA_DEBUG)
    ComPtr<ID3D12DebugDevice> debugDevice;
    if (SUCCEEDED(device.As(&debugDevice)))
    {
        debugDevice->ReportLiveDeviceObjects(D3D12_RLDO_DETAIL | D3D12_RLDO_IGNORE_INTERNAL);
    }

    if (debugCallbackCookie != 0)
    {
        infoQueue->UnregisterMessageCallback(debugCallbackCookie);
    }
#endif // SPONZA_DEBUG

    return 0;
}
