#include "ModelAssets.h"

#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace
{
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
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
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

    void draw() const
    {
        glBindTexture(GL_TEXTURE_2D, texture_);
        glCallList(mesh_);
    }

    float radius() const { return radius_; }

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

class Preview
{
public:
    ~Preview()
    {
        if (context_)
        {
            if (wglGetCurrentContext() == context_)
            {
                for (const auto& model : models_)
                    model.release();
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
        type.lpszClassName = L"Lab13ModelPreview";
        if (!RegisterClassW(&type))
            throw std::runtime_error("Cannot register the preview window.");

        window_ = CreateWindowExW(0, type.lpszClassName, L"Lab 13", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, 960, 720, nullptr, nullptr, instance, this);
        if (!window_)
            throw std::runtime_error("Cannot open the preview window.");
        initializeOpenGL();

        const auto assets = assetsDirectory();
        models_[0].upload(lab13::loadModel(assets / "burger.obj", assets / "burger.png"));
        models_[1].upload(lab13::loadModel(assets / "coca-cola.obj", assets / "coca-cola.png"));
        ready_ = true;
        showModel(0);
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

        glClearColor(0.10f, 0.12f, 0.16f, 1.0f);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_NORMALIZE);
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        const GLfloat ambient[]{0.52f, 0.52f, 0.52f, 1.0f};
        const GLfloat diffuse[]{0.78f, 0.76f, 0.72f, 1.0f};
        const GLfloat direction[]{-0.4f, 0.8f, 1.0f, 0.0f};
        const GLfloat white[]{1.0f, 1.0f, 1.0f, 1.0f};
        glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
        glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
        glLightfv(GL_LIGHT0, GL_POSITION, direction);
        glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE, white);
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
        const double halfHeight = 0.36 * std::max(1.0, 1.0 / aspect);
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glFrustum(-halfHeight * aspect, halfHeight * aspect, -halfHeight, halfHeight, 1.0, 30.0);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glTranslatef(0.0f, 0.0f, -4.4f / zoom_);
        glRotatef(pitch_, 1.0f, 0.0f, 0.0f);
        glRotatef(yaw_, 0.0f, 1.0f, 0.0f);
        const auto& model = models_[selected_];
        const float scale = 1.0f / model.radius();
        glScalef(scale, scale, scale);
        model.draw();
        SwapBuffers(dc_);
    }

    void showModel(std::size_t index)
    {
        selected_ = index;
        yaw_ = index == 0 ? -18.0f : 0.0f;
        pitch_ = index == 0 ? 25.0f : 18.0f;
        zoom_ = 1.0f;
        std::wstring title = index == 0 ? L"Бургер" : L"Банка Coca-Cola";
        title += L" — 1 / 2: модель  |  ЛКМ: поворот  |  Колесо: масштаб";
        SetWindowTextW(window_, title.c_str());
        InvalidateRect(window_, nullptr, FALSE);
    }

    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* preview = reinterpret_cast<Preview*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (preview)
            return preview->handleMessage(window, message, wParam, lParam);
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
            switch (wParam)
            {
            case '1':
            case VK_NUMPAD1:
                showModel(0);
                return 0;
            case '2':
            case VK_NUMPAD2:
                showModel(1);
                return 0;
            case VK_TAB:
                showModel(1 - selected_);
                return 0;
            case VK_ESCAPE:
                PostQuitMessage(0);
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
    std::array<RenderModel, 2> models_;
    bool ready_ = false;
    std::size_t selected_ = 0;
    float yaw_ = 0.0f;
    float pitch_ = 0.0f;
    float zoom_ = 1.0f;
    POINT lastMouse_{};
};

void reportError(const char* message)
{
    const int size = MultiByteToWideChar(CP_UTF8, 0, message, -1, nullptr, 0);
    if (size <= 0)
    {
        MessageBoxW(nullptr, L"Не удалось открыть просмотр моделей.", L"Lab 13", MB_OK | MB_ICONERROR);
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
        Preview preview;
        return preview.run(instance, showCommand);
    }
    catch (const std::exception& error)
    {
        reportError(error.what());
        return 1;
    }
}
