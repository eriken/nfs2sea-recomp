#include <lib/winapp.h>
#include <lib/window.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <SDL3/SDL_opengl.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace win32 {
struct RendererTestAccess {
    static std::vector<unsigned char> read(Renderer& r) {
        std::vector<unsigned char> pixels(size_t(r.getRenderWidth())*r.getRenderHeight()*4);
        r.setCurrent();
        glBindTexture(GL_TEXTURE_2D, r.m_texture);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        if (glGetError() != GL_NO_ERROR) std::abort();
        r.clearCurrent();
        return pixels;
    }
    static void current(Renderer& r) { r.setCurrent(); }
    static void release(Renderer& r) { r.clearCurrent(); }
};
struct GlideRendererTestAccess {
    static void singleSample(GlideRenderer& g, Renderer& r) {
        // Isolate mip derivatives from MSAA sample-grid differences between
        // Apple's hardware and software rasterizers. Coverage is tested by
        // the dedicated MSAA suite and by the earlier bilinear assertions.
        RendererTestAccess::current(r);
        auto bind = reinterpret_cast<PFNGLBINDRENDERBUFFERPROC>(SDL_GL_GetProcAddress("glBindRenderbuffer"));
        auto storage = reinterpret_cast<PFNGLRENDERBUFFERSTORAGEPROC>(SDL_GL_GetProcAddress("glRenderbufferStorage"));
        bind(GL_RENDERBUFFER,g.m_depthBuffer);
        storage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,r.getRenderWidth(),r.getRenderHeight());
        g.m_samples=0;
        RendererTestAccess::release(r);
    }
    static float anisotropy(GlideRenderer& g) { return g.m_maxAnisotropy; }
    static void setAnisotropy(GlideRenderer& g, float value) { g.m_maxAnisotropy = value; }
    static bool sampler(GlideRenderer& g, Renderer& r, float expected) {
        RendererTestAccess::current(r);
        glBindTexture(GL_TEXTURE_2D, g.m_textures.at(8).id);
        GLint filter=0; GLfloat anisotropy=1;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &filter);
        if (expected > 1) glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, &anisotropy);
        const bool ok = filter == GL_LINEAR_MIPMAP_LINEAR && std::abs(anisotropy-expected) < .01f;
        RendererTestAccess::release(r);
        return ok;
    }
};
}
struct App : win32::WinApplication {
    App() : WinApplication("filtering-fog-test", 0x400000, {{nullptr, 0x400000, 16384}}) {}
};

