#include <lib/gliderenderer.h>
#include <lib/widescreen.h>
#include <lib/mainthread.h>
#include <algorithm>
#include <cmath>
#include <lib/renderer.h>
#include <lib/glidetmu.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#undef NFS2_ASSERT
#define NFS2_ASSERT(x) do { if (!(x)) { SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Glide renderer assertion: %s (%s:%d), queued vertices=%u", #x, __FILE__, __LINE__, m_vertexCount); __builtin_trap(); } } while (0)

namespace win32
{

static PFNGLBLENDFUNCSEPARATEPROC glBlendFuncSeparate;
static PFNGLATTACHSHADERPROC glAttachShader;
static PFNGLCOMPILESHADERPROC glCompileShader;
static PFNGLCREATEPROGRAMPROC glCreateProgram;
static PFNGLCREATESHADERPROC glCreateShader;
static PFNGLGETSHADERIVPROC glGetShaderiv;
static PFNGLGETPROGRAMIVPROC glGetProgramiv;
static PFNGLGETPROGRAMINFOLOGPROC glGetProgramInfoLog;
static PFNGLGETSHADERINFOLOGPROC glGetShaderInfoLog;
static PFNGLLINKPROGRAMPROC glLinkProgram;
static PFNGLSHADERSOURCEPROC glShaderSource;
static PFNGLUSEPROGRAMPROC glUseProgram;
static PFNGLGETATTRIBLOCATIONPROC glGetAttribLocation;
static PFNGLVERTEXATTRIBPOINTERPROC glVertexAttribPointer;


static PFNGLBUFFERDATAPROC glBufferData;
static PFNGLGENBUFFERSPROC glGenBuffers;
static PFNGLDELETEBUFFERSPROC glDeleteBuffers;
static PFNGLBINDBUFFERPROC glBindBuffer;
static PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray;
static PFNGLGETUNIFORMLOCATIONPROC glGetUniformLocation;
static PFNGLUNIFORMMATRIX4FVPROC glUniformMatrix4fv;
static PFNGLUNIFORM1IPROC glUniform1i;
static PFNGLUNIFORM4FPROC glUniform4f;
static PFNGLUNIFORM2FPROC glUniform2f;
static PFNGLACTIVETEXTUREPROC glActiveTexture;

static PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers;
static PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers;
static PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus;
static PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D;
static PFNGLFRAMEBUFFERRENDERBUFFERPROC glFramebufferRenderbuffer;
static PFNGLGENRENDERBUFFERSPROC glGenRenderbuffers;
static PFNGLDELETERENDERBUFFERSPROC glDeleteRenderbuffers;
static PFNGLBINDRENDERBUFFERPROC glBindRenderbuffer;
static PFNGLRENDERBUFFERSTORAGEPROC glRenderbufferStorage;
static PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC glRenderbufferStorageMultisample;
static PFNGLBLITFRAMEBUFFERPROC glBlitFramebuffer;
static PFNGLDRAWBUFFERSPROC glDrawBuffers;

static const char g_glVertexShader[] = ""
"#version 120\n"
"attribute vec3 g_position;"
"attribute vec4 g_color;"
"attribute vec2 g_texCoord;"
"attribute vec4 g_combine;"
"attribute vec4 g_atlasInfo;"
"attribute float g_paletteMode;"
"varying vec3 v_texCoord;"
"varying vec4 v_color;"
"varying vec4 v_combine;"
"varying vec4 v_atlasInfo;"
"varying float v_paletteMode;"
"uniform mat4 u_transform;"
"void main()"
"{"
"    v_texCoord = vec3(g_texCoord.st, g_combine.q);"
"    v_combine = g_combine;"
"    v_color = g_color;"
"    v_atlasInfo = g_atlasInfo;"
"    v_paletteMode = g_paletteMode;"
"    gl_Position = u_transform * vec4(g_position, 1.0);"
"}";

static const char g_glFragmentShader[] =
"#version 120\n"
"varying vec3 v_texCoord;"
"varying vec4 v_color;"
"varying vec4 v_combine;"
"varying vec4 v_atlasInfo;"
"varying float v_paletteMode;"

"uniform sampler2D u_texture;"
"uniform sampler2D u_palette;"
"uniform vec4 u_chromaKey;" // RGB in bytes, W enables comparison.
"uniform bool u_chromaTexture;"
"uniform vec2 u_alphaTest;" // Glide comparison function and byte reference.
""
"vec4 getColor(vec2 coords)"
"{"
"    vec2 texCoords = (v_atlasInfo.pq + floor(clamp(coords, 0.0, v_atlasInfo.t-1)) + 0.5)/v_atlasInfo.s;"
"    vec4 texel = texture2D(u_texture, texCoords);"
"    if (v_paletteMode > 0.5) {"
"        float index = floor(texel.r * 255.0 + 0.5);"
"        vec3 rgb = texture2D(u_palette, vec2((index + 0.5)/256.0, 0.5)).rgb;"
"        return vec4(rgb, v_paletteMode > 1.5 ? texel.g : 1.0);"
"    }"
"    return texel;"
"}"
"void main()"
"{"
"    vec2 wrapAxes = vec2(mod(floor(v_combine.p+0.5), 2.0), floor(v_combine.p/2.0));"
"    vec2 texelPos = (v_texCoord.st/v_texCoord.p)*v_atlasInfo.t/(256.0);"
"    vec2 tex1mod = mod(vec2(texelPos.x-0.25, texelPos.y-0.25), v_atlasInfo.t);"
"    vec2 tex2mod = mod(vec2(texelPos.x+0.25, texelPos.y-0.25), v_atlasInfo.t);"
"    vec2 tex3mod = mod(vec2(texelPos.x-0.25, texelPos.y+0.25), v_atlasInfo.t);"
"    vec2 tex4mod = mod(vec2(texelPos.x+0.25, texelPos.y+0.25), v_atlasInfo.t);"
"    vec2 tex1clamp = clamp(vec2(texelPos.x-0.25, texelPos.y-0.25), 0.0, v_atlasInfo.t);"
"    vec2 tex2clamp = clamp(vec2(texelPos.x+0.25, texelPos.y-0.25), 0.0, v_atlasInfo.t);"
"    vec2 tex3clamp = clamp(vec2(texelPos.x-0.25, texelPos.y+0.25), 0.0, v_atlasInfo.t);"
"    vec2 tex4clamp = clamp(vec2(texelPos.x+0.25, texelPos.y+0.25), 0.0, v_atlasInfo.t);"
"    vec2 tex1 = mix(tex1clamp, tex1mod, wrapAxes);"
"    vec2 tex2 = mix(tex2clamp, tex2mod, wrapAxes);"
"    vec2 tex3 = mix(tex3clamp, tex3mod, wrapAxes);"
"    vec2 tex4 = mix(tex4clamp, tex4mod, wrapAxes);"
"    vec4 c1 = mix(getColor(tex1), getColor(tex2), 0.5);"
"    vec4 c2 = mix(getColor(tex3), getColor(tex4), 0.5);"
"    vec4 textureColor = mix(c1, c2, 0.5);"
// Chroma-key compares the color-combiner OTHER input before modulation.
// Compare byte colors, independently of texture alpha and alpha blending.
"    vec3 otherColor = u_chromaTexture ? textureColor.rgb : vec3(0.0);"
"    if (u_chromaKey.w > 0.5 && all(equal(floor(otherColor * 255.0 + 0.5), u_chromaKey.rgb))) discard;"
"    vec4 color = vec4(mix(v_color.rgb, v_color.rgb * textureColor.rgb, v_combine.s),"
"                      mix(v_color.a, v_color.a * textureColor.a, v_combine.t));"
// Alpha test operates on the alpha-combiner output, before blending/depth.
"    float a = floor(clamp(color.a, 0.0, 1.0) * 255.0 + 0.5);"
"    float f = u_alphaTest.x;"
"    float r = u_alphaTest.y;"
"    bool pass = (f == 1.0 && a < r) || (f == 2.0 && a == r) ||"
"                (f == 3.0 && a <= r) || (f == 4.0 && a > r) ||"
"                (f == 5.0 && a != r) || (f == 6.0 && a >= r) || f == 7.0;"
"    if (!pass) discard;"
"    gl_FragColor = color;"
"}";

struct GlVertex
{
    float       x, y, z;
    x86::reg32  color;
    float       u, v;
    float       colorCombine, alphaCombine, texWrap, u2;
    float       atlasSize, width, offX, offY;
    float       paletteMode;
};

static const x86::reg32 s_maxVertexCount = 32000;
static const x86::reg32 s_atlasSize = 2048;

GlideRenderer::GlideRenderer(Renderer* renderer)
    :   m_renderer(renderer)
    ,   m_vertices(new GlVertex[s_maxVertexCount])
    ,   m_vertexCount(0)
    ,   m_zBuffer(true)
    ,   m_zTest(true)
    ,   m_alphaBlend(true)
    ,   m_blendFactors{{GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO}}
{
    m_clipRectangle = {{0, 0, int(m_renderer->m_width), int(m_renderer->m_height)}};
    m_tmus[0] = new GlideTMU(s_atlasSize);
    //m_tmus[1] = new GlideTMU(s_atlasSize);
    onMainThread([&] {
    m_renderer->setCurrent();
    SDL_Log("Initializing native Glide-to-OpenGL renderer");
    glBlendFuncSeparate = (PFNGLBLENDFUNCSEPARATEPROC)SDL_GL_GetProcAddress("glBlendFuncSeparate");
    NFS2_ASSERT(glBlendFuncSeparate);
    glAttachShader = (PFNGLATTACHSHADERPROC)SDL_GL_GetProcAddress("glAttachShader");
    NFS2_ASSERT(glAttachShader);
    glCompileShader = (PFNGLCOMPILESHADERPROC)SDL_GL_GetProcAddress("glCompileShader");
    NFS2_ASSERT(glCompileShader);
    glCreateProgram = (PFNGLCREATEPROGRAMPROC)SDL_GL_GetProcAddress("glCreateProgram");
    NFS2_ASSERT(glCreateProgram);
    glCreateShader = (PFNGLCREATESHADERPROC)SDL_GL_GetProcAddress("glCreateShader");
    NFS2_ASSERT(glCreateShader);
    glGetProgramiv = (PFNGLGETPROGRAMIVPROC)SDL_GL_GetProcAddress("glGetProgramiv");
    NFS2_ASSERT(glGetProgramiv);
    glGetShaderiv = (PFNGLGETSHADERIVPROC)SDL_GL_GetProcAddress("glGetShaderiv");
    NFS2_ASSERT(glGetShaderiv);
    glGetProgramInfoLog = (PFNGLGETPROGRAMINFOLOGPROC)SDL_GL_GetProcAddress("glGetProgramInfoLog");
    NFS2_ASSERT(glGetProgramInfoLog);
    glGetShaderInfoLog = (PFNGLGETSHADERINFOLOGPROC)SDL_GL_GetProcAddress("glGetShaderInfoLog");
    NFS2_ASSERT(glGetShaderInfoLog);
    glLinkProgram = (PFNGLLINKPROGRAMPROC)SDL_GL_GetProcAddress("glLinkProgram");
    NFS2_ASSERT(glLinkProgram);
    glShaderSource = (PFNGLSHADERSOURCEPROC)SDL_GL_GetProcAddress("glShaderSource");
    NFS2_ASSERT(glShaderSource);
    glUseProgram = (PFNGLUSEPROGRAMPROC)SDL_GL_GetProcAddress("glUseProgram");
    NFS2_ASSERT(glUseProgram);
    glGetAttribLocation = (PFNGLGETATTRIBLOCATIONPROC)SDL_GL_GetProcAddress("glGetAttribLocation");
    NFS2_ASSERT(glGetAttribLocation);
    glVertexAttribPointer = (PFNGLVERTEXATTRIBPOINTERPROC)SDL_GL_GetProcAddress("glVertexAttribPointer");
    NFS2_ASSERT(glVertexAttribPointer);


    glDeleteBuffers = (PFNGLDELETEBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteBuffers");
    NFS2_ASSERT(glDeleteBuffers);
    glGenBuffers = (PFNGLGENBUFFERSPROC)SDL_GL_GetProcAddress("glGenBuffers");
    NFS2_ASSERT(glGenBuffers);
    glBindBuffer = (PFNGLBINDBUFFERPROC)SDL_GL_GetProcAddress("glBindBuffer");
    NFS2_ASSERT(glBindBuffer);
    glBufferData = (PFNGLBUFFERDATAPROC)SDL_GL_GetProcAddress("glBufferData");
    NFS2_ASSERT(glBufferData);
    glEnableVertexAttribArray = (PFNGLENABLEVERTEXATTRIBARRAYPROC)SDL_GL_GetProcAddress("glEnableVertexAttribArray");
    NFS2_ASSERT(glEnableVertexAttribArray);
    glGetUniformLocation = (PFNGLGETUNIFORMLOCATIONPROC)SDL_GL_GetProcAddress("glGetUniformLocation");
    NFS2_ASSERT(glGetUniformLocation);
    glUniformMatrix4fv = (PFNGLUNIFORMMATRIX4FVPROC)SDL_GL_GetProcAddress("glUniformMatrix4fv");
    NFS2_ASSERT(glUniformMatrix4fv);
    glUniform1i = (PFNGLUNIFORM1IPROC)SDL_GL_GetProcAddress("glUniform1i");
    NFS2_ASSERT(glUniform1i);
    glUniform4f = (PFNGLUNIFORM4FPROC)SDL_GL_GetProcAddress("glUniform4f");
    NFS2_ASSERT(glUniform4f);
    glUniform2f = (PFNGLUNIFORM2FPROC)SDL_GL_GetProcAddress("glUniform2f");
    NFS2_ASSERT(glUniform2f);
    glActiveTexture = (PFNGLACTIVETEXTUREPROC)SDL_GL_GetProcAddress("glActiveTexture");
    NFS2_ASSERT(glActiveTexture);

    glGenFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glGenFramebuffers");
    NFS2_ASSERT(glGenFramebuffers);
    glDeleteFramebuffers = (PFNGLDELETEFRAMEBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteFramebuffers");
    NFS2_ASSERT(glDeleteFramebuffers);
    glCheckFramebufferStatus = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)SDL_GL_GetProcAddress("glCheckFramebufferStatus");
    NFS2_ASSERT(glCheckFramebufferStatus);
    glBindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBindFramebuffer");
    NFS2_ASSERT(glBindFramebuffer);
    glFramebufferTexture2D = (PFNGLFRAMEBUFFERTEXTURE2DPROC)SDL_GL_GetProcAddress("glFramebufferTexture2D");
    NFS2_ASSERT(glFramebufferTexture2D);
    glFramebufferRenderbuffer = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)SDL_GL_GetProcAddress("glFramebufferRenderbuffer");
    NFS2_ASSERT(glFramebufferRenderbuffer);
    glGenRenderbuffers = (PFNGLGENRENDERBUFFERSPROC)SDL_GL_GetProcAddress("glGenRenderbuffers");
    NFS2_ASSERT(glGenRenderbuffers);
    glDeleteRenderbuffers = (PFNGLDELETERENDERBUFFERSPROC)SDL_GL_GetProcAddress("glDeleteRenderbuffers");
    NFS2_ASSERT(glDeleteRenderbuffers);
    glBindRenderbuffer = (PFNGLBINDRENDERBUFFERPROC)SDL_GL_GetProcAddress("glBindRenderbuffer");
    NFS2_ASSERT(glBindRenderbuffer);
    glRenderbufferStorage = (PFNGLRENDERBUFFERSTORAGEPROC)SDL_GL_GetProcAddress("glRenderbufferStorage");
    NFS2_ASSERT(glRenderbufferStorage);
    glDrawBuffers = (PFNGLDRAWBUFFERSPROC)SDL_GL_GetProcAddress("glDrawBuffers");
    NFS2_ASSERT(glDrawBuffers);

    glRenderbufferStorageMultisample = (PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC)SDL_GL_GetProcAddress("glRenderbufferStorageMultisample");
    if (!glRenderbufferStorageMultisample)
        glRenderbufferStorageMultisample = (PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC)SDL_GL_GetProcAddress("glRenderbufferStorageMultisampleEXT");
    glBlitFramebuffer = (PFNGLBLITFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBlitFramebuffer");
    if (!glBlitFramebuffer)
        glBlitFramebuffer = (PFNGLBLITFRAMEBUFFERPROC)SDL_GL_GetProcAddress("glBlitFramebufferEXT");

    compileShaders();
    glGenTextures(1, &m_paletteTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_paletteTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, m_palette.data());
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &m_atlas);
    glBindTexture(GL_TEXTURE_2D, m_atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, s_atlasSize, s_atlasSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    m_frontTexture = m_renderer->m_texture;
    glGenTextures(1, &m_backTexture);
    glBindTexture(GL_TEXTURE_2D, m_backTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m_renderer->m_canvasWidth*m_renderer->m_renderScale, m_renderer->m_height*m_renderer->m_renderScale, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_BLEND);

    // Compatibility OpenGL keeps vertex attribute state without a VAO.
    glGenBuffers(1, &m_vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, m_vertexBuffer);

    const unsigned width = m_renderer->m_canvasWidth*m_renderer->m_renderScale;
    const unsigned height = m_renderer->m_height*m_renderer->m_renderScale;
    glGenRenderbuffers(1, &m_depthBuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, m_depthBuffer);
    glGenFramebuffers(1, &m_framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_depthBuffer);
    GLenum drawBuffers[1] = { GL_COLOR_ATTACHMENT0 };
    glDrawBuffers(1, drawBuffers);

    GLint maxSamples = 0;
    if (glRenderbufferStorageMultisample && glBlitFramebuffer) glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    if (maxSamples >= 4) {
        glBindRenderbuffer(GL_RENDERBUFFER, m_depthBuffer);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, width, height);
        glGenRenderbuffers(2, m_colorBuffers.data());
        bool complete = true;
        for (auto color : m_colorBuffers) {
            glBindRenderbuffer(GL_RENDERBUFFER, color);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, width, height);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
            complete = (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) && complete;
        }
        const GLenum error = glGetError();
        if (complete && error == GL_NO_ERROR) {
            m_samples = 4;
            glGenFramebuffers(1, &m_resolveFramebuffer);
            glEnable(GL_MULTISAMPLE);
        } else {
            SDL_Log("Glide 4x MSAA allocation failed (GL error=0x%x); using single-sample rendering", error);
            glDeleteRenderbuffers(2, m_colorBuffers.data());
            m_colorBuffers.fill(0);
        }
    }
    if (!m_samples) {
        glBindRenderbuffer(GL_RENDERBUFFER, m_depthBuffer);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
        SDL_Log("Glide 4x MSAA unavailable; using single-sample rendering");
    }
    bindRenderTarget(m_renderBuffer);
    NFS2_ASSERT(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    SDL_Log("Glide framebuffer: %ux%u, samples=%u, GL error=0x%x", width, height, m_samples, glGetError());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    m_renderer->clearCurrent();
    });
}

GlideRenderer::~GlideRenderer()
{
    delete[] m_vertices;
    delete m_tmus[0];
    onMainThread([&] {
        m_renderer->setCurrent();
        glDeleteFramebuffers(1, &m_framebuffer);
        glDeleteFramebuffers(1, &m_resolveFramebuffer);
        glDeleteRenderbuffers(2, m_colorBuffers.data());
        glDeleteRenderbuffers(1, &m_depthBuffer);
        glDeleteBuffers(1, &m_vertexBuffer);
        glDeleteTextures(1, &m_atlas);
        glDeleteTextures(1, &m_backTexture);
        glDeleteTextures(1, &m_paletteTexture);
        m_renderer->clearCurrent();
    });
}

void GlideRenderer::compileShaders()
{
    GLuint vertexShader, fragmentShader;
    const GLint vertexShaderLen = sizeof(g_glVertexShader) - 1;
    const GLint fragmentShaderLen = sizeof(g_glFragmentShader) - 1;
    const GLchar* vertexShaderSrc = g_glVertexShader;
    const GLchar* fragmentShaderSrc = g_glFragmentShader;
    GLint status = 0;

    vertexShader = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vertexShader, 1, &vertexShaderSrc, &vertexShaderLen);
    glCompileShader(vertexShader);

