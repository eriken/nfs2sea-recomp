#include <lib/widescreen.h>
#include <lib/window.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <SDL3/SDL_opengl.h>
#include <vector>
#include <cstdio>
namespace win32 {
struct GlideRendererTestAccess {
    static void poisonDepth(GlideRenderer& glide, Renderer& renderer);
};
struct RendererTestAccess {
    static void current(Renderer& r) { r.setCurrent(); }
    static void release(Renderer& r) { r.clearCurrent(); }
    static unsigned width(Renderer& r) { return r.m_canvasWidth; }
    static void read(Renderer& r,std::vector<unsigned char>& pixels) {
        r.setCurrent();glBindTexture(GL_TEXTURE_2D,r.m_texture);
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());r.clearCurrent();
    }
};
void GlideRendererTestAccess::poisonDepth(GlideRenderer& glide,Renderer& renderer) {
    RendererTestAccess::current(renderer);
    auto bind=reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
    bind(GL_FRAMEBUFFER,glide.m_framebuffer);
    glDisable(GL_SCISSOR_TEST);glDepthMask(GL_TRUE);glClearDepth(0.0);glClear(GL_DEPTH_BUFFER_BIT);
    bind(GL_FRAMEBUFFER,0);RendererTestAccess::release(renderer);
}
}
struct Fixture : win32::WinApplication {
    Fixture() : WinApplication("wide-render-test",0x400000,{{nullptr,0x400000,0x180000}}) {}
};
int main() {
    SDL_setenv_unsafe("NFS2SEA_WIDESCREEN","1",1);
    if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)) return 1;
    int result=0;
    {
        Fixture app;
        win32::Window window("Widescreen coverage regression",0,0,1000,600);
        win32::Renderer renderer(&app,&window);renderer.setVideoMode(640,480,16);
        win32::GlideRenderer glide(&renderer);
        const unsigned width=win32::RendererTestAccess::width(renderer),scale=renderer.getRenderScale();
        if (width<=640) return 2;
        // A race clears before establishing that frame's camera. Seed stale
        // near depth in the entire target so uncleared side regions reject
        // world geometry deterministically instead of depending on GPU memory.
        win32::GlideRendererTestAccess::poisonDepth(glide,renderer);
        glide.clear(0);
        x86::CPU cpu{};cpu.esp=0x570000;cpu.eax=0x560000;
        app.getMemory<float>(cpu.esp+4)=0;app.getMemory<float>(cpu.esp+8)=0;
        app.getMemory<float>(cpu.esp+20)=640;app.getMemory<float>(cpu.esp+24)=480;
        { win32::RaceProjectionHook projection(&app,cpu); }
        app.getMemory<x86::reg32>(cpu.eax)=0;
        app.getMemory<x86::reg32>(0x560104)=3;
        win32::selectRaceDrawCommand(&app,0x560100);
        win32::RaceDrawListHook list(&app,cpu);
        glide.setDepthMode(2);glide.setZTest(true);glide.setZWrite(true);
        glide.setBlendFactors({{GL_ONE,GL_ZERO,GL_ONE,GL_ZERO}});
        glide.setColorFactor(1);glide.setAlphaFactor(1);
        auto quad=[&](float left,float right,x86::reg32 color) {
            std::vector<x86::reg32> texture(64*64,color);
            glide.setTextureData(0,8,texture.data(),2,2,win32::TF_RGBA_8888);glide.setTexture(0,8);
            win32::GrVertex v[4]={};
            for (auto& p:v) { p.r=p.g=p.b=p.a=255;p.oow=0.5f; }
            v[0].x=left;v[1].x=right;v[2].x=left;v[3].x=right;
            v[2].y=v[3].y=480;
            glide.drawTriangle(&v[0],&v[1],&v[2]);glide.drawTriangle(&v[1],&v[3],&v[2]);
        };
        quad(0,width/2.f,0xff0000ff);quad(width/2.f,width,0x0000ffff);
        glide.swap();
        std::vector<unsigned char> pixels(width*480*scale*scale*4);
        win32::RendererTestAccess::read(renderer,pixels);
        for (unsigned x:{1u,width/2-1,width/2+1,width-2}) {
            const auto* p=&pixels[(240*scale*width*scale+x*scale)*4];
            const bool red=x<width/2;
            if (!(p[red?0:2]>240 && p[1]<15 && p[red?2:0]<15)) {
                std::printf("Missing wide geometry at %u/%u: %u,%u,%u\n",x,width,p[0],p[1],p[2]);result=3;
            }
        }
    }
    SDL_Quit();return result;
}
