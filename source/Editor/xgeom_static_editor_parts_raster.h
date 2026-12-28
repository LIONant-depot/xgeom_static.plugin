#ifndef XGEOM_STATIC_EDITOR_PARTS_RASTER_H
#define XGEOM_STATIC_EDITOR_PARTS_RASTER_H
#pragma once

// The quick picture of a parts file while a slider moves, with a depth test per pixel. It is worked out on the processor and
// handed back as runs of one colour per row, so the editor can draw it with plain rectangles: no texture, nothing of the
// graphics card's to make or to free while a hand is on a slider. Flat colour per triangle. No ImGui in here, so the lab can
// test it alone (tools/parts_lab/engine/raster_test.cpp in the private docs).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace xgeom_static_editor::parts_raster
{
    // A triangle on the picture: its corners in pixels of the picture (0,0 = top left), and each corner's distance along the
    // view (the clip W, above zero; bigger is farther)
    struct tri { float m_X[3], m_Y[3], m_W[3]; std::uint32_t m_Color; };

    // Pixels m_X0 .. m_X1-1 of row m_Y have this colour
    struct run { int m_Y, m_X0, m_X1; std::uint32_t m_Color; };

    struct buffers { std::vector<float> m_Near; std::vector<std::uint32_t> m_Color; };       // kept between pictures: no allocation per frame

    // -> the runs of the W x H picture. A pixel no triangle covers is in no run. Of two triangles on one pixel the nearer one
    // shows, also where they pass through each other. Colour 0 is taken as "nothing", so no triangle may use it.
    inline void Rasterize(std::span<const tri> Tris, int W, int H, buffers& B, std::vector<run>& Out) noexcept
    {
        Out.clear();
        if (W <= 0 || H <= 0) return;
        const std::size_t n = static_cast<std::size_t>(W) * static_cast<std::size_t>(H);
        B.m_Near.assign(n, 0.0f);                // 1/W of what shows: 0 = infinitely far
        B.m_Color.assign(n, 0u);

        for (auto& T : Tris)
        {
            if (T.m_W[0] <= 0.0f || T.m_W[1] <= 0.0f || T.m_W[2] <= 0.0f) continue;
            float Area = (T.m_X[1] - T.m_X[0]) * (T.m_Y[2] - T.m_Y[0]) - (T.m_X[2] - T.m_X[0]) * (T.m_Y[1] - T.m_Y[0]);
            if (std::abs(Area) < 1.0e-6f) continue;

            const int x0 = std::max(0,     static_cast<int>(std::floor(std::min({ T.m_X[0], T.m_X[1], T.m_X[2] }))));
            const int x1 = std::min(W - 1, static_cast<int>(std::ceil (std::max({ T.m_X[0], T.m_X[1], T.m_X[2] }))));
            const int y0 = std::max(0,     static_cast<int>(std::floor(std::min({ T.m_Y[0], T.m_Y[1], T.m_Y[2] }))));
            const int y1 = std::min(H - 1, static_cast<int>(std::ceil (std::max({ T.m_Y[0], T.m_Y[1], T.m_Y[2] }))));
            if (x0 > x1 || y0 > y1) continue;

            // 1/W is a straight line across the picture: its value at the pixel is the weighted sum of the corners'
            const float Inv   = 1.0f / Area;
            const float iw[3] = { 1.0f / T.m_W[0], 1.0f / T.m_W[1], 1.0f / T.m_W[2] };
            // The weight of corner k at (x, y) is E_k(x, y) * Inv, with E_k the edge opposite to it
            const float ax[3] = { T.m_Y[1] - T.m_Y[2], T.m_Y[2] - T.m_Y[0], T.m_Y[0] - T.m_Y[1] };
            const float ay[3] = { T.m_X[2] - T.m_X[1], T.m_X[0] - T.m_X[2], T.m_X[1] - T.m_X[0] };
            const float c [3] = { T.m_X[1] * T.m_Y[2] - T.m_X[2] * T.m_Y[1], T.m_X[2] * T.m_Y[0] - T.m_X[0] * T.m_Y[2], T.m_X[0] * T.m_Y[1] - T.m_X[1] * T.m_Y[0] };

            for (int y = y0; y <= y1; ++y)
            {
                const float py = static_cast<float>(y) + 0.5f;
                float*          pNear  = B.m_Near.data()  + static_cast<std::size_t>(y) * static_cast<std::size_t>(W);
                std::uint32_t*  pColor = B.m_Color.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(W);
                for (int x = x0; x <= x1; ++x)
                {
                    const float px = static_cast<float>(x) + 0.5f;
                    const float w0 = (ax[0] * px + ay[0] * py + c[0]) * Inv;
                    const float w1 = (ax[1] * px + ay[1] * py + c[1]) * Inv;
                    const float w2 = (ax[2] * px + ay[2] * py + c[2]) * Inv;
                    if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;
                    const float Near = w0 * iw[0] + w1 * iw[1] + w2 * iw[2];
                    if (Near <= pNear[x]) continue;
                    pNear[x] = Near; pColor[x] = T.m_Color;
                }
            }
        }

        for (int y = 0; y < H; ++y)
        {
            const std::uint32_t* p = B.m_Color.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(W);
            for (int x = 0; x < W; )
            {
                if (p[x] == 0u) { ++x; continue; }
                int e = x + 1;
                while (e < W && p[e] == p[x]) ++e;
                Out.push_back({ y, x, e, p[x] });
                x = e;
            }
        }
    }
    // -> the triangle that shows at the point (x, y) of the picture, by the same rule as Rasterize (the nearer one, by 1/W at the
    // point), or -1 when none covers it. A click on a part asks this.
    inline int Pick(std::span<const tri> Tris, float x, float y) noexcept
    {
        int   iBest = -1;
        float Near  = 0.0f;
        for (std::size_t i = 0; i < Tris.size(); ++i)
        {
            const auto& T = Tris[i];
            if (T.m_W[0] <= 0.0f || T.m_W[1] <= 0.0f || T.m_W[2] <= 0.0f) continue;
            const float Area = (T.m_X[1] - T.m_X[0]) * (T.m_Y[2] - T.m_Y[0]) - (T.m_X[2] - T.m_X[0]) * (T.m_Y[1] - T.m_Y[0]);
            if (std::abs(Area) < 1.0e-6f) continue;
            const float w0 = ((T.m_X[1] - x) * (T.m_Y[2] - y) - (T.m_X[2] - x) * (T.m_Y[1] - y)) / Area;
            const float w1 = ((T.m_X[2] - x) * (T.m_Y[0] - y) - (T.m_X[0] - x) * (T.m_Y[2] - y)) / Area;
            const float w2 = 1.0f - w0 - w1;
            if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;
            const float n = w0 / T.m_W[0] + w1 / T.m_W[1] + w2 / T.m_W[2];
            if (n > Near) { Near = n; iBest = static_cast<int>(i); }
        }
        return iBest;
    }
}
#endif