    glGetShaderiv(vertexShader, GL_COMPILE_STATUS, &status);
    if (!status)
    {
        GLint maxLen = 0;
        GLsizei len = 0;
        glGetShaderiv(vertexShader, GL_INFO_LOG_LENGTH, &maxLen);
        if (maxLen > 1)
        {
            GLchar *log = (GLchar *)malloc(maxLen);
            glGetShaderInfoLog(vertexShader, maxLen, &len, log);
            SDL_LogError(SDL_LOG_CATEGORY_RENDER, "%s", log);
            free(log);
        }
    }
    fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragmentShader, 1, &fragmentShaderSrc, &fragmentShaderLen);
    glCompileShader(fragmentShader);

    glGetShaderiv(fragmentShader, GL_COMPILE_STATUS, &status);
    if (!status)
    {
        GLint maxLen = 0;
        GLsizei len = 0;
        glGetShaderiv(fragmentShader, GL_INFO_LOG_LENGTH, &maxLen);
        if (maxLen > 1)
        {
            GLchar *log = (GLchar *)malloc(maxLen);
            glGetShaderInfoLog(fragmentShader, maxLen, &len, log);
            SDL_LogError(SDL_LOG_CATEGORY_RENDER, "%s", log);
            free(log);
        }
    }

    m_shaderProgram = glCreateProgram();
    glAttachShader(m_shaderProgram, vertexShader);
    glAttachShader(m_shaderProgram, fragmentShader);
    glLinkProgram(m_shaderProgram);

    glGetProgramiv(m_shaderProgram, GL_LINK_STATUS, &status);
    if (!status)
    {
        GLint maxLen = 0;
        GLsizei len = 0;
        glGetProgramiv(m_shaderProgram, GL_INFO_LOG_LENGTH, &maxLen);
        if (maxLen > 1)
        {
            GLchar *log = (GLchar *)malloc(maxLen);
            glGetProgramInfoLog(m_shaderProgram, maxLen, &len, log);
            SDL_LogError(SDL_LOG_CATEGORY_RENDER, "%s", log);
            free(log);
        }
    }
    m_attributes[0] = glGetAttribLocation(m_shaderProgram, "g_position");
    m_attributes[1] = glGetAttribLocation(m_shaderProgram, "g_color");
    m_attributes[2] = glGetAttribLocation(m_shaderProgram, "g_texCoord");
    m_attributes[3] = glGetAttribLocation(m_shaderProgram, "g_combine");
    m_attributes[4] = glGetAttribLocation(m_shaderProgram, "g_atlasInfo");
    m_attributes[5] = glGetAttribLocation(m_shaderProgram, "g_paletteMode");
    glUseProgram(m_shaderProgram);
    m_chromaKeyUniform = glGetUniformLocation(m_shaderProgram, "u_chromaKey");
    m_chromaTextureUniform = glGetUniformLocation(m_shaderProgram, "u_chromaTexture");
    m_alphaTestUniform = glGetUniformLocation(m_shaderProgram, "u_alphaTest");
    glUniform1i(glGetUniformLocation(m_shaderProgram, "u_texture"), 0);
    glUniform1i(glGetUniformLocation(m_shaderProgram, "u_palette"), 1);
    glUseProgram(0);
    m_transform = glGetUniformLocation(m_shaderProgram, "u_transform");
    //glUniform1i(glGetUniformLocation(m_shaderProgram, "u_texture"), 0);
}

