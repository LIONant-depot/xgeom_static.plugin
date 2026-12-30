#ifndef XGEOM_STATIC_EDITOR_WORDS_H
#define XGEOM_STATIC_EDITOR_WORDS_H
#pragma once

// A model from words, in the Static Geom editor: the commands of the box in which a person types what they want. They are named
// and behave as the Kimodo commands of the animation package's editor do (KimodoGenerate, KimodoAccept, KimodoDiscard,
// KimodoSettings, KimodoInfo), so that what was learned there carries over:
//   PartsGenerate -Words "a workbench, 1.8 m, with a shelf"   starts the writer; the editor never waits on it
//   PartsWriterInfo                                            idle / writing... round 2 of 5, 14 s / preview / failed, in words
//   PartsAccept [-Name workbench]                              the written file goes into the project: one undo step
//   PartsDiscard                                               drops what was written, or stops the writer (the Cancel button)
//   PartsWriterSettings [-Command "..."] [-Rounds n] [-Timeout s] [-Folder Assets\Parts] [-Page file]
// Nothing reaches the project's assets before PartsAccept. The job is xparts_writer.h; this file is its place in the editor.
#include "plugins/xgeom_static.plugin/source/Editor/xparts_writer.h"

namespace xgeom_static_editor
{
    struct words_box
    {
        xparts_writer::job      m_Job;
        xparts_writer::settings m_Settings;
        std::wstring            m_Folder = L"Assets\\Parts";    // where a new model's file is saved, inside the project
        std::wstring            m_Page;                         // the format page the writer gets. Empty: FindPage()
        char                    m_Text[2048] = {};              // the Words tab: what the person typed
        char                    m_Name[65]   = {};              // the Words tab: a new model's file name, beside Accept
        std::string             m_Said;                         // the Words tab: why the last press did nothing
        std::wstring            m_NameFor;                      // the written file a name was offered for (once: the person may clear the field)
        std::wstring            m_NumbersFor;                   // the written file the line below was worked out for
        std::string             m_Numbers;                      // the Words tab: what was written, in numbers ("'stool': 4 parts, 3 sliders")

        // The format page: the environment's XLION_PARTS_PAGE, else the plugin's own documentation, looked for upwards from the editor
        static std::wstring FindPage() noexcept
        {
            if (std::wstring E = xparts_writer::EnvW(L"XLION_PARTS_PAGE"); !E.empty()) return E;
            wchar_t Buf[MAX_PATH]; GetModuleFileNameW(nullptr, Buf, MAX_PATH);
            for (auto Dir = std::filesystem::path(Buf).parent_path(); !Dir.empty() && Dir != Dir.root_path(); Dir = Dir.parent_path())
                if (auto P = Dir / L"plugins" / L"xgeom_static.plugin" / L"documentation" / L"parts_format.md"; std::filesystem::exists(P)) return P.wstring();
            return {};
        }
        std::wstring Page() const noexcept { return m_Page.empty() ? FindPage() : m_Page; }

        // What stops Generate, for the tab's amber line ("To generate: ..."); empty: nothing does
        std::string WhyNot() const noexcept
        {
            if (const char* p = xparts_writer::WhyNot(m_Settings)) return p;
            if (Page().empty()) return "the format page is not found: PartsWriterSettings -Page file, or the environment's XLION_PARTS_PAGE";
            return {};
        }

        static bool GoodName(const std::string& Name) noexcept
        {
            if (Name.empty() || Name.size() > 64) return false;
            for (const char c : Name) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
            return true;
        }

        static std::string  Narrow(const std::wstring& W) noexcept { const auto U = std::filesystem::path(W).u8string(); return std::string(U.begin(), U.end()); }
        static std::wstring Wide(const std::string& S) noexcept    { return std::filesystem::path(std::u8string(S.begin(), S.end())).wstring(); }
    };

    // The Words tab: the box in which a person types what they want. It is laid out as the Kimodo tab of the animation package's editor
    // (a line that says what it does, the text, Generate, "writing..." with Cancel, then the result with Accept and Discard), and
    // every press is one of the commands above, so a person and a tool do the same thing.
    // bNew: the model has no parts file yet (Accept needs a file name). Run: runs a command of this editor -> its answer.
    inline void DrawWords(words_box& W, bool bNew, const std::function<std::string(const std::string&)>& Run) noexcept
    {
        using state = xparts_writer::job::state;
        ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
        if (const auto Why = W.WhyNot(); !Why.empty()) { ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "To generate: %s.", Why.c_str()); ImGui::PopTextWrapPos(); return; }
        ImGui::TextDisabled("%s", bNew ? "Describe a model; it is written as a parts file and goes into the project only when you accept it."
                                       : "Say what to change in this model; the file is replaced only when you accept it, and one Undo puts it back.");
        ImGui::PopTextWrapPos();