int main(int argc, char** argv) {
    const bool fog = argc > 1 && std::strcmp(argv[1], "--fog") == 0;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) return 1;
    if (argc > 2 && std::strcmp(argv[2], "--software") == 0)
        SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL,0);
    int failures=0;
    {
        App app;
        // Native mode deliberately has a non-integer ratio to the 64x64 canvas.
        win32::Window window("Filtering and fog regression", 0, 0, 173, 151);
        win32::Renderer renderer(&app, &window);
        renderer.setVideoMode(64, 64, 16);
        win32::GlideRenderer glide(&renderer);
        glide.setBlendFactors({{GL_ONE, GL_ZERO, GL_ONE, GL_ZERO}});
        glide.setZTest(false); glide.setZWrite(false);
        glide.setColorFactor(1); glide.setAlphaFactor(1);
        const float scaleX=float(renderer.getRenderWidth())/64.f;
        const float scaleY=float(renderer.getRenderHeight())/64.f;
        // Each column is a separately queued draw, often sharing the same texture.
        auto quad = [&](unsigned column, float q=1.f, float alpha=255.f,
                        float u=.5f, float v=.5f, float spanU=0.f, float spanV=0.f) {
            win32::GrVertex p[4] = {};
            for (unsigned i=0; i<4; ++i) {
                p[i].x=float(column*8 + (i%2)*8); p[i].y=float((i/2)*64);
                p[i].r=p[i].g=p[i].b=255; p[i].a=alpha; p[i].oow=q;
                p[i].tmuvtx[0].sow=(u+(i%2)*spanU)*256.f*q;
                p[i].tmuvtx[0].tow=(v+(i/2)*spanV)*256.f*q;
            }
            glide.drawTriangle(&p[0],&p[1],&p[2]);
            glide.drawTriangle(&p[1],&p[3],&p[2]);
        };
        using Color=std::array<unsigned,4>;
        const Color red{{255,0,0,255}}, green{{0,255,0,255}}, blue{{0,0,255,255}};
        auto check = [&](const char* name, std::initializer_list<Color> expected, int tolerance=3) {
            glide.swap();
            const auto pixels=win32::RendererTestAccess::read(renderer);
            unsigned column=0;
            for (const auto& rgba : expected) {
                const unsigned x=unsigned((column*8+4)*scaleX), y=renderer.getRenderHeight()/2;
                const auto* p=&pixels[(size_t(y)*renderer.getRenderWidth()+x)*4];
                for (unsigned c=0; c<4; ++c) if (std::abs(int(p[c])-int(rgba[c]))>tolerance) {
                    std::printf("%s column %u: RGBA %u,%u,%u,%u expected %u,%u,%u,%u\n",
                        name,column,p[0],p[1],p[2],p[3],rgba[0],rgba[1],rgba[2],rgba[3]);
                    ++failures; break;
                }
                ++column;
            }
        };
        if (fog) {
            const x86::reg32 texel=0xff0000ff;
            glide.setTextureData(0,8,&texel,8,8,win32::TF_RGBA_8888); glide.setTexture(0,8);
            glide.setFogColor(0x0000ff);
            std::array<x86::reg8,64> table{};
            table.fill(128); glide.setFogTable(table.data());
            glide.clear(0);
            quad(0,1,64); // Fog disabled must preserve source alpha.
            glide.setFogMode(1); quad(1,1,64); // Iterated alpha, not texture alpha.
            glide.setFogMode(2); quad(2,1.f/128.f,64);
            glide.setFogMode(2|0x100); quad(3); // MULT2 removes incoming color.
            glide.setFogMode(2|0x200); quad(4); // ADD2 removes the fog color.
            glide.setFogColor(0x00ff00); glide.setFogMode(2); quad(5);
            table.fill(255); glide.setFogTable(table.data()); quad(6);
            glide.setFogMode(0); quad(7);
            check("fog state, modifiers and alpha", {{{255,0,0,64}},{{191,0,64,64}},
                {{127,0,128,64}},{{0,0,128,255}},{{127,0,0,255}},{{127,128,0,255}},green,red});

            // Exercise the non-uniform table anchors and interpolation between them.
            for (unsigned i=0; i<64; ++i) table[i]=x86::reg8(i*4);
            glide.setFogTable(table.data()); glide.setFogColor(0x0000ff); glide.setFogMode(2);
            glide.clear(0);
            quad(0,1); quad(1,.875f); quad(2,.8125f); quad(3,.5f);
            quad(4,1.f/256.f); quad(5,1.f/52428.8f); quad(6,0); quad(7,2);
            check("fog table anchors and bounds", {red,{{251,0,4,255}},{{249,0,6,255}},
                {{239,0,16,255}},{{127,0,128,255}},{{3,0,252,255}},{{3,0,252,255}},red});

            // Fog is evaluated per fragment using interpolated Q. Fogging only
            // the endpoints would give a different result at the sample pixel.
            glide.clear(0);
            win32::GrVertex p[4] = {};
            for (unsigned i=0; i<4; ++i) {
                p[i].x=float((i%2)*64); p[i].y=float((i/2)*64);
                p[i].r=p[i].g=p[i].b=p[i].a=255; p[i].oow=i%2 ? .0625f : 1.f;
            }
            glide.drawTriangle(&p[0],&p[1],&p[2]); glide.drawTriangle(&p[1],&p[3],&p[2]);
            glide.swap();
            const auto pixels=win32::RendererTestAccess::read(renderer);
            const unsigned x=renderer.getRenderWidth()/2, y=renderer.getRenderHeight()/2;
            const float q=1.f-.9375f*(float(x)+.5f)/renderer.getRenderWidth();
            const unsigned amount=unsigned(std::lround((1.f-q)*32.f));
            const auto* pixel=&pixels[(size_t(y)*renderer.getRenderWidth()+x)*4];
            if (std::abs(int(pixel[2])-int(amount))>3) { std::puts("per-fragment fog failed"); ++failures; }

            // Fog must not change the alpha test, chroma key, or rejected depth.
            glide.clear(0x00ff00);
            glide.setFogMode(1); glide.setAlphaTestFunction(4); glide.setAlphaTestReference(128);
            quad(0,1,64); quad(1,1,192);
            glide.setAlphaTestFunction(7); glide.setChromaKey(0xff0000); glide.setChromaKeyEnabled(true); quad(2);
            check("fog and fragment rejection", {{{0,255,0,0}},{{63,0,192,192}},{{0,255,0,0}}});
        } else {
            glide.clear(0);
            const x86::reg32 pattern[]={0xff0000ff,0x0000ffff,0xff0000ff,0x0000ffff};
            glide.setTextureData(0,8,pattern,7,7,win32::TF_RGBA_8888); glide.setTexture(0,8);
            quad(0,1,255,.375f); // True bilinear weight: 3/4 red, 1/4 blue.
            glide.setTextureFilter(0,false,false); quad(1,1,255,.375f);
            glide.setTextureFilter(0,true,true);
            glide.setTextureClamp(0,true,true); quad(2,1,255,0);
            glide.setTextureClamp(0,false,true); quad(3,1,255,0);
            // Bind a different texture without uploading between queued draws.
            const x86::reg32 texel=0x00ff00ff;
            glide.setTextureData(0,16,&texel,8,8,win32::TF_RGBA_8888); glide.setTexture(0,16); quad(4);
            glide.setTexture(0,8); quad(5,1,255,.375f);
            check("bilinear weights, point sampling, wrap and binding", {{{191,0,64,255}},red,red,
                {{128,0,128,255}},green,{{191,0,64,255}}});

            // All provided levels must be consumed with the format's byte stride.
            // Disable anisotropy only for deterministic LOD color assertions.
            win32::GlideRendererTestAccess::singleSample(glide,renderer);
            const float anisotropy=win32::GlideRendererTestAccess::anisotropy(glide);
            win32::GlideRendererTestAccess::setAnisotropy(glide,1);
            const win32::TextureFormat formats[]={win32::TF_RGBA_8888,win32::TF_RGB_565,
                win32::TF_PALETTE_8,win32::TF_ALPHA_PALETTE_88};
            std::array<x86::reg32,256> palette{};
            palette[1]=0xffff0000; palette[2]=0xff00ff00; palette[3]=0xff0000ff;
            glide.setPalette(palette.data());
            for (auto format : formats) {
                std::vector<unsigned char> source;
                for (unsigned level=0,width=64; width; ++level,width>>=1) {
                    const unsigned index=std::min(level+1,3u);
                    x86::reg32 value=index==1?0xff0000ff:(index==2?0x00ff00ff:0x0000ffff);
                    const unsigned stride=format==win32::TF_RGBA_8888?4:(format==win32::TF_PALETTE_8?1:2);
                    if (format==win32::TF_RGB_565) value=index==1?0xf800:(index==2?0x07e0:0x001f);
                    if (format==win32::TF_PALETTE_8) value=index;
                    if (format==win32::TF_ALPHA_PALETTE_88) value=0xff00|index;
                    for (unsigned i=0; i<width*width; ++i)
                        for (unsigned b=0; b<stride; ++b) source.push_back((value>>(b*8))&255);
                }
                glide.setTextureData(0,8,source.data(),2,8,format); glide.setTexture(0,8);
                glide.clear(0); glide.setMipmapMode(0,0,false);
                const float du=scaleX/4.f, dv=scaleY*2.f; // Two source texels per output pixel.
                quad(0,1,255,0,0,du,dv);
                glide.setMipmapMode(0,1,false); quad(1,1,255,0,0,du,dv);
                quad(2,1,255,0,0,du*2,dv*2);
                // Halfway between LODs 1 and 2 exercises trilinear filtering.
                quad(3,1,255,0,0,du*std::sqrt(2.f),dv*std::sqrt(2.f));
                check("mipmap chain and trilinear selection", {red,green,blue,{{0,128,128,255}}},5);
                if (format==win32::TF_PALETTE_8 || format==win32::TF_ALPHA_PALETTE_88) {
                    glide.clear(0); quad(0,1,255,0,0,du,dv);
                    palette[2]=0xff0000ff; glide.setPalette(palette.data()); quad(1,1,255,0,0,du,dv);
                    check("palette mip update ordering", {green,blue});
                    palette[2]=0xff00ff00; glide.setPalette(palette.data());
                }
            }
            glide.clear(0);
            glide.setTextureData(0,8,pattern,7,7,win32::TF_RGBA_8888); glide.setTexture(0,8);
            quad(0,1,255,0,0,scaleX*8,scaleY*64); // Generated 1x1 tail is purple.
            check("generated tail", {{{128,0,128,255}}});
            // Check actual driver state with normal device limits restored.
            win32::GlideRendererTestAccess::setAnisotropy(glide,anisotropy);
            glide.clear(0); quad(0,1,255,0,0,scaleX*8,scaleY*64); glide.swap();
            if (!win32::GlideRendererTestAccess::sampler(glide,renderer,anisotropy)) {
                std::puts("trilinear/anisotropic sampler state failed"); ++failures;
            }
        }
    }
    SDL_Quit();
    return failures ? 2 : 0;
}