void GlideRenderer::clear(x86::reg32 color)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { clear(color); });
#endif
    submitPending();
    m_renderer->setCurrent();
    glDepthMask(true);
    bindRenderTarget(m_renderBuffer);
    glEnable(GL_SCISSOR_TEST);
    const unsigned margin=raceWidescreenMargin();
    const bool wide=isWidescreenRaceFrame();
    const bool primary=m_clipRectangle[0]==0 && m_clipRectangle[2]==int(m_renderer->m_width);
    // The game clears before it establishes this frame's camera. Clear the
    // full allocated width even while the preceding/menu frame is 4:3, or
    // stale near depth in the side areas will hide world geometry there.
    const int clipX=primary ? 0 : m_clipRectangle[0]+int(wide && !primary ? margin*2 : margin);
    const int clipWidth=primary ? int(m_renderer->m_canvasWidth) : m_clipRectangle[2];
    glScissor(clipX*m_renderer->m_renderScale,m_clipRectangle[1]*m_renderer->m_renderScale,clipWidth*m_renderer->m_renderScale,m_clipRectangle[3]*m_renderer->m_renderScale);
    glClearColor(float(color >> 16 & 0xff)/255.0f, float(color >> 8 & 0xff)/255.0f, float(color >> 0 & 0xff)/255.0f, 0.0f);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    m_colorDirty[m_renderBuffer == 0 ? 0 : 1] = true;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_renderer->clearCurrent();
}