        const state St    = W.m_Job.m_State;
        const bool  bBusy = St == state::writing;
        ImGui::BeginDisabled(bBusy);
        ImGui::InputTextMultiline("##words", W.m_Text, sizeof(W.m_Text), ImVec2(-FLT_MIN, ImGui::GetTextLineHeight() * 4));
        if (ImGui::IsItemHovered()) xeditor::hint::Text("%s", bNew ? "What the model is, in words: \"a workbench, 1.8 m long, with a shelf\"" : "What to change, in words: \"make the shelf deeper\"");
        if (ImGui::Button(St == state::preview ? "Generate again" : "Generate"))
        {
            std::string Words = W.m_Text;       // one line for the command: no line ends, and ' for " so that the text stays one argument
            for (char& c : Words) { if (c == '\r' || c == '\n' || c == '\t') c = ' '; else if (c == '"') c = '\''; }
            const std::string R = Run(std::format("PartsGenerate -Words \"{}\"", Words));
            W.m_Said = R.rfind("PartsGenerate: writing", 0) == 0 ? std::string{} : R;
        }
        ImGui::EndDisabled();
        if (bBusy)
        {
            ImGui::SameLine(); ImGui::Text("%s", W.m_Job.Info().c_str());
            ImGui::SameLine(); if (ImGui::Button("Cancel")) (void)Run("PartsDiscard");
        }
        ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
        if (!W.m_Said.empty()) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.35f, 1.0f), "%s", W.m_Said.c_str());
        if (St == state::preview)
        {
            ImGui::Separator();
            if (W.m_NumbersFor != W.m_Job.m_Candidate)      // worked out once for each written file, not every frame
            {
                W.m_NumbersFor = W.m_Job.m_Candidate; W.m_Numbers.clear();
                if (xparts::source S; xparts::Load(S, W.m_Job.m_Candidate).empty()) W.m_Numbers = std::format("'{}': {} parts, {} sliders. ", S.m_Name, xparts::Evaluate(S).m_Solids.size(), S.m_Params.size());
            }
            ImGui::TextUnformatted(("Written, not in the project yet. " + W.m_Numbers + W.m_Job.m_Status).c_str());
            if (bNew)
            {
                ImGui::SetNextItemWidth(170.0f); ImGui::InputTextWithHint("##name", "file name", W.m_Name, sizeof(W.m_Name));
                if (ImGui::IsItemHovered()) xeditor::hint::Text("The parts file's name in %s: letters, digits and _", words_box::Narrow(W.m_Folder).c_str());
                ImGui::SameLine();
            }
            ImGui::BeginDisabled(bNew && !words_box::GoodName(W.m_Name));
            if (ImGui::Button("Accept")) W.m_Said = Run(bNew ? std::format("PartsAccept -Name {}", W.m_Name) : std::string("PartsAccept"));
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) xeditor::hint::Text("%s", bNew ? "Saves the file under that name and makes the model from it (one Undo takes it back)" : "Replaces this model's parts file (one Undo puts the old one back)");
            ImGui::SameLine(); if (ImGui::Button("Discard")) { (void)Run("PartsDiscard"); W.m_Said.clear(); }
        }
        else if (St == state::failed || St == state::cancelled) { ImGui::Separator(); ImGui::TextColored(St == state::failed ? ImVec4(1.0f, 0.45f, 0.4f, 1.0f) : ImVec4(0.62f, 0.62f, 0.62f, 1.0f), "%s", W.m_Job.Info().c_str()); }
        ImGui::PopTextWrapPos();
    }

    // PartsGenerate and PartsWriterSettings: queries with arguments (they change nothing in the project, so they are no undo steps)
    struct words_text_cmd : xundo::query_command_base
    {
        struct option { const char* m_pName; const char* m_pHelp; };
        const char*                                                             m_pHelp;
        std::vector<option>                                                     m_Options;
        std::function<std::string(const std::vector<std::pair<bool, std::string>>&)>    m_Fn;       // per option: was it given, and its text
        std::vector<xcmdline::parser::handle>                                   m_Handles;
        words_text_cmd(xundo::system& System, const char* pName, const char* pHelp, std::vector<option> Options, std::function<std::string(const std::vector<std::pair<bool, std::string>>&)> Fn) noexcept
            : query_command_base(System, pName, nullptr), m_pHelp(pHelp), m_Options(std::move(Options)), m_Fn(std::move(Fn)) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return m_pHelp; }
        void RegisterArguments() noexcept override
        {
            m_Handles.clear();
            for (auto& O : m_Options) m_Handles.push_back(m_Parser.addOption(O.m_pName, O.m_pHelp, false, 1));
        }
        std::string Query() noexcept override
        {
            std::vector<std::pair<bool, std::string>> Args(m_Handles.size());
            for (std::size_t i = 0; i < m_Handles.size(); ++i) Args[i].first = xeditor::cmd_util::GetArg(m_Parser, m_Handles[i], Args[i].second);
            return m_Fn(Args);
        }
    };

    // PartsAccept: the one command of the box that changes the project, and so the one undo step. What stood at the file's place is
    // kept in the undo step (the model's file when it is a change, nothing when it is new), with the descriptor.
    struct words_accept_cmd : xundo::command_base
    {
        xeditor::descriptor_document&                                           m_Doc;
        std::function<std::string(const std::string&, std::wstring&)>           m_Dest;     // -Name -> where Accept would save, or why not
        std::function<std::string(const std::wstring&)>                         m_Accept;   // saves there and points the model at it, or why not
        std::function<void(const std::string&)>                                 m_Reoffer;  // an undone accept: the text is a preview again (for Redo)
        words_accept_cmd(xundo::system& System, xeditor::descriptor_document& Doc, std::function<std::string(const std::string&, std::wstring&)> Dest, std::function<std::string(const std::wstring&)> Accept, std::function<void(const std::string&)> Reoffer) noexcept
            : command_base(System, "PartsAccept", nullptr), m_Doc(Doc), m_Dest(std::move(Dest)), m_Accept(std::move(Accept)), m_Reoffer(std::move(Reoffer)) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return "Puts the model that PartsGenerate wrote into the project (undoable): a changed model replaces its parts file, a new one is saved in the parts folder and the model is made from it. Usage: PartsAccept [-Name stool] (a new model needs the name)"; }
        void RegisterArguments() noexcept override { m_hName = m_Parser.addOption("Name", "The file's name for a new model, without folder or ending: letters, digits and _", false, 1); }
        std::wstring Dest(std::string& Why) const noexcept
        {
            std::string Name; (void)xeditor::cmd_util::GetArg(m_Parser, m_hName, Name);
            std::wstring D; Why = m_Dest(Name, D);
            return Why.empty() ? D : std::wstring{};
        }
        void BackupCurrenState(xundo::undo_file& File) noexcept override
        {
            std::string Why; const std::wstring D = Dest(Why);
            const auto A = D.empty() ? xparts_writer::job::accepted{} : xparts_writer::job::Before(D);
            xeditor::WriteString(File, m_Doc.Snapshot());
            xeditor::WriteString(File, words_box::Narrow(A.m_File));
            xeditor::WriteString(File, A.m_bHadFile ? "1" : "0");  xeditor::WriteString(File, A.m_FileBefore);
            xeditor::WriteString(File, A.m_bHadWords ? "1" : "0"); xeditor::WriteString(File, A.m_WordsBefore);
        }
        std::string Redo() noexcept override
        {
            if (!m_Doc.m_pDescriptor) return "PartsAccept: nothing loaded";
            std::string Why; const std::wstring D = Dest(Why);
            if (!Why.empty()) return "PartsAccept: " + Why;
            if (Why = m_Accept(D); !Why.empty()) return "PartsAccept: " + Why;
            m_Doc.m_bDirty = true;
            return {};
        }
        void Undo(xundo::undo_file& File) noexcept override
        {
            m_Doc.Restore(xeditor::ReadString(File));
            xparts_writer::job::accepted A;
            A.m_File = words_box::Wide(xeditor::ReadString(File));
            A.m_bHadFile  = xeditor::ReadString(File) == "1"; A.m_FileBefore  = xeditor::ReadString(File);
            A.m_bHadWords = xeditor::ReadString(File) == "1"; A.m_WordsBefore = xeditor::ReadString(File);
            if (A.m_File.empty()) return;
            A.m_WordsFile = std::filesystem::path(A.m_File).replace_extension(L".words.txt").wstring();
            const std::string Text = xparts_writer::ReadAll(A.m_File);
            xparts_writer::job::Undo(A);
            m_Reoffer(Text);
        }
        xcmdline::parser::handle m_hName;
    };
}
#endif
