#include <lib/renderer.h>
#include <lib/widescreen.h>
#include <lib/videomode.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <lib/mainthread.h>
#include <lib/window.h>
#include <lib/gamepad.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#ifndef __APPLE__
#include <GL/gl.h>
#endif

namespace win32
{

void GLAPIENTRY errorCallback(GLenum /*source*/, GLenum type, GLuint /*id*/, GLenum severity, GLsizei /*length*/, const GLchar* message, const void* /*userParam*/)
{
    if (severity != GL_DEBUG_SEVERITY_NOTIFICATION)
    SDL_LogError(SDL_LOG_CATEGORY_RENDER, "OpenGL: %s type = 0x%x, severity = 0x%x, \"%s\"\n",
            (type == GL_DEBUG_TYPE_ERROR ? "** GL ERROR **" : ""),
            type, severity, message);
}
PFNGLDEBUGMESSAGECALLBACKPROC glDebugMessageCallback;

// These entry points also work with the compatibility context used by Glide.
static PFNGLUSEPROGRAMPROC presentationUseProgram;
static PFNGLUNIFORM1FPROC presentationUniform1f;
static PFNGLACTIVETEXTUREPROC presentationActiveTexture;

static GLuint createPresentationProgram()
{
    auto createShader = reinterpret_cast<PFNGLCREATESHADERPROC>(SDL_GL_GetProcAddress("glCreateShader"));
    auto shaderSource = reinterpret_cast<PFNGLSHADERSOURCEPROC>(SDL_GL_GetProcAddress("glShaderSource"));
    auto compileShader = reinterpret_cast<PFNGLCOMPILESHADERPROC>(SDL_GL_GetProcAddress("glCompileShader"));
    auto getShaderiv = reinterpret_cast<PFNGLGETSHADERIVPROC>(SDL_GL_GetProcAddress("glGetShaderiv"));
    auto getShaderInfoLog = reinterpret_cast<PFNGLGETSHADERINFOLOGPROC>(SDL_GL_GetProcAddress("glGetShaderInfoLog"));
    auto createProgram = reinterpret_cast<PFNGLCREATEPROGRAMPROC>(SDL_GL_GetProcAddress("glCreateProgram"));
    auto attachShader = reinterpret_cast<PFNGLATTACHSHADERPROC>(SDL_GL_GetProcAddress("glAttachShader"));
    auto linkProgram = reinterpret_cast<PFNGLLINKPROGRAMPROC>(SDL_GL_GetProcAddress("glLinkProgram"));
    auto getProgramiv = reinterpret_cast<PFNGLGETPROGRAMIVPROC>(SDL_GL_GetProcAddress("glGetProgramiv"));
    auto getProgramInfoLog = reinterpret_cast<PFNGLGETPROGRAMINFOLOGPROC>(SDL_GL_GetProcAddress("glGetProgramInfoLog"));
    auto deleteShader = reinterpret_cast<PFNGLDELETESHADERPROC>(SDL_GL_GetProcAddress("glDeleteShader"));
    presentationUseProgram = reinterpret_cast<PFNGLUSEPROGRAMPROC>(SDL_GL_GetProcAddress("glUseProgram"));
    presentationUniform1f = reinterpret_cast<PFNGLUNIFORM1FPROC>(SDL_GL_GetProcAddress("glUniform1f"));
    presentationActiveTexture = reinterpret_cast<PFNGLACTIVETEXTUREPROC>(SDL_GL_GetProcAddress("glActiveTexture"));
    const char* sources[] = {
        "#version 120\nvoid main() { gl_Position = ftransform(); gl_TexCoord[0] = gl_MultiTexCoord0; }",
        "#version 120\nuniform sampler2D u_scene; uniform float u_inverseGamma; "
        "void main() { vec4 c = texture2D(u_scene, gl_TexCoord[0].xy); "
        "gl_FragColor = vec4(pow(clamp(c.rgb, 0.0, 1.0), vec3(u_inverseGamma)), c.a); }"
    };
    GLuint program = createProgram();
    for (unsigned i = 0; i < 2; ++i) {
        GLuint shader = createShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        shaderSource(shader, 1, &sources[i], nullptr);
        compileShader(shader);
        GLint ok = 0;
        getShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048] = {};
            getShaderInfoLog(shader, sizeof(log), nullptr, log);
            SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Presentation shader compilation failed: %s", log);
            std::abort();
        }
        attachShader(program, shader);
        deleteShader(shader);
    }
    linkProgram(program);
    GLint ok = 0;
    getProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        getProgramInfoLog(program, sizeof(log), nullptr, log);
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Presentation shader linking failed: %s", log);
        std::abort();
    }
    return program;
}


