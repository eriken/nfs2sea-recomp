#ifndef LIB_GLIDERENDERER_H_
#define LIB_GLIDERENDERER_H_

#include <lib/winapp.h>
#include <array>
#include <cstdint>
#include <unordered_map>
#include <winapi/types.h>

namespace win32
{

class Renderer;

enum TextureFormat
{
    TF_RGB_565,
    TF_ARGB_1555,
    TF_ARGB_4444,
    TF_RGBA_8888,
    TF_PALETTE_8,
    TF_ALPHA_PALETTE_88,
};

enum AlphaBlend
{
    AB_1mSrcAlpha,
    AB_1
};

static const x86::reg32 RENDERER_NUM_TMU    = 2;

struct GrTmuVertex
{
    float  sow;
    float  tow;
    float  oow;
};

struct GrVertex
{
    float x, y, z;
    float r, g, b;
    float ooz;
    float a;
    float oow;
    GrTmuVertex  tmuvtx[RENDERER_NUM_TMU];
};

struct GlVertex;

struct DrawCall
{
    x86::reg32 lastTriangle;
    bool depthEnabled;
    bool zTest;
    bool zBuffer;
    bool alphaBlend;
    bool chromaKeyEnabled;
    bool colorOtherTexture;
    x86::reg32 chromaKey;
    x86::reg32 alphaTestFunction;
    x86::reg8 alphaTestReference;
    std::array<unsigned int, 4> blendFactors;
    unsigned texture;
    unsigned textureWrap;
    bool minFilter, magFilter;
    unsigned mipmapMode;
    bool lodBlend;
    unsigned fogMode;
    x86::reg32 fogColor;
    std::array<float, 64> fogTable;
};

class GlideRenderer: public GenericResource
{
    friend struct GlideRendererTestAccess;
public:
    GlideRenderer(Renderer* renderer);
    ~GlideRenderer();

    void clear(x86::reg32 color);
    void swap();
    void render(x86::reg32 buffer);
    void setClipWindow(x86::reg32 minX, x86::reg32 minY, x86::reg32 maxX, x86::reg32 maxY);
    x86::reg32 textureMemStart(x86::reg32 tmu);
    x86::reg32 textureMemEnd(x86::reg32 tmu);
    x86::reg32 getTextureMemSize(x86::reg32 tmu, x86::reg32 largeMipmapSize, TextureFormat format);
    void setDepthMode(x86::reg32 mode);
    void setZWrite(bool enable);
    void setZTest(bool enable);
    void setAlphaBlendDst(AlphaBlend method);
    void setBlendFactors(const std::array<unsigned int, 4>& factors);
    void setColorFactor(float colorFactor);
    void setAlphaFactor(float alphaFactor);
    void setChromaKeyEnabled(bool enabled);
    void setChromaKey(x86::reg32 rgb);
    void setColorOtherTexture(bool texture);
    void setAlphaTestFunction(x86::reg32 function);
    void setAlphaTestReference(x86::reg8 reference);
    void setFogColor(x86::reg32 rgb);
    void setFogMode(x86::reg32 mode);
    void setFogTable(const x86::reg8* table);
    void setTextureFilter(x86::reg32 tmu, bool minBilinear, bool magBilinear);
    void setMipmapMode(x86::reg32 tmu, x86::reg32 mode, bool lodBlend);
    void setTextureClamp(x86::reg32 tmu, bool clampS, bool clampT);
    void setTexture(x86::reg32 tmu, x86::reg32 address);
    void setPalette(const x86::reg32* colors);
    void setTextureData(x86::reg32 tmu, x86::reg32 address, const void* data,
                        x86::reg32 largeMipmap, x86::reg32 smallMimmap, TextureFormat format);
    void drawTriangle(const GrVertex* a, const GrVertex* b, const GrVertex* c);

private:
    struct Texture {
        unsigned id = 0;
        unsigned width = 0;
        std::uint64_t paletteRevision = 0;
        TextureFormat format = TF_RGBA_8888;
        // Packed source levels retain palette indices; never average indices.
        std::vector<std::vector<x86::reg32>> levels;
    };
    void uploadTexture(Texture& texture);
    void setScissor(int x, int y, int width, int height);
    void bindRenderTarget(unsigned buffer);
    void resolveTarget(unsigned buffer);
    void submitPending();
    void compileShaders();
    void flush();

private:
    Renderer*               m_renderer;
    unsigned int            m_depthBuffer;
    unsigned int            m_framebuffer;
    unsigned int            m_resolveFramebuffer = 0;
    std::array<unsigned int, 2> m_colorBuffers{};
    std::array<bool, 2>      m_colorDirty{};
    unsigned                m_samples = 0;
    GlVertex*               m_vertices;
    x86::reg32              m_vertexCount;
    std::vector<DrawCall>   m_drawCalls;
    unsigned int            m_vertexBuffer;
    unsigned int            m_shaderProgram;
    unsigned int            m_frontTexture;
    unsigned int            m_backTexture;
    x86::reg32              m_renderBuffer = 1;
    std::array<int, 4>      m_clipRectangle;
    std::unordered_map<x86::reg32, Texture> m_textures;
    x86::reg32              m_textureAddress = 0;
    std::array<x86::reg32, 256> m_palette{};
    std::uint64_t                m_paletteRevision = 1;
    unsigned                m_textureWrap = 3; // S and T default to wrap.
    bool                    m_minFilter = true, m_magFilter = true;
    unsigned                m_mipmapMode = 0;
    bool                    m_lodBlend = false;
    float                   m_maxAnisotropy = 1;
    unsigned                m_fogMode = 0;
    x86::reg32              m_fogColor = 0;
    std::array<float, 64>    m_fogTable{};
    int                     m_fogModeUniform, m_fogColorUniform, m_fogTableUniform;
    int                     m_attributes[4];
    int                     m_transform;
    int                     m_chromaKeyUniform;
    int                     m_chromaTextureUniform;
    int                     m_alphaTestUniform;
    float                   m_colorFactor;
    float                   m_alphaFactor;
    x86::reg32              m_depthMode = 0;
    bool                    m_zBuffer;
    bool                    m_zTest;
    bool                    m_alphaBlend;
    bool                    m_chromaKeyEnabled = false;
    bool                    m_colorOtherTexture = true;
    x86::reg32              m_chromaKey = 0; // Canonical 0xRRGGBB.
    x86::reg32              m_alphaTestFunction = 7; // GR_CMP_ALWAYS.
    x86::reg8               m_alphaTestReference = 0;
    std::array<unsigned int, 4> m_blendFactors;
};

}

#endif
