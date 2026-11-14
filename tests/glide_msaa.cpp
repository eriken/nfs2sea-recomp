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
    static void current(Renderer& r) { r.setCurrent(); }
    static void release(Renderer& r) { r.clearCurrent(); }
    static void read(Renderer& r, std::vector<unsigned char>& pixels) {
        r.setCurrent();
        glBindTexture(GL_TEXTURE_2D, r.m_texture);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        if (glGetError() != GL_NO_ERROR) std::abort();
        r.clearCurrent();
    }
};
struct GlideRendererTestAccess {
    static bool checkSamples(GlideRenderer& g, Renderer& r) {
        RendererTestAccess::current(r);
        auto bind=reinterpret_cast<PFNGLBINDRENDERBUFFERPROC>(SDL_GL_GetProcAddress("glBindRenderbuffer"));
        auto get=reinterpret_cast<PFNGLGETRENDERBUFFERPARAMETERIVPROC>(SDL_GL_GetProcAddress("glGetRenderbufferParameteriv"));
        bool valid=g.m_samples == 4;
        for (auto buffer : {g.m_depthBuffer,g.m_colorBuffers[0],g.m_colorBuffers[1]}) {
            bind(GL_RENDERBUFFER,buffer);
            GLint samples=0;
            get(GL_RENDERBUFFER,GL_RENDERBUFFER_SAMPLES,&samples);
            valid = samples == 4 && valid;
        }
        RendererTestAccess::release(r);
        return valid;
    }
};
}
struct Application : win32::WinApplication {
    Application() : WinApplication("msaa-test",0x400000,{{nullptr,0x400000,16384}}) {}
};

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)) return 1;
    int failures=0;
    {
        Application app;
        win32::Window window("4x MSAA regression",0,0,64,64);
        win32::Renderer renderer(&app,&window);
        renderer.setVideoMode(64,64,16);
        win32::GlideRenderer glide(&renderer);
        if (!win32::GlideRendererTestAccess::checkSamples(glide,renderer)) {
            std::puts("Expected actual 4-sample colour and depth buffers");
            return 2;
        }
        glide.setZWrite(false); glide.setZTest(false);
        glide.setBlendFactors({{GL_ONE,GL_ZERO,GL_ONE,GL_ZERO}});
        glide.setColorFactor(1); glide.setAlphaFactor(1);
        x86::reg32 white=0xffffffff;
        auto upload=[&] { glide.setTextureData(0,8,&white,8,8,win32::TF_RGBA_8888); glide.setTexture(0,8); };
        auto vertices=[] {
            std::array<win32::GrVertex,4> v{};
            for (auto& p:v) { p.r=p.a=255; p.oow=1; }
            return v;
        };
        auto quad=[&] {
            auto v=vertices();
            v[1].x=v[3].x=64;v[2].y=v[3].y=64;
            glide.drawTriangle(&v[0],&v[1],&v[2]);glide.drawTriangle(&v[1],&v[3],&v[2]);
        };
        const unsigned scale=renderer.getRenderScale(),width=64*scale;
        auto read=[&] {
            std::vector<unsigned char> pixels(width*width*4);
            win32::RendererTestAccess::read(renderer,pixels);
            return pixels;
        };
        auto expect=[&](const char* name,const std::vector<unsigned char>& pixels,unsigned x,unsigned y,std::array<unsigned,3> rgb) {
            const auto* p=&pixels[(y*scale*width+x*scale)*4];
            for (unsigned c=0;c<3;++c) if (std::abs(int(p[c])-int(rgb[c]))>2) {
                std::printf("%s: got %u,%u,%u expected %u,%u,%u\n",name,p[0],p[1],p[2],rgb[0],rgb[1],rgb[2]);
                ++failures;break;
            }
        };
        glide.clear(0);upload();
        auto v=vertices();
        v[0].x=4.1f;v[0].y=3.3f;v[1].x=59.3f;v[1].y=13.7f;v[2].x=11.2f;v[2].y=60.4f;
        glide.drawTriangle(&v[0],&v[1],&v[2]);
        upload(); // Drain geometry mid-frame without losing sample coverage.
        glide.swap();
        const auto triangle=read();
        unsigned partial=0;
        for (unsigned i=0;i<width*width;++i)
            partial += triangle[i*4]>0 && triangle[i*4]<255 && triangle[i*4+1]==0 && triangle[i*4+2]==0;
        std::printf("4x MSAA at %ux: %u partially covered edge pixels\n",scale,partial);
        if (partial<20) { std::puts("Polygon edges were not antialiased");++failures; }
        expect("triangle interior",triangle,20,20,{{255,0,0}});
        expect("triangle background",triangle,60,60,{{0,0,0}});
        glide.clear(0x0000ff);
        if (read()!=triangle) { std::puts("Back clear changed displayed front surface");++failures; }
        glide.swap();expect("next back surface",read(),20,20,{{0,0,255}});
        glide.swap();
        if (read()!=triangle) { std::puts("Repeated swap lost multisample surface contents");++failures; }

        glide.render(0);glide.clear(0x00ff00);glide.render(1);
        glide.swap();expect("front rendering preserves back",read(),20,20,{{0,0,255}});
        glide.swap();expect("front surface retained",read(),20,20,{{0,255,0}});

        glide.clear(0x0000ff);
        glide.setClipWindow(0,0,32,32);quad();glide.swap();
        const auto clipped=read();
        expect("clipped geometry",clipped,16,16,{{255,0,0}});
        expect("resolve ignores scissor",clipped,48,48,{{0,0,255}});
        // Import a CPU background while the previous mirror scissor remains
        // active. It must populate every sample across the full target.
        const auto address=renderer.lock(1);
        for (unsigned i=0;i<64*64;++i) app.getMemory<x86::reg16>(address+i*2)=0x07e0;
        renderer.unlock(1);
        glide.setClipWindow(0,0,64,64);glide.swap();
        const auto background=read();
        for (unsigned y:{8u,56u}) for (unsigned x:{8u,56u})
            expect("software background ignores scissor",background,x,y,{{0,255,0}});
    }
    SDL_Quit();
    return failures ? 3 : 0;
}