Renderer::Renderer(WinApplication* application, Window *window)
    :   m_application(application)
    ,   m_window(window)
    ,   m_renderer(onMainThread([&] { return SDL_GL_CreateContext(m_window->m_window); }))
    ,   m_screenshot(onMainThread([&] { return SDL_GetWindowID(m_window->m_window); }))
    ,   m_videoMemory(new MemMap(800*600*2*2)) // double buffer 16 bits 800x600
    ,   m_currentBuffer(0)
    ,   m_pendingLfbBuffer(0)
    ,   m_depth(16)
    ,   m_colorPalette()
{
    onMainThread([&] {
    if (!m_renderer) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "OpenGL context creation failed: %s", SDL_GetError());
        std::abort();
    }
    setCurrent();
    SDL_Log("OpenGL version: %s; renderer: %s", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    SDL_GL_SetSwapInterval(1);
    glDebugMessageCallback = (PFNGLDEBUGMESSAGECALLBACKPROC)SDL_GL_GetProcAddress("glDebugMessageCallback");
    if (glDebugMessageCallback)
    {
        glEnable(GL_DEBUG_OUTPUT);
        glDebugMessageCallback(errorCallback, 0);
    }

    m_presentationProgram = createPresentationProgram();
    auto getUniform = reinterpret_cast<PFNGLGETUNIFORMLOCATIONPROC>(SDL_GL_GetProcAddress("glGetUniformLocation"));
    auto uniform1i = reinterpret_cast<PFNGLUNIFORM1IPROC>(SDL_GL_GetProcAddress("glUniform1i"));
    m_inverseGammaUniform = getUniform(m_presentationProgram, "u_inverseGamma");
    presentationUseProgram(m_presentationProgram);
    uniform1i(getUniform(m_presentationProgram, "u_scene"), 0);
    presentationUseProgram(0);

    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glEnable(GL_TEXTURE_2D);

    clearCurrent();
    });
}

Renderer::~Renderer()
{
    onMainThread([&] { SDL_GL_DestroyContext(static_cast<SDL_GLContext>(m_renderer)); });
}

void Renderer::setCurrent()
{
    if (!SDL_GL_MakeCurrent(m_window->m_window, static_cast<SDL_GLContext>(m_renderer))) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "OpenGL context activation failed: %s", SDL_GetError());
        std::abort();
    }
}

void Renderer::clearCurrent()
{
    SDL_GL_MakeCurrent(m_window->m_window, nullptr);
}

void Renderer::setVideoMode(x86::reg32 w, x86::reg32 h, x86::reg32 bpp)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { setVideoMode(w, h, bpp); });
#endif
    const char* scale = SDL_getenv("NFS2SEA_RENDER_SCALE");
    m_renderScale = scale && std::strcmp(scale, "2") == 0 ? 2 : (scale && std::strcmp(scale, "3") == 0 ? 3 : 1);
    m_width = w;
    m_height = h;
    m_depth = bpp;
    const char* native = SDL_getenv("NFS2SEA_NATIVE_RESOLUTION");
    m_nativeResolution = native && std::strcmp(native, "1") == 0;
    int pixelWidth=0, pixelHeight=0;
    SDL_GetWindowSizeInPixels(m_window->m_window, &pixelWidth, &pixelHeight);
    unsigned margin=0;
    const char* wide=SDL_getenv("NFS2SEA_WIDESCREEN");
    if (w==640 && h==480 && wide && std::strcmp(wide,"1")==0) {
        if (pixelHeight>0) margin=unsigned(std::max(0, int(std::lround(h*double(pixelWidth)/pixelHeight))-int(w)))/2;
    }
    configureRaceWidescreen(margin);
    m_canvasWidth=w+margin*2;
    m_renderWidth = m_canvasWidth*m_renderScale;
    m_renderHeight = m_height*m_renderScale;
    if (m_nativeResolution && pixelWidth > 0 && pixelHeight > 0) {
        // Widescreen races fill the drawable. The original 4:3 view fits inside
        // it at native pixel density, retaining letterboxing where needed.
        const auto viewport = fitVideoViewport(pixelWidth, pixelHeight, w, h);
        m_renderWidth = margin ? unsigned(pixelWidth) : unsigned(viewport.width);
        m_renderHeight = margin ? unsigned(pixelHeight) : unsigned(viewport.height);
    }
    SDL_Log("Render target: %ux%u%s", m_renderWidth, m_renderHeight, m_nativeResolution ? " (native pixels)" : "");
    SDL_Log("Race canvas: %ux%u; horizontal margin=%u",m_canvasWidth,h,margin);
    setCurrent();
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_renderWidth, m_renderHeight, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, nullptr);
    clearCurrent();
    //glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, nullptr);
}

