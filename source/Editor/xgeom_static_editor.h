#ifndef XGEOM_STATIC_EDITOR_H
#define XGEOM_STATIC_EDITOR_H
#pragma once

// The Static Geom editor: opens a static geometry resource from the asset browser in its own window. The descriptor is edited in an
// inspector and through the node commands (merge groups, deleted nodes), all undoable; the compiled geometry is previewed in 3D next
// to its statistics. Hosts include this header and open editors through xeditor::open_resource_editors.
#include "source/Tools/Editor/xeditor_descriptor_editor.h"
#include "dependencies/xeditor/include/xeditor/hint.h"
#include "source/Tools/Editor/xeditor_camera.h"
#include "source/Tools/Editor/xeditor_camera_toolbar.h"
#include "source/Tools/Editor/xeditor_mesh_budget.h"
#include "source/Tools/Editor/xeditor_transform_gizmo.h"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_inspector_pickers.h"
#include "plugins/xgeom_static.plugin/source/xgeom_static_descriptor.h"
#include "plugins/xmaterial_instance.plugin/source/Editor/xmaterial_instance_import_editor.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_preview.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_thumbnail.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_parts.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_words.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_edit.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_graph.h"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_resources.h"
#include "plugins/xgeom_static.plugin/source/xgeom_static_xgpu_rsc_loader.cpp"      // the resource loader: compiled once, in the host's translation unit

#include <charconv>
#include <functional>

namespace xgeom_static_editor
{
    //--------------------------------------------------------------------------------------------
    // Node commands. A node is named by its path from the root of the imported scene ("Root/Body/Wheel", on the command line).
    // Each one snapshots the descriptor first, so undo puts back everything it touched (groups, ungrouped meshes, deleted list, material counts).
    //--------------------------------------------------------------------------------------------
    struct node_cmd : xundo::command_base
    {
        using apply_fn = std::string(*)(xgeom_static::descriptor&, const xgeom_static::details&, const std::string& Path, int Group);

        xeditor::descriptor_document&   m_Doc;
        xgeom_static::details&          m_Details;
        const char*                     m_pHelp;
        apply_fn                        m_Apply;
        bool                            m_bGroupArg;

        node_cmd(xundo::system& System, xeditor::descriptor_document& Doc, xgeom_static::details& Details, const char* pName, const char* pHelp, apply_fn Apply, bool bGroupArg) noexcept
            : command_base(System, pName, nullptr), m_Doc(Doc), m_Details(Details), m_pHelp(pHelp), m_Apply(Apply), m_bGroupArg(bGroupArg) { RegisterArguments(); }

        const char* getCommandHelp() const noexcept override { return m_pHelp; }
        void RegisterArguments() noexcept override
        {
            m_hNode = m_Parser.addOption("Node", "Node path from the scene root", true, 1);
            if (m_bGroupArg) m_hGroup = m_Parser.addOption("Group", "Index of the merge group", true, 1);
        }

        std::string Redo() noexcept override
        {
            std::string Node, Group;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hNode, Node) || (m_bGroupArg && !xeditor::cmd_util::GetArg(m_Parser, m_hGroup, Group)))
                return std::format("{}: bad arguments", m_pCommandName);
            if (!m_Doc.m_pDescriptor) return std::format("{}: nothing loaded", m_pCommandName);

            int iGroup = 0;
            if (m_bGroupArg) std::from_chars(Group.data(), Group.data() + Group.size(), iGroup);

            const auto Path = Node;
            if (!m_Details.findNode(xgeom_static::SplitNodePath(Path)).first) return std::format("{}: no node '{}' (compile the geometry first)", m_pCommandName, Path);

