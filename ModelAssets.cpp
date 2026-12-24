#include "ModelAssets.h"

#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace lab13
{
namespace
{
std::string displayPath(const std::filesystem::path& path)
{
    const auto utf8 = path.u8string();
    return {utf8.begin(), utf8.end()};
}

std::size_t objIndex(std::string_view token, std::size_t count)
{
    if (token.empty())
        throw std::runtime_error("missing OBJ index");
    long long value = 0;
    const auto end = token.data() + token.size();
    const auto result = std::from_chars(token.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value == 0)
        throw std::runtime_error("invalid OBJ index");

    const auto index = value < 0 ? static_cast<long long>(count) + value : value - 1;
    if (index < 0 || static_cast<std::size_t>(index) >= count)
        throw std::runtime_error("OBJ index out of range");
    return static_cast<std::size_t>(index);
}

using Microsoft::WRL::ComPtr;

void check(HRESULT result, const char* operation)
{
    if (FAILED(result))
    {
        std::ostringstream error;
        error << operation << " (HRESULT 0x" << std::hex << static_cast<unsigned long>(result) << ')';
        throw std::runtime_error(error.str());
    }
}

class ComScope
{
public:
    ComScope()
    {
        const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (result == RPC_E_CHANGED_MODE)
            return; // The calling thread already initialized COM in another apartment.
        check(result, "cannot initialize COM");
        initialized_ = true;
    }

    ~ComScope()
    {
        if (initialized_)
            CoUninitialize();
    }

    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    bool initialized_ = false;
};
}

std::vector<Vertex> loadObj(const std::filesystem::path& path)
{
    std::ifstream input(path);
    if (!input)
        throw std::runtime_error("cannot open OBJ: " + displayPath(path));

    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 2>> texCoords;
    std::vector<Vertex> vertices;
    std::vector<Vertex> face;
    std::istringstream row;
    row.imbue(std::locale::classic());

    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        const auto comment = line.find('#');
        if (comment != std::string::npos)
            line.resize(comment);
        row.clear();
        row.str(line);

        try
        {
            std::string kind;
            row >> kind;
            if (kind == "v")
            {
                std::array<float, 3> position;
                if (!(row >> position[0] >> position[1] >> position[2]) ||
                    !std::isfinite(position[0]) || !std::isfinite(position[1]) || !std::isfinite(position[2]))
                    throw std::runtime_error("expected three finite position coordinates");
                positions.push_back(position);
            }
            else if (kind == "vt")
            {
                std::array<float, 2> uv;
                if (!(row >> uv[0] >> uv[1]) || !std::isfinite(uv[0]) || !std::isfinite(uv[1]))
                    throw std::runtime_error("expected two finite UV coordinates");
                texCoords.push_back(uv);
            }
            else if (kind == "f")
            {
                face.clear();
                std::string corner;
                while (row >> corner)
                {
                    const std::string_view indices(corner);
                    const auto firstSlash = indices.find('/');
                    if (firstSlash == std::string_view::npos)
                        throw std::runtime_error("face corner needs a texture index");
                    const auto uvStart = firstSlash + 1;
                    const auto secondSlash = indices.find('/', uvStart);
                    const auto uvLength = secondSlash == std::string_view::npos
                        ? std::string_view::npos : secondSlash - uvStart;
                    const auto position = objIndex(indices.substr(0, firstSlash), positions.size());
                    const auto uv = objIndex(indices.substr(uvStart, uvLength), texCoords.size());
                    face.push_back({positions[position], texCoords[uv]});
                }
                if (face.size() < 3)
                    throw std::runtime_error("face needs at least three corners");
                for (std::size_t i = 1; i + 1 < face.size(); ++i)
                    vertices.insert(vertices.end(), {face[0], face[i], face[i + 1]});
            }
        }
        catch (const std::runtime_error& error)
        {
            throw std::runtime_error(displayPath(path) + ":" + std::to_string(lineNumber) + ": " + error.what());
        }
    }
    if (input.bad())
        throw std::runtime_error("cannot read OBJ: " + displayPath(path));
    if (vertices.empty())
        throw std::runtime_error("OBJ contains no textured faces: " + displayPath(path));
    return vertices;
}

TextureImage loadTexture(const std::filesystem::path& path)
{
    try
    {
        const ComScope com;
        ComPtr<IWICImagingFactory> factory;
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(factory.GetAddressOf())), "cannot create image factory");

        ComPtr<IWICBitmapDecoder> decoder;
        check(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                 WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf()),
              "cannot open texture");
        ComPtr<IWICBitmapFrameDecode> frame;
        check(decoder->GetFrame(0, frame.GetAddressOf()), "cannot read texture frame");

        ComPtr<IWICFormatConverter> rgba;
        check(factory->CreateFormatConverter(rgba.GetAddressOf()), "cannot create texture converter");
        check(rgba->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                               nullptr, 0.0, WICBitmapPaletteTypeCustom), "cannot convert texture to RGBA");

        UINT width = 0;
        UINT height = 0;
        check(rgba->GetSize(&width, &height), "cannot read texture dimensions");
        constexpr auto maxBuffer = std::numeric_limits<UINT>::max();
        if (width == 0 || height == 0 || width > maxBuffer / 4 || height > maxBuffer / (width * 4))
            throw std::runtime_error("unsupported texture dimensions");

        const UINT stride = width * 4;
        const UINT size = stride * height;
        TextureImage result{width, height, std::vector<std::uint8_t>(size)};
        check(rgba->CopyPixels(nullptr, stride, size, result.pixels.data()), "cannot decode texture pixels");
        for (UINT y = 0; y < height / 2; ++y)
        {
            auto top = result.pixels.begin() + static_cast<std::size_t>(y) * stride;
            auto bottom = result.pixels.begin() + static_cast<std::size_t>(height - 1 - y) * stride;
            std::swap_ranges(top, top + stride, bottom);
        }
        return result;
    }
    catch (const std::runtime_error& error)
    {
        throw std::runtime_error(displayPath(path) + ": " + error.what());
    }
}

ModelAsset loadModel(const std::filesystem::path& objPath, const std::filesystem::path& texturePath)
{
    return {loadObj(objPath), loadTexture(texturePath)};
}
}
