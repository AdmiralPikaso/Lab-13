#include "ModelAssets.h"
#include "SceneShader.h"

#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>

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

class RenderModel
{
public:
    void upload(const lab13::ModelAsset& asset)
    {
        mesh_ = glGenLists(1);
        glGenTextures(1, &texture_);
        if (!mesh_ || !texture_)
            throw std::runtime_error("Cannot allocate the OpenGL model.");

        glBindTexture(GL_TEXTURE_2D, texture_);
        constexpr GLenum generateMipmap = 0x8191;
        glTexParameteri(GL_TEXTURE_2D, generateMipmap, GL_TRUE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        constexpr GLint clampToEdge = 0x812F;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clampToEdge);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clampToEdge);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, static_cast<GLsizei>(asset.texture.width),
                     static_cast<GLsizei>(asset.texture.height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     asset.texture.pixels.data());

        float radiusSquared = 0.0f;
        glNewList(mesh_, GL_COMPILE);
        glBegin(GL_TRIANGLES);
        const auto& vertices = asset.vertices;
        for (std::size_t i = 0; i < vertices.size(); i += 3)
        {
            const auto& a = vertices[i].position;
            const auto& b = vertices[i + 1].position;
            const auto& c = vertices[i + 2].position;
            const std::array<float, 3> ab{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
            const std::array<float, 3> ac{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            glNormal3f(ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2],
                       ab[0] * ac[1] - ab[1] * ac[0]);
            for (std::size_t corner = i; corner < i + 3; ++corner)
            {
                const auto& vertex = vertices[corner];
                const auto& p = vertex.position;
                radiusSquared = std::max(radiusSquared, p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                glTexCoord2fv(vertex.uv.data());
                glVertex3fv(p.data());
            }
        }
        glEnd();
        glEndList();
        radius_ = std::max(std::sqrt(radiusSquared), 0.001f);
        if (glGetError() != GL_NO_ERROR)
            throw std::runtime_error("Cannot upload the model or texture to OpenGL.");
    }

    void draw(float x, float z, float size, float angle) const
    {
        // У каждого экземпляра своё положение, поворот и размер.
        glPushMatrix();
        glTranslatef(x, 0.0f, z);
        glRotatef(angle, 0.0f, 1.0f, 0.0f);
        const float scale = size / radius_;
        glScalef(scale, scale, scale);
        glBindTexture(GL_TEXTURE_2D, texture_);
        glCallList(mesh_);
        glPopMatrix();
    }

    void release() const
    {
        if (mesh_)
            glDeleteLists(mesh_, 1);
        if (texture_)
            glDeleteTextures(1, &texture_);
    }

private:
    GLuint mesh_ = 0;
    GLuint texture_ = 0;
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

        context_ = wglCreateContext(dc_);
        if (!context_ || !wglMakeCurrent(dc_, context_))
            throw std::runtime_error("Cannot start OpenGL.");

        glClearColor(0.055f, 0.075f, 0.125f, 1.0f);
        glEnable(GL_DEPTH_TEST);
        useSceneShader();
    }

    void drawScene(float time) const
    {
        // Самый большой объект — бургер — в центре, он вращается вокруг оси Y.
        burger_.draw(0.0f, 0.0f, 1.25f, time * 24.0f);

        // Каждая банка — отдельная планета: свои размер, орбита, скорость и фаза.
        // Геометрия и текстура у всех банок общие (один RenderModel).
        struct OrbitBody
        {
            float orbitRadius; // радиус круговой орбиты в плоскости XZ
            float size;        // радиус экземпляра модели
            float orbitSpeed;  // угловая скорость, рад/с; знак задаёт направление
            float initialAngle;
            float spinSpeed;   // вращение вокруг собственной оси, град/с
        };
        // Радиусы соседних орбит отличаются больше суммы размеров соседних банок,
        // поэтому орбиты не пересекаются и банки не пролетают друг через друга.
        // Внутренняя орбита также не задевает бургер (его радиус 1.25).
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
            can_.draw(x, z, body.size, time * body.spinSpeed);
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

        const double aspect = static_cast<double>(width) / height;
        // Ортографическая камера сохраняет размер объектов при движении в глубину.
        // 5.55 — самый большой радиус орбиты (5.07) плюс размер внешней банки (0.38) с запасом.
        const double halfHeight = std::max(5.55, 5.55 / aspect) / zoom_;
        const double halfWidth = halfHeight * aspect;
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(-halfWidth, halfWidth, -halfHeight, halfHeight, 1.0, 30.0);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glTranslatef(0.0f, 0.0f, -9.0f);
        glRotatef(pitch_, 1.0f, 0.0f, 0.0f);
        glRotatef(yaw_, 0.0f, 1.0f, 0.0f);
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