            auto Err = m_Apply(static_cast<xgeom_static::descriptor&>(*m_Doc.m_pDescriptor), m_Details, Path, iGroup);
            if (!Err.empty()) return std::format("{}: {}", m_pCommandName, Err);
            m_Doc.m_bDirty = true;
            return {};
        }

        void BackupCurrenState(xundo::undo_file& File) noexcept override { xeditor::WriteString(File, m_Doc.Snapshot()); }
        void Undo(xundo::undo_file& File) noexcept override               { m_Doc.Restore(xeditor::ReadString(File)); }

        xcmdline::parser::handle m_hNode, m_hGroup;
    };

    inline std::string AddToNewGroup(xgeom_static::descriptor& D, const xgeom_static::details&, const std::string& Path, int)
    {
        for (int i = 0; i < 100; ++i)
        {
            auto Name = std::format("Group #{}", i);
            if (std::ranges::any_of(D.m_MergeGroupList, [&](auto& G) { return G.m_Name == Name; })) continue;
            auto& Group = D.m_MergeGroupList.emplace_back();
            Group.m_Name = std::move(Name);
            D.AddNodeInGroupList(Group, Path);
            return {};
        }
        return "too many merge groups";
    }

    inline std::string AddToGroup(xgeom_static::descriptor& D, const xgeom_static::details&, const std::string& Path, int Group)
    {
        if (Group < 0 || Group >= static_cast<int>(D.m_MergeGroupList.size())) return std::format("no merge group {}", Group);
        D.AddNodeInGroupList(D.m_MergeGroupList[Group], Path);
        return {};
    }

    inline std::string RemoveFromGroup(xgeom_static::descriptor& D, const xgeom_static::details& Details, const std::string& Path, int)
    {
        auto Pair = D.findMergeGroupFromNode(Path);
        if (!Pair.first) return "the node is not in a merge group";
        D.RemoveNodeFromGroup(*Pair.first, Pair.second, Details);
        return {};
    }

    inline std::string DeleteNode(xgeom_static::descriptor& D, const xgeom_static::details& Details, const std::string& Path, int)
    {
        if (D.isNodeInDeleteList(Path)) return "the node is already deleted";
        D.AddNodeInDeleteList(Path, Details);
        return {};
    }

    inline std::string UndeleteNode(xgeom_static::descriptor& D, const xgeom_static::details& Details, const std::string& Path, int)
    {
        if (!std::ranges::any_of(D.m_DeleteEntryList, [&](auto& E) { return E.m_MeshName.empty() && E.m_NodePath == Path; })) return "the node itself is not deleted";
        D.RemoveNodeFromDeleteList(Path, Details);
        return {};
    }

    // The nodes with the state that decides what the compiler does with them, one per line: path, group, deleted.
    struct list_nodes_cmd : xundo::query_command_base
    {
        xeditor::descriptor_document&   m_Doc;
        xgeom_static::details&          m_Details;
        list_nodes_cmd(xundo::system& System, xeditor::descriptor_document& Doc, xgeom_static::details& Details) noexcept : query_command_base(System, "ListNodes", nullptr), m_Doc(Doc), m_Details(Details) {}
        const char* getCommandHelp() const noexcept override { return "Lists the scene nodes of the compiled geometry with their merge group and deleted state. Usage: ListNodes"; }
        void RegisterArguments() noexcept override {}
        std::string Query() noexcept override
        {
            if (!m_Doc.m_pDescriptor) return "ListNodes: nothing loaded";
            if (m_Details.m_RootNode.m_Name.empty()) return "ListNodes: no node information yet (compile the geometry first)";
            auto& D = static_cast<xgeom_static::descriptor&>(*m_Doc.m_pDescriptor);

            std::string Out;
            std::function<void(const xgeom_static::details::node&, const std::string&)> Walk = [&](const xgeom_static::details::node& Node, const std::string& Path)
            {
                Out += Path;
                if (auto* pGroup = D.findMergeGroupFromNode(Path).first) Out += std::format("  [group {}]", pGroup->m_Name);
                if (D.isNodeInDeleteList(Path)) Out += "  [deleted]";
                for (auto i : Node.m_MeshList) Out += std::format("  mesh:{}", m_Details.m_MeshList[i].m_Name);
                Out += '\n';
                for (auto& Child : Node.m_Children) Walk(Child, Path + "/" + Child.m_Name);
            };
            Walk(m_Details.m_RootNode, m_Details.m_RootNode.m_Name);
            return Out;
        }
    };

    //--------------------------------------------------------------------------------------------
    // The editor
    //--------------------------------------------------------------------------------------------
    // SetPartsParameter: a parameter of a parts file (.xparts) for this model, what a slider does when it is let go. "-Value file" forgets
    // the value: the file's own is used again. The name is not checked against the file here (the compiler warns about one it does not know).
    struct parts_param_cmd : xundo::command_base
    {
        xeditor::descriptor_document&   m_Doc;
        parts_param_cmd(xundo::system& System, xeditor::descriptor_document& Doc) noexcept : command_base(System, "SetPartsParameter", nullptr), m_Doc(Doc) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return "Sets a parameter of the model's parts file (undoable). Usage: SetPartsParameter -Name text -Value number, or -Value file for the file's own value"; }
        void RegisterArguments() noexcept override
        {
            m_hName  = m_Parser.addOption("Name",  "The parameter's name in the parts file", true, 1);
            m_hValue = m_Parser.addOption("Value", "A number, or file",                      true, 1);
        }
        std::string Redo() noexcept override
        {
            std::string Name, Value;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hName, Name) || !xeditor::cmd_util::GetArg(m_Parser, m_hValue, Value) || Name.empty()) return "SetPartsParameter: bad arguments";
            if (!m_Doc.m_pDescriptor) return "SetPartsParameter: nothing loaded";
            auto& List = static_cast<xgeom_static::descriptor&>(*m_Doc.m_pDescriptor).m_PartsParams;
            auto  It   = std::find_if(List.begin(), List.end(), [&](auto& E) { return E.m_Name == Name; });
            if (Value == "file") { if (It != List.end()) List.erase(It); }
            else
            {
                float V = 0;
                if (auto [p, Ec] = std::from_chars(Value.data(), Value.data() + Value.size(), V); Ec != std::errc{} || p != Value.data() + Value.size()) return std::format("SetPartsParameter: '{}' is not a number", Value);
                if (It != List.end()) It->m_Value = V; else List.push_back({ Name, V });
            }
            m_Doc.m_bDirty = true;
            return {};
        }
        void BackupCurrenState(xundo::undo_file& File) noexcept override { xeditor::WriteString(File, m_Doc.Snapshot()); }
        void Undo(xundo::undo_file& File) noexcept override               { m_Doc.Restore(xeditor::ReadString(File)); }
        xcmdline::parser::handle m_hName, m_hValue;
    };

    // PickPart: what a click on the picture of a model made from a parts file does, typed. -U and -V say where, as parts of the
    // picture (0 0 its top left corner, 1 1 its bottom right). Answers the part's name, its line number and the line.
    struct parts_pick_cmd : xundo::query_command_base
    {
        std::function<std::string(float, float)> m_Pick;
        parts_pick_cmd(xundo::system& System, std::function<std::string(float, float)> Pick) noexcept : query_command_base(System, "PickPart", nullptr), m_Pick(std::move(Pick)) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return "Picks the part of a parts file's model that shows at a point of the picture, as a click does. Usage: PickPart -U 0.5 -V 0.5 (parts of the picture's width and height)"; }
        void RegisterArguments() noexcept override
        {
            m_hU = m_Parser.addOption("U", "Across the picture, 0 (left) to 1 (right)", true, 1);
            m_hV = m_Parser.addOption("V", "Down the picture, 0 (top) to 1 (bottom)",   true, 1);
        }
        std::string Query() noexcept override
        {
            std::string TU, TV; float U = 0, V = 0;
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hU, TU) || !xeditor::cmd_util::GetArg(m_Parser, m_hV, TV)
                || std::from_chars(TU.data(), TU.data() + TU.size(), U).ec != std::errc{} || std::from_chars(TV.data(), TV.data() + TV.size(), V).ec != std::errc{}) return "PickPart: -U and -V take numbers";
            return m_Pick(U, V);
        }
        xcmdline::parser::handle m_hU, m_hV;
    };

    // The Static Geom editor's own actions (Preview/...): keys that act on its 3D preview.
    struct session;
    struct geom_static_actions
    {
        session* m_pS = nullptr;
        geom_static_actions() noexcept = default;
        explicit geom_static_actions(session& S) noexcept : m_pS(&S) {}

        void LightFollowsCamera() noexcept;

        XPROPERTY_DEF
        ( "GeomStatic", geom_static_actions
        , obj_scope<"Preview"
            , obj_action<"LightFollowsCamera", &geom_static_actions::LightFollowsCamera
                , member_help<"The light of the preview follows the camera, or stays where it is">
                , ximgui::actions::member_keys<"L"> >
            >
        )
    };
    XPROPERTY_REG(geom_static_actions)
    XIMGUI_ACTIONS_OWNER(geom_static_actions)

    struct session : xeditor::descriptor_editor
    {
        xgeom_static::details               m_Details;                  // the scene nodes, from the compiler's log (empty until the first compile)
        node_cmd                            m_AddToNewGroup, m_AddToGroup, m_RemoveFromGroup, m_DeleteNode, m_UndeleteNode;
        list_nodes_cmd                      m_ListNodes;
        xeditor::camera_toolbar             m_CameraToolbar;
        xeditor::mesh_budget::state         m_MeshBudget;               // the toolbar's Boxes and Budget (huge meshes): drawn, never saved
        xmaterial_instance::import::editor::session_part m_Import;      // SetImportMaterials, DuplicateImportedMaterial, the slots' override arrows

        preview::runtime                    m_Preview;
        geom_static_actions                 m_EditorActions{ *this };       // this editor's own keys (Preview/...)
        xeditor::transform_gizmo::state     m_Gizmo;                        // the Move / Rotate / Scale gizmo of the preview: the descriptor's PreTranslation
        xeditor::transform_gizmo::actions   m_GizmoActions{ m_Gizmo };      // its keys (Preview/ToolMove...)
        void RegisterActions(ximgui::actions::context& Ctx) noexcept override { Ctx.Scope(m_EditorActions, "Preview"); Ctx.Scope(m_GizmoActions, "Preview"); }
        // 1: a model made from a parts file has its Graph under the picture, so both show at once. A model's saved layout from before the
        // Graph panel put it as a tab over the picture (the dock space is built once). Other models keep the layout they have.
        int LayoutVersion() const noexcept override { std::wstring Path; return PartsFileOf(Path).empty() ? 2 : 0; }
        float BottomShare() const noexcept override { return 0.45f; }      // the Graph with a part's card under the nodes needs the room
        static_geom_inspector               m_Info;
        xeditor::set_preview_cmd<render_settings>  m_SetPreview;
        xeditor::list_preview_cmd<render_settings> m_ListPreview;
        xeditor::lambda_query_cmd                           m_Statistics;
        xeditor::lambda_query_cmd                           m_DumpGI;
        xeditor::lambda_query_cmd                           m_GIReadAt;
        xeditor::camera_cmds                               m_CameraCmds;
        xeditor::inspector_panel            m_SettingsInspector{ "Rendering Settings" };
        xrsc::geom_static                   m_GeomRef;
        bool                                m_bHasGeom = false;         // the compiled geometry is loaded and drawable
        xeditor::transform_gizmo::pre       m_Compiled;                 // the PreTranslation the loaded geometry was compiled with: the preview shows the one being edited against it

        session(xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) noexcept
            : descriptor_editor("StaticGeom", Guid, LibraryGuid, pDevice)
            , m_AddToNewGroup   (m_Undo, m_Document, m_Details, "AddNodeToNewGroup",  "Puts a node in a new merge group (undoable). Usage: AddNodeToNewGroup -Node text",            &AddToNewGroup,   false)
            , m_AddToGroup      (m_Undo, m_Document, m_Details, "AddNodeToGroup",     "Puts a node in a merge group (undoable). Usage: AddNodeToGroup -Node text -Group index",      &AddToGroup,      true)
            , m_RemoveFromGroup (m_Undo, m_Document, m_Details, "RemoveNodeFromGroup","Takes a node out of its merge group (undoable). Usage: RemoveNodeFromGroup -Node text",         &RemoveFromGroup, false)
            , m_DeleteNode      (m_Undo, m_Document, m_Details, "DeleteNode",         "Leaves a node (and its children) out of the compiled geometry (undoable). Usage: DeleteNode -Node text", &DeleteNode, false)
            , m_UndeleteNode    (m_Undo, m_Document, m_Details, "UndeleteNode",       "Puts a deleted node back (undoable). Usage: UndeleteNode -Node text",                         &UndeleteNode,    false)
            , m_ListNodes(m_Undo, m_Document, m_Details)
            , m_Import(m_Undo, m_Document, &GetImportSlots)
            , m_SetPreview(m_Undo, m_Preview.m_Settings), m_ListPreview(m_Undo, m_Preview.m_Settings)
            , m_Statistics(m_Undo, "Statistics", "The statistics of the compiled geometry (meshes, vertices, sizes). Usage: Statistics", [this] { return xeditor::cmd_util::ListProperties({ xproperty::getObject(m_Info), &m_Info }, {}); })
            , m_DumpGI(m_Undo, "DumpGI", "The preview's GI surfels to GIDump.csv in the compile log folder, as the Level's DumpGI (per surfel: the solver's light, the shown light, validity, the captured albedo and emission). A GI view must be on. Usage: DumpGI"
                , [this]
                {
                    const auto Path = xstrtool::To(m_Document.m_LogPath + L"\\GIDump.csv");
                    const int  n    = m_Preview.m_Renderer.DumpGI(Path.c_str());
                    return n < 0 ? std::string("DumpGI: no GI (turn a GI view on)") : std::format("DumpGI: ok\nSurfels={}\nFile={}", n, Path);
                })
            , m_GIReadAt(m_Undo, "GIReadAt", "What the GI reads at the view's center (the camera's ray to its target, its first hit): the cell's list, each surfel's place, facing, corner weights and light, and the triangle's vertex surfels. The light is the solver's copy: DumpGI first when the GPU owns it. Usage: GIReadAt"
                , [this]
                {
                    const auto& V = m_Preview.m_Settings.m_View;
                    const auto  O = V.getPosition();
                    const auto  Dir = (m_Preview.m_Settings.m_CameraTarget - O).NormalizeCopy();
                    return m_Preview.m_Renderer.DescribeGIRead(O, Dir);
                })
            , m_CameraCmds(m_Undo, { &m_Preview.m_Settings.m_Angles, &m_Preview.m_Settings.m_Distance, &m_Preview.m_Settings.m_CameraTarget, [this] { m_Preview.m_Settings.Recenter(); }, &m_Preview.m_Settings.m_Camera })
        {
            if (pDevice) m_CameraToolbar.Init(Guid.m_Instance.m_Value, 636.0f, 412.0f);      // with the Boxes, Budget, Human and the gizmo's tools
            for (auto* pInspector : { &m_DescriptorInspector.m_Inspector, &m_SettingsInspector.m_Inspector })
                xresource_editor::WireResourcePickerCallbacks(*pInspector);
            m_Import.RegisterRowLabels(m_DescriptorInspector.m_Inspector);       // the material slots: names, override arrows, Duplicate as override

            m_Preview.m_Settings.clear();
            m_SettingsInspector.BindObject(*xproperty::getObject(m_Preview.m_Settings), &m_Preview.m_Settings);
            m_SettingsInspector.AppendComponent(*xproperty::getObject(m_Info), &m_Info);

            AddPanel("Rendering Settings", dock::left,   [this] { m_SettingsInspector.Show(); });
            AddPanel("Preview",            dock::center, [this] { RenderPreview(); });
            AddPanel("Scene Hierarchy",    dock::left_bottom, [this] { RenderHierarchy(); });
            AddPanel("Description",        dock::right,  [this] { (void)m_Words.m_Job.Poll(); TakeUpCompile(); DrawPartsParameters(); m_Import.DrawUnusedButton(); m_DescriptorInspector.Show(); });
            // Only a model made from a parts file has a graph. For every other model the panel is not there at all: as a tab it stood in
            // front of the picture of every model whose saved layout was older than the panel (Bistro's, 2026-12-30)
            // The box in which a person types what they want (the Kimodo tab's pattern). Not for a model imported from another kind of file.
            AddPanel("Words",              dock::right,  [this] { (void)m_Words.m_Job.Poll(); TakeUpCompile(); DrawPartsWords(); }, 0, [this] { return WordsFit(); });
            AddPanel("Graph",              dock::bottom, [this] { DrawPartsGraph(); }, 0, [this] { std::wstring Path; return PartsFileOf(Path).empty(); });

            if (pDevice && m_Preview.Init(*pDevice)) ReloadResource();
        }

        ~session() noexcept override { xresource::g_Mgr.ReleaseRef(m_GeomRef); }

        void OnCompileStarted() noexcept override { if (m_Document.m_pDescriptor) m_Parts.OnCompileStarted(static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor)); }
        void OnCompiled() noexcept override { m_Parts.OnCompiled(); ReloadResource(); }

        // A parts file's parameters as sliders, above the descriptor. Moving one shows the new model at once (the parts library works it
        // out, drawn flat over the preview); letting go makes the edit one undo step and starts the compile that replaces the picture.
        parts_panel     m_Parts;
        parts_param_cmd m_SetPartsParam{ m_Undo, m_Document };
        ImVec2          m_PartsPicture = {};        // the size of the preview's picture when it was last drawn, for PickPart
        parts_pick_cmd  m_PickPart{ m_Undo, [this](float U, float V) { return PickPartAt(U, V); } };
        xeditor::lambda_query_cmd m_PartsMistakes{ m_Undo, "PartsMistakes", "What the checks say about the model of a parts file as the sliders stand, and the parts drawn in red. Usage: PartsMistakes", [this]() -> std::string
        {
            if (!m_Document.m_pDescriptor) return "PartsMistakes: nothing loaded";
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "PartsMistakes: this model is not made from a parts file";
            m_Parts.Sync(std::format(L"{}/{}", xresource_editor::g_LibMgr.m_ProjectPath, Desc.m_ImportAsset));     // asked before the panel was ever drawn: read the file here (it is read once)
            return m_Parts.Mistakes(Desc);
        } };
        xeditor::lambda_query_cmd m_PartsHandles{ m_Undo, "PartsHandles", "The handles of the picked part as the picture last drew them: for each size whether it can be dragged, where its dot is (0 to 1 across and down the picture) and what it says. Usage: PartsHandles", [this]() -> std::string
        {
            return m_Parts.HandlesText();
        } };
        xeditor::lambda_query_cmd m_PartsCollision{ m_Undo, "PartsCollision", "The collision shapes the model of a parts file would get as the sliders stand, and the parts that get none. Usage: PartsCollision", [this]() -> std::string
        {
            if (!m_Document.m_pDescriptor) return "PartsCollision: nothing loaded";
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "PartsCollision: this model is not made from a parts file";
            m_Parts.Sync(std::format(L"{}/{}", xresource_editor::g_LibMgr.m_ProjectPath, Desc.m_ImportAsset));
            return m_Parts.CollisionAnswer(Desc);
        } };
        // A model from words: the commands of the box (xgeom_static_editor_words.h). The writer runs outside the editor and is polled
        // once a frame; what it wrote lies in the project's Cache\Temp until PartsAccept.
        words_box       m_Words;
        parts_panel     m_WordsLook;                     // shows the written model over the picture while it is a preview (ShowFile)
        bool            m_bRecenterOnReload = false;     // the camera frames the model when it is next loaded (set by PartsAccept and its Undo)
        std::wstring    PartsFilePath(const xgeom_static::descriptor& Desc) const noexcept { return std::format(L"{}/{}", xresource_editor::g_LibMgr.m_ProjectPath, Desc.m_ImportAsset); }
        words_text_cmd  m_PartsGenerate{ m_Undo, "PartsGenerate", "Writes a model from words: a new one, or a change to this model's parts file. It runs outside the editor (PartsWriterInfo says how far it is) and nothing is saved until PartsAccept. Usage: PartsGenerate -Words \"a workbench, 1.8 m, with a shelf\"",
            { { "Words", "What the model is, or what to change, in plain words" } }, [this](const auto& Args) -> std::string
        {
            if (!m_Document.m_pDescriptor) return "PartsGenerate: nothing loaded";
            if (!Args[0].first) return "PartsGenerate: -Words \"...\" says what the model is";
            if (const auto Why = m_Words.WhyNot(); !Why.empty()) return "PartsGenerate: to generate: " + Why;
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!Desc.m_ImportAsset.empty() && !parts_panel::IsParts(Desc.m_ImportAsset)) return "PartsGenerate: this model is imported from a file that is not a parts file; make a new model for a written one";
            const std::string Page = xparts_writer::ReadAll(m_Words.Page());
            if (Page.empty()) return "PartsGenerate: the format page is empty or missing: " + words_box::Narrow(m_Words.Page());
            const std::string Current = Desc.m_ImportAsset.empty() ? std::string{} : xparts_writer::ReadAll(PartsFilePath(Desc));
            std::string Error;
            if (!m_Words.m_Job.Start(m_Words.m_Settings, m_Document.m_TempDir, Page, Args[0].second, Current, Error)) return "PartsGenerate: " + Error;
            return Current.empty() ? "PartsGenerate: writing a new model" : "PartsGenerate: writing a change to " + words_box::Narrow(Desc.m_ImportAsset);
        } };
        words_text_cmd  m_PartsWriterSettings{ m_Undo, "PartsWriterSettings", "The writer of PartsGenerate, for this editor (not saved, not undo steps); without arguments it says how they stand. Usage: PartsWriterSettings [-Command \"program arguments\"] [-Rounds 5] [-Timeout 180] [-Folder Assets\\Parts] [-Page file]. The command reads the request on its standard input and writes the file's text to its standard output",
            { { "Command", "The writer's command line. Empty text: the environment's XLION_PARTS_WRITER" }, { "Rounds", "How often the writer may try, 1 to 10" }, { "Timeout", "Seconds one round may take, 5 to 900" },
              { "Folder", "Where a new model's parts file is saved, inside the project" }, { "Page", "The format page the writer gets. Empty text: the plugin's own" } }, [this](const auto& Args) -> std::string
        {
            if (m_Words.m_Job.m_State == xparts_writer::job::state::writing && (Args[0].first || Args[1].first || Args[2].first || Args[4].first)) return "PartsWriterSettings: a model is being written; PartsDiscard stops it";
            if (Args[1].first) { int N = 0; if (std::from_chars(Args[1].second.data(), Args[1].second.data() + Args[1].second.size(), N).ec != std::errc{} || N < 1 || N > 10) return "PartsWriterSettings: -Rounds takes 1 to 10"; m_Words.m_Settings.m_Rounds = N; }
            if (Args[2].first) { float T = 0; if (std::from_chars(Args[2].second.data(), Args[2].second.data() + Args[2].second.size(), T).ec != std::errc{} || T < 5 || T > 900) return "PartsWriterSettings: -Timeout takes 5 to 900 seconds"; m_Words.m_Settings.m_TimeoutSeconds = T; }
            if (Args[3].first)
            {
                const std::filesystem::path F(words_box::Wide(Args[3].second));
                if (F.empty() || F.is_absolute() || Args[3].second.find("..") != std::string::npos) return "PartsWriterSettings: -Folder is a folder inside the project, such as Assets\\Parts";
                m_Words.m_Folder = F.wstring();
            }
            if (Args[0].first) m_Words.m_Settings.m_Command = words_box::Wide(Args[0].second);
            if (Args[4].first) m_Words.m_Page = words_box::Wide(Args[4].second);
            const auto Why = m_Words.WhyNot();
            return std::format("PartsWriterSettings: command '{}', rounds {}, timeout {:.0f} s, folder '{}', page '{}'{}", words_box::Narrow(xparts_writer::WriterOf(m_Words.m_Settings)), m_Words.m_Settings.m_Rounds,
                m_Words.m_Settings.m_TimeoutSeconds, words_box::Narrow(m_Words.m_Folder), words_box::Narrow(m_Words.Page()), Why.empty() ? std::string{} : ". To generate: " + Why);
        } };
        xeditor::lambda_query_cmd m_PartsWriterInfo{ m_Undo, "PartsWriterInfo", "How far PartsGenerate is: idle, writing (round and seconds), preview (what was written, not yet saved), failed (what the checker still said). Usage: PartsWriterInfo", [this]() -> std::string
        {
            (void)m_Words.m_Job.Poll();
            std::string Text = "PartsWriterInfo: " + m_Words.m_Job.Info();
            if (m_Words.m_Job.m_State == xparts_writer::job::state::preview)
            {   // what was written, in numbers: the parts and the sliders, as the reader works them out
                xparts::source S;
                if (xparts::Load(S, m_Words.m_Job.m_Candidate).empty())
                {
                    const auto M = xparts::Evaluate(S);
                    Text += std::format(". '{}': {} parts, {} sliders, {} mistakes", S.m_Name, M.m_Solids.size(), S.m_Params.size(), M.m_Errors.size());
                }
            }
            else if (m_Words.m_Job.m_State == xparts_writer::job::state::idle) { if (const auto Why = m_Words.WhyNot(); !Why.empty()) Text += ". To generate: " + Why; }
            return Text;
        } };
        xeditor::lambda_query_cmd m_PartsDiscard{ m_Undo, "PartsDiscard", "Drops the model PartsGenerate wrote (nothing was saved), or stops the writer while it writes (the Cancel button). Usage: PartsDiscard", [this]() -> std::string
        {
            if (m_Words.m_Job.Cancel()) return "PartsDiscard: " + m_Words.m_Job.m_Status;
            if (m_Words.m_Job.m_State == xparts_writer::job::state::idle) return "PartsDiscard: there is nothing to drop";
            m_Words.m_Job.Discard();
            return "PartsDiscard: " + m_Words.m_Job.m_Status;
        } };
        words_accept_cmd m_PartsAccept{ m_Undo, m_Document,
            [this](const std::string& Name, std::wstring& Dest) -> std::string
            {
                if (!m_Document.m_pDescriptor) return "nothing loaded";
                auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
                if (parts_panel::IsParts(Desc.m_ImportAsset))
                {
                    if (!Name.empty()) return "this model has its parts file already; PartsAccept without -Name replaces it (one Undo puts it back)";
                    Dest = PartsFilePath(Desc); return {};
                }
                if (!Desc.m_ImportAsset.empty()) return "this model is imported from a file that is not a parts file";
                if (!words_box::GoodName(Name)) return "a new model needs -Name: letters, digits and _";
                Dest = (std::filesystem::path(xresource_editor::g_LibMgr.m_ProjectPath) / m_Words.m_Folder / (words_box::Wide(Name) + L".xparts")).wstring();
                std::error_code Ec;
                if (std::filesystem::exists(Dest, Ec)) return "a parts file of that name is there already; take another -Name";
                return {};
            },
            [this](const std::wstring& Dest) -> std::string
            {
                (void)m_Words.m_Job.Poll();
                xparts_writer::job::accepted A; std::string Error;
                if (!m_Words.m_Job.Accept(Dest, A, Error)) return Error;
                auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
                if (!parts_panel::IsParts(Desc.m_ImportAsset))
                {   // a new model: it is made from the file from now on (the path as the descriptor keeps it: from the project's folder, as Assets\Parts\stool.xparts)
                    std::error_code Ec;
                    Desc.m_ImportAsset = std::filesystem::relative(Dest, xresource_editor::g_LibMgr.m_ProjectPath, Ec).wstring();
                    if (Desc.m_AllMeshesDetails.m_Name.empty()) Desc.m_AllMeshesDetails.m_Name = std::filesystem::path(Dest).stem().string();      // the compile refuses a final mesh without a name
                }
                m_Edit.m_bCompile = true;       // the accepted model is made at once, as after an edit: the person sees what they accepted
                m_bRecenterOnReload = true;     // ... and whole: a stool in place of a workbench was a small thing in the picture
                return {};
            },
            [this](const std::string& Text) { m_Words.m_Job.Reoffer(Text); m_Edit.m_bCompile = true; m_bRecenterOnReload = true; } };

        // The named edits of the parts file (the edit contract): every view changes the file through PartsEdit; the three
        // commands after it only read. The text is read from the file each time: the file is the one thing saved.
        edit_box        m_Edit;
        std::string     PartsFileOf(std::wstring& Path) const noexcept
        {
            if (!m_Document.m_pDescriptor) return "nothing loaded";
            auto& Desc = static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "this model is not made from a parts file";
            Path = PartsFilePath(Desc); return {};
        }
        // The Graph panel: the file read again only when it changed on disk (its time), the checker asked with it
        bool WordsFit() const noexcept
        {
            if (!m_Document.m_pDescriptor) return false;
            const auto& Asset = static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_ImportAsset;
            return Asset.empty() || parts_panel::IsParts(Asset);
        }
        void DrawPartsWords() noexcept
        {
            if (!m_Document.m_pDescriptor) return;
            const bool bNew = !parts_panel::IsParts(static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_ImportAsset);
            // (PartsAccept is the one undo step; the others are queries, which the undo system runs through another door)
            if (bNew && m_Words.m_Job.m_State == xparts_writer::job::state::preview && m_Words.m_NameFor != m_Words.m_Job.m_Candidate)
            {   // a file name is offered, once for each written file: the model's own name in the file, with a number when that is taken
                m_Words.m_NameFor = m_Words.m_Job.m_Candidate;
                if (xparts::source S; m_Words.m_Name[0] == 0 && xparts::Load(S, m_Words.m_Job.m_Candidate).empty() && words_box::GoodName(S.m_Name))
                {
                    std::string Name = S.m_Name; std::error_code Ec;
                    const auto Folder = std::filesystem::path(xresource_editor::g_LibMgr.m_ProjectPath) / m_Words.m_Folder;
                    for (int n = 2; n < 100 && std::filesystem::exists(Folder / (words_box::Wide(Name) + L".xparts"), Ec); ++n) Name = S.m_Name + std::to_string(n);
                    std::snprintf(m_Words.m_Name, sizeof(m_Words.m_Name), "%s", Name.c_str());
                }
            }
            DrawWords(m_Words, bNew, [this](const std::string& Line) { return Line.rfind("PartsAccept", 0) == 0 ? m_Undo.Execute(Line) : m_Undo.Query(Line); });
        }
        graph_tab::state                m_Graph;
        std::string                     m_GraphText, m_GraphChecker, m_GraphNotes;      // (notes: warnings and remarks about a good file)
        std::filesystem::file_time_type m_GraphTime{};
        void DrawPartsGraph() noexcept
        {
            std::wstring Path;
            if (const std::string Why = PartsFileOf(Path); !Why.empty()) { ImGui::TextDisabled("%s", Why == "nothing loaded" ? "Nothing loaded." : "This model is not made from a parts file, so it has no graph."); return; }
            std::error_code Ec;
            if (const auto Time = std::filesystem::last_write_time(Path, Ec); Ec || Time != m_GraphTime || m_GraphText.empty())
            {
                m_GraphTime = Time; m_GraphText = xparts_writer::ReadAll(Path); m_GraphChecker = xparts_writer::Check(Path); m_GraphNotes.clear(); if (m_GraphChecker.empty()) { bool bWarnings = false; m_GraphNotes = xparts_writer::Notes(Path, bWarnings); }
            }
            if (m_GraphText.empty()) { ImGui::TextDisabled("The parts file is empty or cannot be read."); return; }
            graph_tab::Draw(m_Graph, m_GraphText, m_Parts.m_Picked, [this](const std::string& Name) { m_Parts.SetPicked(Name); }, m_GraphChecker, m_GraphNotes,
                [this](const std::string& Line) { return m_Undo.Execute(Line); });
        }
        // After an edit or its Undo the model is made again. The wish stays until a compile was really queued for it (asked again
        // twice a second, for a minute at most): six Undos in a row left the model of before the last ones (2026-12-30).
        double          m_EditCompileAsked = 0, m_EditCompileSince = 0;
        void TakeUpCompile() noexcept
        {
            if (!m_Edit.m_bCompile) { m_EditCompileSince = 0; return; }
            const double Now = ImGui::GetTime();
            if (m_EditCompileSince == 0) m_EditCompileSince = Now;
            if (Now - m_EditCompileAsked < 0.5) return;
            m_EditCompileAsked = Now;
            m_Edit.m_Compile = m_Undo.Query("Compile");
            if (m_Edit.m_Compile.find("queued") != std::string::npos || Now - m_EditCompileSince > 60.0) m_Edit.m_bCompile = false;
        }
        parts_edit_cmd  m_PartsEdit{ m_Undo, m_Document, m_Edit, [this](std::wstring& Path) { return PartsFileOf(Path); } };
        xeditor::lambda_query_cmd m_PartsEditInfo{ m_Undo, "PartsEditInfo", "What the last PartsEdit did (the lines it changed), and what the checker says about the file now. Usage: PartsEditInfo", [this]() -> std::string
        {
            std::wstring Path; if (const std::string Why = PartsFileOf(Path); !Why.empty()) return "PartsEditInfo: " + Why;
            std::string Checker = xparts_writer::Check(Path);
            if (bool bWarnings = false; Checker.empty()) { if (const std::string N = xparts_writer::Notes(Path, bWarnings); !N.empty()) Checker = "good, and it also says:\n" + N; }
            return std::format("PartsEditInfo: {}. The model: {}. The checker: {}", m_Edit.m_Last.empty() ? std::string("no edit yet") : m_Edit.m_Last, m_Edit.m_bCompile ? std::string("waiting to be made again") : m_Edit.m_Compile.empty() ? std::string("as it was") : m_Edit.m_Compile, Checker.empty() ? std::string("good") : Checker.rfind("good", 0) == 0 ? Checker : "\n" + Checker);
        } };
        xeditor::lambda_query_cmd m_PartsRevision{ m_Undo, "PartsRevision", "The revision of the model's parts file: a short name for its bytes as they are now, for PartsEdit -Rev. Usage: PartsRevision", [this]() -> std::string
        {
            std::wstring Path; if (const std::string Why = PartsFileOf(Path); !Why.empty()) return "PartsRevision: " + Why;
            xparts_edit::doc D; D.Parse(xparts_writer::ReadAll(Path));
            return "PartsRevision: " + D.Revision();
        } };
        words_text_cmd  m_PartsGraph{ m_Undo, "PartsGraph", "The model's parts file as nodes and wires: sliders, formulas, materials, parts, and what leads where. With -Part only what leads into that part and what stands on it. Usage: PartsGraph [-Part shelf]",
            { { "Part", "Only this part and what it depends on" } }, [this](const auto& Args) -> std::string
        {
            std::wstring Path; if (const std::string Why = PartsFileOf(Path); !Why.empty()) return "PartsGraph: " + Why;
            return edit_words::Graph(xparts_writer::ReadAll(Path), Args[0].first ? Args[0].second : std::string{});
        } };
        words_text_cmd  m_PartsWhy{ m_Undo, "PartsWhy", "Why a value of a part is what it is: its formula, the formulas on the way and the sliders it ends at. Usage: PartsWhy -Part shelf -Column Size -Index 2",
            { { "Part", "The part" }, { "Column", "Size, Pos or Rot" }, { "Index", "0, 1 or 2 (0 when left out)" } }, [this](const auto& Args) -> std::string
        {
            std::wstring Path; if (const std::string Why = PartsFileOf(Path); !Why.empty()) return "PartsWhy: " + Why;
            if (!Args[0].first || !Args[1].first) return "PartsWhy: -Part and -Column say which value";
            int Index = 0;
            if (Args[2].first && std::from_chars(Args[2].second.data(), Args[2].second.data() + Args[2].second.size(), Index).ec != std::errc{}) return "PartsWhy: -Index is 0, 1 or 2";
            return edit_words::Why(xparts_writer::ReadAll(Path), Args[0].second, Args[1].second, Index);
        } };

        xmath::fmat4 PartsL2W() const noexcept { return xeditor::transform_gizmo::Matrix(xeditor::transform_gizmo::PreOf(static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_PreTranslation)); }
        std::string PickPartAt(float U, float V) noexcept
        {
            if (!m_Document.m_pDescriptor) return "PickPart: nothing loaded";
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "PickPart: this model is not made from a parts file";
            if (m_PartsPicture.x < 2.0f || m_PartsPicture.y < 2.0f) return "PickPart: the picture has not been drawn yet";
            const auto Name = m_Parts.Pick(Desc, m_Preview.m_Settings.m_View.getW2C(), m_Preview.m_Settings.m_View.getPosition(), PartsL2W(), m_PartsPicture, ImVec2(U * m_PartsPicture.x, V * m_PartsPicture.y));
            return Name.empty() ? std::string("nothing") : m_Parts.PickedText();
        }
        void DrawPartsParameters() noexcept
        {
            if (!m_Document.m_pDescriptor) return;
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) { m_Parts.m_bLive = false; return; }
            m_Parts.Sync(std::format(L"{}/{}", xresource_editor::g_LibMgr.m_ProjectPath, Desc.m_ImportAsset));
            if (Desc.m_bMergeAllMeshes && Desc.m_AllMeshesDetails.m_Name.empty() && m_Parts.m_Why.empty() && !m_Parts.m_Source.m_Name.empty())
            {   // a model just made from a parts file: the final mesh takes the file's own name, so it compiles without one more thing to type
                Desc.m_AllMeshesDetails.m_Name = m_Parts.m_Source.m_Name;
                m_Document.m_bDirty = true;
            }
            if (m_Parts.ApplyMaterials(Desc, &FindProjectMaterial)) { m_Document.m_bDirty = true; (void)m_Undo.Query("Compile"); }     // the model is made again with the material the file names
            const auto Change = m_Parts.Draw(Desc, [this] { return m_Document.Snapshot(); });
            m_Parts.DrawMaterialNotes();
            m_Parts.Follow(Desc);
            if (Change == parts_panel::change::none)
            {
                if (m_Parts.WantsCompile(Desc)) (void)m_Undo.Query("Compile");     // the sliders stand somewhere else than the compiled model and nobody holds one
                return;
            }
            AfterPartsChange(Change);
        }

        // A slider moved or was let go, in its row or by a handle in the picture
        void AfterPartsChange(parts_panel::change Change) noexcept
        {
            m_Document.m_bDirty = true;
            if (Change != parts_panel::change::let_go) return;

            // The release becomes the command a person or a test could have typed: the descriptor goes back to where the drag began, the
            // command sets the value from there, so its undo is the state before the drag (Desc is not valid past the Restore)
            if (!m_Parts.m_Before.empty()) m_Document.Restore(m_Parts.m_Before);
            const std::string Line = m_Parts.m_bEditToFile ? std::format("SetPartsParameter -Name {} -Value file", xeditor::Quote(m_Parts.m_EditName))
                                                           : std::format("SetPartsParameter -Name {} -Value {}", xeditor::Quote(m_Parts.m_EditName), m_Parts.m_EditValue);
            xeditor::LogConsole(Line, xeditor::log_source::User);
            if (auto Err = m_Undo.Execute(Line); !Err.empty()) xeditor::NotifyToast(std::format("edit failed: {}", Err));
        }       // the compile starts on the next frame (WantsCompile), as it does after an undo

        // How many of the project's own material instances have this name (the generated ones of a model are not the project's own, and
        // neither is one in the trash: the same rule as the picker of a material slot). Out: the one, when it is one.
        static int FindProjectMaterial(const std::string& Name, xrsc::material_instance_ref& Out) noexcept
        {
            int n = 0;
            for (auto& L : xresource_editor::g_LibMgr.m_mLibraryDB)
            {
                L.second->m_InfoByTypeDataBase.FindAsReadOnly(xrsc::material_instance_type_guid_v, [&](const std::unique_ptr<xresource_editor::library_db::info_db>& InfoDB)
                {
                    for (auto& I : InfoDB->m_InfoDataBase)
                    {
                        const auto& Info = I.second.m_Info;
                        if (Info.m_Name != Name || xresource_editor::library_db::IsVirtual(I.second)) continue;
                        if (!Info.m_RscLinks.empty() && Info.m_RscLinks[0] == xresource_editor::folder::trash_guid_v) continue;
                        if (++n == 1) Out.m_Instance = I.first;
                    }
                });
            }
            return n;
        }

        // The import part of the descriptor (xmaterial_instance_import_editor.h)
        static xmaterial_instance::import::editor::slots GetImportSlots(xresource_pipeline::descriptor::base& Base) noexcept
        {
            auto& D = static_cast<xgeom_static::descriptor&>(Base);
            xmaterial_instance::import::editor::slots S{ .m_pSettings = &D.m_ImportMaterials, .m_pRefs = &D.m_MaterialInstRefList };
            for (auto& M : D.m_MaterialDetailsList) { S.m_Names.push_back(M.m_Name); S.m_Unused.push_back(M.m_RefCount <= 0); }
            return S;
        }

        bool OnCustomChange(const xproperty::ui::undo::cmd& Cmd) noexcept override { return m_Import.OnCustomChange(Cmd); }

        // Loads the compiled geometry (after a compile, or when the editor opens on an already compiled one): the statistics, the
        // preview's materials and the scene nodes the compiler left in its log.
        void ReloadResource() noexcept
        {
            if (!m_Preview.m_bReady || !std::filesystem::exists(m_Document.m_ResourcePath)) return;

            xresource::g_Mgr.ReleaseRef(m_GeomRef);
            m_GeomRef.m_Instance = m_Document.m_Guid.m_Instance;
            auto* pGeom = xresource::g_Mgr.getResource(m_GeomRef);
            m_bHasGeom = pGeom != nullptr;
            if (!pGeom) return;

            m_Info.Update(m_GeomRef, m_Document.m_ResourcePath);
            m_Preview.RebuildMaterials(*pGeom);
            if (m_bRecenterOnReload) { m_bRecenterOnReload = false; m_Preview.m_Settings.Recenter(); }      // another model came by PartsAccept or its Undo
            if (m_Document.m_pDescriptor)
            {
                const auto& Pre = static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_PreTranslation;
                m_Compiled = xeditor::transform_gizmo::PreOf(Pre);
            }
            LoadDetails();
        }

        // The compiler's list of nodes and meshes. The descriptor is brought in line with it: new meshes appear, vanished ones are dropped.
        void LoadDetails() noexcept
        {
            xtextfile::stream File;
            if (auto Err = File.Open(true, m_Document.m_LogPath + L"\\Details.txt", {}); Err) return;

            m_Details = {};
            xproperty::settings::context Context;
            if (auto Err = xproperty::sprop::serializer::Stream(File, m_Details, Context); Err) { m_Details = {}; return; }
            if (m_Details.m_bCompactTree && m_Details.StreamCompactTree(File, m_Details.m_RootNode)) { m_Details = {}; return; }

            const auto Before = m_Document.Snapshot();
            for (auto& Message : static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor).MergeWithDetails(m_Details, m_Document.m_Guid.m_Instance))
                std::printf("%s\n", Message.c_str());
            if (m_Document.Snapshot() != Before) m_Document.m_bDirty = true;
        }

        // The preview with the toolbar of the camera (the Level editor's kind of toolbar: the user puts it where it suits)
        void RenderPreview() noexcept
        {
            m_CameraToolbar.Render(ImGui::GetContentRegionAvail(), m_Preview.m_Settings.m_Camera, [this] { RenderPreviewBody(); }
                                  , [this](bool bHorizontal, float ButtonHeight)
                                    {
                                        xeditor::mesh_budget::Buttons(m_MeshBudget, bHorizontal, ButtonHeight, static_cast<int>(m_Preview.m_Renderer.getNotDrawn().size()));
                                        xeditor::scale_reference::Button(bHorizontal, ButtonHeight, &m_Preview.m_Settings.m_Distance);
                                        xeditor::transform_gizmo::Buttons(m_Gizmo, bHorizontal, ButtonHeight);
                                    });
        }

        void RenderPreviewBody() noexcept
        {
            const ImVec2 Avail = ImGui::GetContentRegionAvail();
            const ImVec2 Min   = ImGui::GetCursorScreenPos();
            // Flat fill behind the grid, matching GeomSkin/Skeleton's preview background - without this,
            // whatever the grid plane doesn't cover (most of the frame, at this camera framing) shows the
            // theme's plain dark panel color instead. The grid itself is untouched.
            xeditor::transform_gizmo::layer GizmoLayer(m_Gizmo, *ImGui::GetWindowDrawList());     // the gizmo over all of it
            ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetCursorScreenPos(), ImGui::GetCursorScreenPos() + Avail, IM_COL32(115, 115, 115, 255));

            // The gizmo (W E R) on the descriptor's PreTranslation, before the canvas button: while it is hovered a Dummy stands in for the button
            // (the camera and the keys still work), and only its drag keeps the camera out
            bool bGizmo = false;
            if (m_Preview.m_bReady && m_bHasGeom && m_Document.m_pDescriptor)
                bGizmo = xeditor::transform_gizmo::Run(m_Gizmo, *this, GizmoLayer, m_Preview.m_Settings.m_View, Min, Avail
                                                     , xeditor::transform_gizmo::TargetOf(static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_PreTranslation));
            if (bGizmo) ImGui::Dummy(Avail);
            else        ImGui::InvisibleButton("##GeomPreviewCanvas", Avail, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
            if (!xeditor::transform_gizmo::Dragging() && !m_Parts.HandleBusy())      // (a hand on a part's handle, or the mouse over one: the press must not turn the view)
            {
                xeditor::PreviewGestures();
                m_Preview.HandleInput();
            }
            m_Preview.ApplyCameraFrame();

            auto* pHost   = xeditor::host::current();
            auto* pWindow = pHost ? pHost->find<xgpu::window>() : nullptr;
            auto* pGeom   = m_bHasGeom ? xresource::g_Mgr.getResource(m_GeomRef) : nullptr;

            if (!m_Preview.m_bReady || !pWindow) { ImGui::TextDisabled("Preview needs a GPU device (open from the editor)."); return; }
            // The model the Words tab wrote, before Accept (see further down). Asked for here, before the picture gives up on a model that
            // has nothing compiled yet: a new model's first written file is seen too, framed by its own box.
            m_WordsLook.ShowFile(m_Words.m_Job.m_State == xparts_writer::job::state::preview ? m_Words.m_Job.m_Candidate : std::wstring{});
            if (!pGeom && m_WordsLook.m_bLive && m_Preview.m_bReady)
            {
                auto&       S = m_Preview.m_Settings;
                const auto& B = m_WordsLook.m_Live.m_Box;
                const xmath::fvec3 Centre((B.m_Min[0] + B.m_Max[0]) * 0.5f, (B.m_Min[1] + B.m_Max[1]) * 0.5f, (B.m_Min[2] + B.m_Max[2]) * 0.5f);
                const float dx = B.m_Max[0] - B.m_Min[0], dy = B.m_Max[1] - B.m_Min[1], dz = B.m_Max[2] - B.m_Min[2];
                const float Radius = std::max(0.05f, 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz));
                S.m_View.setViewport({ 0, 0, static_cast<int>(Avail.x), static_cast<int>(Avail.y) });
                const float VFov = S.m_View.getFov().m_Value, HFov = 2.0f * std::atan(std::tan(VFov / 2.0f) * S.m_View.getAspect());
                S.m_View.LookAt(Radius / std::tan(std::min(VFov, HFov) / 2.0f) * 1.15f, xmath::radian3(xmath::radian(-0.35f), xmath::radian(0.6f), xmath::radian(0.0f)), Centre);
                m_WordsLook.DrawLive(*ImGui::GetWindowDrawList(), S.m_View.getW2C(), S.m_View.getPosition(), xmath::fmat4::fromIdentity(), Min, Avail);
                ImGui::GetWindowDrawList()->AddText(ImVec2(Min.x + 10.0f, Min.y + 30.0f), IM_COL32(255, 200, 90, 255), "Written by the Words tab, not in the project yet: Accept or Discard there");
                return;
            }
            if (!pGeom)                          { ImGui::TextUnformatted("No compiled resource yet (compile the geometry)."); return; }

            // Drawn by xLIONRender into the preview's own view, then blitted as is into the panel (ImGui::Image would gamma encode
            // the already display-encoded output again). The clip rect is the viewport the render callback gets.
            m_Preview.m_Renderer.m_bBoxesOnly    = m_MeshBudget.m_bBoxesOnly;      // huge meshes: their boxes, or the clusters the frame budget allows
            m_Preview.m_Renderer.m_FrameBudgetMs = m_MeshBudget.FrameBudgetMs();
            if (m_Document.m_pDescriptor)
            {
                const auto& Pre = static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_PreTranslation;
                m_Preview.m_PendingL2W = xeditor::transform_gizmo::PendingTransform(m_Compiled, xeditor::transform_gizmo::PreOf(Pre));
            }
            m_Preview.Render(*pWindow, *pGeom, Avail.x, Avail.y);
            ImGui::PushClipRect(Min, Min + Avail, true);
            xgpu::tools::imgui::AddCustomRenderCallback([this](xgpu::cmd_buffer& CmdBuffer, const ImVec2&, const ImVec2&)
            {
                if (m_bOpen) m_Preview.m_Renderer.Blit(CmdBuffer, m_Preview.m_RenderView);
            });
            ImGui::PopClipRect();
            xeditor::mesh_budget::DrawBoxes(*ImGui::GetWindowDrawList(), m_Preview.m_Settings.m_View.getW2C(), Min, Avail, m_Preview.m_Renderer.getNotDrawn());     // what it did not draw
            if (m_Parts.m_bLive && m_Document.m_pDescriptor)       // a slider is moving, or its compile is on the way: the model as the sliders stand
                m_Parts.DrawLive(*ImGui::GetWindowDrawList(), m_Preview.m_Settings.m_View.getW2C(), m_Preview.m_Settings.m_View.getPosition()
                               , xeditor::transform_gizmo::Matrix(xeditor::transform_gizmo::PreOf(static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_PreTranslation)), Min, Avail);
            // The model the Words tab wrote, before Accept: drawn over the picture as the file stands, so that a person sees what they accept
            if (m_WordsLook.m_bLive && m_Document.m_pDescriptor)
            {
                m_WordsLook.DrawLive(*ImGui::GetWindowDrawList(), m_Preview.m_Settings.m_View.getW2C(), m_Preview.m_Settings.m_View.getPosition()
                                   , xeditor::transform_gizmo::Matrix(xeditor::transform_gizmo::PreOf(static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_PreTranslation)), Min, Avail);
                ImGui::GetWindowDrawList()->AddText(ImVec2(Min.x + 10.0f, Min.y + 30.0f), IM_COL32(255, 200, 90, 255), "Written by the Words tab, not in the project yet: Accept or Discard there");
            }
            if (m_Document.m_pDescriptor && parts_panel::IsParts(static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_ImportAsset))
            {   // a click on a part (not a drag, which turns the view) picks it: its line shows in the panel and it lights up here
                auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
                m_PartsPicture = Avail;
                const ImVec2 Mouse = ImGui::GetMousePos();
                if (ImGui::IsWindowHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::GetIO().MouseDragMaxDistanceSqr[0] < 16.0f && !m_Parts.HandleBusy()
                    && Mouse.x >= Min.x && Mouse.y >= Min.y && Mouse.x < Min.x + Avail.x && Mouse.y < Min.y + Avail.y)
                    m_Parts.Pick(Desc, m_Preview.m_Settings.m_View.getW2C(), m_Preview.m_Settings.m_View.getPosition(), PartsL2W(), Avail, ImVec2(Mouse.x - Min.x, Mouse.y - Min.y));
                m_Parts.DrawPicked(*ImGui::GetWindowDrawList(), Desc, m_Preview.m_Settings.m_View.getW2C(), m_Preview.m_Settings.m_View.getPosition(), PartsL2W(), Min, Avail);
                // the picked part's handles: a drag of one is a slider moved, and is made into the same command when it is let go
                if (const auto Change = m_Parts.DrawHandles(*ImGui::GetWindowDrawList(), Desc, m_Preview.m_Settings.m_View.getW2C(), PartsL2W(), Min, Avail, [this] { return m_Document.Snapshot(); });
                    Change != parts_panel::change::none) AfterPartsChange(Change);       // (Desc is not valid past this)
            }
            {   // the human scale reference: 1.8 m beside the mesh as drawn (the Scale being edited)
                xmath::fvec3 BoxMin = pGeom->m_BBox.m_Min, BoxMax = pGeom->m_BBox.m_Max;
                xeditor::scale_reference::TransformBox(m_Preview.m_PendingL2W, BoxMin, BoxMax);
                xeditor::scale_reference::FrameBeside(m_Preview.m_Settings.m_Distance, m_Preview.m_Settings.m_CameraTarget, m_Preview.m_Settings.m_View, Min, Avail, BoxMin, BoxMax);
                xeditor::scale_reference::DrawBesideBox(*ImGui::GetWindowDrawList(), m_Preview.m_Settings.m_View.getW2C(), m_Preview.m_Settings.m_View.getPosition(), Min, Avail, BoxMin, BoxMax);
            }
            m_Preview.DrawOverlay();
        }

        // The scene nodes, in their own panel. Right click: merge groups and deleting. Every action is a command, run once the tree is drawn.
        void RenderHierarchy() noexcept
        {
            auto& Root = m_Details.m_RootNode;
            if (!m_Document.m_pDescriptor || (Root.m_Children.empty() && Root.m_MeshList.empty())) { ImGui::TextDisabled("No nodes yet (compile the geometry)."); return; }
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,   ImVec2(8, 7));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,  ImVec2(8, 2));
            ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, 12.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 8));

            constexpr ImGuiTreeNodeFlags Flags = ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_SpanAvailWidth;
            auto&  Desc         = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            const auto TextColor    = ImGui::GetStyle().Colors[ImGuiCol_Text];
            const auto GroupColor   = ImVec4(0.5f, 1.0f, 0.5f, 1.0f);
            const auto DeletedColor = ImVec4(0.8f, 0.3f, 0.3f, 1.0f);
            std::string Pending;                                    // the command a menu item asked for

            // A node with nothing to show below it is not drawn
            std::function<bool(const xgeom_static::details::node&)> WorthRendering = [&](const xgeom_static::details::node& N)
            {
                if (!N.m_MeshList.empty()) return true;
                return std::ranges::any_of(N.m_Children, [&](auto& C) { return WorthRendering(C); });
            };

            auto Command = [&](const char* pName, const std::string& Path) { return std::format("{} -Node {}", pName, xeditor::Quote(Path)); };

            std::string Path = Root.m_Name;
            std::function<void(const xgeom_static::details::node&, bool, bool)> DisplayNode = [&](const xgeom_static::details::node& N, bool bIncluded, bool bDeletedParent)
            {
                if (!WorthRendering(N)) return;

                const size_t PrevLength = Path.size();
                Path += "/" + N.m_Name;

                const bool  bInDeleteList = Desc.isNodeInDeleteList(Path);
                const bool  bDeleted      = bDeletedParent || bInDeleteList;
                const auto  Pair          = Desc.findMergeGroupFromNode(Path);
                const char* pGroupName    = Pair.first ? Pair.first->m_Name.c_str() : "";

                if (bDeleted) ImGui::PushStyleColor(ImGuiCol_Text, DeletedColor);
                const bool bOpen = bInDeleteList ? ImGui::TreeNodeEx(&N, Flags, "\xEE\x9D\x8D (%s) %s", pGroupName, N.m_Name.c_str())
                                 : Pair.first    ? ImGui::TreeNodeEx(&N, Flags, "\xEE\xAF\x92 (%s) %s", pGroupName, N.m_Name.c_str())
                                                 : ImGui::TreeNodeEx(&N, Flags, "%s", N.m_Name.c_str());
                if (bDeleted) ImGui::PopStyleColor();

                ImGui::PushID(&N);
                if (ImGui::BeginPopupContextItem("NodeContextMenu"))
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, TextColor);
                    if (!bIncluded)
                    {
                        if (Pair.first)
                        {
                            if (ImGui::MenuItem("Remove from Group")) Pending = Command("RemoveNodeFromGroup", Path);
                        }
                        else
                        {
                            if (ImGui::MenuItem("Add to New Group")) Pending = Command("AddNodeToNewGroup", Path);
                            if (!Desc.m_MergeGroupList.empty() && ImGui::BeginMenu("Add to Merge Group"))
                            {
                                for (int i = 0; i < static_cast<int>(Desc.m_MergeGroupList.size()); ++i)
                                    if (ImGui::MenuItem(Desc.m_MergeGroupList[i].m_Name.c_str())) Pending = std::format("AddNodeToGroup -Node {} -Group {}", xeditor::Quote(Path), i);
                                ImGui::EndMenu();
                            }
                        }
                    }
                    if (!bDeleted)          { if (ImGui::MenuItem("\xEE\x9D\x8D Delete Node"))   Pending = Command("DeleteNode", Path); }
                    else if (bInDeleteList) { if (ImGui::MenuItem("\xEE\x9D\x8D UnDelete Node")) Pending = Command("UndeleteNode", Path); }
                    ImGui::PopStyleColor();
                    ImGui::EndPopup();
                }
                ImGui::PopID();

                if (bOpen)
                {
                    if (bDeleted) ImGui::PushStyleColor(ImGuiCol_Text, DeletedColor);
                    else if (Pair.first) ImGui::PushStyleColor(ImGuiCol_Text, GroupColor);

                    for (int Index : N.m_MeshList)
                    {
                        const auto& Mesh = m_Details.m_MeshList[Index];
                        ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr_t>(Index)), ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen, "\xEE\xAF\x92 %s", Mesh.m_Name.c_str());
                        if (ImGui::IsItemHovered())
                        {
                            xeditor::hint::PlaceAwayFromEdges(16.0f, ImVec2(380.0f, 220.0f)); ImGui::BeginTooltip();
                            ImGui::PushStyleColor(ImGuiCol_Text, TextColor);
                            ImGui::Text("nFaces    : %d\nnUVs      : %d\nnColors   : %d\nnMaterials: %d\n", Mesh.m_NumFaces, Mesh.m_NumUVs, Mesh.m_NumColors, static_cast<int>(Mesh.m_MaterialList.size()));
                            for (auto& Mat : Mesh.m_MaterialList)
                                ImGui::Text("%2d.%s\n", 1 + static_cast<int>(&Mat - Mesh.m_MaterialList.data()), m_Details.m_MaterialList[Mat].c_str());
                            ImGui::PopStyleColor();
                            ImGui::EndTooltip();
                        }
                    }

                    for (auto& Child : N.m_Children) DisplayNode(Child, Pair.first || bIncluded, bDeleted);
                    ImGui::TreePop();

                    if (bDeleted || Pair.first) ImGui::PopStyleColor();
                }

                Path.resize(PrevLength);
            };

            const bool bRootOpen = ImGui::TreeNodeEx(&Root, Flags, Desc.m_bMergeAllMeshes ? "\xEE\xAF\x92 Root" : "Root");
            if (bRootOpen)
            {
                if (Desc.m_bMergeAllMeshes) ImGui::PushStyleColor(ImGuiCol_Text, GroupColor);
                for (auto& Child : Root.m_Children) DisplayNode(Child, Desc.m_bMergeAllMeshes, false);
                ImGui::TreePop();
                if (Desc.m_bMergeAllMeshes) ImGui::PopStyleColor();
            }
            ImGui::PopStyleVar(4);

            if (!Pending.empty()) xeditor::Run(m_Undo, Pending);
        }
    };

    inline void geom_static_actions::LightFollowsCamera() noexcept
    {
        m_pS->m_Preview.m_Settings.m_LightFollowsCamera = !m_pS->m_Preview.m_Settings.m_LightFollowsCamera;
    }

    inline const xeditor::auto_register_resource_editor g_Registration
    { xrsc::geom_static_type_guid_v
    , [](xresource::full_guid Guid, xresource_editor::library::guid LibraryGuid, xgpu::device* pDevice) -> std::unique_ptr<xeditor::resource_editor>
      { return std::make_unique<session>(Guid, LibraryGuid, pDevice); }
    };

    inline const xeditor::auto_register_thumbnail_renderer g_ThumbReg{ xrsc::geom_static_type_guid_v, []{ return std::make_unique<thumbnail_renderer>(); } };
}

#endif // XGEOM_STATIC_EDITOR_H
