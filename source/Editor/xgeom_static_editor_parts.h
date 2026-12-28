#ifndef XGEOM_STATIC_EDITOR_PARTS_H
#define XGEOM_STATIC_EDITOR_PARTS_H
#pragma once

// The sliders of a model written as a parts file (.xparts). The file's parameters become one row each, with the file's own limits.
// A value that differs from the file's is the only thing the descriptor keeps (descriptor::m_PartsParams). While a slider moves the
// model is worked out again by the parts library itself and drawn flat over the preview; when it is let go the real compile runs.
#include "dependencies/xtextfile/source/xtextfile.h"
#include "plugins/xgeom_static.plugin/source/Compiler/xparts.h"
#include "plugins/xgeom_static.plugin/source/xgeom_static_descriptor.h"
#include <filesystem>

namespace xgeom_static_editor
{
    struct parts_panel
    {
        enum class change { none, moved, let_go };

        std::wstring                    m_Path;                 // the file the rows were made from
        std::filesystem::file_time_type m_Time     = {};
        xparts::source                  m_Source;
        std::string                     m_Why;                  // why the file could not be read (empty: it was)
        bool                            m_bLoaded  = false;
        xparts::model                   m_Live;                 // the model as the sliders stand now
        bool                            m_bLive    = false;     // drawn over the preview until the compile lands
        std::string                     m_Before;               // the descriptor when the drag began (for the undo)
        std::string                     m_EditName;             // the parameter the hand is on, and where it was left
        float                           m_EditValue = 0;
        bool                            m_bEditToFile = false;  // left at the file's own value: the descriptor forgets it
        std::string                     m_CompiledSig;          // the parameter values the compiled model was made with
        std::string                     m_PendingSig;           // those of the compile that is running
        std::string                     m_LiveSig;              // those m_Live was worked out for
        bool                            m_bSigKnown = false;

        static bool IsParts(const std::wstring& Asset) noexcept
        {
            auto Ext = std::filesystem::path(Asset).extension().wstring();
            for (auto& c : Ext) c = static_cast<wchar_t>(std::towlower(c));
            return Ext == L".xparts";
        }

        // The rows follow the file: read again when the descriptor names another file or the file was saved
        void Sync(const std::wstring& FullPath) noexcept
        {
            std::error_code Ec;
            const auto Time = std::filesystem::last_write_time(FullPath, Ec);
            if (m_bLoaded && FullPath == m_Path && Time == m_Time) return;
            m_Path = FullPath; m_Time = Time; m_bLoaded = true; m_bLive = false; m_bSigKnown = false;
            m_Source = {};
            m_Why    = Ec ? std::string("the file is not there") : xparts::Load(m_Source, FullPath);
            if (!m_Why.empty()) m_Source = {};
        }

        static float ValueOf(const xgeom_static::descriptor& Desc, const xparts::param& P) noexcept
        {
            for (auto& E : Desc.m_PartsParams) if (E.m_Name == P.m_Name) return E.m_Value;
            return P.m_Value;
        }

        static bool IsChanged(const xgeom_static::descriptor& Desc, const xparts::param& P) noexcept
        {
            for (auto& E : Desc.m_PartsParams) if (E.m_Name == P.m_Name) return true;
            return false;
        }

        // Only what differs from the file is kept
        static void Set(xgeom_static::descriptor& Desc, const xparts::param& P, float V) noexcept
        {
            auto It = std::find_if(Desc.m_PartsParams.begin(), Desc.m_PartsParams.end(), [&](auto& E) { return E.m_Name == P.m_Name; });
            if (V == P.m_Value) { if (It != Desc.m_PartsParams.end()) Desc.m_PartsParams.erase(It); return; }
            if (It != Desc.m_PartsParams.end()) It->m_Value = V;
            else                                Desc.m_PartsParams.push_back({ P.m_Name, V });
        }

        // The descriptor's parameter values as one text: two models are the same when theirs are
        std::string Sig(const xgeom_static::descriptor& Desc) const noexcept
        {
            std::string Out;
            for (auto& P : m_Source.m_Params) if (IsChanged(Desc, P)) Out += std::format("{}={};", P.m_Name, ValueOf(Desc, P));
            return Out;
        }

