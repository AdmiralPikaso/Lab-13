#pragma once

#include "Matrix.h"
#include <glad/gl.h>

class SceneShader
{
public:
    void initialize();
    void setCamera(const lab13::Mat4& view, const lab13::Mat4& projection) const;
    void setModel(const lab13::Mat4& model) const;
    void release() const;

private:
    GLuint program_ = 0;
    GLint modelLocation_ = -1;
    GLint viewLocation_ = -1;
    GLint projectionLocation_ = -1;
};