void GlideRenderer::render(x86::reg32 buffer)
{
    if (buffer != m_renderBuffer) submitPending();
    m_renderBuffer = buffer;
    m_renderer->m_currentBuffer = buffer;
}

void GlideRenderer::setClipWindow(x86::reg32 minX, x86::reg32 minY, x86::reg32 maxX, x86::reg32 maxY)
{
    const auto left = std::min(minX, m_renderer->m_width);
    const auto top = std::min(minY, m_renderer->m_height);
    const auto right = std::max(left, std::min(maxX, m_renderer->m_width));
    const auto bottom = std::max(top, std::min(maxY, m_renderer->m_height));
    const std::array<int, 4> rectangle{{int(left), int(top), int(right-left), int(bottom-top)}};
    if (rectangle == m_clipRectangle) return;
    // Drain old geometry before changing the clip used by subsequent commands.
    submitPending();
    m_clipRectangle = rectangle;
}

void GlideRenderer::flush()
{
    if (!m_vertexCount || (!m_drawCalls.empty() && m_drawCalls.back().lastTriangle == m_vertexCount)) return;
    DrawCall dcall;
    dcall.depthEnabled = m_depthMode != 0;
    dcall.zTest = m_zTest;
    dcall.zBuffer = m_zBuffer;
    dcall.alphaBlend = m_alphaBlend;
    dcall.chromaKeyEnabled = m_chromaKeyEnabled;
    dcall.colorOtherTexture = m_colorOtherTexture;
    dcall.chromaKey = m_chromaKey;
    dcall.alphaTestFunction = m_alphaTestFunction;
    dcall.alphaTestReference = m_alphaTestReference;
    dcall.blendFactors = m_blendFactors;
    dcall.lastTriangle = m_vertexCount;
    m_drawCalls.push_back(dcall);
}