void Renderer::updatePalette(x86::reg32 colorCount, const x86::reg32* colors)
{
    NFS2_ASSERT(colorCount <= 256);
    memcpy(m_colorPalette, colors, colorCount*4);
}

x86::reg32 Renderer::getFrontBuffer() const
{
    return m_videoMemory->getBlockStart() + m_currentBuffer * m_width * m_height * 2;
}

x86::reg32 Renderer::getBackBuffer() const
{
    return m_videoMemory->getBlockStart() + (1 - m_currentBuffer) * m_width * m_height * 2;
}

void Renderer::present()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { present(); });
#endif
    static unsigned diagnosticFrames = 0;
    if (diagnosticFrames++ < 4) SDL_Log("Presenting frame: window %u, %ux%u, texture %u", SDL_GetWindowID(m_window->m_window), m_width, m_height, m_texture);
    Gamepad::updateKeys();
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(m_window->m_window, &w, &h);
    Mouse::present(m_window->m_window, w, h, m_width, m_height);
    drawPresentation(w, h);
    glFlush();
    static unsigned readbackFrames = 0;
    if (++readbackFrames == 30 || readbackFrames == 120) {
        unsigned char sample[8*8*3] = {};
        glReadPixels(w/2-4, h/2-4, 8, 8, GL_RGB, GL_UNSIGNED_BYTE, sample);
        unsigned sum = 0;
        for (auto value : sample) sum += value;
        SDL_Log("Presentation diagnostics: frame=%u GPU center RGB sum=%u GL error=0x%x", readbackFrames, sum, glGetError());
    }
    if (m_screenshot.take()) captureScreenshot();
    SDL_GL_SwapWindow(m_window->m_window);
}

void Renderer::captureScreenshot()
{
    // Render the same completed image (including gamma) at game resolution,
    // without desktop decorations or letterboxing from the window size.
    const unsigned width=isWidescreenRaceFrame() ? m_renderWidth :
        std::max(1u,unsigned(uint64_t(m_renderWidth)*m_width/m_canvasWidth));
    const unsigned height=m_renderHeight;
    auto gen=reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glGenFramebuffers"));
    auto bind=reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
    auto attach=reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(SDL_GL_GetProcAddress("glFramebufferTexture2D"));
    auto check=reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(SDL_GL_GetProcAddress("glCheckFramebufferStatus"));
    auto remove=reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteFramebuffers"));
    if (!gen || !bind || !attach || !check || !remove) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Screenshot failed: framebuffer readback unavailable");
        return;
    }
    SDL_Surface* surface=SDL_CreateSurface(int(width),int(height),SDL_PIXELFORMAT_RGBA32);
    if (!surface) { SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Screenshot failed: %s",SDL_GetError()); return; }
    GLint previousFramebuffer=0,previousActiveTexture=0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&previousFramebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE,&previousActiveTexture);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    GLuint texture=0,framebuffer=0;
    glGenTextures(1,&texture);
    presentationActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    gen(1,&framebuffer); bind(GL_FRAMEBUFFER,framebuffer);
    attach(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0); glReadBuffer(GL_COLOR_ATTACHMENT0);
    bool captured=false;
    if (check(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE) {
        drawPresentation(int(width),int(height));
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glPixelStorei(GL_PACK_ROW_LENGTH,surface->pitch/4);
        glPixelStorei(GL_PACK_SKIP_PIXELS,0); glPixelStorei(GL_PACK_SKIP_ROWS,0);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,surface->pixels);
        captured=glGetError()==GL_NO_ERROR;
    }
    bind(GL_FRAMEBUFFER,GLuint(previousFramebuffer));
    remove(1,&framebuffer); glDeleteTextures(1,&texture);
    glPopClientAttrib(); glPopAttrib();
    presentationActiveTexture(GLenum(previousActiveTexture));
    if (captured) {
        // OpenGL rows start at the bottom; PNG rows start at the top.
        auto* pixels=static_cast<unsigned char*>(surface->pixels);
        for (unsigned y=0;y<height/2;++y)
            std::swap_ranges(pixels+size_t(y)*surface->pitch,pixels+size_t(y+1)*surface->pitch,
                             pixels+size_t(height-1-y)*surface->pitch);
        // Screenshots are opaque, even when scene buffers retain blend alpha.
        for (unsigned y=0;y<height;++y) for (unsigned x=0;x<width;++x)
            pixels[size_t(y)*surface->pitch+x*4+3]=255;
        saveScreenshot(surface);
    } else SDL_LogError(SDL_LOG_CATEGORY_RENDER,"Screenshot failed: could not read rendered frame");
    SDL_DestroySurface(surface);
}

