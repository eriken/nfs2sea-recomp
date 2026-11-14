#include <lib/winapp.h>
#include <lib/window.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <lib/library.h>
#include <winapi/glide2x.h>
#include <SDL3/SDL_opengl.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace win32 {
struct RendererTestAccess {
    static std::array<unsigned char, 4> read(Renderer& r, bool presented) {
        r.setCurrent();
        auto gen = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glGenFramebuffers"));
        auto bind = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
        auto attach = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(SDL_GL_GetProcAddress("glFramebufferTexture2D"));
        auto remove = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteFramebuffers"));
        GLuint output = 0, fbo = 0;
        glGenTextures(1, &output);
        glBindTexture(GL_TEXTURE_2D, output);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 96, 72, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gen(1, &fbo); bind(GL_FRAMEBUFFER, fbo);
        attach(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, presented ? output : r.m_texture, 0);
        glReadBuffer(GL_COLOR_ATTACHMENT0); glDrawBuffer(GL_COLOR_ATTACHMENT0);
        if (presented) r.drawPresentation(96, 72);
        std::array<unsigned char, 4> pixel{};
        glReadPixels(presented ? 48 : r.getRenderWidth()/2, presented ? 36 : r.getRenderHeight()/2,
                     1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
        if (glGetError() != GL_NO_ERROR) std::abort();
        bind(GL_FRAMEBUFFER, 0); remove(1, &fbo); glDeleteTextures(1, &output);
        r.clearCurrent();
        return pixel;
    }
};
}
struct App : win32::WinApplication {
    App() : WinApplication("brightness-test", 0x400000, {{nullptr, 0x400000, 0x4000}}) {}
};
int main() {
    SDL_setenv_unsafe("NFS2SEA_FULLSCREEN", "0", 1);
    SDL_setenv_unsafe("NFS2SEA_WIDESCREEN", "0", 1);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) return 1;
    int failures = 0;
    {
        App app;
        auto gamma = [&](float value) {
            x86::CPU cpu{}; cpu.esp = 0x402000;
            app.getMemory<float>(cpu.esp + 4) = value;
            auto method = (*win32::glide2x::s_glide2xRegistry)["_grGammaCorrectionValue@4"].second;
            if (!method) std::abort();
            method(&app, cpu);
        };
        // Gamma can arrive before either rendering context exists.
        gamma(1.f);
        win32::Window window("Brightness regression", 0, 0, 320, 240);
        win32::Renderer renderer(&app, &window);
        renderer.setVideoMode(640, 480, 16);
        auto verify = [&](win32::Renderer& r, const char* name, float correction) {
            const auto source = win32::RendererTestAccess::read(r, false);
            gamma(correction);
            for (int frame = 0; frame < 2; ++frame) {
                const auto output = win32::RendererTestAccess::read(r, true);
                for (unsigned c = 0; c < 4; ++c) {
                    const int expected = c == 3 ? source[c] : int(std::lround(255 * std::pow(source[c]/255.f, 1.f/correction)));
                    if (std::abs(int(output[c]) - expected) > 2) {
                        std::printf("%s gamma=%g channel=%u got=%u expected=%d\n", name, correction, c, output[c], expected);
                        ++failures;
                    }
                }
            }
            if (win32::RendererTestAccess::read(r, false) != source) ++failures;
        };
        {
            win32::GlideRenderer glide(&renderer);
            // Real resolved 4x MSAA race output, including black and white endpoints.
            for (unsigned color : {0x4080c0u, 0u, 0xffffffu}) {
                glide.clear(color); glide.swap();
                for (float g : {1.f, 1.7f, 2.3f, 0.5f}) verify(renderer, "race", g);
            }
        }
        // The software menu renderer is a second context sharing the same app.
        win32::Renderer menu(&app, &window);
        for (unsigned depth : {16u, 8u}) {
            menu.setVideoMode(640, 480, depth);
            x86::reg32 palette[2] = {0, 0x4080c0ff}; menu.updatePalette(2, palette);
            const auto address = menu.lock(1);
            for (unsigned i = 0; i < 640*480; ++i) {
                if (depth == 16) app.getMemory<x86::reg16>(address + i*2) = 0x4418;
                else app.getMemory<x86::reg8>(address + i) = 1;
            }
            menu.unlock(1); menu.swap();
            for (float g : {1.f, 1.7f, 2.3f}) verify(menu, "menu", g);
        }
        gamma(1.7f);
        for (float invalid : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
            gamma(invalid);
            if (app.gammaCorrection() != 1.7f) ++failures;
        }
    }
    SDL_Quit();
    return failures ? 2 : 0;
}