// Buffer 0 is the displayed/front surface; buffer 1 is the back surface.
// Keep separate multisample colour surfaces so rendering/clearing either one
// cannot overwrite the other, including across repeated swaps without a clear.
void GlideRenderer::bindRenderTarget(unsigned buffer)
{
    glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    if (m_samples)
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_colorBuffers[buffer == 0 ? 0 : 1]);
    else
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, buffer == 0 ? m_frontTexture : m_backTexture, 0);
}

void GlideRenderer::resolveTarget(unsigned buffer)
{
    if (!m_samples || !m_colorDirty[buffer]) return;
    bindRenderTarget(buffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_resolveFramebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, buffer == 0 ? m_frontTexture : m_backTexture, 0);
    // The most recent draw may have been clipped to the rear-view mirror.
    // Resolve the whole surface at identical dimensions, without resampling.
    glPushAttrib(GL_SCISSOR_BIT);
    glDisable(GL_SCISSOR_TEST);
    const unsigned width = m_renderer->m_canvasWidth*m_renderer->m_renderScale;
    const unsigned height = m_renderer->m_height*m_renderer->m_renderScale;
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glPopAttrib();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_colorDirty[buffer] = false;
}

void GlideRenderer::submitPending()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { submitPending(); });
#endif
    if (!m_vertexCount && !m_renderer->m_pendingLfbBuffer) return;
    m_renderer->setCurrent();
    // A staged CPU background belongs underneath all geometry, including
    // batches submitted before swap because an atlas upload needs ordering.
    if (m_renderer->m_pendingLfbBuffer) {
        const auto displayed = m_renderer->m_texture;
        m_renderer->m_texture = m_backTexture;
        m_renderer->uploadBuffer(m_renderer->m_pendingLfbBuffer);
        m_renderer->m_texture = displayed;
        m_renderer->m_pendingLfbBuffer = 0;
        if (m_samples) {
            // Replicate each software-background pixel into every sample before
            // drawing geometry. This copy must ignore a stale mirror scissor.
            bindRenderTarget(1);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_resolveFramebuffer);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_backTexture, 0);
            glPushAttrib(GL_SCISSOR_BIT);
            glDisable(GL_SCISSOR_TEST);
            const unsigned width = m_renderer->m_canvasWidth*m_renderer->m_renderScale;
            const unsigned height = m_renderer->m_height*m_renderer->m_renderScale;
            glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glPopAttrib();
            m_colorDirty[1] = true;
        }
    }
    bindRenderTarget(m_renderBuffer);
    if (m_vertexCount)
    {
        m_colorDirty[m_renderBuffer == 0 ? 0 : 1] = true;
        glEnable(GL_SCISSOR_TEST);
        const unsigned margin=raceWidescreenMargin();
    const bool wide=isWidescreenRaceFrame();
    const bool primary=m_clipRectangle[0]==0 && m_clipRectangle[2]==int(m_renderer->m_width);
    const int clipX=primary && wide ? 0 : m_clipRectangle[0]+int(wide && !primary ? margin*2 : margin);
    const int clipWidth=primary && wide ? int(m_renderer->m_canvasWidth) : m_clipRectangle[2];
    glScissor(clipX*m_renderer->m_renderScale,m_clipRectangle[1]*m_renderer->m_renderScale,clipWidth*m_renderer->m_renderScale,m_clipRectangle[3]*m_renderer->m_renderScale);
        flush();
        glViewport(0, 0, m_renderer->m_canvasWidth*m_renderer->m_renderScale, m_renderer->m_height*m_renderer->m_renderScale);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0, m_renderer->m_canvasWidth, 0, m_renderer->m_height, 0, -65536.0f);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glUseProgram(m_shaderProgram);
        float matrix[16];
        glGetFloatv(GL_PROJECTION_MATRIX, matrix);
        glUniformMatrix4fv(m_transform, 1, GL_FALSE, matrix);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, m_paletteTexture);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, m_atlas);
        glBindBuffer(GL_ARRAY_BUFFER, m_vertexBuffer);
        glBufferData(GL_ARRAY_BUFFER, sizeof(GlVertex)*m_vertexCount, m_vertices, GL_STREAM_DRAW);
        glVertexAttribPointer(m_attributes[0], 3, GL_FLOAT, GL_FALSE, sizeof(GlVertex), 0);
        glEnableVertexAttribArray(m_attributes[0]);
        glVertexAttribPointer(m_attributes[1], 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GlVertex), (const void*)(4*3));
        glEnableVertexAttribArray(m_attributes[1]);
        glVertexAttribPointer(m_attributes[2], 2, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (const void*)(4*4));
        glEnableVertexAttribArray(m_attributes[2]);
        glVertexAttribPointer(m_attributes[3], 4, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (const void*)(4*6));
        glEnableVertexAttribArray(m_attributes[3]);
        glVertexAttribPointer(m_attributes[4], 4, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (const void*)(4*10));
        glEnableVertexAttribArray(m_attributes[4]);
        glVertexAttribPointer(m_attributes[5], 1, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (const void*)(4*14));
        glEnableVertexAttribArray(m_attributes[5]);
        x86::reg32 first = 0;
        for (std::vector<DrawCall>::const_iterator it = m_drawCalls.begin(); it != m_drawCalls.end(); ++it)
        {
            if (it->depthEnabled)
            {
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(it->zTest ? GL_LEQUAL : GL_ALWAYS);
            }
            else
            {
                glDisable(GL_DEPTH_TEST);
            }
            glDepthMask(it->zBuffer ? GL_TRUE : GL_FALSE);
            glBlendFuncSeparate(it->blendFactors[0], it->blendFactors[1], it->blendFactors[2], it->blendFactors[3]);
            glUniform4f(m_chromaKeyUniform, (it->chromaKey >> 16) & 255,
                        (it->chromaKey >> 8) & 255, it->chromaKey & 255, it->chromaKeyEnabled ? 1.f : 0.f);
            glUniform1i(m_chromaTextureUniform, it->colorOtherTexture);
            glUniform2f(m_alphaTestUniform, float(it->alphaTestFunction), float(it->alphaTestReference));
            glDrawArrays(GL_TRIANGLES, first, it->lastTriangle-first);
            first = it->lastTriangle;
        }
        m_drawCalls.clear();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(0);
    glFlush();
    m_vertexCount = 0;
    m_renderer->clearCurrent();
}

