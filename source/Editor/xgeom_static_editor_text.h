#ifndef XGEOM_STATIC_EDITOR_TEXT_H
#define XGEOM_STATIC_EDITOR_TEXT_H
#pragma once

// A model's parts file as a whole text, for whoever writes it outside the editor: a person in a text editor, or the AI a person
// talks to (Tomas 2026-12-30: the person asks in their own AI's chat, that AI works through this command line).
//   PartsCheck -File stool.xparts                 what the checks say about any parts file, and every part's place and size
//   PartsText -File stool.xparts [-Name stool]    that text becomes this model's parts file: checked first, one undo step
//   PartsDescribe                                 every part of the open model as the sliders stand: where it is, how big
// PartsText is what stayed of the Words tab's Accept: nothing bad reaches the project, and one Undo puts the old file back.
#include "plugins/xgeom_static.plugin/source/Editor/xparts_writer.h"

namespace xgeom_static_editor
{
    struct parts_text
    {
        static bool GoodName(const std::string& Name) noexcept
        {
            if (Name.empty() || Name.size() > 64) return false;
            for (const char c : Name) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
            return true;
        }
        static std::string  Narrow(const std::wstring& W) noexcept { const auto U = std::filesystem::path(W).u8string(); return std::string(U.begin(), U.end()); }
        static std::wstring Wide(const std::string& S) noexcept    { return std::filesystem::path(std::u8string(S.begin(), S.end())).wstring(); }

        // Every solid of a model, one a line: its name, its box in metres, its material. The same words as the checker of the lab prints.
        static std::string Describe(const xparts::source& S, const xparts::model& M) noexcept
        {
            const auto& B = M.m_Box;
            std::string Out = std::format("'{}' measures {:.3f} x {:.3f} x {:.3f} m (X Y Z; Y is up, the floor is y 0), {} solids, {} triangles\n", S.m_Name, B.m_Max[0] - B.m_Min[0], B.m_Max[1] - B.m_Min[1], B.m_Max[2] - B.m_Min[2], M.m_Solids.size(), M.m_nTriangles);
            std::size_t Width = 4; for (auto& So : M.m_Solids) Width = std::max(Width, So.m_Name.size());
            for (auto& So : M.m_Solids)
            {
                if (So.m_Corners.empty()) continue;
                xparts::box Box; Box.m_Min = Box.m_Max = So.m_Corners[0].m_Pos; for (auto& C : So.m_Corners) Box.Add(C.m_Pos);
                const std::string Mat = So.m_iMaterial >= 0 && So.m_iMaterial < static_cast<std::int32_t>(S.m_Materials.size()) ? S.m_Materials[So.m_iMaterial].m_Name : std::string("-");
                Out += std::format("  {:<{}}  x {:7.3f} to {:7.3f}   y {:7.3f} to {:7.3f}   z {:7.3f} to {:7.3f}   {}\n", So.m_Name, Width, Box.m_Min[0], Box.m_Max[0], Box.m_Min[1], Box.m_Max[1], Box.m_Min[2], Box.m_Max[2], Mat);
            }
            // The lamps the model carries, as they come out with the sliders where they stand
            for (auto& L : M.m_Lights)
                Out += std::format("  light {}{}: at {:.3f} {:.3f} {:.3f}, colour {:.2f} {:.2f} {:.2f}, strength {:.3g}, reach {:.3g} m\n", L.m_Name, L.m_On.empty() || L.m_On == "-" ? std::string() : " on " + L.m_On
                                   , L.m_At[0], L.m_At[1], L.m_At[2], L.m_Color[0], L.m_Color[1], L.m_Color[2], L.m_Intensity, L.m_Radius);
            return Out;
        }

        // What the checks say about a parts file on disk, whole: "good" with the parts, or what to correct. Warnings and remarks follow.
        static std::string CheckFile(const std::filesystem::path& File, bool& bGood) noexcept
        {
            bGood = false;
            std::error_code Ec; if (!std::filesystem::exists(File, Ec)) return "the file is not there: " + Narrow(File.wstring());
            xparts::source S;
            if (const std::string E = xparts::Load(S, File.wstring()); !E.empty()) return "not good: the file could not be read: " + E;
            const auto M = xparts::Evaluate(S);
            std::string Out;
            if (!M.m_Errors.empty()) { Out = std::format("not good: {} thing{} to correct\n", M.m_Errors.size(), M.m_Errors.size() == 1 ? "" : "s"); for (auto& E : M.m_Errors) Out += "- " + E + "\n"; }
            else { bGood = true; Out = "good: " + Describe(S, M); }
            for (auto& E : M.m_Warnings) Out += "warning: " + E + "\n";
            for (auto& E : M.m_Remarks)  Out += "remark: " + E + "\n";
            return Out;
        }
    };

    // A query with named options, each a text (PartsGraph, PartsWhy, PartsCheck): they change nothing, so they are no undo steps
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

