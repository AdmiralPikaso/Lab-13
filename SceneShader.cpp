#include "SceneShader.h"

#include <windows.h>
#include <GL/gl.h>

#include <stdexcept>
#include <string>

namespace
{
constexpr const char* vertexSource = R"(
#version 120
varying vec2 uv;
varying vec3 normal;

void main()
{
    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;
    uv = gl_MultiTexCoord0.xy;
    normal = gl_NormalMatrix * gl_Normal;
}
)";

constexpr const char* fragmentSource = R"(
#version 120
uniform sampler2D modelTexture;
varying vec2 uv;
varying vec3 normal;

void main()
{
    vec3 color = texture2D(modelTexture, uv).rgb;
    vec3 light = normalize(vec3(-0.4, 0.8, 1.0));
    float diffuse = max(dot(normalize(normal), light), 0.0);
    gl_FragColor = vec4(color * (0.50 + 0.65 * diffuse), 1.0);
}
)";

// Windows gl.h содержит только OpenGL 1.1. Функции GLSL получаем из драйвера.
template<typename Function>
Function* loadGL(const char* name)
{
    auto address = wglGetProcAddress(name);
    if (!address)
        throw std::runtime_error(std::string("OpenGL 2.1 required: ") + name);
    return reinterpret_cast<Function*>(address);
}

void attachShader(GLuint program, GLenum type, const char* source)
{
    const auto create = loadGL<GLuint(GLenum)>("glCreateShader");
    const auto setSource = loadGL<void(GLuint, GLsizei, const char**, const GLint*)>("glShaderSource");
    const auto compile = loadGL<void(GLuint)>("glCompileShader");
    const auto attach = loadGL<void(GLuint, GLuint)>("glAttachShader");
    const auto deleteShader = loadGL<void(GLuint)>("glDeleteShader");
    const auto getStatus = loadGL<void(GLuint, GLenum, GLint*)>("glGetShaderiv");
    const auto getLog = loadGL<void(GLuint, GLsizei, GLsizei*, char*)>("glGetShaderInfoLog");

    const GLuint shader = create(type);
    setSource(shader, 1, &source, nullptr);
    compile(shader);
    constexpr GLenum compileStatus = 0x8B81;
    GLint success = 0;
    getStatus(shader, compileStatus, &success);
    if (!success)
    {
        char log[1024]{};
        getLog(shader, sizeof(log), nullptr, log);
        deleteShader(shader);
        throw std::runtime_error(std::string("Shader compilation failed: ") + log);
    }
    attach(program, shader);
    deleteShader(shader);
}
}

void useSceneShader()
{
    const auto create = loadGL<GLuint()>("glCreateProgram");
    const auto link = loadGL<void(GLuint)>("glLinkProgram");
    const auto getStatus = loadGL<void(GLuint, GLenum, GLint*)>("glGetProgramiv");
    const auto getLog = loadGL<void(GLuint, GLsizei, GLsizei*, char*)>("glGetProgramInfoLog");
    const auto use = loadGL<void(GLuint)>("glUseProgram");
    const auto deleteProgram = loadGL<void(GLuint)>("glDeleteProgram");

    constexpr GLenum vertexShader = 0x8B31;
    constexpr GLenum fragmentShader = 0x8B30;
    constexpr GLenum linkStatus = 0x8B82;
    const GLuint program = create();
    attachShader(program, vertexShader, vertexSource);
    attachShader(program, fragmentShader, fragmentSource);
    link(program);
    GLint success = 0;
    getStatus(program, linkStatus, &success);
    if (!success)
    {
        char log[1024]{};
        getLog(program, sizeof(log), nullptr, log);
        deleteProgram(program);
        throw std::runtime_error(std::string("Shader link failed: ") + log);
    }
    use(program);
    // Активная программа останется доступной до закрытия контекста.
    deleteProgram(program);
}