void Renderer::drawPresentation(int w, int h)
{
    // Correct the completed image, leaving scene textures and transparency intact.
    GLint previousProgram = 0, previousTexture = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousTexture);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    presentationActiveTexture(GL_TEXTURE0);
    presentationUseProgram(m_presentationProgram);
    presentationUniform1f(m_inverseGammaUniform, 1.f / m_application->gammaCorrection());
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_SCISSOR_TEST);
    glColor4f(1.f, 1.f, 1.f, 1.f);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, m_texture);

    const bool wideFrame=isWidescreenRaceFrame();
    const float texLeft=wideFrame ? 0.f : float((m_canvasWidth-m_width)/2)/m_canvasWidth;
    const float texRight=wideFrame ? 1.f : float((m_canvasWidth+m_width)/2)/m_canvasWidth;
    const auto viewport = m_nativeResolution && wideFrame
        ? fitVideoViewport(w, h, m_renderWidth, m_renderHeight)
        : fitVideoViewport(w, h, wideFrame ? m_canvasWidth : m_width, m_height);

    glViewport(0, 0, w, h);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);

    // Render the game texture into the aspect-ratio-correct viewport
    glViewport(viewport.x, viewport.y, viewport.width, viewport.height);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, m_width, m_height, 0, -1.0f, 1.0f);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glBegin(GL_TRIANGLES);
        glTexCoord2f(texLeft, 0.f);
        glVertex3f(0.f, 0.f, 1.f);
        glTexCoord2f(texRight, 0.f);
        glVertex3f(GLfloat(m_width), 0.f, 1.f);
        glTexCoord2f(texLeft, 1.f);
        glVertex3f(0.f, GLfloat(m_height), 1.f);

        glTexCoord2f(texRight, 0.f);
        glVertex3f(GLfloat(m_width), 0.f, 1.f);
        glTexCoord2f(texRight, 1.f);
        glVertex3f(GLfloat(m_width), GLfloat(m_height), 1.f);
        glTexCoord2f(texLeft, 1.f);
        glVertex3f(0.f, GLfloat(m_height), 1.f);
    glEnd();
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    presentationUseProgram(GLuint(previousProgram));
    glPopAttrib();
    presentationActiveTexture(GLenum(previousTexture));
}

