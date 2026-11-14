#include <lib/winapp.h>
#include <lib/window.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <SDL3/SDL_opengl.h>
#include <array>
#include <vector>
#include <cstdio>
#include <cstdlib>

namespace win32 {
struct RendererTestAccess {
    static void read(Renderer& r, std::vector<unsigned char>& pixels) {
        r.setCurrent();
        glBindTexture(GL_TEXTURE_2D, r.m_texture);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        r.clearCurrent();
    }
};
}
struct Application : win32::WinApplication {
    Application() : WinApplication("transparency-test", 0x400000, {{nullptr, 0x400000, 16384}}) {}
};

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) return 1;
    int failures = 0;
    {
        Application app;
        win32::Window window("Glide transparency regression", 0, 0, 64, 64);
        win32::Renderer renderer(&app, &window);
        renderer.setVideoMode(64, 64, 16);
        win32::GlideRenderer glide(&renderer);
        glide.setBlendFactors({{GL_ONE, GL_ZERO, GL_ONE, GL_ZERO}});
        glide.setColorFactor(1);
        glide.setAlphaFactor(1);
        glide.setZWrite(false);
        glide.setZTest(false);
        auto quad = [&](unsigned column, float alpha=255.f, float light=255.f, float z=0.f, float u=0.f) {
            win32::GrVertex v[4] = {};
            for (auto& p : v) { p.r=p.g=p.b=light; p.a=alpha; p.oow=1; p.ooz=z; p.tmuvtx[0].sow=u; }
            v[0].x=v[2].x=float(column*8);
            v[1].x=v[3].x=float(column*8+8);
            v[2].y=v[3].y=64;
            glide.drawTriangle(&v[0], &v[1], &v[2]);
            glide.drawTriangle(&v[1], &v[3], &v[2]);
        };
        auto texture = [&](const void* data, win32::TextureFormat format) {
            glide.setTextureData(0, 8, data, 8, 8, format);
            glide.setTexture(0, 8);
        };
        auto check = [&](const char* name, std::initializer_list<std::array<unsigned, 3>> expected) {
            glide.swap();
            const unsigned scale=renderer.getRenderScale(), width=64*scale;
            std::vector<unsigned char> pixels(width*width*4);
            win32::RendererTestAccess::read(renderer, pixels);
            unsigned column=0;
            for (const auto& rgb : expected) {
                const auto* p=&pixels[(32*scale*width+(column*8+4)*scale)*4];
                for (unsigned c=0; c<3; ++c) {
                    if (std::abs(int(p[c])-int(rgb[c]))>2) {
                        std::printf("%s column %u: got %u,%u,%u expected %u,%u,%u\n", name, column,
                                    p[0],p[1],p[2],rgb[0],rgb[1],rgb[2]);
                        ++failures; break;
                    }
                }
                ++column;
            }
        };
        const std::array<unsigned,3> red{{255,0,0}}, blue{{0,0,255}}, green{{0,255,0}}, black{{0,0,0}};
        x86::reg32 rgba=0x00ff00ff;
        texture(&rgba,win32::TF_RGBA_8888);
        glide.clear(0x0000ff);
        // All draws share an upload and a frame. Mode/value changes must keep
        // the state of already queued geometry, independent of alpha combine.
        glide.setAlphaFactor(0);
        glide.setChromaKey(0x00ff00);
        quad(0);
        glide.setChromaKeyEnabled(true); quad(1);
        glide.setChromaKey(0); quad(2);
        glide.setChromaKey(0x00ff00); quad(3,255,128);
        glide.setChromaKeyEnabled(false); quad(4);
        check("key state and lighting", {green,blue,green,blue,green});

        glide.clear(0x0000ff);
        glide.setChromaKeyEnabled(true);
        glide.setChromaKey(0);
        rgba=0x000000ff; texture(&rgba,win32::TF_RGBA_8888); quad(0);
        glide.setChromaKeyEnabled(false); quad(1);
        rgba=0x00fe00ff; texture(&rgba,win32::TF_RGBA_8888);
        glide.setChromaKeyEnabled(true); glide.setChromaKey(0x00ff00); quad(2);
        check("black key and exact matching", {blue,black,{{0,254,0}}});

        glide.clear(0x0000ff);
        x86::reg16 packed=0x07e0;
        texture(&packed,win32::TF_RGB_565); quad(0);
        glide.setChromaKeyEnabled(false); quad(1);
        packed=0x83e0; texture(&packed,win32::TF_ARGB_1555);
        glide.setChromaKeyEnabled(true); quad(2);
        packed=0xf0f0; texture(&packed,win32::TF_ARGB_4444); quad(3);
        std::array<x86::reg32,256> palette{};
        palette[7]=0xff00ff00;
        glide.setPalette(palette.data());
        x86::reg8 index=7; texture(&index,win32::TF_PALETTE_8); quad(4);
        packed=0xff07; texture(&packed,win32::TF_ALPHA_PALETTE_88); quad(5);
        // Palette changes also change the comparison color of existing indices.
        palette[7]=0xffff0000; glide.setPalette(palette.data()); quad(6);
        check("texture formats and palette ordering", {blue,green,blue,blue,blue,blue,red});

        glide.clear(0x0000ff);
        rgba=0x00ff00ff; texture(&rgba,win32::TF_RGBA_8888);
        glide.setChromaKey(0);
        glide.setColorOtherTexture(false); quad(0);
        glide.setColorOtherTexture(true); quad(1);
        check("chroma OTHER source", {blue,green});

        glide.clear(0x0000ff);
        // Compare the filtered texture color, rather than converting keyed
        // texels to alpha before filtering (which changes Glide semantics).
        const x86::reg32 pattern[4]={0xff0000ff,0x00ff00ff,0xff0000ff,0x00ff00ff};
        glide.setTextureData(0,8,pattern,7,7,win32::TF_RGBA_8888);
        glide.setTexture(0,8);
        glide.setChromaKey(0x00ff00);
        quad(0,255,255,0,128);
        check("chroma after filtering", {{{128,128,0}}});

        glide.setChromaKeyEnabled(false);
        rgba=0xff0000ff; texture(&rgba,win32::TF_RGBA_8888);
        glide.setAlphaFactor(1);
        for (unsigned function=0; function<8; ++function) {
            glide.clear(0x0000ff);
            glide.setAlphaTestFunction(function);
            glide.setAlphaTestReference(128);
            quad(0,127); quad(1,128); quad(2,129);
            static const bool expected[8][3] = {
                {false,false,false}, {true,false,false}, {false,true,false}, {true,true,false},
                {false,false,true}, {true,false,true}, {false,true,true}, {true,true,true}
            };
            check("alpha comparison", {expected[function][0]?red:blue,
                  expected[function][1]?red:blue, expected[function][2]?red:blue});
        }
        glide.clear(0x0000ff);
        glide.setAlphaTestFunction(4); glide.setAlphaTestReference(0);
        quad(0,0); quad(1,1); quad(2,15);
        glide.setAlphaTestReference(128); quad(3,128); quad(4,129);
        glide.setAlphaTestFunction(7); quad(5,0);
        glide.setAlphaTestFunction(0); quad(6);
        check("alpha state and low opacity", {blue,red,red,blue,red,red,blue});

        glide.clear(0x0000ff);
        glide.setAlphaTestFunction(4); glide.setAlphaTestReference(0);
        rgba=0xff000000; texture(&rgba,win32::TF_RGBA_8888); quad(0);
        glide.setAlphaFactor(0); quad(1);
        packed=0x7c00; texture(&packed,win32::TF_ARGB_1555);
        glide.setAlphaFactor(1); quad(2);
        packed=0x1f00; texture(&packed,win32::TF_ARGB_4444); quad(3);
        palette[7]=0xffff0000; glide.setPalette(palette.data());
        packed=0x0007; texture(&packed,win32::TF_ALPHA_PALETTE_88); quad(4);
        packed=0x0107; texture(&packed,win32::TF_ALPHA_PALETTE_88); quad(5);
        check("texture alpha and alpha combine", {blue,red,blue,red,blue,red});

        // Rejected fragments must not hide later geometry behind their quads.
        glide.clear(0x0000ff);
        glide.setDepthMode(1); glide.setZTest(true); glide.setZWrite(true);
        glide.setChromaKeyEnabled(true); glide.setChromaKey(0x00ff00);
        packed=0x07e0; texture(&packed,win32::TF_RGB_565); quad(0,255,255,100);
        glide.setChromaKeyEnabled(false);
        rgba=0xff000000; texture(&rgba,win32::TF_RGBA_8888); quad(1,255,255,100);
        rgba=0xff0000ff; texture(&rgba,win32::TF_RGBA_8888);
        quad(0,255,255,200); quad(1,255,255,200);
        check("rejected fragments preserve depth", {red,red});
    }
    SDL_Quit();
    return failures ? 2 : 0;
}
