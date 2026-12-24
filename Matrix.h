#pragma once

#include <array>
#include <cmath>

namespace lab13
{
// OpenGL хранит матрицы по столбцам.
struct Mat4
{
    std::array<float, 16> values;

    Mat4 operator*(const Mat4& rhs) const
    {
        Mat4 result{};
        for (int col = 0; col < 4; ++col)
            for (int row = 0; row < 4; ++row)
                for (int k = 0; k < 4; ++k)
                    result.values[4 * col + row] += values[4 * k + row] * rhs.values[4 * col + k];
        return result;
    }
};

inline Mat4 translate(float x, float y, float z)
{
    return {{1, 0, 0, 0,
             0, 1, 0, 0,
             0, 0, 1, 0,
             x, y, z, 1}};
}

inline Mat4 scale(float s)
{
    return {{s, 0, 0, 0,
             0, s, 0, 0,
             0, 0, s, 0,
             0, 0, 0, 1}};
}

inline float radians(float degrees)
{
    return degrees * (3.14159265f / 180.0f);
}

inline Mat4 rotateX(float degrees)
{
    const float c = std::cos(radians(degrees));
    const float s = std::sin(radians(degrees));
    return {{1, 0, 0, 0,
             0, c, s, 0,
             0,-s, c, 0,
             0, 0, 0, 1}};
}

inline Mat4 rotateY(float degrees)
{
    const float c = std::cos(radians(degrees));
    const float s = std::sin(radians(degrees));
    return {{c, 0,-s, 0,
             0, 1, 0, 0,
             s, 0, c, 0,
             0, 0, 0, 1}};
}

inline Mat4 ortho(float halfWidth, float halfHeight, float nearPlane, float farPlane)
{
    const float depth = farPlane - nearPlane;
    return {{1 / halfWidth, 0, 0, 0,
             0, 1 / halfHeight, 0, 0,
             0, 0, -2 / depth, 0,
             0, 0, -(farPlane + nearPlane) / depth, 1}};
}
}
