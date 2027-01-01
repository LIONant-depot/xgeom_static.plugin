#ifndef XGEOM_STATIC_EDITOR_EDIT_H
#define XGEOM_STATIC_EDITOR_EDIT_H
#pragma once
// The named edits of a model's parts file, as commands of the model editor. Every view (the graph, the side panel, a handle,
// an AI's accepted change) changes the file through PartsEdit and through nothing else, so that:
//   - an edit rewrites only the lines it concerns (xparts_edit.h),
//   - an edit made for an older revision of the file is refused with nothing written (-Rev),
//   - each edit is one step of Undo, which puts the file's bytes back as they were.
// What the edit did and what the checker says afterwards is kept for PartsEditInfo; a command that worked answers nothing.
#include <sstream>
#include "plugins/xgeom_static.plugin/source/Editor/xparts_edit.h"
#include "plugins/xgeom_static.plugin/source/Editor/xparts_writer.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_text.h"

namespace xgeom_static_editor
{
    // What the editor keeps about the last edit, and the wish for a new compile (taken up once a frame by the panel).
    struct edit_box
    {
        std::string     m_Last;                     // what the last PartsEdit did, in words
        std::string     m_Checker;                  // what the checker said about the file after it: empty when good
        bool            m_bCompile = false;
        std::string     m_Compile;                  // what the editor answered when the model was last asked to be made again

        static std::string Lines(const std::vector<std::size_t>& L)
        {
            std::string S;
            for (auto N : L) { if (!S.empty()) S += ", "; S += std::to_string(N); }
            return S;
        }
    };

    struct parts_edit_cmd : xundo::command_base
    {
        xeditor::descriptor_document&                   m_Doc;
        edit_box&                                       m_Box;
        std::function<std::string(std::wstring&)>       m_File;         // the model's parts file, or why there is none

        parts_edit_cmd(xundo::system& System, xeditor::descriptor_document& Doc, edit_box& Box, std::function<std::string(std::wstring&)> File) noexcept
            : command_base(System, "PartsEdit", nullptr), m_Doc(Doc), m_Box(Box), m_File(std::move(File)) { RegisterArguments(); }

        const char* getCommandHelp() const noexcept override
        {
            return "Changes the model's parts file by one named edit (undoable; only the lines concerned are rewritten). "
                   "Usage: PartsEdit -Do set -Record Part -Row shelf -Column Size -Index 2 -Text \"depth - 0.2\" | "
                   "-Do rename -Kind part|input -Name leg -To post | -Do copy -Name shelf -To shelf2 | -Do delete -Name backbd | "
                   "-Do light -Name lamp [-On glass] [-At \"0 1.2 0\"] (a new lamp: warm white, strength 4, reach 5 m; set changes it, as -Record Light -Row lamp -Column Radius -Text 7) | -Do delete -Kind light -Name lamp | "
                   "-Do input -Name slats -Value 3 -Min 2 -Max 4 [-Step 1] [-Help \"how many boards\"] (a new slider, which nothing uses until a formula names it). "
                   "With -Rev <revision of PartsRevision> the edit is refused when the file has changed since. PartsEditInfo says what it did";
        }

