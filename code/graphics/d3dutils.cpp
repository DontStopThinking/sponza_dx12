#include "graphics/d3dutils.h"

#include <d3dcompiler.h>

std::wstring toWide(std::string_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    return result;
}

std::string toUtf8(std::wstring_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr,
                        nullptr);
    return result;
}

ComPtr<ID3DBlob> compileShader(std::string_view fileName, std::string_view entryPoint, std::string_view target)
{
    ComPtr<ID3DBlob> result;

    ComPtr<ID3DBlob> errors;
    UINT flags = 0;
#if defined(SPONZA_DEBUG)
    flags = (D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION);
#endif // SPONZA_DEBUG
    const HRESULT hr = D3DCompileFromFile(toWide(fileName).c_str(), nullptr, nullptr, entryPoint.data(),
                                          target.data(), flags, 0, &result, &errors);
    if (FAILED(hr))
    {
        const std::string message = errors
            ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize())
            : "";
        FATAL_ERROR(
            std::format("Shader \"{}\" compilation failed (HRESULT 0x{:08X}): {}", fileName,
                        static_cast<uint32_t>(hr),
                        message));
    }

    return result;
}
