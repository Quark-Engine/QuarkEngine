#include "ft2build.h"
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <filesystem>
#include <cmath>
#include <string>
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <memory>

#if _WIN32
#include <cstdlib>

#elif __APPLE__
#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>

#endif

#include "engine/glyph_triangulator.h"
#include "engine/ui_font_cache.h"
#include "text_mesh.h"

namespace fs = std::filesystem;

struct SFTOutlineCtx
{
    std::vector<std::vector<Vector2>> m_vContours;
    Vector2 m_Current = { 0, 0 };
    float m_Scale = 1.0f;
};

static std::string LowercaseCopy(const std::string& str)
{
    std::string result = str;

    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c)
                   {
                       return std::tolower(c);
                   });

    return result;
}

CFreetypeTextMesh::~CFreetypeTextMesh()
{
    Unload();
}

void CFreetypeTextMesh::Init()
{
    if (m_pLibrary)
    {
        return;
    }

    FT_Library pLibrary = nullptr;
    if (FT_Init_FreeType(&pLibrary))
    {
        TraceLog(LogLevel::Error, "Freetype", "failed to init");
        return;
    }
    m_pLibrary = pLibrary;
}

void CFreetypeTextMesh::Unload()
{
    if (m_pLibrary)
    {
        FT_Done_FreeType(m_pLibrary);
        m_pLibrary = nullptr;
    }
}

bool CFreetypeTextMesh::IsReady() const
{
    return m_pLibrary != nullptr;
}

namespace
{
    using TFontList = std::vector<std::pair<std::string, std::string>>;

    TFontList FindFonts(const fs::path& directory)
    {
        TFontList vFonts;
        std::error_code ec;
        for (fs::recursive_directory_iterator iterator(directory, fs::directory_options::skip_permission_denied, ec),
             end;
             !ec && iterator != end; iterator.increment(ec))
        {
            const fs::path& path = iterator->path();
            const std::string ext = LowercaseCopy(path.extension().string());
            std::error_code entryError;
            if ((ext == ".ttf" || ext == ".otf") && iterator->is_regular_file(entryError))
            {
                vFonts.emplace_back(path.stem().string(), path.generic_string());
            }
        }
        std::sort(vFonts.begin(), vFonts.end());
        return vFonts;
    }

    TFontList FindEngineFonts()
    {
        for (const std::string& directory :
             { std::string("assets/font"), std::string("../assets/font"), std::string("../../assets/font"),
               quark::ui::CUiFontCache::Get().GetSearchDirectory() })
        {
            TFontList vFonts = FindFonts(directory);
            if (!vFonts.empty())
            {
                return vFonts;
            }
        }
        return {};
    }
} // anonymous

std::vector<std::pair<std::string, std::string>> CFreetypeTextMesh::GetSystemFonts(const std::string& projectPath)
{
    TFontList vResult = FindEngineFonts();
    if (!projectPath.empty())
    {
        const fs::path resources = fs::path(projectPath) / "resources";
        for (auto& [name, path] : FindFonts(resources))
        {
            vResult.emplace_back(name, fs::path(path).lexically_relative(resources).generic_string());
        }
        std::sort(vResult.begin(), vResult.end());
    }
    return vResult;
}

static void PushQuadBezier(std::vector<Vector2>& vOut, Vector2 point0, Vector2 point1, Vector2 point2, int steps = 8)
{
    for (int i = 1; i <= steps; i++)
    {
        float t = (float)i / steps;
        float it = 1.f - t;

        vOut.push_back({ it * it * point0.x + 2 * it * t * point1.x + t * t * point2.x,
                         it * it * point0.y + 2 * it * t * point1.y + t * t * point2.y });
    }
}

static void PushCubicBezier(std::vector<Vector2>& vOut, Vector2 point0, Vector2 point1, Vector2 point2, Vector2 point3,
                            int steps = 8)
{
    for (int i = 1; i <= steps; i++)
    {
        float t = (float)i / steps, it = 1.f - t;
        vOut.push_back(
            { it * it * it * point0.x + 3 * it * it * t * point1.x + 3 * it * t * t * point2.x + t * t * t * point3.x,
              it * it * it * point0.y + 3 * it * it * t * point1.y + 3 * it * t * t * point2.y +
                  t * t * t * point3.y });
    }
}

static int FtMoveTo(const FT_Vector* pTo, void* pUser)
{
    SFTOutlineCtx* pCtx = (SFTOutlineCtx*)pUser;

    pCtx->m_vContours.push_back({});
    pCtx->m_Current = { (float)pTo->x * pCtx->m_Scale, (float)pTo->y * pCtx->m_Scale };
    pCtx->m_vContours.back().push_back(pCtx->m_Current);

    return 0;
}