        // The flat picture shows whenever the sliders say something else than the compiled model: while one moves, until its compile
        // lands, and after an undo (which puts the value back but compiles nothing)
        void Follow(const xgeom_static::descriptor& Desc) noexcept
        {
            if (!m_Why.empty()) { m_bLive = false; return; }
            const auto Now = Sig(Desc);
            if (!m_bSigKnown) { m_CompiledSig = Now; m_bSigKnown = true; }      // on opening: the compiled model is taken to be the descriptor's
            if (Now == m_CompiledSig) { m_bLive = false; return; }
            if (!m_bLive || Now != m_LiveSig) { Evaluate(Desc); m_LiveSig = Now; }
            m_bLive = true;
        }
        void OnCompileStarted(const xgeom_static::descriptor& Desc) noexcept { m_PendingSig = Sig(Desc); }
        void OnCompiled() noexcept { m_CompiledSig = m_PendingSig; m_bSigKnown = true; }

        void Evaluate(const xgeom_static::descriptor& Desc) noexcept
        {
            std::map<std::string, float> Sliders;
            for (auto& P : m_Source.m_Params) if (IsChanged(Desc, P)) Sliders[P.m_Name] = ValueOf(Desc, P);
            m_Live = xparts::Evaluate(m_Source, Sliders);
        }

        // The rows. Says whether a slider moved (the descriptor already has the new value) or was let go (time to compile)
        change Draw(xgeom_static::descriptor& Desc, const std::function<std::string()>& Snapshot) noexcept
        {
            change Result = change::none;
            if (!ImGui::CollapsingHeader("Parameters", ImGuiTreeNodeFlags_DefaultOpen)) return Result;
            if (!m_Why.empty())           { ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", m_Why.c_str()); return Result; }
            if (m_Source.m_Params.empty()) { ImGui::TextDisabled("This parts file has no parameters."); return Result; }

            const float Full   = ImGui::GetContentRegionAvail().x;
            const float LabelW = std::min(Full * 0.34f, 160.0f);
            const float ResetW = ImGui::GetFrameHeight();
            ImGui::PushID("PartsParams");
            for (auto& P : m_Source.m_Params)
            {
                ImGui::PushID(P.m_Name.c_str());
                const bool bChanged = IsChanged(Desc, P);
                float      V        = ValueOf(Desc, P);

                ImGui::AlignTextToFramePadding();
                if (bChanged) ImGui::TextUnformatted(P.m_Name.c_str());
                else          ImGui::TextDisabled("%s", P.m_Name.c_str());
                if (!P.m_Help.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nthe file's own value: %g, from %g to %g", P.m_Help.c_str(), P.m_Value, P.m_Min, P.m_Max);
                ImGui::SameLine(LabelW);
                ImGui::SetNextItemWidth(std::max(40.0f, Full - LabelW - ResetW - ImGui::GetStyle().ItemSpacing.x));

                const bool bMoved = P.m_Max > P.m_Min ? ImGui::SliderFloat("##v", &V, P.m_Min, P.m_Max, "%.3f", ImGuiSliderFlags_AlwaysClamp)
                                                      : ImGui::DragFloat("##v", &V, 0.01f, 0.0f, 0.0f, "%.3f");
                if (ImGui::IsItemActivated()) m_Before = Snapshot();
                if (bMoved)
                {
                    Set(Desc, P, V);
                    m_EditName = P.m_Name; m_EditValue = V; m_bEditToFile = V == P.m_Value;
                    Result  = change::moved;
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) { m_EditName = P.m_Name; m_EditValue = ValueOf(Desc, P); m_bEditToFile = !IsChanged(Desc, P); Result = change::let_go; }

                ImGui::SameLine();
                ImGui::BeginDisabled(!bChanged);
                if (ImGui::Button("<", ImVec2(ResetW, 0)))                    // back to the file's own value
                {
                    m_Before = Snapshot();
                    Set(Desc, P, P.m_Value);
                    m_EditName = P.m_Name; m_EditValue = P.m_Value; m_bEditToFile = true;
                    Result  = change::let_go;
                }
                ImGui::EndDisabled();
                if (bChanged && ImGui::IsItemHovered()) ImGui::SetTooltip("Back to the file's own value: %g", P.m_Value);
                ImGui::PopID();
            }
            ImGui::PopID();

            // What the checks say about the model as the sliders stand (the same checks the compile runs)
            if (m_bLive)
            {
                for (auto& E : m_Live.m_Errors) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.4f, 1.0f), "%s", E.c_str());
                if (m_Live.m_Errors.empty())
                    ImGui::TextDisabled("%.2f x %.2f x %.2f m    %zu triangles", m_Live.m_Box.m_Max[0] - m_Live.m_Box.m_Min[0], m_Live.m_Box.m_Max[1] - m_Live.m_Box.m_Min[1]
                                        , m_Live.m_Box.m_Max[2] - m_Live.m_Box.m_Min[2], m_Live.m_nTriangles);
            }
            ImGui::Separator();
            return Result;
        }

