#ifndef __ENGINE_GLYPH_TRIANGULATOR_H__
#define __ENGINE_GLYPH_TRIANGULATOR_H__

#include "QuarkCore/QuarkCore.hpp"

#include <vector>

namespace quark
{
    struct SGlyphShape
    {
        std::vector<Vec2> m_vPoints;
        std::vector<int> m_vTriangles;
        std::vector<std::vector<Vec2>> m_vOutlines;
    };

    class CGlyphTriangulator
    {
    public:
        static std::vector<SGlyphShape> BuildShapes(const std::vector<std::vector<Vec2>>& vContours);
    };
} // quark

#endif // __ENGINE_GLYPH_TRIANGULATOR_H__
