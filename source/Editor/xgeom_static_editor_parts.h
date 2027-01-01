#ifndef XGEOM_STATIC_EDITOR_PARTS_H
#define XGEOM_STATIC_EDITOR_PARTS_H
#pragma once

// The sliders of a model written as a parts file (.xparts). The file's parameters become one row each, with the file's own limits.
// A value that differs from the file's is the only thing the descriptor keeps (descriptor::m_PartsParams). While a slider moves the
// model is worked out again by the parts library itself and drawn flat over the preview; when it is let go the real compile runs.
// A parameter with a Step in the file (1 for a count) moves on its steps only.
#include <fstream>
#include <set>
#include <iterator>
#include "dependencies/xtextfile/source/xtextfile.h"
#include "plugins/xgeom_static.plugin/source/Compiler/xparts.h"
#include "plugins/xgeom_static.plugin/source/xgeom_static_descriptor.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_parts_raster.h"
#include <cstring>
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
        std::string                     m_AskedSig;             // those a compile was last asked for by Follow (asked once: a failed compile is not asked again)
        bool                            m_bHeld     = false;    // a hand is on a slider
        int                             m_LiveSerial = 0;       // counts the times m_Live was worked out
        bool                            m_bMaterialsDue = false;    // the file was read: its materials are put on the slots once (ApplyMaterials)
        std::vector<std::string>        m_MaterialNotes;        // what could not be done about a material the file names, in words
        std::vector<xparts::part_line>  m_PartLines;            // where each part is written in the file
        std::string                     m_Picked;               // the part that was clicked in the picture (empty: none)
        std::string                     m_Wanted;               // a part to pick once the file is read again (see SetPicked)
        std::set<std::string>           m_PickedParams;         // the parameters that reach it: their rows light up
        xparts::model                   m_Whole;                // the model as the sliders stand, for the click (m_Live is only there while a compile is due)
        std::string                     m_WholeSig;
        bool                            m_bWhole = false;
        std::string                     m_CollisionSig, m_CollisionText, m_CollisionLeft;      // what Collision() worked out, and for which sliders

        // The handles of the picked part: one dot on a face for each of its three sizes. A drag of a dot does what the slider of the
        // size's one input does (xparts::DragSize); a size with several inputs or none has a hollow dot that says what drives it.
        struct handles
        {
            int         m_Axis   = -1;          // the size a hand is on (-1: none)
            bool        m_bHover = false;       // the mouse was over a dot that can be dragged when the picture was last drawn
            std::size_t m_iPart  = 0;
            float       m_Size0  = 0;           // the size when the drag began
            float       m_Rate   = 0.5f;        // how far the held face moves for a metre of size (0.5: it grows to both sides; 1: its other face stays)
            std::string m_SidesFor;             // the part and the file's time m_Plus was measured for
            float       m_Plus[3] = { 0.5f, 0.5f, 0.5f };      // for each size, how far the + face moves for a metre of it (the - face: that less 1, the other way)
            ImVec2      m_Start  = {};          // the mouse when the drag began
            ImVec2      m_PerMetre = {};        // the picture's pixels for a metre along the size, at the face
            bool        m_bShown[3] = {};       // what was last drawn, for PartsHandles: is the dot there, where (0..1 of the picture), what it says
            bool        m_bDrag[3]  = {};
            ImVec2      m_At[3]     = {};
            std::string m_Words[3];
            std::string m_Said;                 // what the last drag did
            ImVec2      m_Mouse  = {};          // where the mouse was when the picture was last drawn (0..1 of the picture), and whether it counted as over it
            bool        m_bOver  = false;
        }                               m_Handle;
        bool HandleBusy() const noexcept { return m_Handle.m_Axis >= 0 || m_Handle.m_bHover; }

        // The quick picture, kept until the view or the model changes
        struct picture
        {
            float                                   m_Key[34] = {};
            int                                     m_Serial  = -1, m_W = 0, m_H = 0, m_Cell = 1;
            std::vector<parts_raster::tri>          m_Tris;
            std::vector<parts_raster::run>          m_Runs;
            parts_raster::buffers                   m_Buffers;
        };
        mutable picture                 m_Picture;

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
            m_Path = FullPath; m_Time = Time; m_bLoaded = true; m_bLive = false; m_bSigKnown = false; m_bMaterialsDue = true;
            m_Source = {};
            m_Why    = Ec ? std::string("the file is not there") : xparts::Load(m_Source, FullPath);
            if (!m_Why.empty()) m_Source = {};
            m_PartLines.clear(); m_bWhole = false;
            if (m_Why.empty())
            {
                std::ifstream In(std::filesystem::path(FullPath), std::ios::binary);
                const std::string Text((std::istreambuf_iterator<char>(In)), std::istreambuf_iterator<char>());
                m_PartLines = xparts::PartLines(Text);
            }
            SetPicked(m_Wanted.empty() ? m_Picked : m_Wanted);        // the same part stays picked when the file is saved, if it is still there
            m_Wanted.clear();
        }

        // For a second panel that only shows a file as it stands, with the file's own slider values: the model the Words tab wrote,
        // before Accept. No rows, no compile; DrawLive draws it. An empty path shows nothing.
        void ShowFile(const std::wstring& FullPath) noexcept
        {
            std::error_code Ec;
            const auto Time = FullPath.empty() ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(FullPath, Ec);
            if (m_bLoaded && FullPath == m_Path && Time == m_Time) return;
            m_Path = FullPath; m_Time = Time; m_bLoaded = true; m_bLive = false; m_Source = {}; m_Live = {};
            if (FullPath.empty()) return;
            m_Why = xparts::Load(m_Source, FullPath);
            if (!m_Why.empty()) { m_Source = {}; return; }
            m_Live = xparts::Evaluate(m_Source); ++m_LiveSerial; m_bLive = !m_Live.m_Solids.empty();
        }

        // What is picked is a line of the file. A line of shape use stands for every part of the file it uses ("wide" for "wide/front").
        // -> the first part the line stands for, or -1
        int PartIndex(const std::string& Name) const noexcept
        {
            for (std::size_t i = 0; i < m_Source.m_Parts.size(); ++i) if (xparts::LinePartOf(m_Source.m_Parts[i].m_Name) == Name) return static_cast<int>(i);
            return -1;
        }
        bool isPicked(const xparts::solid& S) const noexcept
        {
            return !m_Picked.empty() && static_cast<std::size_t>(S.m_iPart) < m_Source.m_Parts.size() && xparts::LinePartOf(m_Source.m_Parts[S.m_iPart].m_Name) == m_Picked;
        }
        // -> the parts file the picked line uses, or nothing
        std::string PickedFile() const noexcept
        {
            for (auto& U : m_Source.m_Used) if (U.m_iOuter < 0 && U.m_Part == m_Picked) return U.m_File;
            return {};
        }
        void SetPicked(const std::string Asked) noexcept      // (by value: it is called with m_Picked and m_Wanted themselves)
        {
            const std::string Name = xparts::LinePartOf(Asked);        // a part inside a used file: the line that uses the file
            const int i = PartIndex(Name);
            m_Wanted       = i < 0 ? Name : std::string{};      // a part the file as it was read does not have yet (a copy, a rename just made): picked when the file is read again
            m_Picked       = i < 0 ? std::string{} : Name;
            m_PickedParams.clear();
            if (i >= 0) for (std::size_t k = 0; k < m_Source.m_Parts.size(); ++k) if (xparts::LinePartOf(m_Source.m_Parts[k].m_Name) == Name)
                for (auto& N : xparts::ParamsOf(m_Source, k)) m_PickedParams.insert(N);
        }
        // "leg: line 27 of stool.xparts", then the line itself (empty when nothing is picked)
        std::string PickedText() const noexcept
        {
            const int i = PartIndex(m_Picked);
            if (i < 0) return {};
            const auto File = std::filesystem::path(m_Path).filename().string();
            // the line is found by the name it starts with: the parts of a used file stand in no line of this file
            const xparts::part_line* pLine = nullptr;
            for (auto& L : m_PartLines)
            {
                const auto a = L.m_Text.find('"'); const auto b = a == std::string::npos ? a : L.m_Text.find('"', a + 1);
                if (b != std::string::npos && L.m_Text.compare(a + 1, b - a - 1, m_Picked) == 0) { pLine = &L; break; }
            }
            const std::string Made = PickedFile().empty() ? std::string{} : std::format(" (made from {}; change that file to change every model that uses it)", PickedFile());
            if (!pLine || pLine->m_Line == 0) return std::format("{}: in {}{}", m_Picked, File, Made);
            return std::format("{}: line {} of {}{}\n{}", m_Picked, pLine->m_Line, File, Made, pLine->m_Text);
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
            std::string Out = "|";       // never empty: an empty m_PendingSig or m_AskedSig means "none", also when every value is the file's own
            for (auto& P : m_Source.m_Params) if (IsChanged(Desc, P)) Out += std::format("{}={};", P.m_Name, ValueOf(Desc, P));
            for (auto& M : Desc.m_PartsMaterials) Out += std::format("{}@{};", M.m_Name, M.m_Path);      // a material put on a slot is a change of the model too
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

        // -> true once for each state of the sliders that is not the compiled one and that no hand is on: the editor then compiles.
        // This is what starts the compile after a drag, after an undo or a redo and after a typed SetPartsParameter alike.
        bool WantsCompile(const xgeom_static::descriptor& Desc) noexcept
        {
            if (!m_bLive || m_bHeld || m_Handle.m_Axis >= 0 || !m_Live.m_Errors.empty()) return false;      // a model the checks refuse is not sent to the compiler: its lines say why
            const auto Now = Sig(Desc);
            if (Now == m_CompiledSig || Now == m_PendingSig || Now == m_AskedSig) return false;
            m_AskedSig = Now;
            return true;
        }
        void OnCompileStarted(const xgeom_static::descriptor& Desc) noexcept { m_PendingSig = Sig(Desc); }
        void OnCompiled() noexcept { m_CompiledSig = m_PendingSig; m_bSigKnown = true; m_AskedSig.clear(); }

        // A material of the file with a Path names one of the project's own material instances by its name: the model's slot for it takes
        // that instance. Find(Name, Out) -> how many of the project's material instances have that name (Out: the one, when it is one).
        // Done once after the file is read. The file's word wins when it changes; a material picked by hand on the slot stays otherwise.
        // -> true when the descriptor changed.
        template<typename T_FIND>
        bool ApplyMaterials(xgeom_static::descriptor& Desc, T_FIND&& Find) noexcept
        {
            if (!m_bMaterialsDue) return false;
            m_bMaterialsDue = false;
            m_MaterialNotes.clear();
            if (!m_Why.empty()) return false;
            bool bChanged = false;
            auto Applied = [&](const std::string& Name) { return std::find_if(Desc.m_PartsMaterials.begin(), Desc.m_PartsMaterials.end(), [&](auto& E) { return E.m_Name == Name; }); };
            auto Slot    = [&](const std::string& Name) -> xrsc::material_instance_ref&
            {
                int i = Desc.findMaterial(Name);
                if (i == -1)        // before the first compile the model has no slots yet: this one is made as the compile's merge makes it
                {
                    Desc.m_MaterialDetailsList.emplace_back(xgeom_static::material_details{ .m_Key = xgeom_static::material_details::NameKey(Name), .m_Name = Name });
                    Desc.m_MaterialInstRefList.resize(Desc.m_MaterialDetailsList.size());
                    i = static_cast<int>(Desc.m_MaterialDetailsList.size()) - 1;
                }
                if (Desc.m_MaterialInstRefList.size() < Desc.m_MaterialDetailsList.size()) Desc.m_MaterialInstRefList.resize(Desc.m_MaterialDetailsList.size());
                return Desc.m_MaterialInstRefList[static_cast<std::size_t>(i)];
            };

            for (auto& M : m_Source.m_Materials)
            {
                auto It = Applied(M.m_Name);
                if (M.m_Path.empty())
                {
                    if (It == Desc.m_PartsMaterials.end()) continue;
                    Slot(M.m_Name) = {};                                // the file no longer asks: the slot is free again (the import fills it)
                    Desc.m_PartsMaterials.erase(It); bChanged = true;
                    continue;
                }
                if (It != Desc.m_PartsMaterials.end() && It->m_Path == M.m_Path) continue;       // already done for this name; what is on the slot now stays
                xrsc::material_instance_ref Ref;
                const int n = Find(M.m_Path, Ref);
                if (n == 1)
                {
                    Slot(M.m_Name) = Ref;
                    if (It != Desc.m_PartsMaterials.end()) It->m_Path = M.m_Path; else Desc.m_PartsMaterials.push_back({ M.m_Name, M.m_Path });
                    bChanged = true;
                }
                else if (n == 0) m_MaterialNotes.push_back(std::format("material '{}': the project has no material instance named '{}' in its folders (its Finish colour is used)", M.m_Name, M.m_Path));
                else             m_MaterialNotes.push_back(std::format("material '{}': {} material instances of the project are named '{}'; give one a name of its own (its Finish colour is used)", M.m_Name, n, M.m_Path));
            }
            for (std::size_t i = 0; i < Desc.m_PartsMaterials.size(); )         // a material the file no longer has
            {
                const auto& Name = Desc.m_PartsMaterials[i].m_Name;
                if (std::any_of(m_Source.m_Materials.begin(), m_Source.m_Materials.end(), [&](auto& M) { return M.m_Name == Name; })) { ++i; continue; }
                Desc.m_PartsMaterials.erase(Desc.m_PartsMaterials.begin() + static_cast<std::ptrdiff_t>(i)); bChanged = true;
            }
            return bChanged;
        }

        // The lines about materials, under the sliders
        void DrawMaterialNotes() const noexcept
        {
            // Wrapped: a note is a whole sentence and the panel is narrow
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f));
            for (auto& N : m_MaterialNotes) ImGui::TextWrapped("%s", N.c_str());
            ImGui::PopStyleColor();
        }

        // THE LAMPS of the model (the file's Light record). A value written as a plain number is a control here; one written as a
        // formula shows what it comes to, and is changed in the text. While a control is held the lamp in the picture follows; when
        // it is let go the change becomes PartsEdit lines (-> what to run, as one step of undo), as a person or a test would type them.
        static std::string LampNumber(float V) noexcept
        {
            std::string S = std::format("{:.3f}", V);
            while (S.back() == '0') S.pop_back();
            if (S.back() == '.') S.pop_back();
            return S == "-0" ? std::string("0") : S;
        }
        std::vector<std::string> DrawLamps(const xgeom_static::descriptor& Desc) noexcept
        {
            std::vector<std::string> Run;
            if (!m_Why.empty() || !ImGui::CollapsingHeader("Lamps", ImGuiTreeNodeFlags_DefaultOpen)) return Run;
            const xparts::model Now = Whole(Desc);       // (a copy: a control below changes the source the model is worked out from)
            auto Plain = [](const std::string& T, float& V) { char* pEnd = nullptr; V = std::strtof(T.c_str(), &pEnd); return !T.empty() && pEnd == T.c_str() + T.size(); };
            auto Changed = [&](const std::string& Lamp, const char* pColumn, int Index, std::string& Cell, float V)
            {
                Cell = LampNumber(V); m_bWhole = false;
                m_LampEdits[std::format("{}|{}|{}", Lamp, pColumn, Index)] = Cell;
            };
            const float Full = ImGui::GetContentRegionAvail().x, LabelW = std::min(Full * 0.34f, 160.0f), Gap = ImGui::GetStyle().ItemInnerSpacing.x;
            m_LampControls.clear();
            auto Seen = [&](std::string What) { const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); m_LampControls.push_back({ std::move(What), { a.x, a.y, b.x, b.y } }); };
            ImGui::PushID("PartsLamps");
            if (m_Source.m_Lights.empty()) ImGui::TextDisabled("This model carries no lamp.");
            for (auto& L : m_Source.m_Lights)
            {
                ImGui::PushID(L.m_Name.c_str());
                const xparts::light_at* pNow = nullptr; for (auto& A : Now.m_Lights) if (A.m_Name == L.m_Name) pNow = &A;
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(L.m_Name.c_str());
                if (!L.m_On.empty() && L.m_On != "-") { ImGui::SameLine(); ImGui::TextDisabled("on %s", L.m_On.c_str()); }
                // A lamp that came with a used file is that file's: shown here, changed there
                const bool bUsed = L.m_iUse >= 0;
                if (bUsed)
                {
                    const std::string File = static_cast<std::size_t>(L.m_iUse) < m_Source.m_Used.size() ? m_Source.m_Used[static_cast<std::size_t>(L.m_iUse)].m_File : std::string("a used file");
                    ImGui::SameLine(); ImGui::TextDisabled("(from %s: change it in that file)", File.c_str());
                    Seen(L.m_Name + " from " + File);
                }
                else
                {
                    ImGui::SameLine(Full - ImGui::GetFrameHeight());
                    if (ImGui::Button("x", ImVec2(ImGui::GetFrameHeight(), 0))) Run.push_back(std::format("PartsEdit -Do delete -Kind light -Name {}", L.m_Name));
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Take this lamp away");
                    Seen(L.m_Name + " away");
                }
                ImGui::BeginDisabled(bUsed);

                // One value: a control when the file has a plain number, else what the formula comes to
                auto Cell = [&](const char* pId, const char* pColumn, int Index, std::string& Text, float Shown, float Min, float Max, float Speed, float Width, const char* pForm)
                {
                    float V = 0; ImGui::SetNextItemWidth(Width);
                    if (Plain(Text, V))
                    {
                        if (ImGui::DragFloat(pId, &V, Speed, Min, Max, pForm, ImGuiSliderFlags_AlwaysClamp)) Changed(L.m_Name, pColumn, Index, Text, V);
                    }
                    else
                    {
                        ImGui::BeginDisabled(); float S = Shown; ImGui::DragFloat(pId, &S, 0.0f, 0.0f, 0.0f, pForm); ImGui::EndDisabled();
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s\na formula of the file: it follows the sliders, and is changed in the text", Text.c_str());
                    }
                    Seen(std::format("{} {}{} = {}{}", L.m_Name, pColumn, std::string_view(pColumn) == "At" ? std::format("[{}]", Index) : std::string(), Text
                                     , Plain(Text, V) ? std::string() : std::format(" (a formula, {} now)", LampNumber(Shown))));
                };
                auto Label = [&](const char* pText) { ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", pText); ImGui::SameLine(LabelW); };
                const float Wide = std::max(40.0f, Full - LabelW), Third = std::max(20.0f, (Wide - 2 * Gap) / 3.0f);

                Label("colour");
                {
                    float C[3] = {}; const bool bPlain = Plain(L.m_Color[0], C[0]) & Plain(L.m_Color[1], C[1]) & Plain(L.m_Color[2], C[2]);
                    if (bPlain)
                    {
                        // Three numbers and a swatch. The swatch opens the picker: ours, not the one ColorEdit3 brings, so that PartsLamps
                        // can say where the picker is (a test's mouse, or an AI's, finds it) and the whole pick is one step of Undo.
                        const float Sw = ImGui::GetFrameHeight();
                        auto Took = [&] { for (int i = 0; i < 3; ++i) if (LampNumber(std::clamp(C[i], 0.0f, 1.0f)) != L.m_Color[i]) Changed(L.m_Name, "Color", i, L.m_Color[i], std::clamp(C[i], 0.0f, 1.0f)); };
                        ImGui::SetNextItemWidth(std::max(30.0f, Wide - Sw - Gap));
                        if (ImGui::ColorEdit3("##colour", C, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoPicker)) Took();
                        const ImVec2 RowMin = ImGui::GetItemRectMin();
                        ImGui::SameLine(0.0f, Gap);
                        if (ImGui::ColorButton("##swatch", ImVec4(C[0], C[1], C[2], 1.0f), ImGuiColorEditFlags_NoTooltip, ImVec2(Sw, Sw))) ImGui::OpenPopup("##pick");
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pick the lamp's colour");
                        const ImVec2 RowMax = ImGui::GetItemRectMax();
                        if (ImGui::BeginPopup("##pick"))
                        {
                            m_bLampPicker = true;       // the pick is written when the picker closes: one line of the file, one Undo
                            if (ImGui::ColorPicker3("##p", C, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoInputs)) Took();
                            Seen(L.m_Name + " colour picker (the square, then the hue bar)");
                            ImGui::EndPopup();
                        }
                        m_LampControls.push_back({ std::format("{} Color = {} {} {}", L.m_Name, L.m_Color[0], L.m_Color[1], L.m_Color[2]), { RowMin.x, RowMin.y, RowMax.x, RowMax.y } });
                    }
                    else
                    {
                        const ImVec4 Col = pNow ? ImVec4(pNow->m_Color[0], pNow->m_Color[1], pNow->m_Color[2], 1.0f) : ImVec4(0, 0, 0, 1);
                        ImGui::ColorButton("##colour", Col, ImGuiColorEditFlags_NoTooltip, ImVec2(Wide, ImGui::GetFrameHeight()));
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s  %s  %s\na formula of the file: it follows the sliders, and is changed in the text", L.m_Color[0].c_str(), L.m_Color[1].c_str(), L.m_Color[2].c_str());
                    }
                    if (!bPlain) Seen(std::format("{} Color = {} {} {} (a formula)", L.m_Name, L.m_Color[0], L.m_Color[1], L.m_Color[2]));
                }
                Label("strength"); Cell("##strength", "Intensity", 0, L.m_Intensity, pNow ? pNow->m_Intensity : 0.0f, 0.01f, 100.0f, 0.05f, Wide, "%.2f");
                Label("reach");    Cell("##reach",    "Radius",    0, L.m_Radius,    pNow ? pNow->m_Radius    : 0.0f, 0.05f, 50.0f,  0.05f, Wide, "%.2f m");
                Label("place");
                for (int i = 0; i < 3; ++i)
                {
                    ImGui::PushID(i);
                    Cell("##at", "At", i, L.m_At[i], pNow ? pNow->m_At[i] : 0.0f, i == 1 ? 0.0f : -1000.0f, 1000.0f, 0.01f, Third, i == 0 ? "x %.2f" : i == 1 ? "y %.2f" : "z %.2f");
                    ImGui::PopID();
                    if (i < 2) ImGui::SameLine(0.0f, Gap);
                }
                ImGui::EndDisabled();
                ImGui::PopID();
            }

            // A new lamp: over the part that is picked and sitting on it, or over the whole model
            ImGui::BeginDisabled(m_Source.m_Lights.size() >= 8 || !Now.m_Errors.empty() || Now.m_Solids.empty());
            const bool bOnPart = PartIndex(m_Picked) >= 0;
            if (ImGui::Button(bOnPart ? std::format("Add a lamp on {}", m_Picked).c_str() : "Add a lamp"))
            {
                xparts::box Box; bool bAny = false;
                for (auto& So : Now.m_Solids)
                {
                    if (So.m_Corners.empty() || (bOnPart && !isPicked(So))) continue;
                    if (!bAny) { Box.m_Min = Box.m_Max = So.m_Corners[0].m_Pos; bAny = true; }
                    for (auto& C : So.m_Corners) Box.Add(C.m_Pos);
                }
                std::string Name = "lamp";
                for (int n = 2; std::any_of(m_Source.m_Lights.begin(), m_Source.m_Lights.end(), [&](auto& L) { return L.m_Name == Name; }); ++n) Name = std::format("lamp{}", n);
                if (bAny) Run.push_back(std::format("PartsEdit -Do light -Name {}{} -At \"{} {} {}\"", Name, bOnPart ? " -On " + m_Picked : std::string()
                                                    , LampNumber((Box.m_Min[0] + Box.m_Max[0]) * 0.5f), LampNumber(Box.m_Max[1] + 0.1f), LampNumber((Box.m_Min[2] + Box.m_Max[2]) * 0.5f)));
            }
            ImGui::EndDisabled();
            Seen("add a lamp");
            if (m_Source.m_Lights.size() >= 8 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("A model carries 8 lamps at most: each one costs in every level it is placed in");
            ImGui::PopID();

            // Let go: every value that was moved becomes its line
            const bool bPicking = m_bLampPicker; m_bLampPicker = false;
            if (!m_LampEdits.empty() && !bPicking && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                for (auto& [Key, Text] : m_LampEdits)
                {
                    const auto a = Key.find('|'), b = Key.rfind('|');
                    Run.push_back(std::format("PartsEdit -Do set -Record Light -Row {} -Column {} -Index {} -Text {}", Key.substr(0, a), Key.substr(a + 1, b - a - 1), Key.substr(b + 1), Text));
                }
                m_LampEdits.clear();
            }
            if (!Run.empty()) m_bLoaded = false;        // the rows are read again from the file, whatever the edit answers
            return Run;
        }
        struct lamp_control { std::string m_What; std::array<float, 4> m_Rect; };
        std::vector<lamp_control>          m_LampControls;  // the controls of the Lamps section as it was last drawn, for a test's mouse
        bool m_bLampPicker = false;     // a lamp's colour picker is open this frame: its changes wait until it closes
        std::map<std::string, std::string> m_LampEdits;     // lamp|column|index -> the value a control was moved to and not yet let go

        void Evaluate(const xgeom_static::descriptor& Desc) noexcept
        {
            std::map<std::string, float> Sliders;
            for (auto& P : m_Source.m_Params) if (IsChanged(Desc, P)) Sliders[P.m_Name] = ValueOf(Desc, P);
            m_Live = xparts::Evaluate(m_Source, Sliders); ++m_LiveSerial;
        }

        // The rows. Says whether a slider moved (the descriptor already has the new value) or was let go (time to compile)
        change Draw(xgeom_static::descriptor& Desc, const std::function<std::string()>& Snapshot) noexcept
        {
            change Result = change::none;
            if (!ImGui::CollapsingHeader("Parameters", ImGuiTreeNodeFlags_DefaultOpen)) return Result;
            if (!m_Why.empty())           { ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f)); ImGui::TextWrapped("%s", m_Why.c_str()); ImGui::PopStyleColor(); return Result; }
            if (m_Source.m_Params.empty()) { ImGui::TextDisabled("This parts file has no parameters."); return Result; }

            const float Full   = ImGui::GetContentRegionAvail().x;
            const float LabelW = std::min(Full * 0.34f, 160.0f);
            const float ResetW = ImGui::GetFrameHeight();
            m_bHeld = false;
            ImGui::PushID("PartsParams");
            for (auto& P : m_Source.m_Params)
            {
                ImGui::PushID(P.m_Name.c_str());
                const bool bChanged = IsChanged(Desc, P);
                float      V        = ValueOf(Desc, P);

                ImGui::AlignTextToFramePadding();
                if (m_PickedParams.count(P.m_Name)) ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.25f, 1.0f), "%s", P.m_Name.c_str());     // it reaches the part that was clicked
                else if (bChanged) ImGui::TextUnformatted(P.m_Name.c_str());
                else               ImGui::TextDisabled("%s", P.m_Name.c_str());
                if (!P.m_Help.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s\nthe file's own value: %g, from %g to %g", P.m_Help.c_str(), P.m_Value, P.m_Min, P.m_Max);
                ImGui::SameLine(LabelW);
                ImGui::SetNextItemWidth(std::max(40.0f, Full - LabelW - ResetW - ImGui::GetStyle().ItemSpacing.x));

                // A parameter on steps shows no more decimals than its steps have: a count reads 6, never 6.37
                const bool  bWhole = P.m_Step > 0 && P.m_Step == std::floor(P.m_Step) && P.m_Min == std::floor(P.m_Min);
                const char* pForm  = bWhole ? "%.0f" : "%.3f";
                const float Was    = V;
                bool bMoved = P.m_Max > P.m_Min ? ImGui::SliderFloat("##v", &V, P.m_Min, P.m_Max, pForm, ImGuiSliderFlags_AlwaysClamp)
                                                : ImGui::DragFloat("##v", &V, P.m_Step > 0 ? P.m_Step : 0.01f, 0.0f, 0.0f, pForm);
                if (ImGui::IsItemActivated()) m_Before = Snapshot();
                m_bHeld |= ImGui::IsItemActive();
                // the same two numbers a command line shows: the real value, and the place in the range
                if (P.m_Max > P.m_Min && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s = %g%s of %g to %g", P.m_Name.c_str(), V, PlaceText(P, V).c_str(), P.m_Min, P.m_Max);
                if (bMoved && P.m_Step > 0)
                {
                    V = xparts::Snap(P, V);
                    if (P.m_Max > P.m_Min) V = std::clamp(V, P.m_Min, P.m_Max);
                    bMoved = V != Was;
                }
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

            // What the checks say about the model as the sliders stand (the same checks the compile runs). Always there, also for
            // a file that is wrong as it was saved: the mistake is then in the panel and on the part, not only in the compiler's log.
            {
                const auto& Now = Whole(Desc);
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f));
                for (auto& E : Now.m_Errors) ImGui::TextWrapped("%s", E.c_str());
                ImGui::PopStyleColor();
                // Three weights: red stops the model, amber is worth correcting, grey only tells
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.78f, 0.3f, 1.0f));
                for (auto& E : Now.m_Warnings) ImGui::TextWrapped("%s", E.c_str());
                ImGui::PopStyleColor();
                for (auto& E : Now.m_Remarks) { ImGui::PushTextWrapPos(0.0f); ImGui::TextDisabled("%s", E.c_str()); ImGui::PopTextWrapPos(); }
                if (Now.m_Errors.empty() && m_bLive)
                    ImGui::TextDisabled("%.2f x %.2f x %.2f m    %zu triangles", Now.m_Box.m_Max[0] - Now.m_Box.m_Min[0], Now.m_Box.m_Max[1] - Now.m_Box.m_Min[1]
                                        , Now.m_Box.m_Max[2] - Now.m_Box.m_Min[2], Now.m_nTriangles);
                // The collision it would get in a level, and in plain words the parts one would walk through
                if (Now.m_Errors.empty() && m_bLive)
                {
                    Collision(Desc);
                    ImGui::TextDisabled("%s", m_CollisionText.c_str());
                    if (!m_CollisionLeft.empty())
                    {
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.75f, 0.3f, 1.0f));
                        ImGui::TextWrapped("One would walk through: %s. They are thinner than 5 cm and get no collision shape. The Arg collide 1 on a part gives it one.", m_CollisionLeft.c_str());
                        ImGui::PopStyleColor();
                    }
                }
            }
            // The part that was clicked: where it is written, and its line
            if (const auto Text = PickedText(); !Text.empty())
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.82f, 0.25f, 1.0f));
                ImGui::TextWrapped("%s", Text.c_str());
                ImGui::PopStyleColor();
                if (ImGui::SmallButton("Copy the line")) ImGui::SetClipboardText(Text.substr(Text.find('\n') == std::string::npos ? 0 : Text.find('\n') + 1).c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton("Clear")) SetPicked({});
            }
            else if (m_Why.empty()) ImGui::TextDisabled("Click a part in the picture to see its line in the file.");
            ImGui::Separator();
            return Result;
        }

        // The model as the sliders stand, kept for the click and for the picked part's outline
        const xparts::model& Whole(const xgeom_static::descriptor& Desc) noexcept
        {
            if (const auto Now = Sig(Desc); !m_bWhole || Now != m_WholeSig)
            {
                std::map<std::string, float> Sliders;
                for (auto& P : m_Source.m_Params) if (IsChanged(Desc, P)) Sliders[P.m_Name] = ValueOf(Desc, P);
                m_Whole = xparts::Evaluate(m_Source, Sliders); m_WholeSig = Now; m_bWhole = true;
            }
            return m_Whole;
        }
        // The collision shapes the model would get, in words: m_CollisionText says how many and what, m_CollisionLeft names the
        // parts one would walk through (empty: none). Worked out once for each state of the sliders.
        void Collision(const xgeom_static::descriptor& Desc) noexcept
        {
            const auto& M = Whole(Desc);
            if (m_CollisionSig == m_WholeSig && !m_CollisionText.empty()) return;
            m_CollisionSig = m_WholeSig; m_CollisionLeft.clear();
            if (!M.m_Errors.empty()) { m_CollisionText = "Collision: none while the model has a mistake"; return; }
            static const char* const kind_v[] = { "box", "cylinder", "sphere", "capsule" };
            std::vector<std::string> Left;
            const auto L = xparts::Colliders(m_Source, M, {}, &Left);
            int nHinged = 0; for (auto& C : L) nHinged += C.m_iHinge >= 0;
            m_CollisionText = std::format("Collision: {} shape{}", L.size(), L.size() == 1 ? "" : "s");
            if (L.size() == 1) m_CollisionText += std::format(", a {} {:.2f} x {:.2f} x {:.2f} m", kind_v[L[0].m_Kind], L[0].m_Size[0], L[0].m_Size[1], L[0].m_Size[2]);
            if (nHinged) m_CollisionText += std::format(", {} on a hinge", nHinged);
            for (auto& N : Left) { m_CollisionLeft += m_CollisionLeft.empty() ? "" : ", "; m_CollisionLeft += N; }
        }
        // The same as one answer for a typed question
        std::string CollisionAnswer(const xgeom_static::descriptor& Desc) noexcept
        {
            if (!m_Why.empty()) return m_Why;
            Collision(Desc);
            return m_CollisionLeft.empty() ? m_CollisionText : m_CollisionText + "\nno shape for: " + m_CollisionLeft;
        }
        // One triangle of a solid on the picture (pixels from the picture's corner). -> false: behind the eye, without area, or facing away
        static bool OnPicture(const xparts::solid& S, const std::array<std::int32_t, 3>& T, const xmath::fmat4& W2C, const xmath::fvec3& Eye, const xmath::fmat4& L2W, const ImVec2& Size, parts_raster::tri& Out) noexcept
        {
            xmath::fvec3 W[3];
            for (int i = 0; i < 3; ++i)
            {
                const auto& P = S.m_Corners[T[i]].m_Pos;
                const xmath::fvec4 Pw = L2W * xmath::fvec4{ P[0], P[1], P[2], 1.0f };
                const xmath::fvec4 C  = W2C * xmath::fvec4{ Pw.m_X, Pw.m_Y, Pw.m_Z, 1.0f };
                if (C.m_W < 1.0e-3f) return false;
                W[i] = xmath::fvec3(Pw.m_X, Pw.m_Y, Pw.m_Z);
                Out.m_X[i] = (C.m_X / C.m_W * 0.5f + 0.5f) * Size.x; Out.m_Y[i] = (C.m_Y / C.m_W * 0.5f + 0.5f) * Size.y; Out.m_W[i] = C.m_W;
            }
            const xmath::fvec3 A = W[1] - W[0], B = W[2] - W[0], ToEye = Eye - W[0];
            const xmath::fvec3 N(A.m_Y * B.m_Z - A.m_Z * B.m_Y, A.m_Z * B.m_X - A.m_X * B.m_Z, A.m_X * B.m_Y - A.m_Y * B.m_X);
            return N.m_X * N.m_X + N.m_Y * N.m_Y + N.m_Z * N.m_Z > 1.0e-24f && N.m_X * ToEye.m_X + N.m_Y * ToEye.m_Y + N.m_Z * ToEye.m_Z > 0.0f;
        }
        // What the checks say about the model as the sliders stand, a line each, then the parts they name. "good" when nothing.
        // A slider's place in its range as words: ", at 0.73" (0 the smallest, 1 the largest); nothing for a slider without a range
        static std::string PlaceText(const xparts::param& P, float Value) noexcept
        {
            if (!(P.m_Max > P.m_Min)) return {};
            return std::format(", at {:.3g}", std::clamp((Value - P.m_Min) / (P.m_Max - P.m_Min), 0.0f, 1.0f));
        }
        std::string Mistakes(const xgeom_static::descriptor& Desc) noexcept
        {
            if (!m_Why.empty()) return m_Why;
            const auto& Now = Whole(Desc);
            // Three weights: the errors and the parts drawn in red; "good" when there is none. Warnings and remarks follow on lines of their own.
            std::string Out;
            for (auto& E : Now.m_Errors) { Out += E; Out += '\n'; }
            if (Now.m_Errors.empty()) Out = "good";
            else { Out += "drawn in red:"; for (auto& N : xparts::NamedParts(Now.m_Errors)) { Out += ' '; Out += N; } }
            for (auto& E : Now.m_Warnings) { Out += "\nwarning: "; Out += E; }
            for (auto& E : Now.m_Remarks)  { Out += "\nremark: ";  Out += E; }
            return Out;
        }

        // A click at At (pixels from the picture's corner): the part that shows there becomes the picked one; a click on nothing clears it.
        // -> the part's name (empty: nothing there)
        std::string Pick(const xgeom_static::descriptor& Desc, const xmath::fmat4& W2C, const xmath::fvec3& Eye, const xmath::fmat4& L2W, const ImVec2& Size, const ImVec2& At) noexcept
        {
            if (!m_Why.empty()) return {};
            const auto& M = Whole(Desc);
            std::vector<parts_raster::tri> Tris; std::vector<std::int32_t> Part;
            for (auto& S : M.m_Solids) for (auto& T : S.m_Triangles)
                if (parts_raster::tri Out{}; OnPicture(S, T, W2C, Eye, L2W, Size, Out)) { Tris.push_back(Out); Part.push_back(S.m_iPart); }
            const int i = parts_raster::Pick(Tris, At.x, At.y);
            SetPicked(i < 0 || static_cast<std::size_t>(Part[i]) >= m_Source.m_Parts.size() ? std::string{} : m_Source.m_Parts[Part[i]].m_Name);
            return m_Picked;
        }
        // The picked part, lit up over the picture (every copy of it)
        void DrawPicked(ImDrawList& DL, const xgeom_static::descriptor& Desc, const xmath::fmat4& W2C, const xmath::fvec3& Eye, const xmath::fmat4& L2W, const ImVec2& Min, const ImVec2& Size) noexcept
        {
            if (!m_Why.empty()) return;
            const auto& Now   = Whole(Desc);
            const auto  Wrong = xparts::NamedParts(Now.m_Errors);       // the parts and copies a mistake names: red, so the eye finds them
            auto        Noted = xparts::NamedParts(Now.m_Warnings);     // the ones a warning or a remark names: amber, a lighter weight
            for (auto& N : xparts::NamedParts(Now.m_Remarks)) Noted.insert(N);
            if (PartIndex(m_Picked) < 0 && Wrong.empty() && Noted.empty()) return;
            DL.PushClipRect(Min, ImVec2(Min.x + Size.x, Min.y + Size.y), true);
            // Without the draw list's smoothed edges: a see-through fill smoothed on each triangle shows a line where two of them meet
            const auto Flags = DL.Flags; DL.Flags &= ~ImDrawListFlags_AntiAliasedFill;
            // (a part that takes away is in no picture: picked in the graph or the text, or named by a message, it is shown as the shape it takes)
            for (auto* pList : { &Now.m_Solids, &Now.m_Cutters }) for (auto& S : *pList)
            {
                const bool bWrong = Wrong.count(S.m_Name) || (static_cast<std::size_t>(S.m_iPart) < m_Source.m_Parts.size() && Wrong.count(m_Source.m_Parts[S.m_iPart].m_Name));
                const bool bNoted = !bWrong && (Noted.count(S.m_Name) || (static_cast<std::size_t>(S.m_iPart) < m_Source.m_Parts.size() && Noted.count(m_Source.m_Parts[S.m_iPart].m_Name)));
                if (!bWrong && !bNoted && !isPicked(S)) continue;
                const ImU32 Color = bWrong ? IM_COL32(255, 45, 30, 150) : isPicked(S) ? (pList == &Now.m_Cutters ? IM_COL32(90, 190, 255, 70) : IM_COL32(255, 205, 60, 90)) : IM_COL32(255, 150, 40, 110);
                for (auto& T : S.m_Triangles)
                    if (parts_raster::tri Out{}; OnPicture(S, T, W2C, Eye, L2W, Size, Out))
                        DL.AddTriangleFilled(ImVec2(Min.x + Out.m_X[0], Min.y + Out.m_Y[0]), ImVec2(Min.x + Out.m_X[1], Min.y + Out.m_Y[1]), ImVec2(Min.x + Out.m_X[2], Min.y + Out.m_Y[2]), Color);
            }
            DL.Flags = Flags;
            DL.PopClipRect();
        }

        // The handles of the picked part, over the picture. -> what the slider rows return: moved while a dot is dragged (the
        // descriptor has the new value), let_go when it is released (m_Before, m_EditName and m_EditValue say what to make of it).
        change DrawHandles(ImDrawList& DL, xgeom_static::descriptor& Desc, const xmath::fmat4& W2C, const xmath::fmat4& L2W, const ImVec2& Min, const ImVec2& Size, const std::function<std::string()>& Snapshot) noexcept
        {
            auto& H = m_Handle;
            for (int a = 0; a < 3; ++a) { H.m_bShown[a] = false; H.m_bDrag[a] = false; H.m_Words[a].clear(); }
            H.m_bHover = false;
            auto Drop = [&] { H.m_Axis = -1; return change::none; };
            if (!m_Why.empty() || m_Picked.empty() || Size.x < 2.0f || Size.y < 2.0f) return Drop();
            // a line that uses another file has no size of its own: its handles are in that file
            std::size_t iPart = m_Source.m_Parts.size();
            for (std::size_t i = 0; i < m_Source.m_Parts.size(); ++i) if (m_Source.m_Parts[i].m_Name == m_Picked) { iPart = i; break; }
            if (iPart == m_Source.m_Parts.size() || m_Source.m_Parts[iPart].m_Shape == "tube") return Drop();
            const auto& Now = Whole(Desc);
            const xparts::solid* pSolid = nullptr;
            for (auto* pList : { &Now.m_Solids, &Now.m_Cutters }) for (auto& S : *pList) if (!pSolid && static_cast<std::size_t>(S.m_iPart) == iPart && !S.m_Boxes.empty()) pSolid = &S;
            if (!pSolid) return Drop();
            if (H.m_Axis >= 0 && H.m_iPart != iPart) H.m_Axis = -1;

            std::map<std::string, float> Sliders;
            for (auto& P : m_Source.m_Params) if (IsChanged(Desc, P)) Sliders[P.m_Name] = ValueOf(Desc, P);
            auto OnScreen = [&](const xparts::vec3& V, ImVec2& Out)
            {
                const xmath::fvec4 Pw = L2W * xmath::fvec4{ V[0], V[1], V[2], 1.0f };
                const xmath::fvec4 C  = W2C * xmath::fvec4{ Pw.m_X, Pw.m_Y, Pw.m_Z, 1.0f };
                if (C.m_W < 1.0e-3f) return false;
                Out = ImVec2(Min.x + (C.m_X / C.m_W * 0.5f + 0.5f) * Size.x, Min.y + (C.m_Y / C.m_W * 0.5f + 0.5f) * Size.y);
                return true;
            };
            auto Face = [](const xparts::solid& S, int a, float Side, float Out = 0.0f)      // Side +1: the face its axis points at; -1: the one behind
            {
                const auto& B = S.m_Boxes[0]; xparts::vec3 F = B.m_C;
                for (int c = 0; c < 3; ++c) F[c] += Side * B.m_Axis[a][c] * (B.m_Half[a] + Out);
                return F;
            };
            // Which face moves when a size changes is measured once for a picked part: the model is made with the size's input a little
            // further, and the + face looked at again. A board placed by its middle grows to both sides (0.5); one that hangs from
            // its upper side grows downwards (0), and its dot then sits on the lower face.
            if (const auto Key = std::format("{}|{}", m_Picked, m_Time.time_since_epoch().count()); H.m_SidesFor != Key && H.m_Axis < 0)
            {
                H.m_SidesFor = Key;
                for (int a = 0; a < 3; ++a)
                {
                    H.m_Plus[a] = 0.5f;
                    const auto Hd = xparts::SizeHandle(m_Source, iPart, a, Sliders);
                    if (!Hd.m_bDrag) continue;
                    auto Tried = Sliders; std::string Unused;
                    const float Span = Hd.m_High - Hd.m_Low;
                    if (!xparts::DragSize(m_Source, iPart, a, Hd.m_Size + (Hd.m_Size + 0.1f * Span <= Hd.m_High ? 0.1f : -0.1f) * Span, Tried, Unused)) continue;
                    const auto There = xparts::Evaluate(m_Source, Tried);
                    const auto Hd2   = xparts::SizeHandle(m_Source, iPart, a, Tried);
                    if (std::abs(Hd2.m_Size - Hd.m_Size) <= 1.0e-5f) continue;
                    for (auto* pList : { &There.m_Solids, &There.m_Cutters }) for (auto& S : *pList) if (S.m_Name == pSolid->m_Name && !S.m_Boxes.empty())
                    {
                        const auto F0 = Face(*pSolid, a, 1.0f), F1 = Face(S, a, 1.0f); const auto& Ax = pSolid->m_Boxes[0].m_Axis[a];
                        H.m_Plus[a] = ((F1[0] - F0[0]) * Ax[0] + (F1[1] - F0[1]) * Ax[1] + (F1[2] - F0[2]) * Ax[2]) / (Hd2.m_Size - Hd.m_Size);
                    }
                }
            }
            auto SideOf = [&](int a) { return H.m_Plus[a] >= 0.5f ? 1.0f : -1.0f; };                      // the face that moves more carries the dot
            auto RateOf = [&](int a) { return std::max(0.05f, H.m_Plus[a] >= 0.5f ? H.m_Plus[a] : 1.0f - H.m_Plus[a]); };

            change Result = change::none;
            const ImVec2 Mouse = ImGui::GetMousePos();
            // (with the flag: the press makes the picture's own button the active item, and a window counts as not hovered then)
            const bool   bOver = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) || H.m_Axis >= 0;
            H.m_Mouse = ImVec2((Mouse.x - Min.x) / Size.x, (Mouse.y - Min.y) / Size.y); H.m_bOver = bOver;

            // The drag that is under way
            if (H.m_Axis >= 0)
            {
                const int a = H.m_Axis;
                const float L2 = H.m_PerMetre.x * H.m_PerMetre.x + H.m_PerMetre.y * H.m_PerMetre.y;
                const float Along  = L2 > 1.0e-6f ? ((Mouse.x - H.m_Start.x) * H.m_PerMetre.x + (Mouse.y - H.m_Start.y) * H.m_PerMetre.y) / L2 : 0.0f;       // metres the face is asked to move
                const float Wanted = H.m_Size0 + Along / H.m_Rate;
                const auto  Was    = Sliders;
                std::string Words;
                if (xparts::DragSize(m_Source, iPart, a, Wanted, Sliders, Words))
                {
                    H.m_Said = Words;
                    for (auto& P : m_Source.m_Params) if (auto It = Sliders.find(P.m_Name); It != Sliders.end() && It->second != ValueOf(Desc, P))
                    {
                        Set(Desc, P, It->second);
                        m_EditName = P.m_Name; m_EditValue = It->second; m_bEditToFile = It->second == P.m_Value;
                        Result = change::moved;
                    }
                }
                ImGui::SetTooltip("%s", H.m_Said.c_str());
                if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    const auto Hd = xparts::SizeHandle(m_Source, iPart, a, Sliders);
                    for (auto& P : m_Source.m_Params) if (P.m_Name == Hd.m_Param) { m_EditName = P.m_Name; m_EditValue = ValueOf(Desc, P); m_bEditToFile = !IsChanged(Desc, P); }
                    H.m_Axis = -1;
                    Result = change::let_go;
                }
            }

            // The three dots
            DL.PushClipRect(Min, ImVec2(Min.x + Size.x, Min.y + Size.y), true);
            const xparts::model& Shown = Result == change::none ? Now : Whole(Desc);        // after a move the dots sit on the new model
            const xparts::solid* pNow = nullptr;
            for (auto* pList : { &Shown.m_Solids, &Shown.m_Cutters }) for (auto& S : *pList) if (!pNow && static_cast<std::size_t>(S.m_iPart) == iPart && !S.m_Boxes.empty()) pNow = &S;
            if (pNow) for (int a = 0; a < 3; ++a)
            {
                ImVec2 At;
                if (!OnScreen(Face(*pNow, a, SideOf(a)), At)) continue;
                const auto Hd = xparts::SizeHandle(m_Source, iPart, a, Sliders);
                const bool bHeld = H.m_Axis == a;
                const bool bNear = bOver && (Mouse.x - At.x) * (Mouse.x - At.x) + (Mouse.y - At.y) * (Mouse.y - At.y) <= 81.0f;
                H.m_bShown[a] = true; H.m_bDrag[a] = Hd.m_bDrag; H.m_Words[a] = Hd.m_Words;
                H.m_At[a] = ImVec2((At.x - Min.x) / Size.x, (At.y - Min.y) / Size.y);
                if (Hd.m_bDrag)
                {
                    DL.AddCircleFilled(At, bHeld || bNear ? 7.5f : 6.0f, bHeld ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 205, 60, 255));
                    DL.AddCircle(At, bHeld || bNear ? 7.5f : 6.0f, IM_COL32(30, 30, 30, 255), 0, 1.5f);
                }
                else DL.AddCircle(At, 5.0f, IM_COL32(190, 190, 190, 220), 0, 1.5f);
                if (H.m_Axis >= 0 || !bNear) continue;
                ImGui::SetTooltip("%s", Hd.m_Words.c_str());
                if (!Hd.m_bDrag) continue;
                H.m_bHover = true;
                if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) continue;
                // A drag begins
                H.m_Axis = a; H.m_iPart = iPart; H.m_Size0 = Hd.m_Size; H.m_Start = Mouse; H.m_Rate = RateOf(a); H.m_Said = Hd.m_Words;
                m_Before = Snapshot();
                ImVec2 Further;
                H.m_PerMetre = OnScreen(Face(*pNow, a, SideOf(a), 0.1f), Further) ? ImVec2((Further.x - At.x) * 10.0f, (Further.y - At.y) * 10.0f) : ImVec2(0, 0);
            }
            DL.PopClipRect();
            return Result;
        }

        // What the handles of the picked part are, as they were last drawn: for a test, and for whoever cannot see the picture
        std::string HandlesText() const noexcept
        {
            if (m_Picked.empty()) return "PartsHandles: no part is picked";
            std::string Out; const char* const axis[] = { "x", "y", "z" };
            for (int a = 0; a < 3; ++a) if (m_Handle.m_bShown[a])
                Out += std::format("{}{}: {} at {:.4f} {:.4f}: {}", Out.empty() ? "" : "\n", axis[a], m_Handle.m_bDrag[a] ? "drag" : "fixed", m_Handle.m_At[a].x, m_Handle.m_At[a].y, m_Handle.m_Words[a]);
            Out += std::format("\nthe mouse: {:.4f} {:.4f}{}", m_Handle.m_Mouse.x, m_Handle.m_Mouse.y, m_Handle.m_bOver ? "" : ", not over the picture");
            if (!m_Handle.m_Said.empty()) Out += std::format("\nlast drag: {} (the face moves {:.2f} m for a metre of size)", m_Handle.m_Said, m_Handle.m_Rate);
            return Out.empty() ? std::format("PartsHandles: '{}' has no handles (a tube, a used file, or the picture is not drawn)", m_Picked) : Out;
        }

        // The model as the sliders stand, flat shaded over the preview (the compiled one behind it is dimmed), each material in its own
        // Finish colour when the file gives one. No bake, no LODs: it is there for the hand on the slider, the compile replaces it.
        // The nearer surface shows at every pixel (parts_raster), also where two parts pass through each other. The picture is
        // worked out again only when the view or the model changed.
        void DrawLive(ImDrawList& DL, const xmath::fmat4& W2C, const xmath::fvec3& Eye, const xmath::fmat4& L2W, const ImVec2& Min, const ImVec2& Size) const noexcept
        {
            if (!m_bLive || m_Live.m_Solids.empty() || Size.x < 2.0f || Size.y < 2.0f) return;      // a model with a mistake is drawn too, as far as it could be made: the mistake shows on it
            constexpr float kNearW  = 1.0e-3f;
            constexpr float kPixels = 450000.0f;            // above this the picture is made of cells of 2, 3 ... pixels: the cost stays the same on a big screen
            auto& Pic = m_Picture;

            float Key[34];
            std::memcpy(Key, &W2C, sizeof(float) * 16); std::memcpy(Key + 16, &L2W, sizeof(float) * 16); Key[32] = Size.x; Key[33] = Size.y;
            if (Pic.m_Serial != m_LiveSerial || std::memcmp(Key, Pic.m_Key, sizeof(Key)) != 0)
            {
                std::memcpy(Pic.m_Key, Key, sizeof(Key)); Pic.m_Serial = m_LiveSerial;
                Pic.m_Cell = std::max(1, static_cast<int>(std::ceil(std::sqrt(Size.x * Size.y / kPixels))));
                Pic.m_W    = static_cast<int>(std::ceil(Size.x / static_cast<float>(Pic.m_Cell)));
                Pic.m_H    = static_cast<int>(std::ceil(Size.y / static_cast<float>(Pic.m_Cell)));
                Pic.m_Tris.clear(); Pic.m_Tris.reserve(m_Live.m_nTriangles);

                static constexpr float Tint[6][3] = { {0.80f,0.66f,0.46f}, {0.55f,0.60f,0.68f}, {0.74f,0.74f,0.70f}, {0.62f,0.48f,0.36f}, {0.50f,0.62f,0.52f}, {0.70f,0.56f,0.60f} };
                const xmath::fvec3 Light = xmath::fvec3(0.35f, 0.80f, 0.48f);
                const float ToCell = 1.0f / static_cast<float>(Pic.m_Cell);
                for (auto& S : m_Live.m_Solids)
                {
                    // (after a cut a solid wears two materials: its own, and on the faces of the opening the cutter's)
                    std::int32_t iBaseOf = -1; float Base[3] = {};
                    for (std::size_t iTri = 0; iTri < S.m_Triangles.size(); ++iTri)
                    {
                        const auto& T = S.m_Triangles[iTri];
                        if (const std::int32_t iNow = std::max(0, S.m_TriMaterial.empty() ? S.m_iMaterial : S.m_TriMaterial[iTri]); iNow != iBaseOf)
                        {
                            iBaseOf = iNow; const std::size_t iMat = static_cast<std::size_t>(iNow);
                            Base[0] = Tint[iMat % 6][0]; Base[1] = Tint[iMat % 6][1]; Base[2] = Tint[iMat % 6][2];
                            if (iMat < m_Source.m_Materials.size())
                                for (auto& F : m_Source.m_Finishes) if (F.m_Material == m_Source.m_Materials[iMat].m_Name) { Base[0] = F.m_R; Base[1] = F.m_G; Base[2] = F.m_B; }
                        }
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
                        parts_raster::tri Out;
                        for (int i = 0; i < 3; ++i)
                        {
                            Out.m_X[i] = (C[i].m_X / C[i].m_W * 0.5f + 0.5f) * Size.x * ToCell;
                            Out.m_Y[i] = (C[i].m_Y / C[i].m_W * 0.5f + 0.5f) * Size.y * ToCell;
                            Out.m_W[i] = C[i].m_W;
                        }
                        auto Byte = [&](float v) { return std::clamp(static_cast<int>(v * Lit * 255.0f), 1, 255); };      // never 0: colour 0 is "nothing" to the raster
                        Out.m_Color = IM_COL32(Byte(Base[0]), Byte(Base[1]), Byte(Base[2]), 255);
                        Pic.m_Tris.push_back(Out);
                    }
                }
                parts_raster::Rasterize(Pic.m_Tris, Pic.m_W, Pic.m_H, Pic.m_Buffers, Pic.m_Runs);
            }

            DL.PushClipRect(Min, ImVec2(Min.x + Size.x, Min.y + Size.y), true);
            DL.AddRectFilled(Min, ImVec2(Min.x + Size.x, Min.y + Size.y), IM_COL32(115, 115, 115, 215));                   // the compiled model fades behind
            const float Cell = static_cast<float>(Pic.m_Cell);
            constexpr std::size_t kChunk = 4096;                                                                            // rectangles per reservation: a draw list's indices are 16 bits
            for (std::size_t i = 0; i < Pic.m_Runs.size(); i += kChunk)
            {
                const std::size_t n = std::min(kChunk, Pic.m_Runs.size() - i);
                DL.PrimReserve(static_cast<int>(n * 6), static_cast<int>(n * 4));
                for (std::size_t j = i; j < i + n; ++j)
                {
                    const auto& R = Pic.m_Runs[j];
                    DL.PrimRect(ImVec2(Min.x + static_cast<float>(R.m_X0) * Cell, Min.y + static_cast<float>(R.m_Y) * Cell), ImVec2(Min.x + static_cast<float>(R.m_X1) * Cell, Min.y + static_cast<float>(R.m_Y + 1) * Cell), R.m_Color);
                }
            }
            DL.PopClipRect();
        }
    };
}
#endif
