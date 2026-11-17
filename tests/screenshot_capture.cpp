#include <lib/winapp.h>
#include <lib/window.h>
#include <lib/renderer.h>
#include <lib/gliderenderer.h>
#include <lib/widescreen.h>
#include <SDL3/SDL_opengl.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <vector>

namespace win32 {
struct RendererTestAccess {
    static unsigned canvas(Renderer& r) { return r.m_canvasWidth; }
    static void checkGL(Renderer& r) {
        r.setCurrent();
        if (glGetError()!=GL_NO_ERROR) std::abort();
        GLint framebuffer=-1;glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);
        if (framebuffer!=0) std::abort();
        r.clearCurrent();
    }
};
}
struct App : win32::WinApplication {
    App() : WinApplication("screenshot-capture-test",0x400000,{{nullptr,0x400000,0x180000}}) {}
};

int main(int argc,char** argv) {
    namespace fs=std::filesystem;
    if (!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)) return 1;
    if (argc>1) SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL,0);
    const fs::path root=fs::temp_directory_path()/("nfs2sea-screenshot-"+std::to_string(SDL_GetTicksNS()));
    if (!fs::create_directory(root)) return 2;
    const fs::path output=root/"captures";
    SDL_setenv_unsafe("NFS2SEA_SCREENSHOT_DIRECTORY",output.string().c_str(),1);
    int failures=0;
    {
        App app;win32::Window window("Screenshot regression",0,0,903,537);
        win32::Renderer renderer(&app,&window);renderer.setVideoMode(640,480,16);
        win32::GlideRenderer glide(&renderer);
        glide.setBlendFactors({{GL_ONE,GL_ZERO,GL_ONE,GL_ZERO}});
        glide.setZTest(false);glide.setZWrite(false);
        glide.setColorFactor(0);glide.setAlphaFactor(0);
        int count=0;auto** windows=SDL_GetWindows(&count);
        if (count!=1) std::abort();
        const auto id=SDL_GetWindowID(windows[0]);SDL_free(windows);
        auto key=[&](bool repeat=false,SDL_Keymod mods=0,SDL_WindowID target=0) {
            SDL_Event event{};event.type=SDL_EVENT_KEY_DOWN;event.key.windowID=target?target:id;
            event.key.scancode=SDL_SCANCODE_TAB;event.key.key=SDLK_TAB;event.key.repeat=repeat;
            event.key.mod=mods;
            if (!SDL_PushEvent(&event)) std::abort();
        };
        auto files=[&] {
            std::set<fs::path> paths;
            if (fs::exists(output)) for (const auto& entry:fs::directory_iterator(output))
                if (entry.path().extension()==".png") paths.insert(entry.path());
            return paths;
        };
        const unsigned width=renderer.getRenderWidth(),height=renderer.getRenderHeight();
        const unsigned canvas=win32::RendererTestAccess::canvas(renderer);
        const bool wide=canvas>640;
        auto scene=[&] {
            if (wide) {
                x86::CPU cpu{};cpu.esp=0x570000;
                app.getMemory<float>(cpu.esp+4)=0;app.getMemory<float>(cpu.esp+8)=0;
                app.getMemory<float>(cpu.esp+20)=640;app.getMemory<float>(cpu.esp+24)=480;
                { win32::RaceProjectionHook projection(&app,cpu); }
            }
            glide.clear(0x0000ff);
            win32::GrVertex v[4]{};
            for (auto& p:v) {p.r=128;p.a=64;p.oow=1;}
            v[1].x=v[3].x=640;v[2].y=v[3].y=240;
            glide.drawTriangle(&v[0],&v[1],&v[2]);glide.drawTriangle(&v[1],&v[3],&v[2]);
        };
        auto verify=[&](const fs::path& path,unsigned expectedWidth,unsigned expectedHeight,unsigned red) {
            auto* image=SDL_LoadPNG(path.string().c_str());
            if (!image) {std::printf("PNG decode failed: %s\n",SDL_GetError());++failures;return;}
            if (image->w!=int(expectedWidth)||image->h!=int(expectedHeight)) {
                std::printf("Screenshot dimensions %dx%d expected %ux%u\n",image->w,image->h,expectedWidth,expectedHeight);++failures;
            }
            Uint8 r=0,g=0,b=0,a=0;
            SDL_ReadSurfacePixel(image,image->w/2,image->h/4,&r,&g,&b,&a);
            if (std::abs(int(r)-int(red))>2||g||b||a!=255) {
                std::printf("Screenshot top: RGBA %u,%u,%u,%u expected %u,0,0,255\n",r,g,b,a,red);++failures;
            }
            SDL_ReadSurfacePixel(image,image->w/2,image->h*3/4,&r,&g,&b,&a);
            if (r||g||b!=255||a!=255) {std::puts("Screenshot bottom/orientation incorrect");++failures;}
            SDL_DestroySurface(image);
        };
        auto screenshot=[&](unsigned expectedRed) {
            const auto before=files();scene();key();glide.swap();
            auto after=files();for(const auto& old:before)after.erase(old);
            if (after.size()!=1) {std::puts("Tab must create exactly one PNG");++failures;return fs::path{};}
            verify(*after.begin(),width,height,expectedRed);
            win32::RendererTestAccess::checkGL(renderer);
            return *after.begin();
        };
        scene();glide.swap();if(!files().empty())++failures;
        const auto first=screenshot(128);
        std::ifstream firstFile(first,std::ios::binary);
        const std::vector<char> original((std::istreambuf_iterator<char>(firstFile)),{});
        const auto before=files();
        // Holding Tab, switching apps, or keys for another window must not capture.
        scene();key(true);key(false,SDL_KMOD_GUI);key(false,SDL_KMOD_ALT);key(false,0,id+1000);glide.swap();
        if (files()!=before) {std::puts("Repeated/modified/foreign key captured unexpectedly");++failures;}
        app.setGammaCorrection(2.f);screenshot(unsigned(std::lround(255*std::sqrt(128.f/255.f))));
        std::ifstream again(first,std::ios::binary);
        const std::vector<char> preserved((std::istreambuf_iterator<char>(again)),{});
        if(original!=preserved||files().size()!=2) {std::puts("Screenshots overwrote an earlier image");++failures;}

        // A second rendering context consumes the same window's request once.
        app.setGammaCorrection(1.f);
        win32::Renderer menu(&app,&window);menu.setVideoMode(640,480,16);
        auto address=menu.lock(1);
        for(unsigned y=0;y<480;++y)for(unsigned x=0;x<640;++x)
            app.getMemory<x86::reg16>(address+(y*640+x)*2)=y<240?0x8000:0x001f;
        const auto beforeMenu=files();key();menu.swap();
        auto menuFiles=files();for(const auto& p:beforeMenu)menuFiles.erase(p);
        if(menuFiles.size()!=1 || files().size()!=3) {std::puts("Menu request must capture once");++failures;}
        const unsigned menuWidth=std::max(1u,unsigned(uint64_t(menu.getRenderWidth())*640/win32::RendererTestAccess::canvas(menu)));
        for(const auto& p:menuFiles)verify(p,menuWidth,menu.getRenderHeight(),131);
        scene();glide.swap();if(files().size()!=3) {std::puts("Inactive context retained screenshot request");++failures;}

        // A save failure is recoverable and must not interrupt presentation.
        const fs::path blocked=root/"not-a-directory";std::ofstream(blocked)<<"keep";
        SDL_setenv_unsafe("NFS2SEA_SCREENSHOT_DIRECTORY",blocked.string().c_str(),1);
        scene();key();glide.swap();win32::RendererTestAccess::checkGL(renderer);
        SDL_setenv_unsafe("NFS2SEA_SCREENSHOT_DIRECTORY",output.string().c_str(),1);
        screenshot(128);if(files().size()!=4)++failures;
    }
    fs::remove_all(root);
    SDL_Quit();return failures?3:0;
}
