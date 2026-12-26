#include "ModelAssets.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "third_party/stb_image.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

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
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input)
            throw std::runtime_error("cannot open texture");
        const std::streamoff length = input.tellg();
        if (length <= 0 || length > std::numeric_limits<int>::max())
            throw std::runtime_error("unsupported texture file size");

        std::vector<stbi_uc> encoded(static_cast<std::size_t>(length));
        if (!input.seekg(0) ||
            !input.read(reinterpret_cast<char*>(encoded.data()), static_cast<std::streamsize>(length)))
            throw std::runtime_error("cannot read texture");

        int width = 0;
        int height = 0;
        const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> rgba(
            stbi_load_from_memory(encoded.data(), static_cast<int>(length), &width, &height,
                                  nullptr, STBI_rgb_alpha),
            stbi_image_free);
        if (!rgba)
        {
            const char* reason = stbi_failure_reason();
            throw std::runtime_error(reason ? reason : "cannot decode texture");
        }

        const auto rows = static_cast<std::size_t>(height);
        const auto stride = static_cast<std::size_t>(width) * STBI_rgb_alpha;
        TextureImage result{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                            std::vector<std::uint8_t>(stride * rows)};
        for (std::size_t y = 0; y < rows; ++y)
        {
            std::copy_n(rgba.get() + (rows - 1 - y) * stride, stride,
                        result.pixels.data() + y * stride);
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
