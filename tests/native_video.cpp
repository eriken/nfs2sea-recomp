#include <lib/winapp.h>
#include <lib/window.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <lib/videomode.h>
#include <lib/widescreen.h>
#include <SDL3/SDL_opengl.h>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace win32 {
struct RendererTestAccess {
    static void current(Renderer& r) { r.setCurrent(); }
    static void release(Renderer& r) { r.clearCurrent(); }
    static unsigned canvas(Renderer& r) { return r.m_canvasWidth; }
    static std::vector<unsigned char> read(Renderer& r) {
        std::vector<unsigned char> pixels(size_t(r.getRenderWidth())*r.getRenderHeight()*4);
        r.setCurrent();glBindTexture(GL_TEXTURE_2D,r.m_texture);
        GLint width=0,height=0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);
        if (width!=int(r.getRenderWidth()) || height!=int(r.getRenderHeight())) std::abort();
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        if (glGetError()!=GL_NO_ERROR) std::abort();
        r.clearCurrent();return pixels;
    }
};
struct GlideRendererTestAccess {
    static bool multisampled(GlideRenderer& g,Renderer& r) {
        RendererTestAccess::current(r);g.bindRenderTarget(1);
        GLint samples=0;glGetIntegerv(GL_SAMPLES,&samples);
        auto bind=reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
        bind(GL_FRAMEBUFFER,0);RendererTestAccess::release(r);
        return samples==4;
    }
};
}
struct App: win32::WinApplication {
    App():WinApplication("native-video-test",0x400000,{{nullptr,0x400000,0x180000}}){}
};
int main(int argc,char** argv) {
    const bool wide=argc>1 && std::strcmp(argv[1],"--wide")==0;
    SDL_setenv_unsafe("NFS2SEA_NATIVE_RESOLUTION","1",1);
    SDL_setenv_unsafe("NFS2SEA_RENDER_SCALE","3",1); // Must be overridden by pixel sizing.
    SDL_setenv_unsafe("NFS2SEA_FULLSCREEN","0",1); // Small test drawable, no desktop takeover.
    SDL_setenv_unsafe("NFS2SEA_WIDESCREEN",wide?"1":"0",1);
    SDL_unsetenv_unsafe("NFS2SEA_WINDOW_HEIGHT_PERCENT");
    if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS))return 1;
    int failures=0;
    {
        App app;win32::Window window("Native video regression",0,0,903,537);
        int count=0,pw=0,ph=0;SDL_Window** windows=SDL_GetWindows(&count);
        for(int i=0;i<count;++i)if(std::strstr(SDL_GetWindowTitle(windows[i]),"Native video regression")) {
            SDL_SyncWindow(windows[i]);SDL_GetWindowSizeInPixels(windows[i],&pw,&ph);
        }
        SDL_free(windows);
        if(pw<=0||ph<=0)return 2;
        win32::Renderer renderer(&app,&window);renderer.setVideoMode(640,480,16);
        const auto fit=win32::fitVideoViewport(pw,ph,640,480);
        const unsigned width=renderer.getRenderWidth(),height=renderer.getRenderHeight();
        const unsigned canvas=win32::RendererTestAccess::canvas(renderer),margin=(canvas-640)/2;
        if(width!=unsigned(wide?pw:fit.width)||height!=unsigned(wide?ph:fit.height)||height==480*3)return 3;
        std::printf("Native %s: drawable %dx%d, target %ux%u, logical canvas %u\n",wide?"wide":"4:3",pw,ph,width,height,canvas);
        win32::GlideRenderer glide(&renderer);
        if(!win32::GlideRendererTestAccess::multisampled(glide,renderer))return 4;
        glide.setZTest(false);glide.setZWrite(false);glide.setColorFactor(1);glide.setAlphaFactor(1);
        glide.setBlendFactors({{GL_ONE,GL_ZERO,GL_ONE,GL_ZERO}});
        auto expect=[&](const char* name,const std::vector<unsigned char>& pixels,unsigned x,unsigned y,unsigned r,unsigned g,unsigned b) {
            const auto* p=&pixels[(size_t(y)*width+x)*4];
            if(std::abs(int(p[0])-int(r))>2||std::abs(int(p[1])-int(g))>2||std::abs(int(p[2])-int(b))>2) {
                std::printf("%s: RGB %u,%u,%u expected %u,%u,%u\n",name,p[0],p[1],p[2],r,g,b);++failures;
            }
        };
        glide.clear(0);
        const auto address=renderer.lock(1);
        for(unsigned y=0;y<480;++y)for(unsigned x=0;x<640;++x)
            app.getMemory<x86::reg16>(address+(y*640+x)*2)=y<240?(x<320?0xf800:0x07e0):(x<320?0x001f:0xffff);
        renderer.unlock(1);glide.swap();
        const auto background=win32::RendererTestAccess::read(renderer);
        const unsigned left=(margin+160)*width/canvas,right=(margin+480)*width/canvas;
        expect("software red",background,left,height/4,255,0,0);
        expect("software green",background,right,height/4,0,255,0);
        expect("software blue",background,left,height*3/4,0,0,255);
        expect("software white",background,right,height*3/4,255,255,255);
        if(wide) {
            expect("left menu margin",background,1,height/2,0,0,0);
            expect("right menu margin",background,width-2,height/2,0,0,0);
            x86::CPU cpu{};cpu.esp=0x570000;cpu.eax=0x560000;
            app.getMemory<float>(cpu.esp+4)=0;app.getMemory<float>(cpu.esp+8)=0;
            app.getMemory<float>(cpu.esp+20)=640;app.getMemory<float>(cpu.esp+24)=480;
            { win32::RaceProjectionHook projection(&app,cpu); }
            app.getMemory<x86::reg32>(cpu.eax)=0;
            app.getMemory<x86::reg32>(0x560104)=3;
            win32::selectRaceDrawCommand(&app,0x560100);
        }
        x86::CPU drawCPU{};drawCPU.eax=0x560000;
        win32::RaceDrawListHook list(&app,drawCPU);
        // Rasterize a full race surface, then a mirror-sized clear followed by
        // keyed geometry. Fractional-scale clipping and transparency must agree.
        glide.clear(0);
        x86::reg32 texture=0xff0000ff;
        glide.setTextureData(0,8,&texture,8,8,win32::TF_RGBA_8888);glide.setTexture(0,8);
        auto quad=[&] {
            win32::GrVertex v[4]={};for(auto& p:v){p.r=p.g=p.b=p.a=255;p.oow=0.5f;}
            v[1].x=v[3].x=float(canvas);v[2].y=v[3].y=480;
            glide.drawTriangle(&v[0],&v[1],&v[2]);glide.drawTriangle(&v[1],&v[3],&v[2]);
        };
        quad();glide.setClipWindow(320,120,640,360);glide.clear(0x0000ff);
        texture=0x00ff00ff;glide.setTextureData(0,8,&texture,8,8,win32::TF_RGBA_8888);glide.setTexture(0,8);
        glide.setChromaKey(0x00ff00);glide.setChromaKeyEnabled(true);quad();
        glide.setClipWindow(0,0,640,480);glide.swap();
        const auto race=win32::RendererTestAccess::read(renderer);
        expect("unclipped scene",race,(wide?10:160)*width/canvas,height/2,255,0,0);
        expect("mirror clear and cutout",race,(480+(wide?margin*2:0))*width/canvas,height/2,0,0,255);
        expect("outside mirror vertically",race,(480+(wide?margin*2:0))*width/canvas,height/8,255,0,0);
        if(wide)expect("wide right coverage",race,width-10,height/8,255,0,0);
    }
    SDL_Quit();return failures?5:0;
}