void Renderer::uploadBuffer(x86::reg32 address)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { uploadBuffer(address); });
#endif
    static unsigned uploadFrames = 0;
    if (++uploadFrames < 8 || uploadFrames == 30 || uploadFrames == 120) {
        const auto* pixels = &m_application->getMemory<x86::reg8>(address);
        size_t nonzero = 0;
        for (size_t i=0; i<size_t(m_width)*m_height*(m_depth/8); i+=17) nonzero += pixels[i] != 0;
        SDL_Log("Upload diagnostics: depth=%u nonzero samples=%zu front=%x", m_depth, nonzero, address);
    }
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (m_nativeResolution) {
        const auto* bytes = &m_application->getMemory<x86::reg8>(address);
        const auto* words = reinterpret_cast<const x86::reg16*>(bytes);
        m_scaledPixels.assign(size_t(m_renderWidth)*m_renderHeight, 0x000000ff);
        const unsigned margin = (m_canvasWidth-m_width)/2;
        std::vector<int> columns(m_renderWidth, -1);
        for (unsigned x=0; x<m_renderWidth; ++x) {
            const unsigned canvasX = unsigned((uint64_t(x)*2+1)*m_canvasWidth/(uint64_t(m_renderWidth)*2));
            if (canvasX >= margin && canvasX < margin+m_width) columns[x] = int(canvasX-margin);
        }
        unsigned previousY = unsigned(-1);
        for (unsigned y=0; y<m_renderHeight; ++y) {
            auto* row = m_scaledPixels.data()+size_t(y)*m_renderWidth;
            const unsigned sourceY = unsigned((uint64_t(y)*2+1)*m_height/(uint64_t(m_renderHeight)*2));
            if (sourceY == previousY) {
                std::memcpy(row, row-m_renderWidth, size_t(m_renderWidth)*sizeof(*row));
                continue;
            }
            previousY = sourceY;
            for (unsigned x=0; x<m_renderWidth; ++x) {
                if (columns[x] < 0) continue;
                const unsigned i = sourceY*m_width+unsigned(columns[x]);
                if (m_depth == 16) {
                    const unsigned pixel = words[i];
                    row[x] = ((((pixel>>11)&31)*255/31)<<24) | ((((pixel>>5)&63)*255/63)<<16) | (((pixel&31)*255/31)<<8) | 255;
                } else row[x] = m_colorPalette[bytes[i]];
            }
        }
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,m_renderWidth,m_renderHeight,GL_RGBA,GL_UNSIGNED_INT_8_8_8_8,m_scaledPixels.data());
        return;
    }
    if (m_renderScale > 1 || m_canvasWidth != m_width) {
        const auto* bytes = &m_application->getMemory<x86::reg8>(address);
        const auto* words = reinterpret_cast<const x86::reg16*>(bytes);
        const unsigned width = m_canvasWidth*m_renderScale;
        m_scaledPixels.assign(size_t(width)*m_height*m_renderScale,0x000000ff);
        for (unsigned y=0; y<m_height; ++y) {
            auto* row = m_scaledPixels.data()+size_t(y*m_renderScale)*width;
            for (unsigned x=0; x<m_width; ++x) {
                const unsigned i=y*m_width+x;
                x86::reg32 color;
                if (m_depth == 16) {
                    const unsigned pixel=words[i];
                    color = ((((pixel>>11)&31)*255/31)<<24) | ((((pixel>>5)&63)*255/63)<<16) | (((pixel&31)*255/31)<<8) | 255;
                } else color=m_colorPalette[bytes[i]];
                for (unsigned dx=0; dx<m_renderScale; ++dx) row[(x+(m_canvasWidth-m_width)/2)*m_renderScale+dx]=color;
            }
            for (unsigned dy=1; dy<m_renderScale; ++dy)
                std::memcpy(row+size_t(dy)*width,row,size_t(width)*sizeof(*row));
        }
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,m_height*m_renderScale,GL_RGBA,GL_UNSIGNED_INT_8_8_8_8,m_scaledPixels.data());
        return;
    }
    if (m_depth == 16)
    {
        //MemMap::fillDebugGraph(&m_application->getMemory<x86::reg16>(address) + m_width*2);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_width, m_height, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, &m_application->getMemory<x86::reg16>(address));
    }
    else
    {
        x86::reg8* srcData = &m_application->getMemory<x86::reg8>(address);
        x86::reg32* screenData = reinterpret_cast<x86::reg32*>(malloc(m_width * m_height * 4));
        for (x86::reg32 i = 0; i < m_width*m_height; ++i)
        {
            screenData[i] = m_colorPalette[srcData[i]];
        }
        //MemMap::fillDebugGraph(screenData + m_width*2);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_width, m_height, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, screenData);
        free(screenData);
    }
}

void Renderer::update()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { update(); });
#endif
    uploadBuffer(getFrontBuffer());
    present();
}

x86::reg32 Renderer::lock(x86::reg32 index)
{
    return index == 0 ? getFrontBuffer() : getBackBuffer();
}

void Renderer::unlock(x86::reg32 index)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { unlock(index); });
#endif
    if (index != 0) {
        // Glide can write menus/video into the back LFB. Upload on its next swap.
        m_pendingLfbBuffer = lock(index);
        return;
    }
    if (index == 0)
    {
        setCurrent();
        SDL_GL_SetSwapInterval(0);
        update();
        clearCurrent();
    }
}

void Renderer::swap()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { swap(); });
#endif
    setCurrent();
    const SDL_DisplayMode* mode = onMainThread([] { return SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay()); });
    SDL_GL_SetSwapInterval(1);
    m_currentBuffer = 1 - m_currentBuffer;
    for (int i = 0; i < (mode ? (int)(mode->refresh_rate / 30) : 2); ++i)
    {
        // We enabled vsync and now render until we have a refresh rate of 30
        update();
    }
    clearCurrent();
}

}