        void RegisterArguments() noexcept override
        {
            m_hDo     = m_Parser.addOption("Do",     "set, rename, copy, delete, input or light", true, 1);
            m_hValue  = m_Parser.addOption("Value",  "input: the new slider's value", false, 1);
            m_hMin    = m_Parser.addOption("Min",    "input: its lowest value", false, 1);
            m_hMax    = m_Parser.addOption("Max",    "input: its highest value", false, 1);
            m_hStep   = m_Parser.addOption("Step",   "input: its step, 0 or left out for any value", false, 1);
            m_hHelp   = m_Parser.addOption("Help",   "input: what the slider is for, in a few words", false, 1);
            m_hRecord = m_Parser.addOption("Record", "set: the record, as Part, Param, Value or Arg", false, 1);
            m_hRow    = m_Parser.addOption("Row",    "set: the row's name (its first value)", false, 1);
            m_hColumn = m_Parser.addOption("Column", "set: the column, as Size, Pos, Value or Formula", false, 1);
            m_hIndex  = m_Parser.addOption("Index",  "set: which of a column's three values, 0 to 2 (0 when left out)", false, 1);
            m_hText   = m_Parser.addOption("Text",   "set: the new value or formula", false, 1);
            m_hKind   = m_Parser.addOption("Kind",   "rename: part or input (a part and an input may carry the same name); delete: light for a lamp (part when left out)", false, 1);
            m_hName   = m_Parser.addOption("Name",   "rename, copy, delete: the part or input it is about", false, 1);
            m_hTo     = m_Parser.addOption("To",     "rename, copy: the new name", false, 1);
            m_hOn     = m_Parser.addOption("On",     "light: the part the lamp sits on (it turns with that part's hinge); none when left out", false, 1);
            m_hAt     = m_Parser.addOption("At",     "light: where it is, three values in one text, as \"0 1.2 0\" (metres, y up from the floor); 0 1 0 when left out", false, 1);
            m_hRev    = m_Parser.addOption("Rev",    "The revision of the file this edit was made for", false, 1);
        }

        std::string Arg(xcmdline::parser::handle H) const noexcept { std::string S; (void)xeditor::cmd_util::GetArg(m_Parser, H, S); return S; }

        void BackupCurrenState(xundo::undo_file& File) noexcept override
        {
            std::wstring Path; const std::string Why = m_File(Path);
            xeditor::WriteString(File, m_Doc.Snapshot());
            xeditor::WriteString(File, Why.empty() ? parts_text::Narrow(Path) : std::string{});
            xeditor::WriteString(File, Why.empty() ? xparts_writer::ReadAll(Path) : std::string{});
        }

