#include "ModelAssets.h"
#include "SceneShader.h"

#define NOMINMAX
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
constexpr UINT_PTR animationTimer = 1;

std::filesystem::path assetsDirectory()
{
    std::wstring executable(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (length == 0 || length == executable.size())
        throw std::runtime_error("Cannot determine the executable path.");
    executable.resize(length);
    return std::filesystem::path(executable).parent_path() / "assets";
}

HGLRC createCoreContext(HDC dc)
{
    // Временный контекст нужен только для получения функции WGL.
    HGLRC temporary = wglCreateContext(dc);
    if (!temporary || !wglMakeCurrent(dc, temporary))
    {
        if (temporary)
            wglDeleteContext(temporary);
        throw std::runtime_error("Cannot initialize WGL.");
    }

    using CreateContext = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
    auto create = reinterpret_cast<CreateContext>(wglGetProcAddress("wglCreateContextAttribsARB"));
    constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091;
    constexpr int WGL_CONTEXT_MINOR_VERSION_ARB = 0x2092;
    constexpr int WGL_CONTEXT_PROFILE_MASK_ARB = 0x9126;
    constexpr int WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 0x0001;
    const int attributes[] = {
        WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
        WGL_CONTEXT_MINOR_VERSION_ARB, 3,
        WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
        0
    };
    HGLRC core = create ? create(dc, nullptr, attributes) : nullptr;
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(temporary);

    if (!core || !wglMakeCurrent(dc, core))
    {
        if (core)
            wglDeleteContext(core);
        throw std::runtime_error("OpenGL 3.3 Core Profile is required.");
    }
    return core;
}

struct GpuVertex
{
    std::array<float, 3> position;
    std::array<float, 2> uv;
    std::array<float, 3> normal;
};

class RenderModel
{
public:
    void upload(const lab13::ModelAsset& asset)
    {
        const auto& vertices = asset.vertices;
        std::vector<GpuVertex> mesh;
        mesh.reserve(vertices.size());
        float radiusSquared = 0.0f;
        for (std::size_t i = 0; i < vertices.size(); i += 3)
        {
            const auto& a = vertices[i].position;
            const auto& b = vertices[i + 1].position;
            const auto& c = vertices[i + 2].position;
            const std::array<float, 3> ab{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            const std::array<float, 3> ac{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const std::array<float, 3> normal{
                ab[1] * ac[2] - ab[2] * ac[1],
                ab[2] * ac[0] - ab[0] * ac[2],
                ab[0] * ac[1] - ab[1] * ac[0]
            };
            for (std::size_t corner = i; corner < i + 3; ++corner)
            {
                const auto& vertex = vertices[corner];
                const auto& p = vertex.position;
                radiusSquared = std::max(radiusSquared, p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                mesh.push_back({p, vertex.uv, normal});
            }
        }
        radius_ = std::max(std::sqrt(radiusSquared), 0.001f);
        vertexCount_ = static_cast<GLsizei>(mesh.size());

        glGenVertexArrays(1, &vao_);
        glBindVertexArray(vao_);
        glGenBuffers(1, &vbo_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glBufferData(GL_ARRAY_BUFFER, mesh.size() * sizeof(GpuVertex), mesh.data(), GL_STATIC_DRAW);

        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(GpuVertex), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GpuVertex),
                              reinterpret_cast<void*>(offsetof(GpuVertex, uv)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(GpuVertex),
                              reinterpret_cast<void*>(offsetof(GpuVertex, normal)));
        glBindVertexArray(0);

        glGenTextures(1, &texture_);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(asset.texture.width),
                     static_cast<GLsizei>(asset.texture.height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     asset.texture.pixels.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        if (glGetError() != GL_NO_ERROR)
            throw std::runtime_error("Cannot upload the model or texture to OpenGL.");
    }

    void draw(const SceneShader& shader, float x, float z, float size, float angle) const
    {
        const auto model = lab13::translate(x, 0.0f, z) * lab13::rotateY(angle) * lab13::scale(size / radius_);
        shader.setModel(model);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glBindVertexArray(vao_);
        glDrawArrays(GL_TRIANGLES, 0, vertexCount_);
    }

    void release() const
    {
        if (vao_)
            glDeleteVertexArrays(1, &vao_);
        if (vbo_)
            glDeleteBuffers(1, &vbo_);
        if (texture_)
            glDeleteTextures(1, &texture_);
    }

private:
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint texture_ = 0;
    GLsizei vertexCount_ = 0;
    float radius_ = 1.0f;
};

class Scene
{
public:
    ~Scene()
    {
        if (context_)
        {
            if (wglGetCurrentContext() == context_)
            {
                burger_.release();
                can_.release();
                shader_.release();
                wglMakeCurrent(nullptr, nullptr);
            }
            wglDeleteContext(context_);
        }
        if (dc_)
            ReleaseDC(window_, dc_);
        if (window_)
            DestroyWindow(window_);
    }

    int run(HINSTANCE instance, int showCommand)
    {
        WNDCLASSW type{};
        type.style = CS_OWNDC;
        type.lpfnWndProc = windowProc;
        type.hInstance = instance;
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        type.lpszClassName = L"Lab13Scene";
        if (!RegisterClassW(&type))
            throw std::runtime_error("Cannot register the window.");

        window_ = CreateWindowExW(0, type.lpszClassName, L"Лабораторная № 13 — Солнечная система", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 960, 720, nullptr, nullptr, instance, this);
        if (!window_)
            throw std::runtime_error("Cannot open the window.");
        initializeOpenGL();

        const auto assets = assetsDirectory();
        burger_.upload(lab13::loadModel(assets / "burger.obj", assets / "burger.png"));
        can_.upload(lab13::loadModel(assets / "coca-cola.obj", assets / "coca-cola.png"));
        startTime_ = std::chrono::steady_clock::now();
        if (!SetTimer(window_, animationTimer, 16, nullptr))
            throw std::runtime_error("Cannot start the animation timer.");
        ready_ = true;
        ShowWindow(window_, showCommand);
        UpdateWindow(window_);

        MSG message{};
        BOOL result;
        while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0)
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return result < 0 ? 1 : static_cast<int>(message.wParam);
    }

private:
    void initializeOpenGL()
    {
        dc_ = GetDC(window_);
        if (!dc_)
            throw std::runtime_error("Cannot get the window device context.");

        PIXELFORMATDESCRIPTOR format{};
        format.nSize = sizeof(format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        format.iPixelType = PFD_TYPE_RGBA;
        format.cColorBits = 32;
        format.cDepthBits = 24;
        const int chosen = ChoosePixelFormat(dc_, &format);
        if (!chosen || !SetPixelFormat(dc_, chosen, &format))
            throw std::runtime_error("Cannot set the OpenGL pixel format.");

        context_ = createCoreContext(dc_);
        if (!gladLoaderLoadGL() || !GLAD_GL_VERSION_3_3)
            throw std::runtime_error("Cannot load OpenGL 3.3.");

        GLint profile = 0, major = 0, minor = 0;
        glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (!(profile & GL_CONTEXT_CORE_PROFILE_BIT))
            throw std::runtime_error("OpenGL Core Profile is required.");

        const std::wstring title = L"Лабораторная № 13 — Солнечная система | OpenGL " +
            std::to_wstring(major) + L"." + std::to_wstring(minor) + L" Core | GLSL 330";
        SetWindowTextW(window_, title.c_str());

        glActiveTexture(GL_TEXTURE0);
        glClearColor(0.055f, 0.075f, 0.125f, 1.0f);
        glEnable(GL_DEPTH_TEST);
        shader_.initialize();
    }

    void drawScene(float time) const
    {
        burger_.draw(shader_, 0.0f, 0.0f, 1.25f, time * 24.0f);

        struct OrbitBody
        {
            float orbitRadius;
            float size;
            float orbitSpeed;
            float initialAngle;
            float spinSpeed;
        };
        constexpr OrbitBody bodies[] = {
            {1.81f, 0.44f,  0.72f, 0.0f,  95.0f},
            {2.67f, 0.36f, -0.55f, 2.1f, -75.0f},
            {3.51f, 0.42f,  0.43f, 4.0f,  68.0f},
            {4.31f, 0.32f, -0.34f, 1.1f, -110.0f},
            {5.07f, 0.38f,  0.28f, 5.2f,  60.0f},
        };
        for (const auto& body : bodies)
        {
            const double angle = static_cast<double>(body.initialAngle) +
                static_cast<double>(body.orbitSpeed) * time;
            const float x = static_cast<float>(std::cos(angle)) * body.orbitRadius;
            const float z = static_cast<float>(std::sin(angle)) * body.orbitRadius;
            can_.draw(shader_, x, z, body.size, time * body.spinSpeed);
        }
    }

    void draw() const
    {
        RECT area{};
        GetClientRect(window_, &area);
        const int width = area.right;
        const int height = area.bottom;
        if (!ready_ || width < 1 || height < 1)
            return;

        const float aspect = static_cast<float>(width) / height;
        const float orbitHeight = 5.07f * std::abs(std::sin(lab13::radians(pitch_))) + 0.48f;
        const float halfHeight = std::max({3.6f, orbitHeight, 5.55f / aspect}) / zoom_;
        const float halfWidth = halfHeight * aspect;
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const auto projection = lab13::ortho(halfWidth, halfHeight, 1.0f, 30.0f);
        const auto view = lab13::translate(0.0f, 0.0f, -9.0f) * lab13::rotateX(pitch_) * lab13::rotateY(yaw_);
        shader_.setCamera(view, projection);
        const float time = static_cast<float>(
            std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime_).count());
        drawScene(time);
        SwapBuffers(dc_);
    }

    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* scene = reinterpret_cast<Scene*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (scene)
            return scene->handleMessage(window, message, wParam, lParam);
        return DefWindowProcW(window, message, wParam, lParam);
    }

    LRESULT handleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_PAINT:
        {
            PAINTSTRUCT paint{};
            BeginPaint(window, &paint);
            draw();
            EndPaint(window, &paint);
            return 0;
        }
        case WM_SIZE:
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE)
            {
                PostQuitMessage(0);
                return 0;
            }
            break;
        case WM_TIMER:
            if (wParam == animationTimer)
            {
                InvalidateRect(window, nullptr, FALSE);
                UpdateWindow(window);
                return 0;
            }
            break;
        case WM_LBUTTONDOWN:
            SetCapture(window);
            lastMouse_ = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            return 0;
        case WM_LBUTTONUP:
            if (GetCapture() == window)
                ReleaseCapture();
            return 0;
        case WM_MOUSEMOVE:
            if (GetCapture() == window && (wParam & MK_LBUTTON))
            {
                const POINT mouse{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                yaw_ = std::fmod(yaw_ + static_cast<float>(mouse.x - lastMouse_.x) * 0.5f, 360.0f);
                pitch_ = std::clamp(pitch_ + static_cast<float>(mouse.y - lastMouse_.y) * 0.5f, -90.0f, 90.0f);
                lastMouse_ = mouse;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEWHEEL:
            zoom_ = std::clamp(zoom_ * std::pow(1.12f, static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) /
                                                       WHEEL_DELTA), 0.55f, 1.45f);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_CLOSE:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    HWND window_ = nullptr;
    HDC dc_ = nullptr;
    HGLRC context_ = nullptr;
    SceneShader shader_;
    RenderModel burger_;
    RenderModel can_;
    std::chrono::steady_clock::time_point startTime_ = std::chrono::steady_clock::now();
    bool ready_ = false;
    float yaw_ = 0.0f;
    float pitch_ = 36.0f;
    float zoom_ = 1.0f;
    POINT lastMouse_{};
};

void reportError(const char* message)
{
    const int size = MultiByteToWideChar(CP_UTF8, 0, message, -1, nullptr, 0);
    if (size <= 0)
    {
        MessageBoxW(nullptr, L"Не удалось открыть сцену.", L"Lab 13", MB_OK | MB_ICONERROR);
        return;
    }
    std::wstring text(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, message, -1, text.data(), size);
    MessageBoxW(nullptr, text.c_str(), L"Lab 13", MB_OK | MB_ICONERROR);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    try
    {
        Scene scene;
        return scene.run(instance, showCommand);
    }
    catch (const std::exception& error)
    {
        reportError(error.what());
        return 1;
    }
}