    // PartsText: a whole new text for the model's parts file (undoable). The text is checked where it will lie (a file it uses is
    // looked for from there), and a text the checks refuse changes nothing. What stood at the file's place is kept in the undo step.
    struct parts_text_cmd : xundo::command_base
    {
        xeditor::descriptor_document&                                           m_Doc;
        std::function<std::string(const std::string&, std::wstring&)>           m_Dest;     // -Name -> the file the text goes into, or why not
        std::function<std::string(const std::wstring&)>                         m_Placed;   // the text lies there now: point the model at it and make it again
        std::function<std::wstring(const std::string&)>                         m_Find;     // -File as typed -> the full path
        std::function<void()>                                                   m_Undone;
        std::string                                                             m_Last;     // what the last PartsText said when it worked (the command's answer is its error)
        parts_text_cmd(xundo::system& System, xeditor::descriptor_document& Doc, std::function<std::string(const std::string&, std::wstring&)> Dest, std::function<std::string(const std::wstring&)> Placed, std::function<std::wstring(const std::string&)> Find, std::function<void()> Undone) noexcept
            : command_base(System, "PartsText", nullptr), m_Doc(Doc), m_Dest(std::move(Dest)), m_Placed(std::move(Placed)), m_Find(std::move(Find)), m_Undone(std::move(Undone)) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return "A whole new text for this model's parts file (undoable, one step): the text is checked first, and a text the checks refuse changes nothing and is answered with what to correct. For a model that has no parts file yet, -Name says the new file's name in Assets\\Parts and the model is made from it. Usage: PartsText -File \"path of the new text\" [-Name stool]"; }
        void RegisterArguments() noexcept override
        {
            m_hFile = m_Parser.addOption("File", "The file that holds the new text: a full path, or one from the project's folder. It is read, not kept", true, 1);
            m_hName = m_Parser.addOption("Name", "Only for a model without a parts file: the new file's name, without folder or ending (letters, digits and _)", false, 1);
        }
        std::wstring Dest(std::string& Why) const noexcept
        {
            std::string Name; (void)xeditor::cmd_util::GetArg(m_Parser, m_hName, Name);
            std::wstring D; Why = m_Dest(Name, D);
            return Why.empty() ? D : std::wstring{};
        }
        void BackupCurrenState(xundo::undo_file& File) noexcept override
        {
            std::string Why; const std::wstring D = Dest(Why); std::error_code Ec;
            const bool bHad = !D.empty() && std::filesystem::exists(D, Ec);
            xeditor::WriteString(File, m_Doc.Snapshot());
            xeditor::WriteString(File, parts_text::Narrow(D));
            xeditor::WriteString(File, bHad ? "1" : "0"); xeditor::WriteString(File, bHad ? xparts_writer::ReadAll(D) : std::string{});
        }
        std::string Redo() noexcept override
        {
            if (!m_Doc.m_pDescriptor) return "PartsText: nothing loaded";
            std::string From; (void)xeditor::cmd_util::GetArg(m_Parser, m_hFile, From);
            const std::filesystem::path Source = m_Find(From); std::error_code Ec;
            if (From.empty() || !std::filesystem::exists(Source, Ec)) return "PartsText: the file with the new text is not there: " + parts_text::Narrow(Source.wstring());
            const std::string Text = xparts_writer::ReadAll(Source);
            if (Text.empty()) return "PartsText: the file with the new text is empty: " + parts_text::Narrow(Source.wstring());
            std::string Why; const std::filesystem::path D = Dest(Why);
            if (!Why.empty()) return "PartsText: " + Why;
            if (D.extension() != L".xparts") return "PartsText: the model's parts file must end in .xparts";
            std::filesystem::create_directories(D.parent_path(), Ec);
            // checked where it will lie, under a name of its own, so that nothing bad ever stands in the model's file
            const std::filesystem::path Try = D.parent_path() / (L"~" + D.stem().wstring() + L".check.xparts");
            if (!xparts_writer::WriteAll(Try, Text)) return "PartsText: the folder could not be written: " + parts_text::Narrow(D.parent_path().wstring());
            bool bGood = false; const std::string Said = parts_text::CheckFile(Try, bGood);
            std::filesystem::remove(Try, Ec);
            if (!bGood) return "PartsText: nothing was changed. The new text is " + Said;
            if (!xparts_writer::WriteAll(D, Text)) return "PartsText: the file could not be written: " + parts_text::Narrow(D.wstring());
            if (Why = m_Placed(D.wstring()); !Why.empty()) return "PartsText: " + Why;
            m_Doc.m_bDirty = true;
            m_Last = std::format("the text is in {} and the model is being made again; it is {}", parts_text::Narrow(D.filename().wstring()), Said);
            m_Receipt = "ok: " + m_Last.substr(0, m_Last.find('\n'));
            return {};
        }
        void Undo(xundo::undo_file& File) noexcept override
        {
            // The file first: when it cannot be put back, nothing is, and the step says so (it stays the last edit)
            const std::string  Doc = xeditor::ReadString(File);
            const std::wstring D   = parts_text::Wide(xeditor::ReadString(File));
            const bool bHad = xeditor::ReadString(File) == "1"; const std::string Before = xeditor::ReadString(File);
            if (!D.empty())
            {
                std::error_code Ec;
                if (bHad ? !xparts_writer::WriteAll(D, Before) : (std::filesystem::remove(D, Ec), std::filesystem::exists(D, Ec)))
                {
                    m_UndoProblem = std::format("the parts file could not be {}: {} (is it open or read only?); the model and its file are as they were", bHad ? "written back" : "removed", parts_text::Narrow(D));
                    return;
                }
            }
            m_Doc.Restore(Doc);
            if (D.empty()) return;
            m_Undone();
        }
        xcmdline::parser::handle m_hFile, m_hName;
    };
}
#endif