void GlideRenderer::swap()
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { swap(); });
#endif
    m_renderer->setCurrent();
    static unsigned frameDiagnostics = 0;
    if (frameDiagnostics++ < 5) {
        size_t frontCount=0, backCount=0;
        const auto* front=&m_renderer->m_application->getMemory<x86::reg8>(m_renderer->getFrontBuffer());
        const auto* back=&m_renderer->m_application->getMemory<x86::reg8>(m_renderer->getBackBuffer());
        for (size_t i=0; i<size_t(m_renderer->m_width)*m_renderer->m_height*2; i+=17) {
            frontCount += front[i] != 0;
            backCount += back[i] != 0;
        }
        SDL_Log("Glide frame diagnostics: vertices=%u front nonzero=%zu back nonzero=%zu", m_vertexCount, frontCount, backCount);
    }
    m_renderer->clearCurrent();
    submitPending();
    m_renderer->setCurrent();
    resolveTarget(0);
    resolveTarget(1);
    std::swap(m_frontTexture, m_backTexture);
    std::swap(m_colorBuffers[0], m_colorBuffers[1]);
    std::swap(m_colorDirty[0], m_colorDirty[1]);
    m_renderer->m_texture = m_frontTexture;
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
    SDL_GL_SetSwapInterval(mode ? (int)(mode->refresh_rate / 60) : 1);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glUseProgram(0);
    glFlush();
    glBindTexture(GL_TEXTURE_2D, m_renderer->m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    m_renderer->present();
    m_renderer->clearCurrent();
    m_vertexCount = 0;
    endWidescreenRaceFrame();
}

x86::reg32 GlideRenderer::textureMemStart(x86::reg32 tmu)
{
    return m_tmus[tmu]->textureMemStart() + sizeof(GlTextureSlot*);
}

x86::reg32 GlideRenderer::textureMemEnd(x86::reg32 tmu)
{
    return m_tmus[tmu]->textureMemEnd();
}

x86::reg32 GlideRenderer::getTextureMemSize(x86::reg32 /*largeMipmapSize*/, x86::reg32 /*smallMipmapSize*/, TextureFormat /*format*/)
{
    return sizeof(GlTextureSlot*);
}

void GlideRenderer::setDepthMode(x86::reg32 mode)
{
    NFS2_ASSERT(mode <= 4);
    if (mode != m_depthMode) {
        flush();
        m_depthMode = mode;
        static unsigned diagnostics = 0;
        if (diagnostics++ < 8) SDL_Log("Glide depth mode: %u", mode);
    }
}

void GlideRenderer::setZWrite(bool enable)
{
    if (enable != m_zBuffer)
    {
        flush();
        m_zBuffer = enable;
    }
}

void GlideRenderer::setZTest(bool enable)
{
    if (enable != m_zTest)
    {
        flush();
        m_zTest = enable;
    }
}

void GlideRenderer::setAlphaBlendDst(AlphaBlend method)
{
    if (m_alphaBlend != (method == AB_1mSrcAlpha))
    {
        flush();
        m_alphaBlend = method == AB_1mSrcAlpha;
    }
}

void GlideRenderer::setBlendFactors(const std::array<unsigned int, 4>& factors)
{
    if (factors != m_blendFactors) {
        flush();
        m_blendFactors = factors;
    }
}

void GlideRenderer::setColorFactor(float colorFactor)
{
    m_colorFactor = colorFactor;
}

void GlideRenderer::setAlphaFactor(float alphaFactor)
{
    m_alphaFactor = alphaFactor;
}

void GlideRenderer::setChromaKeyEnabled(bool enabled)
{
    if (enabled != m_chromaKeyEnabled) {
        flush();
        m_chromaKeyEnabled = enabled;
    }
}

void GlideRenderer::setChromaKey(x86::reg32 rgb)
{
    rgb &= 0xffffff;
    if (rgb != m_chromaKey) {
        flush();
        m_chromaKey = rgb;
    }
}

void GlideRenderer::setColorOtherTexture(bool texture)
{
    if (texture != m_colorOtherTexture) {
        flush();
        m_colorOtherTexture = texture;
    }
}

void GlideRenderer::setAlphaTestFunction(x86::reg32 function)
{
    NFS2_ASSERT(function <= 7);
    if (function != m_alphaTestFunction) {
        flush();
        m_alphaTestFunction = function;
    }
}

