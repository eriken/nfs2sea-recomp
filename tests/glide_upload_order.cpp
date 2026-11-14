#include <lib/winapp.h>
#include <lib/window.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <SDL3/SDL_opengl.h>
#include <vector>
#include <cstdio>
#include <cstring>

namespace win32 {
struct RendererTestAccess {
    static void read(Renderer& r, std::vector<unsigned char>& pixels) {
        r.setCurrent();
        glBindTexture(GL_TEXTURE_2D, r.m_texture);
        GLint width=0, height=0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
        if (width != int(r.m_width*r.m_renderScale) || height != int(r.m_height*r.m_renderScale)) std::abort();
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        r.clearCurrent();
    }
};
}
struct Fixture : win32::WinApplication {
    Fixture() : WinApplication("render-order-test", 0x400000, {{nullptr, 0x400000, 16384}}) {}
};
int main(int argc, char** argv) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) return 1;
    const bool softwareWrap = argc > 1 && std::strcmp(argv[1], "--atlas-wrap-software") == 0;
    if (softwareWrap) SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 0);
    int result = 0;
    {
        Fixture app;
        win32::Window window("Rendering regression test", 0, 0, 64, 64);
        win32::Renderer renderer(&app, &window);
        renderer.setVideoMode(64, 64, 16);
        win32::GlideRenderer glide(&renderer);
        glide.setZTest(false);
        glide.setZWrite(false);
        glide.setBlendFactors({{GL_ONE, GL_ZERO, GL_ONE, GL_ZERO}});
        glide.setColorFactor(1);
        glide.setAlphaFactor(1);
        glide.clear(0);
        if (argc > 1 && std::strcmp(argv[1], "--lfb") == 0) {
            // A CPU-written blue background must be applied before GPU geometry,
            // including batches submitted early because of texture replacement.
            const auto address = renderer.lock(1);
            for (unsigned i=0; i<64*64; ++i) app.getMemory<x86::reg16>(address+i*2) = 0x001f;
            renderer.unlock(1);
        }
        const bool wrapEdges = softwareWrap || (argc > 1 && std::strcmp(argv[1], "--atlas-wrap") == 0);
        const bool tileEdges = wrapEdges || (argc > 1 && std::strcmp(argv[1], "--atlas-edges") == 0);
        auto quad = [&](float left, float right, float reciprocalW=1.f, float z=0.f) {
            win32::GrVertex v[4] = {};
            for (auto& vertex : v) {
                vertex.r=vertex.g=vertex.b=vertex.a=255;
                vertex.oow=reciprocalW;
                vertex.ooz=z;
            }
            v[0].x=left; v[0].y=0;
            v[1].x=right; v[1].y=0;
            v[2].x=left; v[2].y=64;
            v[3].x=right; v[3].y=64;
            // Hold UV at the texture corner for the wrap assertion. Different
            // MSAA implementations can shade at different sample locations;
            // interpolating UV here would change the expected tap mix.
            if (tileEdges && !wrapEdges) {
                v[1].tmuvtx[0].sow=v[3].tmuvtx[0].sow=256.f*reciprocalW;
                v[2].tmuvtx[0].tow=v[3].tmuvtx[0].tow=256.f*reciprocalW;
            }
            glide.drawTriangle(&v[0], &v[1], &v[2]);
            glide.drawTriangle(&v[1], &v[3], &v[2]);
        };
        std::vector<x86::reg32> red(64*64, 0xff0000ff), blue(64*64, 0x0000ffff);
        if (tileEdges) {
            // Opposite edges differ: wrapping a smoothing tap at UV=0 would
            // pull blue into the red edge, creating a seam at enhanced scales.
            glide.setTextureClamp(0,!wrapEdges,!wrapEdges);
            auto texture=red;
            for (unsigned i=0; i<64; ++i) { texture[63*64+i]=blue[0]; texture[i*64+63]=blue[0]; }
            glide.setTextureData(0,8,texture.data(),2,2,win32::TF_RGBA_8888);
            glide.setTexture(0,8);
            quad(0,64);
        } else if (argc > 1 && (std::strcmp(argv[1], "--wdepth") == 0 || std::strcmp(argv[1], "--wdepth-reverse") == 0 || std::strcmp(argv[1], "--zdepth") == 0)) {
            const bool wdepth = std::strcmp(argv[1], "--zdepth") != 0;
            glide.setDepthMode(wdepth ? 2 : 1);
            glide.setZTest(true);
            glide.setZWrite(true);
            // W-buffer geometry does not initialize OOZ. Test close surfaces
            // in both draw orders, as car panels change order with the camera.
            const bool reverse = std::strcmp(argv[1], "--wdepth-reverse") == 0;
            auto nearPanel = [&] {
                glide.setTextureData(0, 8, red.data(), 2, 2, win32::TF_RGBA_8888);
                glide.setTexture(0, 8);
                quad(0, 32, wdepth ? 1.f/164.f : 1.f, wdepth ? 0.f : 1000.f);
            };
            auto farPanel = [&] {
                glide.setTextureData(0, 8, blue.data(), 2, 2, win32::TF_RGBA_8888);
                glide.setTexture(0, 8);
                quad(0, 64, wdepth ? 1.f/164.02f : 1.f, wdepth ? 1e-34f : 2000.f);
            };
            if (reverse) { farPanel(); nearPanel(); }
            else { nearPanel(); farPanel(); }
        } else if (argc > 1 && std::strcmp(argv[1], "--palette") == 0) {
            std::vector<x86::reg8> indices(64*64, 1);
            // Upload indices before their palette, as the game does for cars.
            glide.setTextureData(0, 8, indices.data(), 2, 2, win32::TF_PALETTE_8);
            std::array<x86::reg32, 256> palette{};
            palette[1] = 0xffff0000;
            glide.setPalette(palette.data());
            glide.setTexture(0, 8);
            quad(0, 32);
            palette[1] = 0xff0000ff;
            glide.setPalette(palette.data());
            // An existing bound texture must use the updated palette too.
            quad(32, 64);
        } else {
            glide.setTextureData(0, 8, red.data(), 2, 2, win32::TF_RGBA_8888);
            glide.setTexture(0, 8);
            quad(0, 32);
            glide.setTextureData(0, 8, blue.data(), 2, 2, win32::TF_RGBA_8888);
            glide.setTexture(0, 8);
            quad(32, 64);
        }
        if (argc > 1 && std::strcmp(argv[1], "--clip") == 0) {
            // The mirror's clear and geometry must not overwrite the main view.
            glide.setTextureData(0, 8, red.data(), 2, 2, win32::TF_RGBA_8888);
            glide.setTexture(0, 8);
            quad(0, 64);
            glide.setClipWindow(32, 16, 64, 48);
            glide.clear(0x0000ff);
            glide.setTextureData(0, 8, blue.data(), 2, 2, win32::TF_RGBA_8888);
            glide.setTexture(0, 8);
            quad(0, 64);
            glide.setClipWindow(0, 0, 64, 64);
        }
        glide.swap();
        if (argc > 1 && std::strcmp(argv[1], "--backbuffer") == 0) glide.clear(0x0000ff);
        const unsigned scale = renderer.getRenderScale();
        const unsigned width = 64*scale;
        std::vector<unsigned char> pixels(width*width*4);
        win32::RendererTestAccess::read(renderer, pixels);
        const auto* left=&pixels[(32*scale*width+16*scale)*4];
        const auto* right=&pixels[(32*scale*width+48*scale)*4];
        std::printf("Left RGB: %u,%u,%u; right RGB: %u,%u,%u\n",left[0],left[1],left[2],right[0],right[1],right[2]);
        if (argc > 1 && std::strcmp(argv[1], "--clip") == 0) {
            for (unsigned y : {8u, 56u}) {
                const auto* outside=&pixels[(y*scale*width+48*scale)*4];
                if (!(outside[0]>240 && outside[1]<15 && outside[2]<15)) result=3;
            }
        }
        if (wrapEdges) {
            const auto* corner=pixels.data();
            std::printf("Wrapped corner RGB: %u,%u,%u\n",corner[0],corner[1],corner[2]);
            if (!(corner[0]>40 && corner[0]<90 && corner[2]>170 && corner[2]<210)) result=5;
        } else if (tileEdges) {
            for (unsigned i=0; i<width-scale*2; ++i) {
                for (unsigned offset : {i*4, i*width*4}) {
                    const auto* pixel=&pixels[offset];
                    if (!(pixel[0]>240 && pixel[1]<15 && pixel[2]<15)) {
                        std::printf("Opposite-edge bleed: %u,%u,%u\n",pixel[0],pixel[1],pixel[2]);
                        result=4; break;
                    }
                }
                if (result) break;
            }
        } else
        if (!(left[0]>240 && left[1]<15 && left[2]<15 && right[0]<15 && right[1]<15 && right[2]>240)) result=2;
    }
    SDL_Quit();
    return result;
}