        std::string Redo() noexcept override
        {
            if (!m_Doc.m_pDescriptor) return "PartsEdit: nothing loaded";
            std::wstring Path;
            if (const std::string Why = m_File(Path); !Why.empty()) return "PartsEdit: " + Why;
            const std::string Before = xparts_writer::ReadAll(Path);
            if (Before.empty()) return "PartsEdit: the parts file is empty or cannot be read: " + parts_text::Narrow(Path);

            xparts_edit::doc D; D.Parse(Before);
            const std::string Do = Arg(m_hDo), Rev = Arg(m_hRev), Name = Arg(m_hName), To = Arg(m_hTo);
            xparts_edit::result R;
            if (Do == "set")
            {
                int Index = 0;
                if (const std::string I = Arg(m_hIndex); !I.empty())
                    if (auto [p, Ec] = std::from_chars(I.data(), I.data() + I.size(), Index); Ec != std::errc{} || p != I.data() + I.size()) return std::format("PartsEdit: -Index '{}' is not a number", I);
                const std::string Record = Arg(m_hRecord), Row = Arg(m_hRow), Column = Arg(m_hColumn);
                if (Record.empty() || Row.empty() || Column.empty()) return "PartsEdit: set needs -Record, -Row, -Column and -Text";
                R = xparts_edit::Set(D, Record, Row, Column, Index, Arg(m_hText), Rev);
            }
            else if (Do == "rename")
            {
                const std::string Kind = Arg(m_hKind);
                if (Kind != "part" && Kind != "input") return "PartsEdit: rename needs -Kind part or -Kind input";
                if (Name.empty() || To.empty()) return "PartsEdit: rename needs -Name and -To";
                R = xparts_edit::Rename(D, Kind == "part" ? xparts_edit::kind::PART : xparts_edit::kind::INPUT, Name, To, Rev);
            }
            else if (Do == "copy")
            {
                if (Name.empty() || To.empty()) return "PartsEdit: copy needs -Name (the part to copy) and -To (the new part's name)";
                R = xparts_edit::CopyPart(D, Name, To, Rev);
            }
            else if (Do == "delete")
            {
                if (Name.empty()) return "PartsEdit: delete needs -Name";
                const std::string Kind = Arg(m_hKind);
                if (!Kind.empty() && Kind != "part" && Kind != "light") return "PartsEdit: delete takes -Kind part or -Kind light";
                R = Kind == "light" ? xparts_edit::DeleteLight(D, Name, Rev) : xparts_edit::DeletePart(D, Name, Rev);
            }
            else if (Do == "input")
            {
                if (Name.empty() || Arg(m_hValue).empty() || Arg(m_hMin).empty() || Arg(m_hMax).empty()) return "PartsEdit: input needs -Name, -Value, -Min and -Max";
                R = xparts_edit::NewInput(D, Name, Arg(m_hValue), Arg(m_hMin), Arg(m_hMax), Arg(m_hStep), Arg(m_hHelp), Rev);
            }
            else if (Do == "light")
            {
                if (Name.empty()) return "PartsEdit: light needs -Name";
                std::string At = Arg(m_hAt); if (At.empty()) At = "0 1 0";
                std::vector<std::string> V; { std::istringstream In(At); for (std::string W; In >> W;) V.push_back(W); }
                if (V.size() != 3) return std::format("PartsEdit: -At \"{}\" is not three values with spaces between (a formula is written without spaces: gy+0.2)", At);
                R = xparts_edit::NewLight(D, Name, Arg(m_hOn), V[0], V[1], V[2], Rev);
            }
            else return std::format("PartsEdit: -Do '{}' is not set, rename, copy, delete, input or light", Do);

            if (!R) return "PartsEdit: " + R.m_Words;
            const std::string After = D.Text();
            if (After != Before && !xparts_writer::WriteAll(Path, After)) return "PartsEdit: the parts file could not be written: " + parts_text::Narrow(Path);
            m_Box.m_Last     = R.m_Words + (R.m_Lines.empty() ? std::string{} : (R.m_Lines.size() == 1 ? "; line " : "; lines ") + edit_box::Lines(R.m_Lines));
            m_Box.m_Checker  = xparts_writer::Check(Path);
            m_Box.m_bCompile = After != Before;
            {   // the receipt: what changed, and what the checker says about the file now (its first line; PartsEditInfo has all)
                std::string First = m_Box.m_Checker.substr(0, m_Box.m_Checker.find('\n'));
                if (First.empty() && !m_Box.m_Checker.empty()) { const auto b = m_Box.m_Checker.find_first_not_of("\n"); First = b == std::string::npos ? std::string{} : m_Box.m_Checker.substr(b, m_Box.m_Checker.find('\n', b) - b); }
                m_Receipt = std::format("ok: {}; checked the file: {}", m_Box.m_Last, m_Box.m_Checker.empty() ? std::string("good") : "NOT good, " + First);
            }
            return {};
        }

        void Undo(xundo::undo_file& File) noexcept override
        {
            // The file first: when it cannot be written back, nothing is put back and the step says so (it stays the last edit)
            const std::string Doc = xeditor::ReadString(File);
            const std::string Path = xeditor::ReadString(File), Text = xeditor::ReadString(File);
            if (Path.empty()) { m_Doc.Restore(Doc); return; }
            const std::wstring W = parts_text::Wide(Path);
            if (xparts_writer::ReadAll(W) != Text)
            {
                if (!xparts_writer::WriteAll(W, Text))
                {
                    m_UndoProblem = std::format("the parts file could not be written back: {} (is it open or read only?); the model and its file are as they were", Path);
                    return;
                }
                m_Box.m_bCompile = true;
            }
            m_Doc.Restore(Doc);
            m_Box.m_Last    = "the last edit was undone";
            m_Box.m_Checker = xparts_writer::Check(W);
        }

        xcmdline::parser::handle m_hDo, m_hRecord, m_hRow, m_hColumn, m_hIndex, m_hText, m_hKind, m_hName, m_hTo, m_hRev, m_hValue, m_hMin, m_hMax, m_hStep, m_hHelp, m_hOn, m_hAt;
    };