static int FtLineTo(const FT_Vector* pTo, void* pUser)
{
    SFTOutlineCtx* pCtx = (SFTOutlineCtx*)pUser;

    pCtx->m_Current = { (float)pTo->x * pCtx->m_Scale, (float)pTo->y * pCtx->m_Scale };

    if (!pCtx->m_vContours.empty())
    {
        pCtx->m_vContours.back().push_back(pCtx->m_Current);
    }

    return 0;
}

static int FtConicTo(const FT_Vector* pCtrl, const FT_Vector* pTo, void* pUser)
{
    SFTOutlineCtx* pCtx = (SFTOutlineCtx*)pUser;
    if (pCtx->m_vContours.empty())
    {
        return 0;
    }

    Vector2 point1 = { (float)pCtrl->x * pCtx->m_Scale, (float)pCtrl->y * pCtx->m_Scale };
    Vector2 point2 = { (float)pTo->x * pCtx->m_Scale, (float)pTo->y * pCtx->m_Scale };

    PushQuadBezier(pCtx->m_vContours.back(), pCtx->m_Current, point1, point2);
    pCtx->m_Current = point2;

    return 0;
}

static int FtCubicTo(const FT_Vector* pC1, const FT_Vector* pC2, const FT_Vector* pTo, void* pUser)
{
    auto* pCtx = (SFTOutlineCtx*)pUser;
    if (pCtx->m_vContours.empty())
    {
        return 0;
    }

    Vector2 point1 = { (float)pC1->x * pCtx->m_Scale, (float)pC1->y * pCtx->m_Scale };
    Vector2 point2 = { (float)pC2->x * pCtx->m_Scale, (float)pC2->y * pCtx->m_Scale };
    Vector2 point3 = { (float)pTo->x * pCtx->m_Scale, (float)pTo->y * pCtx->m_Scale };

    PushCubicBezier(pCtx->m_vContours.back(), pCtx->m_Current, point1, point2, point3);
    pCtx->m_Current = point3;

    return 0;
}

static const FT_Outline_Funcs s_FtOutlineFuncs = { FtMoveTo, FtLineTo, FtConicTo, FtCubicTo, 0, 0 };

struct SMeshBuilder
{
    static constexpr size_t MAX_VERTICES = 65535;

    std::vector<float> m_vVerts;
    std::vector<float> m_vNorms;
    std::vector<float> m_vUvs;
    std::vector<unsigned short> m_vIndices;
    float m_Scale = 1.0f;
    float m_OffsetX = 0.0f;

    int AddVertex(const Vec2& point, float z, const Vec3& normal, const Vec2& uv)
    {
        const int index = static_cast<int>(m_vVerts.size() / 3);
        m_vVerts.insert(m_vVerts.end(), { point.x * m_Scale + m_OffsetX, point.y * m_Scale, z });
        m_vNorms.insert(m_vNorms.end(), { normal.x, normal.y, normal.z });
        m_vUvs.insert(m_vUvs.end(), { uv.x, uv.y });
        return index;
    }

    void AddTriangle(int first, int second, int third)
    {
        m_vIndices.insert(m_vIndices.end(),
                          { static_cast<unsigned short>(first), static_cast<unsigned short>(second),
                            static_cast<unsigned short>(third) });
    }

    void AddFace(const quark::SGlyphShape& shape, float z, bool isFront)
    {
        const int base = static_cast<int>(m_vVerts.size() / 3);
        for (const Vec2& point : shape.m_vPoints)
        {
            AddVertex(point, z, { 0.0f, 0.0f, isFront ? 1.0f : -1.0f },
                      { point.x * m_Scale + m_OffsetX, point.y * m_Scale });
        }
        for (size_t i = 0; i + 2 < shape.m_vTriangles.size(); i += 3)
        {
            const int second = shape.m_vTriangles[i + (isFront ? 1 : 2)];
            const int third = shape.m_vTriangles[i + (isFront ? 2 : 1)];
            AddTriangle(base + shape.m_vTriangles[i], base + second, base + third);
        }
    }

    void AddWall(const std::vector<Vec2>& vOutline, float depth)
    {
        for (size_t i = 0; i < vOutline.size(); ++i)
        {
            const Vec2& start = vOutline[i];
            const Vec2& end = vOutline[(i + 1) % vOutline.size()];
            const float length = std::hypot(end.x - start.x, end.y - start.y);
            const Vec3 normal = { (end.y - start.y) / length, (start.x - end.x) / length, 0.0f };
            const int first = AddVertex(start, 0.0f, normal, { 0.0f, 0.0f });
            const int second = AddVertex(end, 0.0f, normal, { 1.0f, 0.0f });
            const int third = AddVertex(end, depth, normal, { 1.0f, 1.0f });
            const int fourth = AddVertex(start, depth, normal, { 0.0f, 1.0f });
            AddTriangle(first, second, third);
            AddTriangle(first, third, fourth);
        }
    }

