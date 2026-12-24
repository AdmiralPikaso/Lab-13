#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace lab13
{
struct Vertex
{
    std::array<float, 3> position;
    std::array<float, 2> uv;
};

struct TextureImage
{
    std::uint32_t width;
    std::uint32_t height;
    // RGBA8, with the bottom row first. OBJ texture coordinates are unchanged.
    std::vector<std::uint8_t> pixels;
};

struct ModelAsset
{
    std::vector<Vertex> vertices; // Three consecutive vertices per triangle.
    TextureImage texture;
};

std::vector<Vertex> loadObj(const std::filesystem::path& path);
TextureImage loadTexture(const std::filesystem::path& path);
ModelAsset loadModel(const std::filesystem::path& objPath, const std::filesystem::path& texturePath);
}