        // The model as the sliders stand, flat shaded over the preview (the compiled one behind it is dimmed). No bake, no LODs: it is
        // there for the hand on the slider, the compile replaces it
        void DrawLive(ImDrawList& DL, const xmath::fmat4& W2C, const xmath::fvec3& Eye, const xmath::fmat4& L2W, const ImVec2& Min, const ImVec2& Size) const noexcept
        {
            if (!m_bLive || !m_Live.m_Errors.empty()) return;
            constexpr float kNearW = 1.0e-3f;
            struct tri { ImVec2 m_P[3]; float m_Depth; ImU32 m_Color; };
            std::vector<tri> Tris;
            Tris.reserve(m_Live.m_nTriangles);
            static constexpr float Tint[6][3] = { {0.80f,0.66f,0.46f}, {0.55f,0.60f,0.68f}, {0.74f,0.74f,0.70f}, {0.62f,0.48f,0.36f}, {0.50f,0.62f,0.52f}, {0.70f,0.56f,0.60f} };
            const xmath::fvec3 Light = xmath::fvec3(0.35f, 0.80f, 0.48f);

            for (auto& S : m_Live.m_Solids)
            {
                const float* pTint = Tint[static_cast<std::size_t>(std::max(0, S.m_iMaterial)) % 6];
                for (auto& T : S.m_Triangles)
                {
                    xmath::fvec3 W[3]; xmath::fvec4 C[3]; bool bBehind = false;
                    for (int i = 0; i < 3; ++i)
                    {
                        const auto& P = S.m_Corners[T[i]].m_Pos;
                        const xmath::fvec4 Pw = L2W * xmath::fvec4{ P[0], P[1], P[2], 1.0f };
                        W[i] = xmath::fvec3(Pw.m_X, Pw.m_Y, Pw.m_Z);
                        C[i] = W2C * xmath::fvec4{ Pw.m_X, Pw.m_Y, Pw.m_Z, 1.0f };
                        bBehind |= C[i].m_W < kNearW;
                    }
                    if (bBehind) continue;
                    const xmath::fvec3 A = W[1] - W[0], B = W[2] - W[0];
                    xmath::fvec3 N(A.m_Y * B.m_Z - A.m_Z * B.m_Y, A.m_Z * B.m_X - A.m_X * B.m_Z, A.m_X * B.m_Y - A.m_Y * B.m_X);
                    const float Len = std::sqrt(N.m_X * N.m_X + N.m_Y * N.m_Y + N.m_Z * N.m_Z);
                    if (Len < 1.0e-12f) continue;
                    const xmath::fvec3 ToEye = Eye - W[0];
                    if (N.m_X * ToEye.m_X + N.m_Y * ToEye.m_Y + N.m_Z * ToEye.m_Z <= 0.0f) continue;       // faces away
                    const float Lit = 0.42f + 0.58f * std::max(0.0f, (N.m_X * Light.m_X + N.m_Y * Light.m_Y + N.m_Z * Light.m_Z) / Len);
                    tri Out;
                    for (int i = 0; i < 3; ++i) Out.m_P[i] = ImVec2(Min.x + (C[i].m_X / C[i].m_W * 0.5f + 0.5f) * Size.x, Min.y + (C[i].m_Y / C[i].m_W * 0.5f + 0.5f) * Size.y);
                    Out.m_Depth = (C[0].m_W + C[1].m_W + C[2].m_W) / 3.0f;
                    Out.m_Color = IM_COL32(static_cast<int>(pTint[0] * Lit * 255.0f), static_cast<int>(pTint[1] * Lit * 255.0f), static_cast<int>(pTint[2] * Lit * 255.0f), 255);
                    Tris.push_back(Out);
                }
            }
            std::sort(Tris.begin(), Tris.end(), [](const tri& a, const tri& b) { return a.m_Depth > b.m_Depth; });      // far ones first

            DL.PushClipRect(Min, ImVec2(Min.x + Size.x, Min.y + Size.y), true);
            DL.AddRectFilled(Min, ImVec2(Min.x + Size.x, Min.y + Size.y), IM_COL32(115, 115, 115, 215));                   // the compiled model fades behind
            const auto Flags = DL.Flags; DL.Flags &= ~ImDrawListFlags_AntiAliasedFill;                                     // no seams between the triangles
            for (auto& T : Tris) DL.AddTriangleFilled(T.m_P[0], T.m_P[1], T.m_P[2], T.m_Color);
            DL.Flags = Flags;
            DL.PopClipRect();
        }
    };
}
#endif