    // The words of the views that only read: the same file as nodes and wires, and why a value is what it is.
    namespace edit_words
    {
        inline const char* KindOf(xparts_edit::node_kind K) noexcept
        {
            switch (K) { case xparts_edit::node_kind::PARAM: return "slider"; case xparts_edit::node_kind::VALUE: return "formula"; case xparts_edit::node_kind::MATERIAL: return "material"; case xparts_edit::node_kind::PART: return "part"; default: return "model"; }
        }
        inline const char* RoleOf(xparts_edit::role R) noexcept
        {
            switch (R) { case xparts_edit::role::FORMULA: return "size"; case xparts_edit::role::STANDS_ON: return "stands on"; case xparts_edit::role::MATERIAL: return "material"; case xparts_edit::role::CUTS: return "takes away"; default: return "model"; }
        }

        // Without a part: the counts and every node. With a part: only what leads into it and what stands on it, which is what
        // the graph tab shows for a selection.
        inline std::string Graph(const std::string& Text, const std::string& Part)
        {
            xparts_edit::doc D; D.Parse(Text); const xparts_edit::graph G = xparts_edit::Graph(D);
            int Roles[5] = {}; for (auto& W : G.m_Wires) if (static_cast<std::size_t>(W.m_Role) < 5) ++Roles[int(W.m_Role)];
            std::string S = std::format("PartsGraph: revision {}; {} nodes, {} wires ({} sizes, {} stands on, {} materials, {} into the model{})", D.Revision(), G.m_Nodes.size(), G.m_Wires.size(), Roles[0], Roles[1], Roles[2], Roles[3], Roles[4] ? std::format(", {} take away", Roles[4]) : std::string{});
            const auto Unused = G.Unused();
            if (!Unused.empty()) { S += "; leads nowhere (a warning):"; for (auto& U : Unused) S += " " + U; }
            if (Part.empty())
            {
                for (auto& N : G.m_Nodes) if (N.m_Line) S += std::format("\n  {} {} (line {})", KindOf(N.m_Kind), N.m_Name, N.m_Line);
                return S;
            }
            bool bFound = false; for (auto& N : G.m_Nodes) if (N.m_Kind == xparts_edit::node_kind::PART && N.m_Name == Part) { S += std::format("\n  part {} (line {})", Part, N.m_Line); bFound = true; }
            if (!bFound) return "PartsGraph: there is no part called " + Part;
            for (auto& W : G.m_Wires) if (W.m_To == Part && W.m_ToKind == xparts_edit::node_kind::PART) S += std::format("\n  in: {} {} -> {} ({})", KindOf(W.m_FromKind), W.m_From, W.m_Port, RoleOf(W.m_Role));
            for (auto& W : G.m_Wires) if (W.m_From == Part && W.m_FromKind == xparts_edit::node_kind::PART && W.m_Role == xparts_edit::role::STANDS_ON) S += std::format("\n  out: {} stands on it", W.m_To);
            for (auto& W : G.m_Wires) if (W.m_From == Part && W.m_FromKind == xparts_edit::node_kind::PART && W.m_Role == xparts_edit::role::CUTS) S += std::format("\n  out: it is taken out of {}", W.m_To);
            return S;
        }

        inline std::string Why(const std::string& Text, const std::string& Part, const std::string& Column, int Index)
        {
            xparts_edit::doc D; D.Parse(Text); const xparts_edit::why W = xparts_edit::Why(D, Part, Column, Index);
            if (!W.m_bOk) return std::format("PartsWhy: there is no {}[{}] of a part called {}", Column, Index, Part);
            std::string S = std::format("PartsWhy: {}.{}[{}] is \"{}\" (line {})", Part, Column, Index, W.m_Formula, W.m_Line);
            for (auto& V : W.m_Values) S += std::format("\n  {} is \"{}\"", V.first, V.second);
            if (W.m_Sliders.empty()) S += "\n  no slider drives it: it is a plain number";
            else { S += "\n  sliders that drive it:"; for (auto& N : W.m_Sliders) S += " " + N; }
            return S;
        }
    }
}
#endif
