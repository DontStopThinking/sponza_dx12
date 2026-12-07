#pragma once

#include <array>

#include "graphics/d3dutils.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <windows.h>

constexpr int FRAMES_IN_FLIGHT = 2;
constexpr int BACK_BUFFER_COUNT = 2;

// NOTE(sbalse): Per-frame resources. We use this to be able to have multiple frames in flight so the CPU
// records frame N + 1 while the GPU is still running frame N. This way we reduce the CPU needing to
// constantly wait around for the GPU and vice versa.
struct Frame_Context
{
    ComPtr<ID3D12CommandAllocator> m_commandAllocator;
    UINT64 m_fenceValue{0};
};

struct Device
{
    ComPtr<IDXGIFactory6> m_factory;
    ComPtr<ID3D12Device> m_device;
    ComPtr<ID3D12CommandQueue> m_commandQueue;

    ComPtr<IDXGISwapChain3> m_swapChain;
    std::array<ComPtr<ID3D12Resource>, BACK_BUFFER_COUNT> m_backBuffers{};
    int m_currentBackBufferIndex{0}; // Do not modify from outside

    ComPtr<ID3D12DescriptorHeap> m_rtvHeap;
    uint32_t m_rtvHandleIncrementSize{0}; // Do not modify from outside

    ComPtr<ID3D12GraphicsCommandList> m_commandList;
    std::array<Frame_Context, FRAMES_IN_FLIGHT> m_frames{};
    int m_currentFrameIndex{0}; // Do not modify from outside

    ComPtr<ID3D12Fence> m_fence;
    HANDLE m_fenceEvent{nullptr};
    uint64_t m_nextFenceValue{1};

    SPONZA_DEBUG_ONLY(ComPtr<ID3D12InfoQueue1> m_infoQueue);
    SPONZA_DEBUG_ONLY(DWORD m_debugCallbackCookie{0});

    ~Device();
};

void createDevice(HWND windowHandle, int width, int height, Device& outDevice);
ID3D12GraphicsCommandList* beginFrame(Device& device);
void endFrame(Device& device);

void resizeBackBuffers(Device& device, int newWidth, int newHeight);
D3D12_CPU_DESCRIPTOR_HANDLE getCurrentBackBufferHandle(const Device& device);
void waitForGpuIdle(Device& device);
