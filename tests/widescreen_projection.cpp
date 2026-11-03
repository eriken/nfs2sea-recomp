#include <lib/widescreen.h>
#include <cstdio>
#include <cmath>
struct Fixture : win32::WinApplication {
    Fixture() : WinApplication("projection-test",0x400000,{{nullptr,0x400000,0x180000}}) {}
};
int main() {
    Fixture app;
    x86::CPU cpu{};
    cpu.esp=0x570000;
    auto set=[&](unsigned a,float f) { app.getMemory<float>(a)=f; };
    auto get=[&](unsigned a) { return float(app.getMemory<float>(a)); };
    auto setup=[&](float width,float height) {
        set(cpu.esp+4,0);set(cpu.esp+8,0);set(cpu.esp+20,width);set(cpu.esp+24,height);
        for (unsigned a:{0x4efbc0u,0x4efbd8u}) set(a,0);
        for (unsigned a:{0x4efbccu,0x4efbe8u}) set(a,width);
        set(0x4d30b0,320);set(0x4d30b4,-320);set(0x4d30b8,320);set(0x4d30bc,240);set(0x4d30c0,320);
        app.getMemory<x86::reg32>(0x4d8a28)=320;
        app.getMemory<x86::reg32>(0x4d8a30)=0;
        app.getMemory<x86::reg32>(0x4d8a40)=320;
    };
    for (unsigned margin:{0u,64u,107u,256u}) {
        win32::configureRaceWidescreen(margin);setup(640,480);
        {
            win32::RaceProjectionHook projection(&app,cpu);
            const float width=get(cpu.esp+20);
            if (width!=640.f+2*margin) return 4;
            set(0x4d30b0,width/2);set(0x4d30b8,width/2);set(0x4d30c0,width/2);
        }
        if (get(0x4efbc0)!=0.f || get(0x4efbcc)!=640.f+2*margin ||
            get(0x4d30b0)!=320 || get(0x4d30b4)!=-320 ||
            get(0x4d30b8)!=320.f+margin || get(0x4d30bc)!=240 || cpu.esp!=0x570000 ||
            win32::isWidescreenRaceFrame()!=(margin!=0)) return 1;
        if (margin) {
            cpu.eax=0x560000;
            auto view=[&](unsigned id,unsigned command) {
                app.getMemory<x86::reg32>(cpu.eax)=id;
                app.getMemory<x86::reg32>(0x560104)=command;
                win32::selectRaceDrawCommand(&app,0x560100);
            };
            view(0,3);
            { win32::RaceDrawListHook list(&app,cpu);
              if (win32::widescreenDrawX(0,0,240,480)!=0 || win32::widescreenDrawX(640,640,240,480)!=640) return 5; }
            view(1,7);
            { win32::RaceDrawListHook list(&app,cpu);
              if (win32::widescreenDrawX(486,500,80,110)!=486+2*margin) return 6; }
            view(2,20);
            { win32::RaceDrawListHook list(&app,cpu);
              if (win32::widescreenDrawX(10,40,30,60)!=10 || win32::widescreenDrawX(272,288,20,30)!=272+margin ||
                  win32::widescreenDrawX(482,550,80,114)!=482+2*margin) return 7; }
            view(2,29);
            { win32::RaceDrawListHook list(&app,cpu);
              if (win32::widescreenDrawX(0,0,20,36)!=0 || win32::widescreenDrawX(640,600,20,36)!=640+2*margin) return 8; }
            view(3,30);
            { win32::RaceDrawListHook list(&app,cpu);
              if (win32::widescreenDrawX(532,580,380,450)!=532+2*margin) return 9; }
        }
        win32::endWidescreenRaceFrame();
        if (win32::isWidescreenRaceFrame()) return 2;
        setup(150,70);
        { win32::RaceProjectionHook projection(&app,cpu); }
        if (get(0x4efbc0)!=0 || get(0x4efbcc)!=150 || win32::isWidescreenRaceFrame()) return 3;
    }
    std::puts("Widescreen: wider bounds, unchanged scale/center, mirror bypass, and frame reset passed.");
}