    bool AddGlyph(const std::vector<quark::SGlyphShape>& vShapes, float depth)
    {
        size_t vertexCount = m_vVerts.size() / 3;
        for (const quark::SGlyphShape& shape : vShapes)
        {
            vertexCount += shape.m_vPoints.size() * 2;
            for (const std::vector<Vec2>& vOutline : shape.m_vOutlines)
            {
                vertexCount += vOutline.size() * 4;
            }
        }
        if (vertexCount > MAX_VERTICES)
        {
            return false;
        }
        for (const quark::SGlyphShape& shape : vShapes)
        {
            AddFace(shape, depth, true);
            AddFace(shape, 0.0f, false);
            for (const std::vector<Vec2>& vOutline : shape.m_vOutlines)
            {
                AddWall(vOutline, depth);
            }
        }
        return true;
    }

    Mesh Build(float textWidth)
    {
        for (size_t i = 0; i < m_vVerts.size(); i += 3)
        {
            m_vVerts[i] -= textWidth * 0.5f;
        }
        Mesh mesh{};
        mesh.vertexCount = static_cast<int>(m_vVerts.size() / 3);
        mesh.triangleCount = static_cast<int>(m_vIndices.size() / 3);
        mesh.vertices = new float[m_vVerts.size()];
        mesh.normals = new float[m_vNorms.size()];
        mesh.texcoords = new float[m_vUvs.size()];
        mesh.indices = new unsigned short[m_vIndices.size()];
        std::copy(m_vVerts.begin(), m_vVerts.end(), mesh.vertices);
        std::copy(m_vNorms.begin(), m_vNorms.end(), mesh.normals);
        std::copy(m_vUvs.begin(), m_vUvs.end(), mesh.texcoords);
        std::copy(m_vIndices.begin(), m_vIndices.end(), mesh.indices);
        UploadMesh(&mesh, false);
        return mesh;
    }
};

Model CFreetypeTextMesh::Generate(const std::string& text, float size, float thickness, float letterSpacing,
                                  const std::string& fontPath) const
{
    auto makeFallback = []()
    {
        return LoadModelFromMesh(GenMeshCube(0.001f, 0.001f, 0.001f));
    };

    if (!m_pLibrary)
    {
        TraceLog(LogLevel::Warn, "Freetype", "not initialised");
        return makeFallback();
    }
    if (text.empty() || fontPath.empty())
    {
        return makeFallback();
    }

    FT_Face pFace;
    if (FT_New_Face(m_pLibrary, fontPath.c_str(), 0, &pFace))
    {
        TraceLog(LogLevel::Warn, "Freetype", TextFormat("cannot load font %s", fontPath.c_str()));
        return makeFallback();
    }

    constexpr int RESOLUTION = 128;
    constexpr float FIXED_POINT_SCALE = 1.0f / 64.0f;
    FT_Set_Pixel_Sizes(pFace, 0, RESOLUTION);

    SMeshBuilder builder;
    builder.m_Scale = size / static_cast<float>(RESOLUTION);
    int byteCount = 0;
    for (size_t position = 0; position < text.size(); position += static_cast<size_t>(std::max(byteCount, 1)))
    {
        const int codepoint = GetCodepointNext(text.c_str() + position, &byteCount);
        if (codepoint < ' ' ||
            FT_Load_Char(pFace, static_cast<FT_ULong>(codepoint), FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING))
        {
            continue;
        }

        const FT_GlyphSlot pSlot = pFace->glyph;
        if (pSlot->format == FT_GLYPH_FORMAT_OUTLINE)
        {
            SFTOutlineCtx outlineCtx;
            outlineCtx.m_Scale = FIXED_POINT_SCALE;
            FT_Outline_Decompose(&pSlot->outline, &s_FtOutlineFuncs, &outlineCtx);
            if (!builder.AddGlyph(quark::CGlyphTriangulator::BuildShapes(outlineCtx.m_vContours), thickness))
            {
                TraceLog(LogLevel::Warn, "Freetype", "3D Text is too long for one mesh; the rest is not shown");
                break;
            }
        }
        builder.m_OffsetX += static_cast<float>(pSlot->advance.x) * FIXED_POINT_SCALE * builder.m_Scale + letterSpacing;
    }

    FT_Done_Face(pFace);

    if (builder.m_vIndices.empty())
    {
        return makeFallback();
    }

    Model model = LoadModelFromMesh(builder.Build(builder.m_OffsetX));
    if (model.materialCount == 0)
    {
        model.materials = new Material[1];
        model.materials[0] = LoadMaterialDefault();
        model.materialCount = 1;
    }
    return model;
}

std::string CFreetypeTextMesh::GetDefaultFontPath()
{
    const TFontList vFonts = FindEngineFonts();
    return vFonts.empty() ? "" : vFonts.front().second;
}
