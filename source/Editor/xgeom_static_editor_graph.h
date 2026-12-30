#ifndef XGEOM_STATIC_EDITOR_GRAPH_H
#define XGEOM_STATIC_EDITOR_GRAPH_H
#pragma once
// The Graph panel of a model made from a parts file: the same file as the text and the sliders, seen as what it is built from.
//
// What a person sees (the edit contract, xLION_Docs areas/art/plans/mesh_common_language_2026-12-29.md):
//   - As it opens: the parts and the model, and which part stands on which. Not every wire: a workbench of 6 parts has 54.
//   - "Everything" adds the sliders, the formulas and the materials as nodes, their wires dimmed until a node is pointed at.
//   - A click on a part selects it here and lights it in the picture, and a click on it in the picture selects it here. Under the
//     canvas its card says why it has its size and place: each formula, and the sliders behind it. A formula typed there is a
//     rewire; the buttons copy, rename and delete.
//   - Nothing is saved for this view. The system places the nodes (the layout model "stack", as in the material editor), so the
//     file stays the one thing that is saved, and two people never differ in where a node sits.
// Every change goes out as a PartsEdit command with the revision this panel drew, so it is one Undo step and is refused, with
// nothing written, if the file changed underneath. Laid out and routed by xgraph, drawn as the render graph's canvas is.
#include "dependencies/xgraph/source/xgraph_view.h"
#include "plugins/xgeom_static.plugin/source/Editor/xparts_edit.h"
#include "dependencies/imgui/imgui.h"
#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace xgeom_static_editor::graph_tab
{
    namespace gl = xgraph::layout;
    namespace gr = xgraph::routes;
    namespace pe = xparts_edit;

    struct step { pe::node_kind m_Kind; std::string m_Name; std::vector<std::string> m_In, m_Out; std::size_t m_Line = 0; std::string m_File = {}; };     // m_File: the part is another parts file

    struct field { std::string m_Column; int m_Index = 0; char m_Text[192] = {}; std::string m_Drivers; };

    struct state
    {
        xgraph::view::view              m_View;
        bool                            m_bAll = false;
        std::string                     m_Key;                  // what the layout was made for
        std::vector<step>               m_Steps;
        std::vector<gl::edge>           m_Edges;
        std::shared_ptr<gr::result>     m_pRoutes;
        std::string                     m_CardFor;              // the part and revision the card's fields were filled for
        std::vector<field>              m_Fields;
        std::string                     m_StandsOn, m_Material;
        char                            m_NewName[64] = {};
        std::string                     m_Reply;                // what the last edit answered: empty when it went in
    };

    using run_fn = std::function<std::string(const std::string&)>;       // a command line -> why not, or nothing when it worked

    inline std::string Quote(std::string_view S) { return "\"" + std::string(S) + "\""; }

    // The steps in an order where every wire leads from an earlier step to a later one, and the wires between them.
    inline void Build(const pe::doc& D, bool bAll, std::vector<step>& Steps, std::vector<gl::edge>& Edges)
    {
        Steps.clear(); Edges.clear();
        const pe::graph G = pe::Graph(D);
        std::map<std::pair<int, std::string>, int> At;                  // (kind, name) -> step

        // Formulas may use formulas, and parts stand on parts: both go in after what they need
        auto Ordered = [&](pe::node_kind K, pe::role R)
        {
            std::vector<std::string> Names, Out; for (auto& N : G.m_Nodes) if (N.m_Kind == K) Names.push_back(N.m_Name);
            std::set<std::string> Done;
            for (std::size_t Pass = 0; Pass <= Names.size() && Out.size() < Names.size(); ++Pass)
                for (auto& N : Names)
                {
                    if (Done.count(N)) continue;
                    bool bReady = true;
                    for (auto& W : G.m_Wires) if (W.m_To == N && W.m_ToKind == K && W.m_FromKind == K && (W.m_Role == R || W.m_Role == pe::role::CUTS) && W.m_From != N && !Done.count(W.m_From)) { bReady = false; break; }
                    if (bReady || Pass == Names.size()) { Out.push_back(N); Done.insert(N); }
                }
            return Out;
        };
        auto LineOf = [&](pe::node_kind K, const std::string& N) { for (auto& Nd : G.m_Nodes) if (Nd.m_Kind == K && Nd.m_Name == N) return Nd.m_Line; return std::size_t(0); };
        auto Add = [&](pe::node_kind K, const std::string& N, std::vector<std::string> In, std::vector<std::string> Out)
        {
            At[{ int(K), N }] = static_cast<int>(Steps.size());
            std::string File; for (auto& Nd : G.m_Nodes) if (Nd.m_Kind == K && Nd.m_Name == N) File = Nd.m_File;
            Steps.push_back({ K, N, std::move(In), std::move(Out), LineOf(K, N), std::move(File) });
        };

        if (bAll)
        {
            for (auto& N : G.m_Nodes) if (N.m_Kind == pe::node_kind::PARAM) Add(N.m_Kind, N.m_Name, {}, { "" });
            for (auto& N : Ordered(pe::node_kind::VALUE, pe::role::FORMULA)) Add(pe::node_kind::VALUE, N, { "from" }, { "" });
            for (auto& N : G.m_Nodes) if (N.m_Kind == pe::node_kind::MATERIAL) Add(N.m_Kind, N.m_Name, {}, { "" });
        }
        const std::vector<std::string> PartIn = bAll ? std::vector<std::string>{ "stands on", "size", "place", "material" } : std::vector<std::string>{ "stands on" };
        // A part that others are taken out of (their Arg cuts) has one more way in, "cut by": the cutter's wire ends there, and the
        // cutter itself has no wire into the model.
        std::set<std::string> CutParts; for (auto& W : G.m_Wires) if (W.m_Role == pe::role::CUTS) CutParts.insert(W.m_To);
        for (auto& N : Ordered(pe::node_kind::PART, pe::role::STANDS_ON))
        {
            auto In = PartIn; if (CutParts.count(N)) In.push_back("cut by");
            Add(pe::node_kind::PART, N, std::move(In), { "" });
        }
        Add(pe::node_kind::MODEL, "model", { "parts" }, {});

        std::set<std::tuple<int, int, int>> Seen;
        for (auto& W : G.m_Wires)
        {
            const auto F = At.find({ int(W.m_FromKind), W.m_From }), T = At.find({ int(W.m_ToKind), W.m_To });
            if (F == At.end() || T == At.end() || F->second >= T->second) continue;
            int Row = 0;
            if (W.m_ToKind == pe::node_kind::PART)
                Row = W.m_Role == pe::role::CUTS ? static_cast<int>(PartIn.size()) : W.m_Role == pe::role::STANDS_ON ? 0 : W.m_Role == pe::role::MATERIAL ? 3 : (W.m_Port.starts_with("Pos") || W.m_Port.starts_with("Rot")) ? 2 : 1;
            if (!Seen.insert({ F->second, T->second, Row }).second) continue;
            Edges.push_back({ F->second, 0, T->second, Row, std::uint64_t(F->second) << 8, Edges.size() });
        }
    }

    // Fills the card's fields for a part from the text: every Size and Pos formula with the sliders behind it.
    inline void FillCard(state& S, const pe::doc& D, const std::string& Part)
    {
        S.m_Fields.clear(); S.m_StandsOn.clear(); S.m_Material.clear();
        const pe::record* pR = D.Record("Part"); if (!pR) return;
        const pe::row* pW = D.Row(*pR, Part);    if (!pW) return;
        for (auto* pColumn : { "Size", "Pos" })
            for (int i = 0; i < 3; ++i)
            {
                const pe::why W = pe::Why(D, Part, pColumn, i); if (!W.m_bOk) continue;
                field F; F.m_Column = pColumn; F.m_Index = i;
                std::snprintf(F.m_Text, sizeof(F.m_Text), "%s", W.m_Formula.c_str());
                for (auto& N : W.m_Sliders) { if (!F.m_Drivers.empty()) F.m_Drivers += ", "; F.m_Drivers += N; }
                S.m_Fields.push_back(F);
            }
        if (auto* pC = pe::doc::Column(*pR, "On"))       S.m_StandsOn = std::string(D.Value(*pW, pC->m_First));
        if (auto* pC = pe::doc::Column(*pR, "Material")) S.m_Material = std::string(D.Value(*pW, pC->m_First));
    }

    // Text: the parts file as it is on disk. Picked: the part lit in the picture ("" for none); SetPicked lights another.
    // Checker: what the checker says about the file now ("" when good). Run: runs a command of this editor.
    inline void Draw(state& S, const std::string& Text, const std::string& Picked, const std::function<void(const std::string&)>& SetPicked, const std::string& Checker, const std::string& Notes, const run_fn& Run) noexcept
    {
        pe::doc D; D.Parse(Text);
        const std::string Rev = D.Revision();
        const auto Send = [&](const std::string& Edit) { S.m_Reply = Run("PartsEdit " + Edit + " -Rev " + Rev); };

        ImGui::Checkbox("Everything", &S.m_bAll);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Also the sliders, the formulas and the materials, with every wire. Off: the parts and what stands on what.");
        ImGui::SameLine();
        if (!S.m_Reply.empty())     ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.25f, 1), "%s", S.m_Reply.c_str());
        else if (!Checker.empty())  ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.25f, 1), "%s", Checker.substr(0, Checker.find('\n')).c_str());
        else if (!Notes.empty())    ImGui::TextColored(Notes.rfind("- warning", 0) == 0 ? ImVec4(1.0f, 0.78f, 0.3f, 1) : ImVec4(0.62f, 0.62f, 0.62f, 1), "%s", Notes.substr(2, Notes.find('\n') - 2).c_str());
        else                        ImGui::TextDisabled("Click a part: its card below says why it has its size. Right drag pans, the wheel zooms, Home resets.");

        const std::string Key = std::format("{}|{}|{}", Rev, S.m_bAll ? 1 : 0, ImGui::GetFontSize());
        if (Key != S.m_Key || !S.m_pRoutes)
        {
            Build(D, S.m_bAll, S.m_Steps, S.m_Edges);
            gl::input In(1);
            for (const auto& St : S.m_Steps)
            {
                float W = ImGui::CalcTextSize(St.m_File.empty() ? St.m_Name.c_str() : (St.m_Name + "  " + St.m_File).c_str()).x + 16;
                for (auto& R : St.m_In) W = std::max(W, ImGui::CalcTextSize(R.c_str()).x + gl::geo::MID_GAP);
                In[0].m_Steps.push_back({ static_cast<std::uint64_t>(In[0].m_Steps.size() + 1), gl::StepW(W), static_cast<int>(std::max<std::size_t>(std::max(St.m_In.size(), St.m_Out.size()), 1)) });
            }
            S.m_pRoutes = std::make_shared<gr::result>(gr::Build(In, S.m_Edges));
            S.m_Key = Key;
        }
        const auto& Steps = S.m_Steps; const auto& Edges = S.m_Edges; const auto& R = *S.m_pRoutes;

        int Selected = -1;
        for (std::size_t i = 0; i < Steps.size(); ++i) if (Steps[i].m_Kind == pe::node_kind::PART && Steps[i].m_Name == Picked) Selected = static_cast<int>(i);
        const float CardH = Selected >= 0 ? ImGui::GetFrameHeightWithSpacing() * 5.2f : 0.0f;

        ImGui::BeginChild("##partsgraph", ImVec2(0, -CardH), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        static const xgraph::view::style Style = [] { xgraph::view::style St{}; St.m_Dim = 0.3f; return St; }();
        (void)S.m_View.Input(Style, ImGui::GetContentRegionAvail());
        auto* pDL = ImGui::GetWindowDrawList(); auto& V = S.m_View;
        V.DrawBackground(pDL, Style);
        const ImVec2 Mouse = ImGui::GetIO().MousePos;
        int Hover = -1;
        for (std::size_t i = 0; i < Steps.size(); ++i)
        {
            const auto& B = R.m_Layout.m_Steps[i];
            const ImVec2 a = V.ToScreen(B.m_X, B.m_Y), b = V.ToScreen(B.m_X + B.m_W, B.m_Y + B.m_H);
            if (ImGui::IsWindowHovered() && Mouse.x >= a.x && Mouse.x < b.x && Mouse.y >= a.y && Mouse.y < b.y) Hover = static_cast<int>(i);
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            const bool bPart = Hover >= 0 && Steps[std::size_t(Hover)].m_Kind == pe::node_kind::PART;
            if (bPart || Hover < 0) { SetPicked(bPart ? Steps[std::size_t(Hover)].m_Name : std::string{}); S.m_Reply.clear(); }
        }
        // sliders blue, formulas amber, materials brown, parts green, the model grey: the kinds of the file, told apart at a glance
        const auto HeadOf = [](pe::node_kind K) noexcept -> ImU32
        {
            switch (K) { case pe::node_kind::PARAM: return IM_COL32(70, 90, 120, 255); case pe::node_kind::VALUE: return IM_COL32(120, 100, 55, 255); case pe::node_kind::MATERIAL: return IM_COL32(110, 80, 60, 255);
                         case pe::node_kind::PART: return IM_COL32(70, 105, 85, 255); default: return IM_COL32(90, 90, 96, 255); }
        };
        const ImU32 kBox = IM_COL32(48, 52, 60, 255), kSel = IM_COL32(230, 180, 90, 255), kText = IM_COL32(230, 230, 230, 255), kDim = IM_COL32(150, 150, 150, 255);
        {
            std::vector<ImU32> Colors(R.m_Sources.size(), IM_COL32(150, 180, 220, 255));
            std::vector<float> Lit(Edges.size(), 0.0f);
            for (const int Focus : { Selected, Hover })
                if (Focus >= 0) for (std::size_t e = 0; e < Edges.size(); ++e) if (Edges[e].m_From == Focus || Edges[e].m_To == Focus) Lit[e] = Focus == Selected ? 1.0f : std::max(Lit[e], 0.9f);
            V.DrawRoutes(pDL, Style, R, Colors, Lit);
        }
        ImFont* pFont = ImGui::GetFont(); const float Font = ImGui::GetFontSize() * V.m_Zoom;
        for (std::size_t i = 0; i < Steps.size(); ++i)
        {
            const auto& St = Steps[i]; const auto& B = R.m_Layout.m_Steps[i];
            const ImVec2 a = V.ToScreen(B.m_X, B.m_Y), b = V.ToScreen(B.m_X + B.m_W, B.m_Y + B.m_H);
            pDL->AddRectFilled(a, b, kBox, V.Len(4.0f));
            pDL->AddRectFilled(a, ImVec2(b.x, a.y + V.Len(gl::geo::HEADER_H)), HeadOf(St.m_Kind), V.Len(4.0f), ImDrawFlags_RoundCornersTop);
            if (static_cast<int>(i) == Selected) pDL->AddRect(a, b, kSel, V.Len(4.0f), 0, 2.0f);
            pDL->AddText(pFont, Font, ImVec2(a.x + V.Len(8), a.y + V.Len(5)), kText, St.m_Name.c_str());
            // a node that holds others (R242): the file it is made from stands on it, dimmer, and a second frame says there is more inside
            if (!St.m_File.empty())
            {
                pDL->AddText(pFont, Font, ImVec2(a.x + V.Len(8) + ImGui::CalcTextSize((St.m_Name + "  ").c_str()).x * (Font / ImGui::GetFontSize()), a.y + V.Len(5)), IM_COL32(200, 210, 225, 150), St.m_File.c_str());
                pDL->AddRect(ImVec2(a.x - V.Len(3.0f), a.y - V.Len(3.0f)), ImVec2(b.x + V.Len(3.0f), b.y + V.Len(3.0f)), IM_COL32(150, 180, 220, 120), V.Len(5.0f));
            }
            for (std::size_t r = 0; r < St.m_In.size(); ++r)
            {
                const float y = a.y + V.Len(gl::RowY(static_cast<int>(r)));
                pDL->AddCircleFilled(ImVec2(a.x, y), V.Len(4.0f), IM_COL32(150, 180, 220, 255));
                pDL->AddText(pFont, Font, ImVec2(a.x + V.Len(8), y - Font * 0.5f), kDim, St.m_In[r].c_str());
            }
            for (std::size_t r = 0; r < St.m_Out.size(); ++r) pDL->AddCircleFilled(ImVec2(b.x, a.y + V.Len(gl::RowY(static_cast<int>(r)))), V.Len(4.0f), IM_COL32(150, 180, 220, 255));
        }
        if (Hover >= 0 && Steps[std::size_t(Hover)].m_Line) ImGui::SetTooltip("%s, line %d of the file", Steps[std::size_t(Hover)].m_Name.c_str(), static_cast<int>(Steps[std::size_t(Hover)].m_Line));
        ImGui::EndChild();

        // The card of the selected part: why it has its size and place, and the edits
        if (Selected < 0) { S.m_CardFor.clear(); return; }
        const std::string& Part = Steps[std::size_t(Selected)].m_Name;
        if (const std::string For = Part + "|" + Rev; For != S.m_CardFor) { FillCard(S, D, Part); S.m_CardFor = For; S.m_NewName[0] = 0; }
        ImGui::BeginChild("##partcard", ImVec2(0, 0), true);
        ImGui::TextColored(ImVec4(0.9f, 0.7f, 0.35f, 1), "%s", Part.c_str()); ImGui::SameLine();
        ImGui::TextDisabled("line %d   stands on: %s   material: %s", static_cast<int>(Steps[std::size_t(Selected)].m_Line), S.m_StandsOn.empty() ? "-" : S.m_StandsOn.c_str(), S.m_Material.empty() ? "-" : S.m_Material.c_str());
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 330.0f);
        ImGui::SetNextItemWidth(120.0f); ImGui::InputTextWithHint("##newname", "new name", S.m_NewName, sizeof(S.m_NewName));
        const bool bName = S.m_NewName[0] != 0;
        ImGui::SameLine(); ImGui::BeginDisabled(!bName);
        if (ImGui::Button("Copy"))   { Send(std::format("-Do copy -Name {} -To {}", Part, S.m_NewName)); if (S.m_Reply.empty()) SetPicked(S.m_NewName); }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("A second part like this one, under the new name. It starts in the same place: give it its own place next.");
        ImGui::SameLine();
        if (ImGui::Button("Rename")) { Send(std::format("-Do rename -Kind part -Name {} -To {}", Part, S.m_NewName)); if (S.m_Reply.empty()) SetPicked(S.m_NewName); }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("The new name, here and everywhere the file refers to this part.");
        ImGui::EndDisabled(); ImGui::SameLine();
        if (ImGui::Button("Delete")) { Send(std::format("-Do delete -Name {}", Part)); if (S.m_Reply.empty()) SetPicked({}); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Takes the part out of the model. Undo puts it back.");

        static const char* s_Axis[] = { "x", "y", "z" };
        if (ImGui::BeginTable("##why", 3, ImGuiTableFlags_SizingStretchProp))
        {
            for (int c = 0; c < 3; ++c)
            {
                ImGui::TableNextColumn();
                for (auto& F : S.m_Fields)
                {
                    if (F.m_Index != c) continue;
                    ImGui::PushID(&F);
                    ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s %s", F.m_Column == "Size" ? "size" : "place", s_Axis[c]); ImGui::SameLine();
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::InputText("##f", F.m_Text, sizeof(F.m_Text), ImGuiInputTextFlags_EnterReturnsTrue))
                        Send(std::format("-Do set -Record Part -Row {} -Column {} -Index {} -Text {}", Part, F.m_Column, F.m_Index, Quote(F.m_Text)));
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip(F.m_Drivers.empty() ? "A plain number: no slider moves it. Type a formula and press Enter to tie it to one." : "Moved by the sliders: %s\nType another formula and press Enter to rewire it.", F.m_Drivers.c_str());
                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();
    }
}
#endif