void GlideRenderer::setAlphaTestReference(x86::reg8 reference)
{
    if (reference != m_alphaTestReference) {
        flush();
        m_alphaTestReference = reference;
    }
}

void GlideRenderer::setTexture(x86::reg32 tmu, x86::reg32 address)
{
    NFS2_ASSERT(tmu == 0);
    GlTextureSlot** info = m_tmus[tmu]->getTextureInfo(address);
    m_textureOffsetW = 256 >> (*info)->lod;
    m_textureOffsetX = (*info)->x;
    m_textureOffsetY = (*info)->y;
    m_texturePaletteMode = float((*info)->paletteMode);
}

void GlideRenderer::setPalette(const x86::reg32* colors)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { setPalette(colors); });
#endif
    if (std::equal(m_palette.begin(), m_palette.end(), colors)) return;
    // Palette changes affect existing index textures, but not already queued draws.
    submitPending();
    std::copy(colors, colors + 256, m_palette.begin());
    std::array<x86::reg32, 256> rgba;
    for (unsigned i=0; i<256; ++i) rgba[i] = (colors[i] << 8) | 0xff;
    m_renderer->setCurrent();
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_paletteTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, rgba.data());
    glActiveTexture(GL_TEXTURE0);
    m_renderer->clearCurrent();
}

void GlideRenderer::setTextureData(x86::reg32 tmu, x86::reg32 address, const void* data,
                                   x86::reg32 largeMipmap, x86::reg32 smallMipmap, TextureFormat format)
{
#ifdef __APPLE__
    if (!SDL_IsMainThread()) return onMainThread([&] { setTextureData(tmu, address, data, largeMipmap, smallMipmap, format); });
#endif
    NFS2_ASSERT(tmu == 0);
    x86::reg32 largeMipmapSize = 256 >> largeMipmap;
    x86::reg32 smallMipmapSize = 256 >> smallMipmap;

    // Preserve draw/upload order before reusing any atlas region. Earlier
    // triangles must sample the old pixels, even when no frame has swapped yet.
    submitPending();
    m_renderer->setCurrent();
    glBindTexture(GL_TEXTURE_2D, m_atlas);
    GlTextureSlot** info = m_tmus[tmu]->getTextureInfo(address);
    if (*info)
    {
        m_tmus[tmu]->returnTextureSlot(*info);
    }
    *info = m_tmus[tmu]->reserveTextureSlot(largeMipmap);
    (*info)->paletteMode = format == TF_PALETTE_8 ? 1 : (format == TF_ALPHA_PALETTE_88 ? 2 : 0);

    x86::reg32 x = (*info)->x;
    x86::reg32 y = (*info)->y;
    x86::reg32* textureData = reinterpret_cast<x86::reg32*>(malloc(largeMipmapSize*largeMipmapSize*4));
    x86::reg32 lod = 0;
    for (; largeMipmapSize >= smallMipmapSize; ++lod, largeMipmapSize >>= 1)
    {
        const x86::reg16* pixelData = reinterpret_cast<const x86::reg16*>(data);
        for (x86::reg32 i = 0; i < largeMipmapSize*largeMipmapSize; ++i)
        {
            textureData[i] = 0;
            switch(format)
            {
            case TF_PALETTE_8:
                textureData[i] = (x86::reg32(reinterpret_cast<const x86::reg8*>(data)[i]) << 24) | 0x00ff00ff;
                break;
            case TF_ALPHA_PALETTE_88:
                textureData[i] = ((pixelData[i] & 255u) << 24) | ((pixelData[i] >> 8) << 16) | 0xff;
                break;
            case TF_RGBA_8888:
                textureData[i] = reinterpret_cast<const x86::reg32*>(data)[i];
                break;
            case TF_RGB_565:
                textureData[i] = (((pixelData[i] >> 11) * 255 / 31) << 24)
                               | ((((pixelData[i] >> 5) & 63) * 255 / 63) << 16)
                               | (((pixelData[i] & 31) * 255 / 31) << 8)
                               | 0xff;
                break;
            case TF_ARGB_1555:
                textureData[i] = (((pixelData[i] & 0x7c00) >> 10) * 0xff / 0x1f) << 24
                               | (((pixelData[i] & 0x03e0) >> 5) * 0xff / 0x1f)  << 16
                               | (((pixelData[i] & 0x001f) >> 0) * 0xff / 0x1f)  << 8
                               | ((pixelData[i] & 0x8000) ? 0xff : 0x00);
                break;
            case TF_ARGB_4444:
                {
                    x86::reg8 r = pixelData[i] >> 8  & 0xf;
                    x86::reg8 g = pixelData[i] >> 4  & 0xf;
                    x86::reg8 b = pixelData[i]       & 0xf;
                    x86::reg8 a = pixelData[i] >> 12 & 0xf;
                    textureData[i] = r << 28
                                   | r << 24
                                   | g << 20
                                   | g << 16
                                   | b << 12
                                   | b << 8
                                   | a << 4
                                   | a;
                    break;
                    }
            default:
                NFS2_ASSERT(false);
            }
        }
        glTexSubImage2D(GL_TEXTURE_2D, lod, x, y, largeMipmapSize, largeMipmapSize, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, textureData);
        data = pixelData + largeMipmapSize * largeMipmapSize;
        break;
    }
    for (x86::reg32 mmSize = largeMipmapSize; mmSize >= 1; ++lod, mmSize >>= 1)
    {
        /* TODO */
        //glTexSubImage2D(GL_TEXTURE_2D, lod, 0, 0, mmSize, mmSize, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, textureData);
    }
    static unsigned textureDiagnostics = 0;
    if (textureDiagnostics++ < 3) SDL_Log("Glide texture: first RGBA=%08x, width=%u, attributes=%d,%d,%d,%d,%d", textureData[0], largeMipmapSize,m_attributes[0],m_attributes[1],m_attributes[2],m_attributes[3],m_attributes[4]);
    free(textureData);
    m_renderer->clearCurrent();
}

// The NFS II Glide executable uses the Voodoo XY snap bias (3 * 2^18).
// Recover screen coordinates before passing them to a conventional GPU API.
static float screenCoordinate(float coordinate)
{
    constexpr float bias = 786432.f;
    return coordinate > bias - 65536.f && coordinate < bias + 65536.f ? coordinate - bias : coordinate;
}

