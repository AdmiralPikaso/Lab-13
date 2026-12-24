#include "SceneShader.h"

#include <stdexcept>
#include <string>

namespace
{
constexpr const char* vertexSource = R"(#version 330 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 texCoord;
layout(location = 2) in vec3 normal;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

out vec2 uv;
out vec3 viewNormal;

void main()
{
    mat4 modelView = view * model;
    gl_Position = projection * modelView * vec4(position, 1.0);
    uv = texCoord;
    viewNormal = transpose(inverse(mat3(modelView))) * normal;
}
)";

constexpr const char* fragmentSource = R"(#version 330 core
in vec2 uv;
in vec3 viewNormal;
uniform sampler2D modelTexture;
out vec4 fragColor;

void main()
{
    vec3 color = texture(modelTexture, uv).rgb;
    vec3 light = normalize(vec3(-0.4, 0.8, 1.0));
    float diffuse = max(dot(normalize(viewNormal), light), 0.0);
    fragColor = vec4(color * (0.50 + 0.65 * diffuse), 1.0);
}
)";

void attachShader(GLuint program, GLenum type, const char* source)
{
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint success = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success)
    {
        char log[2048]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        glDeleteShader(shader);
        throw std::runtime_error(std::string("Shader compilation failed: ") + log);
    }
    glAttachShader(program, shader);
    glDeleteShader(shader);
}
}

void SceneShader::initialize()
{
    program_ = glCreateProgram();
    attachShader(program_, GL_VERTEX_SHADER, vertexSource);
    attachShader(program_, GL_FRAGMENT_SHADER, fragmentSource);
    glLinkProgram(program_);

    GLint success = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &success);
    if (!success)
    {
        char log[2048]{};
        glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
        throw std::runtime_error(std::string("Shader link failed: ") + log);
    }

    glUseProgram(program_);
    modelLocation_ = glGetUniformLocation(program_, "model");
    viewLocation_ = glGetUniformLocation(program_, "view");
    projectionLocation_ = glGetUniformLocation(program_, "projection");
    glUniform1i(glGetUniformLocation(program_, "modelTexture"), 0);
}

void SceneShader::setCamera(const lab13::Mat4& view, const lab13::Mat4& projection) const
{
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, view.values.data());
    glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, projection.values.data());
}

void SceneShader::setModel(const lab13::Mat4& model) const
{
    glUniformMatrix4fv(modelLocation_, 1, GL_FALSE, model.values.data());
}

void SceneShader::release() const
{
    if (program_)
    {
        glUseProgram(0);
        glDeleteProgram(program_);
    }
}