// Capture both clamp axes in each vertex so queued batches retain their state.
void GlideRenderer::setTextureClamp(x86::reg32 tmu, bool clampS, bool clampT)
{
    NFS2_ASSERT(tmu == 0);
    m_textureWrap = (clampS ? 0u : 1u) | (clampT ? 0u : 2u);
}

void GlideRenderer::drawTriangle(const GrVertex* a, const GrVertex* b, const GrVertex* c)
{
    static unsigned vertexDiagnostics = 0;
    if (vertexDiagnostics++ < 4) SDL_Log("Glide triangle: pos=(%f,%f,%f) rgba=(%f,%f,%f,%f) oow=%f tex=(%f,%f) combine=(%f,%f) atlas=%u,%u,%u", a->x,a->y,a->ooz,a->r,a->g,a->b,a->a,a->oow,a->tmuvtx[0].sow,a->tmuvtx[0].tow,m_colorFactor,m_alphaFactor,m_textureOffsetX,m_textureOffsetY,m_textureOffsetW);
    const float centerX=(screenCoordinate(a->x)+screenCoordinate(b->x)+screenCoordinate(c->x))/3.f;
    const float centerY=(screenCoordinate(a->y)+screenCoordinate(b->y)+screenCoordinate(c->y))/3.f;
    const float maxY=std::max({screenCoordinate(a->y),screenCoordinate(b->y),screenCoordinate(c->y)});
    const auto screenX=[&](const GrVertex* vertex) {
        return widescreenDrawX(screenCoordinate(vertex->x),centerX,centerY,maxY);
    };
    // Glide limits depth in hardware; XY/menu primitives may leave OOZ
    // outside that range, particularly while depth testing is disabled.
    auto depth = [&](const GrVertex* vertex) {
        if (m_depthMode == 0) return 0.f;
        if (m_depthMode == 2 || m_depthMode == 4) {
            // Glide W buffering consumes OOW; OOZ may be uninitialized.
            // Reverse reciprocal W preserves near/far comparisons in GL.
            const float oow = std::isfinite(vertex->oow) ? std::clamp(vertex->oow, 0.f, 1.f) : 0.f;
            return (1.f - oow) * 65536.f;
        }
        return std::isfinite(vertex->ooz) ? std::clamp(vertex->ooz, 0.f, 65535.f) : 0.f;
    };
    m_vertices[m_vertexCount].x = screenX(a);
    m_vertices[m_vertexCount].y = screenCoordinate(a->y);
    m_vertices[m_vertexCount].z = depth(a);
    m_vertices[m_vertexCount].color = (x86::reg8)(a->r)
                                    | (x86::reg8)(a->g) << 8
                                    | (x86::reg8)(a->b) << 16
                                    | (x86::reg8)(a->a) << 24;
    m_vertices[m_vertexCount].u = a->tmuvtx[0].sow;
    m_vertices[m_vertexCount].v = a->tmuvtx[0].tow;
    m_vertices[m_vertexCount].colorCombine = m_colorFactor;
    m_vertices[m_vertexCount].alphaCombine = m_alphaFactor;
    m_vertices[m_vertexCount].atlasSize = s_atlasSize;
    m_vertices[m_vertexCount].texWrap = float(m_textureWrap);
    m_vertices[m_vertexCount].u2 = a->oow;
    m_vertices[m_vertexCount].width = float(m_textureOffsetW);
    m_vertices[m_vertexCount].offX = float(m_textureOffsetX);
    m_vertices[m_vertexCount].offY = float(m_textureOffsetY);
    m_vertices[m_vertexCount].paletteMode = m_texturePaletteMode;
    m_vertexCount++;

    m_vertices[m_vertexCount].x = screenX(b);
    m_vertices[m_vertexCount].y = screenCoordinate(b->y);
    m_vertices[m_vertexCount].z = depth(b);
    m_vertices[m_vertexCount].color = (x86::reg8)(b->r)
                                              | (x86::reg8)(b->g) << 8
                                              | (x86::reg8)(b->b) << 16
                                              | (x86::reg8)(b->a) << 24;
    m_vertices[m_vertexCount].u = b->tmuvtx[0].sow;
    m_vertices[m_vertexCount].v = b->tmuvtx[0].tow;
    m_vertices[m_vertexCount].colorCombine = m_colorFactor;
    m_vertices[m_vertexCount].alphaCombine = m_alphaFactor;
    m_vertices[m_vertexCount].atlasSize = s_atlasSize;
    m_vertices[m_vertexCount].texWrap = float(m_textureWrap);
    m_vertices[m_vertexCount].u2 = b->oow;
    m_vertices[m_vertexCount].width = float(m_textureOffsetW);
    m_vertices[m_vertexCount].offX = float(m_textureOffsetX);
    m_vertices[m_vertexCount].offY = float(m_textureOffsetY);
    m_vertices[m_vertexCount].paletteMode = m_texturePaletteMode;
    m_vertexCount++;

    m_vertices[m_vertexCount].x = screenX(c);
    m_vertices[m_vertexCount].y = screenCoordinate(c->y);
    m_vertices[m_vertexCount].z = depth(c);
    m_vertices[m_vertexCount].color = (x86::reg8)(c->r)
                                              | (x86::reg8)(c->g) << 8
                                              | (x86::reg8)(c->b) << 16
                                              | (x86::reg8)(c->a) << 24;
    m_vertices[m_vertexCount].u = c->tmuvtx[0].sow;
    m_vertices[m_vertexCount].v = c->tmuvtx[0].tow;
    m_vertices[m_vertexCount].colorCombine = m_colorFactor;
    m_vertices[m_vertexCount].alphaCombine = m_alphaFactor;
    m_vertices[m_vertexCount].texWrap = float(m_textureWrap);
    m_vertices[m_vertexCount].u2 = c->oow;
    m_vertices[m_vertexCount].atlasSize = s_atlasSize;
    m_vertices[m_vertexCount].width = float(m_textureOffsetW);
    m_vertices[m_vertexCount].offX = float(m_textureOffsetX);
    m_vertices[m_vertexCount].offY = float(m_textureOffsetY);
    m_vertices[m_vertexCount].paletteMode = m_texturePaletteMode;
    m_vertexCount++;

    NFS2_ASSERT(m_vertexCount < s_maxVertexCount);
}

}
