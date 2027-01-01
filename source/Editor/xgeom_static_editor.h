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
#include "source/Tools/Editor/xeditor_frame_tasks.h"
#include "dependencies/xbmp_tools/src/xbmp_tools.h"
#include "source/Tools/Editor/xeditor_thumbnail_camera_fit.h"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_inspector_pickers.h"
#include "plugins/xgeom_static.plugin/source/xgeom_static_descriptor.h"
#include "plugins/xmaterial_instance.plugin/source/Editor/xmaterial_instance_import_editor.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_preview.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_thumbnail.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_parts.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_text.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_edit.h"
#include "plugins/xgeom_static.plugin/source/Editor/xgeom_static_editor_graph.h"
#include "dependencies/xresource_pipeline_v2/source/editor/xresource_editor_resources.h"
#include "plugins/xgeom_static.plugin/source/xgeom_static_xgpu_rsc_loader.cpp"      // the resource loader: compiled once, in the host's translation unit

#include <charconv>
#include <fstream>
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
    // the value: the file's own is used again. m_Check (the editor's, which has the file) refuses what would be accepted in silence and
    // break the model: a model without a parts file, a name the file has not, a value outside the slider's range.
    struct parts_param_cmd : xundo::command_base
    {
        xeditor::descriptor_document&   m_Doc;
        std::function<std::string(const std::string&, const float*, std::string&)> m_Check;      // refusal, or empty and the receipt
        parts_param_cmd(xundo::system& System, xeditor::descriptor_document& Doc) noexcept : command_base(System, "SetPartsParameter", nullptr), m_Doc(Doc) { RegisterArguments(); }
        const char* getCommandHelp() const noexcept override { return "Sets a slider (an input) of the model's parts file (undoable). -Value is the real value, as the slider and the file show it; -At says the same by its place in the slider's range, 0 the smallest and 1 the largest. Usage: SetPartsParameter -Name text -Value number | -At 0..1 | -Value file (the file's own value)"; }
        void RegisterArguments() noexcept override
        {
            m_hName  = m_Parser.addOption("Name",  "The parameter's name in the parts file", true, 1);
            m_hValue = m_Parser.addOption("Value", "The real value (a number), or file",     false, 1);
            m_hAt    = m_Parser.addOption("At",    "The place in the slider's range, 0 to 1", false, 1);
        }
        std::string Redo() noexcept override
        {
            std::string Name, Value, At;
            const bool bValue = xeditor::cmd_util::GetArg(m_Parser, m_hValue, Value), bAt = xeditor::cmd_util::GetArg(m_Parser, m_hAt, At);
            if (!xeditor::cmd_util::GetArg(m_Parser, m_hName, Name) || Name.empty()) return "rejected: nothing was changed. SetPartsParameter needs -Name";
            if (bValue == bAt) return "rejected: nothing was changed. Give one of -Value (the real value, or file) and -At (the place in the range, 0 to 1)";
            if (bAt)
            {
                // the place becomes the real value here, so that everything after it (the check, the receipt, Undo) knows one number only
                float A = 0;
                if (auto [p, Ec] = std::from_chars(At.data(), At.data() + At.size(), A); Ec != std::errc{} || p != At.data() + At.size()) return std::format("rejected: nothing was changed. -At '{}' is not a number", At);
                if (A < 0 || A > 1) return std::format("rejected: nothing was changed. -At is the place in the slider's range, 0 (the smallest) to 1 (the largest); {:g} is outside", A);
                float V = 0;
                if (!m_FromPlace) return "rejected: nothing was changed. This editor cannot turn a place into a value";
                if (auto Why = m_FromPlace(Name, A, V); !Why.empty()) return Why;
                Value = std::format("{}", V);
            }
            if (!m_Doc.m_pDescriptor) return "SetPartsParameter: nothing loaded";
            auto& List = static_cast<xgeom_static::descriptor&>(*m_Doc.m_pDescriptor).m_PartsParams;
            auto  It   = std::find_if(List.begin(), List.end(), [&](auto& E) { return E.m_Name == Name; });
            std::string Receipt;
            if (Value == "file") { if (m_Check) if (auto Why = m_Check(Name, nullptr, Receipt); !Why.empty()) return Why; if (It != List.end()) List.erase(It); }
            else
            {
                float V = 0;
                if (auto [p, Ec] = std::from_chars(Value.data(), Value.data() + Value.size(), V); Ec != std::errc{} || p != Value.data() + Value.size()) return std::format("SetPartsParameter: '{}' is not a number", Value);
                if (m_Check) if (auto Why = m_Check(Name, &V, Receipt); !Why.empty()) return Why;
                if (It != List.end()) It->m_Value = V; else List.push_back({ Name, V });
            }
            m_Doc.m_bDirty = true;
            m_Receipt = std::move(Receipt);
            return {};
        }
        void BackupCurrenState(xundo::undo_file& File) noexcept override { xeditor::WriteString(File, m_Doc.Snapshot()); }
        void Undo(xundo::undo_file& File) noexcept override               { m_Doc.Restore(xeditor::ReadString(File)); }
        std::function<std::string(const std::string&, float, float&)> m_FromPlace;      // a slider's place (0 to 1) as its real value, on its steps
        xcmdline::parser::handle m_hName, m_hValue, m_hAt;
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
            , m_Statistics(m_Undo, "Statistics", "The statistics of the compiled geometry (meshes, vertices, sizes). Usage: Statistics", [this]() -> std::string { if (!m_bHasGeom) return "Statistics: there is no compiled model yet (Compile, then CompileStatus says how it went)"; return xeditor::cmd_util::ListProperties({ xproperty::getObject(m_Info), &m_Info }, {}); })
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
            AddPanel("Description",        dock::right,  [this] { DrawPartsParameters(); m_Import.DrawUnusedButton(); m_DescriptorInspector.Show(); });
            // Only a model made from a parts file has a graph. For every other model the panel is not there at all: as a tab it stood in
            // front of the picture of every model whose saved layout was older than the panel (Bistro's, 2026-12-30)
            AddPanel("Graph",              dock::bottom, [this] { DrawPartsGraph(); }, 0, [this] { std::wstring Path; return PartsFileOf(Path).empty(); });

            if (pDevice && m_Preview.Init(*pDevice)) ReloadResource();
            m_pDevice   = pDevice;
            // once a frame also while another editor is in front (the panels, and RenderExtraWindows with them, are not drawn then)
            m_FrameTask = xeditor::g_FrameTasks.Add([this] { if (m_KeptFrame != ImGui::GetFrameCount()) KeepPartsFile(); KeepPicture(); });
        }

        ~session() noexcept override { xeditor::g_FrameTasks.Remove(m_FrameTask); xresource::g_Mgr.ReleaseRef(m_GeomRef); }

        void OnCompileStarted() noexcept override { if (m_Document.m_pDescriptor) m_Parts.OnCompileStarted(static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor)); }
        void OnCompiled() noexcept override { m_Parts.OnCompiled(); ReloadResource(); }
        // Once a frame, whichever panel is in front or hidden: what a parts file needs from its model. (Until 2026-12-30 this was the
        // Description panel's work, so a model driven by commands with that panel behind another got no mesh name, no materials and no compile.)
        void RenderExtraWindows(const ImGuiWindowClass&) noexcept override { KeepPartsFile(); }

        // A parts file's parameters as sliders, above the descriptor. Moving one shows the new model at once (the parts library works it
        // out, drawn flat over the preview); letting go makes the edit one undo step and starts the compile that replaces the picture.
        parts_panel     m_Parts;
        // Save keeps a model the checks refuse, and says so: "saved" alone read as "all is well"
        bool m_bSaveNote = (m_Save.m_Note = [this]() -> std::string
        {
            if (!m_Document.m_pDescriptor) return {};
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return {};
            m_Parts.Sync(std::format(L"{}/{}", xresource_editor::g_LibMgr.m_ProjectPath, Desc.m_ImportAsset));
            const std::string Said = m_Parts.Mistakes(Desc);
            if (Said.starts_with("good")) return {};
            return "The model is NOT good as it stands: " + Said.substr(0, Said.find('\n')) + " (PartsMistakes says all of it)";
        }, true);
        parts_param_cmd m_SetPartsParam{ m_Undo, m_Document };
        bool m_bSetPartsParamChecked = (m_SetPartsParam.m_Check = [this](const std::string& Name, const float* pValue, std::string& Receipt) -> std::string
        {
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "rejected: nothing was changed. This model is not made from a parts file (PartsText gives it one)";
            m_Parts.Sync(PartsFilePath(Desc));
            if (!m_Parts.m_Why.empty()) return "rejected: nothing was changed. The parts file does not read: " + m_Parts.m_Why;
            std::string Names;
            for (auto& P : m_Parts.m_Source.m_Params)
            {
                Names += (Names.empty() ? "" : ", ") + P.m_Name;
                if (P.m_Name != Name) continue;
                if (pValue && (*pValue < P.m_Min || *pValue > P.m_Max))
                    return std::format("rejected: nothing was changed. {:g} is outside the range of '{}', {:g} to {:g}; it stays at {:g}", *pValue, Name, P.m_Min, P.m_Max, parts_panel::ValueOf(Desc, P));
                // the receipt, in the words every editor's edits use: ok, or at_limit when it now stands at an end of its range
                const float Was = parts_panel::ValueOf(Desc, P), Now = pValue ? *pValue : P.m_Value;
                const bool  bTop = Now >= P.m_Max, bBottom = Now <= P.m_Min;
                Receipt = std::format("{}: {} = {:g}{}{} (was {:g}; {}{:g} to {:g})", bTop || bBottom ? "at_limit" : "ok", Name, Now, parts_panel::PlaceText(P, Now), pValue ? "" : ", the file's value", Was
                    , bTop ? "the top of " : bBottom ? "the bottom of " : "", P.m_Min, P.m_Max);
                return {};
            }
            return std::format("rejected: nothing was changed. The file has no slider '{}'. Its sliders: {} (PartsSliders says their ranges)", Name, Names.empty() ? "none" : Names);
        }, m_SetPartsParam.m_FromPlace = [this](const std::string& Name, float At, float& Out) -> std::string
        {
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "rejected: nothing was changed. This model is not made from a parts file (PartsText gives it one)";
            m_Parts.Sync(PartsFilePath(Desc));
            for (auto& P : m_Parts.m_Source.m_Params) if (P.m_Name == Name)
            {
                if (!(P.m_Max > P.m_Min)) return std::format("rejected: nothing was changed. The slider '{}' has no range, so it has no places; give -Value", Name);
                Out = std::clamp(xparts::Snap(P, P.m_Min + At * (P.m_Max - P.m_Min)), P.m_Min, P.m_Max);
                return {};
            }
            Out = 0; return {};     // a name the file has not: the check after this says so, with the names
        }, true);
        ImVec2          m_PartsPicture = {};        // the size of the preview's picture when it was last drawn, for PickPart
        parts_pick_cmd  m_PickPart{ m_Undo, [this](float U, float V) { return PickPartAt(U, V); } };
        // The file's materials whose Path names no material of the project, as warning lines (empty when there is none). The
        // checker does not know the project, so only the editor can say this; the model still compiles, with the plain colour.
        std::string MaterialsTheProjectLacks() noexcept
        {
            std::set<std::string> Have;
            for (auto& L : xresource_editor::g_LibMgr.m_mLibraryDB)
                L.second->m_InfoByTypeDataBase.FindAsReadOnly(xrsc::material_instance_type_guid_v, [&](const std::unique_ptr<xresource_editor::library_db::info_db>& InfoDB)
                {
                    for (auto& I : InfoDB->m_InfoDataBase)
                    {
                        const auto& Info = I.second.m_Info;
                        if (Info.m_Name.empty() || xresource_editor::library_db::IsVirtual(I.second)) continue;
                        if (!Info.m_RscLinks.empty() && Info.m_RscLinks[0] == xresource_editor::folder::trash_guid_v) continue;
                        Have.insert(Info.m_Name);
                    }
                });
            std::string Out;
            for (auto& M : m_Parts.m_Source.m_Materials) if (!M.m_Path.empty() && !Have.count(M.m_Path))
                Out += std::format("\nwarning: material '{}' names \"{}\", which is no material of the project: its plain colour is used (PartsMaterials lists the names a Path can take)", M.m_Name, M.m_Path);
            return Out;
        }
        xeditor::lambda_query_cmd m_PartsMistakes{ m_Undo, "PartsMistakes", "What the checks say about the model of a parts file as the sliders stand, and the parts drawn in red. Usage: PartsMistakes", [this]() -> std::string
        {
            if (!m_Document.m_pDescriptor) return "PartsMistakes: nothing loaded";
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "PartsMistakes: this model is not made from a parts file";
            m_Parts.Sync(std::format(L"{}/{}", xresource_editor::g_LibMgr.m_ProjectPath, Desc.m_ImportAsset));     // asked before the panel was ever drawn: read the file here (it is read once)
            return m_Parts.Mistakes(Desc) + MaterialsTheProjectLacks();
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
        // A model's parts file as a whole text, for whoever writes it outside the editor (xgeom_static_editor_text.h)
        bool            m_bRecenterOnReload = false;     // the camera frames the model when it is next loaded (set by PartsText and its Undo)
        std::wstring    m_PartsFolder = L"Assets\\Parts";      // where a new model's file is saved, inside the project
        std::wstring    PartsFilePath(const xgeom_static::descriptor& Desc) const noexcept { return std::format(L"{}/{}", xresource_editor::g_LibMgr.m_ProjectPath, Desc.m_ImportAsset); }
        static std::wstring InProject(const std::string& Typed) noexcept
        {
            const std::filesystem::path P(parts_text::Wide(Typed));
            return P.is_absolute() ? P.wstring() : (std::filesystem::path(xresource_editor::g_LibMgr.m_ProjectPath) / P).wstring();
        }
        xeditor::lambda_query_cmd m_PartsDescribe{ m_Undo, "PartsDescribe", "Every part of the model of a parts file as the sliders stand, one a line: its name, where it is and how big (its box in metres: x left to right, y up from the floor, z back to front) and its material. Usage: PartsDescribe", [this]() -> std::string
        {
            if (!m_Document.m_pDescriptor) return "PartsDescribe: nothing loaded";
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "PartsDescribe: this model is not made from a parts file";
            m_Parts.Sync(PartsFilePath(Desc));
            if (!m_Parts.m_Why.empty()) return "PartsDescribe: " + m_Parts.m_Why;
            const auto& Now = m_Parts.Whole(Desc);
            return (Now.m_Errors.empty() ? std::string{} : std::string("(the checks refuse this model: PartsMistakes says why)\n")) + parts_text::Describe(m_Parts.m_Source, Now);
        } };
        xeditor::lambda_query_cmd m_PartsSliders{ m_Undo, "PartsSliders", "Every slider (input) of the model's parts file, one a line: its real value now and its place in the range (at 0 the smallest, at 1 the largest), what the file says, its range and step, and what it is for. A slider's value is kept by the model, not in the file; SetPartsParameter moves one. Usage: PartsSliders", [this]() -> std::string
        {
            if (!m_Document.m_pDescriptor) return "PartsSliders: nothing loaded";
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return "PartsSliders: this model is not made from a parts file";
            m_Parts.Sync(PartsFilePath(Desc));
            if (!m_Parts.m_Why.empty()) return "PartsSliders: " + m_Parts.m_Why;
            if (m_Parts.m_Source.m_Params.empty()) return "PartsSliders: the file has no inputs";
            std::string Out; std::size_t Width = 4; for (auto& P : m_Parts.m_Source.m_Params) Width = std::max(Width, P.m_Name.size());
            for (auto& P : m_Parts.m_Source.m_Params)
            {
                const bool bMoved = parts_panel::IsChanged(Desc, P);
                Out += std::format("  {:<{}} = {:g}{}   ({}; {:g} to {:g}{})   {}\n", P.m_Name, Width, parts_panel::ValueOf(Desc, P), parts_panel::PlaceText(P, parts_panel::ValueOf(Desc, P)), bMoved ? std::format("moved, the file says {:g}", P.m_Value) : std::string("as the file says"),
                                   P.m_Min, P.m_Max, P.m_Step > 0 ? std::format(" in steps of {:g}", P.m_Step) : std::string{}, P.m_Help);
            }
            return Out;
        } };
        xeditor::lambda_query_cmd m_PartsLamps{ m_Undo, "PartsLamps", "The Lamps section of the model's panel as it was last drawn: each control, the value the file has for it, and where it is on the screen (left, top, right, bottom). PartsDescribe says where each lamp is and how it shines; PartsEdit changes one. Usage: PartsLamps", [this]() -> std::string
        {
            if (!m_Document.m_pDescriptor) return "PartsLamps: nothing loaded";
            if (!parts_panel::IsParts(static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_ImportAsset)) return "PartsLamps: this model is not made from a parts file";
            if (m_Parts.m_LampControls.empty()) return "PartsLamps: the Lamps section is not drawn (the Description panel is hidden, or the section is folded)";
            std::string Out;
            for (auto& C : m_Parts.m_LampControls) Out += std::format("{}   at {:.0f} {:.0f} {:.0f} {:.0f}\n", C.m_What, C.m_Rect[0], C.m_Rect[1], C.m_Rect[2], C.m_Rect[3]);
            return Out;
        } };
        xeditor::lambda_query_cmd m_PartsMaterials{ m_Undo, "PartsMaterials", "The materials of the model's parts file and what each wears, then every material instance of the project that a file can name in the Path column of its Material record (the model then wears that material, with its textures, in place of a plain colour). Usage: PartsMaterials", [this]() -> std::string
        {
            // the project's own material instances by name, and how often each name is there (the same rule as FindProjectMaterial)
            std::map<std::string, int> Names;
            std::map<std::string, std::string> Lacks;       // a material -> the textures it names that were never compiled (it is drawn with the grey grid, and nothing else says why)
            // (read from the files: the instance's descriptor names its textures as "#instance #type"; a compiled texture lies in the cache under its id)
            auto Folder = [](std::uint64_t G) { return std::format(L"{:02X}\\{:02X}\\{:X}", G & 0xff, (G >> 8) & 0xff, G); };
            auto LacksOf = [&](const std::wstring& Descriptors, const std::wstring& Resources, std::uint64_t Instance) -> std::string
            {
                std::ifstream In(std::filesystem::path(std::format(L"{}\\MaterialInstance\\{}.desc\\Descriptor.txt", Descriptors, Folder(Instance))));
                std::string Line, Out;
                while (std::getline(In, Line))
                {
                    if (Line.find("/Texture\"") == std::string::npos) continue;
                    const auto H = Line.find('#');
                    if (H == std::string::npos) continue;
                    std::uint64_t G = 0;
                    if (std::from_chars(Line.data() + H + 1, Line.data() + Line.size(), G, 16).ec != std::errc() || G == 0) continue;
                    std::error_code Ec;
                    if (std::filesystem::exists(std::filesystem::path(std::format(L"{}\\Texture\\{}", Resources, Folder(G))), Ec)) continue;
                    std::string Name = std::format("{:X}", G);
                    std::ifstream Info(std::filesystem::path(std::format(L"{}\\Texture\\{}.desc\\Info.txt", Descriptors, Folder(G))));
                    for (std::string I; std::getline(Info, I);)
                        if (I.find("\"Info/Name\"") != std::string::npos) { const auto E = I.rfind('"'); const auto B = E == std::string::npos || E == 0 ? std::string::npos : I.rfind('"', E - 1); if (B != std::string::npos && E > B + 1) Name = std::format("\"{}\" ({:X})", I.substr(B + 1, E - B - 1), G); break; }
                    Out += (Out.empty() ? "" : ", ") + Name;
                }
                return Out;
            };
            // What a material is made of, so that it can be chosen without trying it blind: the picture files its textures read, by
            // their names (wood_base_01, Brick_Large_03). A name says more than an id; the colour itself is seen only in a Picture.
            std::map<std::string, std::string> Pictures;
            auto PicturesOf = [&](const std::wstring& Descriptors, std::uint64_t Instance) -> std::string
            {
                std::ifstream In(std::filesystem::path(std::format(L"{}\\MaterialInstance\\{}.desc\\Descriptor.txt", Descriptors, Folder(Instance))));
                std::string Line, Out, ColourFile; std::set<std::string> Seen;
                while (std::getline(In, Line))
                {
                    if (Line.find("/Texture\"") == std::string::npos) continue;
                    const auto H = Line.find('#');
                    std::uint64_t G = 0;
                    if (H == std::string::npos || std::from_chars(Line.data() + H + 1, Line.data() + Line.size(), G, 16).ec != std::errc() || G == 0) continue;
                    std::ifstream Tex(std::filesystem::path(std::format(L"{}\\Texture\\{}.desc\\Descriptor.txt", Descriptors, Folder(G))));
                    bool bColour = false;
                    for (std::string I; std::getline(Tex, I);)
                    {
                        if (I.find("Texture/Usage\"") != std::string::npos) { bColour = I.find("\"COLOR\"") != std::string::npos; continue; }
                        if (I.find("ilename\"") == std::string::npos && I.find("ileName\"") == std::string::npos) continue;
                        const auto E = I.rfind('"'); const auto B = E == std::string::npos || E == 0 ? std::string::npos : I.rfind('"', E - 1);
                        if (B == std::string::npos || E <= B + 1) continue;
                        std::string File = I.substr(B + 1, E - B - 1);
                        if (bColour && ColourFile.empty()) ColourFile = File;
                        if (const auto S = File.find_last_of("\\/"); S != std::string::npos) File = File.substr(S + 1);
                        if (const auto D = File.rfind('.'); D != std::string::npos) File = File.substr(0, D);
                        if (File.empty() || !Seen.insert(File).second || Seen.size() > 4) continue;
                        Out += (Out.empty() ? "" : ", ") + File;
                    }
                }
                // The colour picture's average, so a material can be chosen by what it looks like: read once for each file
                // and kept (a picture is a few megabytes to decode). In the picture's own numbers (sRGB, 0 to 1), with a word.
                if (!ColourFile.empty() && !Out.empty())
                {
                    static std::map<std::wstring, std::string> s_Average;
                    std::string Path; for (std::size_t k = 0; k < ColourFile.size(); ++k) { if (ColourFile[k] == '\\' && k + 1 < ColourFile.size() && ColourFile[k + 1] == '\\') ++k; Path += ColourFile[k]; }
                    const std::wstring Full = (std::filesystem::path(Descriptors).parent_path() / std::filesystem::path(Path)).wstring();
                    auto It = s_Average.find(Full);
                    if (It == s_Average.end())
                    {
                        std::string Said;
                        xbitmap Bmp;
                        if (auto Err = xbmp::tools::loader::LoadSTDImage(Bmp, Full); !Err && Bmp.getWidth() && Bmp.getHeight())
                        {
                            const auto Px = std::as_const(Bmp).getMip<xcolori>(0);
                            const std::size_t Step = std::max<std::size_t>(1, Px.size() / 65536);
                            double R = 0, G = 0, B = 0; std::size_t n = 0;
                            for (std::size_t k = 0; k < Px.size(); k += Step, ++n) { R += Px[k].m_R; G += Px[k].m_G; B += Px[k].m_B; }
                            if (n)
                            {
                                R /= n * 255.0; G /= n * 255.0; B /= n * 255.0;
                                const double Hi = std::max({ R, G, B }), Lo = std::min({ R, G, B }), L = (Hi + Lo) / 2, C = Hi - Lo;
                                double H = 0; if (C > 1e-6) { H = Hi == R ? std::fmod((G - B) / C + 6.0, 6.0) : Hi == G ? (B - R) / C + 2 : (R - G) / C + 4; H *= 60; }
                                const char* pTone = L < 0.2 ? "dark " : L > 0.7 ? "light " : "";
                                const char* pHue  = C < 0.08 ? (L < 0.12 ? "black" : L > 0.85 ? "white" : "grey")
                                                  : H < 20 || H >= 340 ? "red" : H < 50 ? (L < 0.55 ? "brown" : "orange") : H < 70 ? "yellow" : H < 170 ? "green" : H < 200 ? "cyan" : H < 260 ? "blue" : H < 300 ? "purple" : "pink";
                                const bool bPlain = C < 0.08 && (L < 0.12 || L > 0.85);
                                Said = std::format("; colour about {:.2f} {:.2f} {:.2f}, {}{}", R, G, B, bPlain ? "" : pTone, pHue);
                            }
                        }
                        It = s_Average.emplace(Full, std::move(Said)).first;
                    }
                    Out += It->second;
                }
                return Out;
            };
            for (auto& L : xresource_editor::g_LibMgr.m_mLibraryDB)
            {
                L.second->m_InfoByTypeDataBase.FindAsReadOnly(xrsc::material_instance_type_guid_v, [&](const std::unique_ptr<xresource_editor::library_db::info_db>& InfoDB)
                {
                    for (auto& I : InfoDB->m_InfoDataBase)
                    {
                        const auto& Info = I.second.m_Info;
                        if (Info.m_Name.empty() || xresource_editor::library_db::IsVirtual(I.second)) continue;
                        if (!Info.m_RscLinks.empty() && Info.m_RscLinks[0] == xresource_editor::folder::trash_guid_v) continue;
                        ++Names[Info.m_Name];
                        if (std::string Pics = PicturesOf(L.second->m_Library.m_UserDescriptorPath, I.first.m_Value); !Pics.empty()) Pictures[Info.m_Name] = std::move(Pics);
                        if (std::string Why = LacksOf(L.second->m_Library.m_UserDescriptorPath, L.second->m_Library.m_ResourcePath, I.first.m_Value); !Why.empty()) Lacks[Info.m_Name] = std::move(Why);
                    }
                });
            }
            std::string Out;
            if (m_Document.m_pDescriptor)
            {
                auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
                if (parts_panel::IsParts(Desc.m_ImportAsset))
                {
                    m_Parts.Sync(PartsFilePath(Desc));
                    if (m_Parts.m_Why.empty())
                    {
                        Out += "The file's materials:\n";
                        for (auto& M : m_Parts.m_Source.m_Materials)
                        {
                            const bool bFinish = std::any_of(m_Parts.m_Source.m_Finishes.begin(), m_Parts.m_Source.m_Finishes.end(), [&](auto& F) { return F.m_Material == M.m_Name; });
                            const auto It = Names.find(M.m_Path);
                            std::string Wears = M.m_Path.empty() ? std::string(bFinish ? "a plain colour (its Finish line)" : "nothing: no Path and no Finish line, so it is the grey of a model without material")
                                              : It == Names.end() ? std::format("Path \"{}\" is no material of the project; {}", M.m_Path, bFinish ? "its Finish colour is used" : "it is grey")
                                              : It->second > 1    ? std::format("Path \"{}\" is the name of {} materials of the project, so none is taken; {}", M.m_Path, It->second, bFinish ? "its Finish colour is used" : "it is grey")
                                              : std::format("the project's material \"{}\", one repeat of its texture every {:g} m", M.m_Path, M.m_Size);
                            if (It != Names.end() && It->second == 1) if (const auto Lk = Lacks.find(M.m_Path); Lk != Lacks.end())
                                Wears += std::format("; BUT it will be drawn with a grey grid: its texture {} was never compiled (open that texture in the editor and compile it, or give the material another)", Lk->second);
                            Out += std::format("  {:<14} {}\n", M.m_Name, Wears);
                        }
                    }
                }
            }
            Out += std::format("The project's materials a file can name in Path ({}):\n", Names.size());
            if (Names.empty()) Out += "  none: the project has no material instance of its own, so a parts file can only give plain colours (Finish)\n";
            for (auto& [Name, n] : Names) if (n == 1 && Lacks.count(Name)) Out += std::format("  {}   (not usable yet: its texture {} was never compiled, it would be drawn with a grey grid)\n", Name, Lacks[Name]); else Out += n == 1 ? (Pictures.count(Name) ? std::format("  {}   (pictures: {})\n", Name, Pictures[Name]) : std::format("  {}   (no picture: a colour or numbers only)\n", Name)) : std::format("  {}   (there {} times: a name that is there more than once cannot be named)\n", Name, n);
            return Out;
        } };
        // Picture: the compiled model alone, drawn into a picture of its own: the size and the direction asked for, no panel, no camera
        // ring, and whether or not this editor is the one in front. (An AI judges its model by pictures: the panel's was 618 x 338 with
        // the camera's globe on the model, and of whichever editor stood in front. 2026-12-30)
        struct model_shot
        {
            preview::runtime            m_Runtime;
            bool                        m_bReady = false, m_bBusy = false, m_bDone = false, m_bWant = false;      // m_bWant: asked for, drawn at the next frame's task (a command runs outside a frame, where nothing may be drawn)
            xgpu::window*               m_pWindow = nullptr;
            int                         m_WantW = 0, m_WantH = 0, m_Settle = 0, m_Waited = 0;
            bool                        m_bFit = false, m_bTarget = false;
            std::vector<std::uint32_t>  m_Pixels;
            int                         m_Width = 0, m_Height = 0, m_Frames = 0;
            std::wstring                m_Path;
        };
        std::unique_ptr<model_shot>     m_pShot;
        std::string                     m_PictureLast, m_PictureAt;
        xgpu::device*                   m_pDevice   = nullptr;
        int                             m_FrameTask = 0, m_KeptFrame = -1;
        // The lights the model's parts file names, handed to a view before it draws (none for a model that is not made from parts)
        void SetModelLamps(render_settings& S) noexcept
        {
            S.m_ModelLamps.clear();
            if (!m_Document.m_pDescriptor) return;
            if (!parts_panel::IsParts(static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor).m_ImportAsset) || !m_Parts.m_Why.empty()) return;
            for (const auto& L : m_Parts.Whole(static_cast<const xgeom_static::descriptor&>(*m_Document.m_pDescriptor)).m_Lights)
                S.m_ModelLamps.push_back({ xmath::fvec3(L.m_At[0], L.m_At[1], L.m_At[2]), xmath::fvec3(L.m_Color[0], L.m_Color[1], L.m_Color[2]), L.m_Intensity, L.m_Radius });
        }

        // A picture is of the COMPILED model. When the last compile failed, that is an older model than the file as it stands, and a
        // picture of it looks like a result (2026-12-31: a lantern "checked" in main was the model of the compile before; its last
        // compile had failed on a record the compiler did not know). So every answer about a picture says it, in words nobody can miss.
        std::string FailedCompileNote() noexcept
        {
            if (m_Undo.Query("CompileStatus -Lines 1").find("state: failed") == std::string::npos) return {};
            return ". WARNING: THE MODEL'S LAST COMPILE FAILED, so this picture shows the model of an older compile, not the file as it is now. CompileStatus says why";
        }

        void KeepPicture() noexcept
        {
            if (!m_pShot || !m_pShot->m_bBusy) return;
            auto& Sh = *m_pShot;
            if (Sh.m_bWant)
            {
                // the picture is of the model as it stands: a change that is still being compiled (a slider just moved, a text just
                // given) is waited for, and then a few frames more for the new model to be loaded
                const std::string State = m_Undo.Query("CompileStatus -Lines 1");
                bool bMaking = m_Edit.m_bCompile || State.find("state: compiling") != std::string::npos || State.find("state: queued") != std::string::npos;      // (queued: a compile that was asked for and has not begun is waited for too)
                if (m_Document.m_pDescriptor && m_Parts.m_bLive && m_Parts.m_Live.m_Errors.empty() && m_Parts.m_bSigKnown)        // the sliders or the text stand elsewhere than the compiled model
                    bMaking = bMaking || m_Parts.Sig(static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor)) != m_Parts.m_CompiledSig;
                Sh.m_Settle = bMaking ? 0 : Sh.m_Settle + 1;
                if (Sh.m_Settle < 6 && ++Sh.m_Waited < 20000) { if (bMaking) m_PictureLast = "waiting for the model to be made again; then the picture is drawn"; return; }
                Sh.m_bWant = false;
                auto* pGeom = m_bHasGeom ? xresource::g_Mgr.getResource(m_GeomRef) : nullptr;
                if (!pGeom || !Sh.m_pWindow) { Sh.m_bBusy = false; m_PictureLast = "the compiled model was gone before the picture could be drawn"; return; }
                Sh.m_Runtime.RebuildMaterials(*pGeom);
                {
                    auto& S = Sh.m_Runtime.m_Settings;
                    if (!Sh.m_bTarget) S.m_CameraTarget = pGeom->m_BBox.getCenter();
                    if (Sh.m_bFit)
                    {
                        // as near as shows every corner of the model's box: from a start far away, each step moves to where the corner that
                        // reaches farthest out lies on the picture's edge (a near corner looks larger, so one step from afar cuts it off)
                        const xmath::fvec3 Half = (pGeom->m_BBox.m_Max - pGeom->m_BBox.m_Min) * 0.5f, C = pGeom->m_BBox.getCenter();
                        float D = std::max(100.0f * Half.Length(), 0.01f);
                        for (int Step = 0; Step < 12; ++Step)
                        {
                            S.m_View.LookAt(D, S.m_Angles, S.m_CameraTarget);
                            const auto& W2C = S.m_View.getW2C();
                            float MaxNdc = 0;
                            for (float sx : { -1.0f, 1.0f }) for (float sy : { -1.0f, 1.0f }) for (float sz : { -1.0f, 1.0f })
                            {
                                const auto Clip = W2C * xmath::fvec4{ C.m_X + sx * Half.m_X, C.m_Y + sy * Half.m_Y, C.m_Z + sz * Half.m_Z, 1.0f };
                                if (Clip.m_W > 1e-6f) MaxNdc = std::max({ MaxNdc, std::fabs(Clip.m_X / Clip.m_W), std::fabs(Clip.m_Y / Clip.m_W) }); else MaxNdc = std::max(MaxNdc, 4.0f);
                            }
                            D *= std::max(MaxNdc, 1e-6f);
                        }
                        S.m_Distance = 1.06f * D;
                    }
                    // the light stands beside and above the camera, so the side that is looked at is the lit one
                    S.m_View.LookAt(S.m_Distance, S.m_Angles, S.m_CameraTarget);
                    xmath::fvec3 L = S.m_View.getPosition() - S.m_CameraTarget;
                    const float Len = std::max(L.Length(), 1e-4f), Ca = 0.819f, Sa = 0.574f;       // 35 degrees round the upright axis
                    L = xmath::fvec3(L.m_X * Ca + L.m_Z * Sa, L.m_Y + 0.55f * Len, -L.m_X * Sa + L.m_Z * Ca);
                    S.m_LightFollowsCamera = false;
                    S.m_LightPosition  = S.m_CameraTarget + L;
                    S.m_LightDirection = -L; S.m_LightDirection.NormalizeSafe();
                    m_PictureAt = std::format("distance {:.3f}, looking at {:.3f},{:.3f},{:.3f}", S.m_Distance, S.m_CameraTarget.m_X, S.m_CameraTarget.m_Y, S.m_CameraTarget.m_Z);
                }
                SetModelLamps(Sh.m_Runtime.m_Settings);
                Sh.m_Runtime.Render(*Sh.m_pWindow, *pGeom, static_cast<float>(Sh.m_WantW), static_cast<float>(Sh.m_WantH));
                if (!Sh.m_Runtime.m_RenderView.m_Output.m_Private) { Sh.m_bBusy = false; Sh.m_Runtime.ReleaseMaterials(); m_PictureLast = "the renderer gave no picture"; return; }
                Sh.m_Frames = 0; Sh.m_bDone = false;
                (void)Sh.m_pWindow->ReadbackTexture(Sh.m_Runtime.m_RenderView.m_Output, Sh.m_Pixels, Sh.m_Width, Sh.m_Height, Sh.m_bDone);
                return;
            }
            if (!Sh.m_bDone) { if (++Sh.m_Frames > 900) { Sh.m_bBusy = false; Sh.m_Runtime.ReleaseMaterials(); m_PictureLast = "the picture was not read back in 900 frames; nothing was written"; } return; }
            Sh.m_bBusy = false;
            Sh.m_Runtime.ReleaseMaterials();
            if (Sh.m_Width <= 0 || Sh.m_Height <= 0 || Sh.m_Pixels.size() < static_cast<std::size_t>(Sh.m_Width) * Sh.m_Height) { m_PictureLast = "the picture came back empty; nothing was written"; return; }
            // (an xbitmap of raw pixels starts with the offset of its first mip, one slot ahead of the pixels; the alpha is made opaque)
            std::vector<std::uint32_t> Padded(1 + static_cast<std::size_t>(Sh.m_Width) * Sh.m_Height);
            Padded[0] = sizeof(xbitmap::mip);
            for (std::size_t i = 0; i < static_cast<std::size_t>(Sh.m_Width) * Sh.m_Height; ++i) Padded[1 + i] = Sh.m_Pixels[i] | 0xFF000000u;
            xbitmap Bitmap;
            Bitmap.setup(Sh.m_Width, Sh.m_Height, xbitmap::format::R8G8B8A8, static_cast<std::uint64_t>(Sh.m_Width) * Sh.m_Height * sizeof(std::uint32_t), std::as_writable_bytes(std::span(Padded)), false, 1, 1);
            std::filesystem::path Final(Sh.m_Path), Temp = Final;
            Temp.replace_extension(L".part" + Final.extension().wstring());
            if (xbmp::tools::writers::SaveSTDImage(Temp.wstring(), Bitmap)) { m_PictureLast = "the picture could not be written to " + parts_text::Narrow(Sh.m_Path); return; }
            std::error_code Ec;
            std::filesystem::rename(Temp, Final, Ec);
            if (Ec) { std::filesystem::remove(Final, Ec); std::filesystem::rename(Temp, Final, Ec); }
            m_PictureLast = std::format("written: {} ({} x {}), {}{}", parts_text::Narrow(Sh.m_Path), Sh.m_Width, Sh.m_Height, m_PictureAt, FailedCompileNote());
        }
        words_text_cmd  m_Picture{ m_Undo, "Picture", "Saves a picture of the compiled model alone (png, bmp, tga or jpg by the extension): no panel, no camera ring, whichever editor is in front. Without -Distance the whole model is in the picture. The file appears a few frames later; PictureInfo says when it is written. Usage: Picture -File \"D:/look/stool.png\" [-Size 1024x768] [-Yaw 30] [-Pitch 20] [-Distance 2.5] [-Target x,y,z]",
            { { "File", "Where to write the picture" }, { "Size", "Width x height in picture elements, 64 to 2048 each (1024x768 when left out)" }, { "Yaw", "Degrees round the model (30 when left out); 180 more is the other side" },
              { "Pitch", "Degrees the camera stands above the horizon, 89 is nearly straight down (20 when left out)" }, { "Distance", "How far the camera is from what it looks at (as far as shows the whole model when left out)" }, { "Target", "What the camera looks at: x,y,z (the model's middle when left out)" } },
            [this](const auto& Args) -> std::string
        {
            if (!Args[0].first || Args[0].second.empty()) return "Picture: -File is missing. Usage: Picture -File \"D:/look/stool.png\" [-Size 1024x768] [-Yaw 30] [-Pitch 20]";
            const std::filesystem::path Path = parts_text::Wide(Args[0].second);
            if (Path.extension().empty()) return "Picture: the file needs an extension (png, bmp, tga or jpg)";
            auto Number = [](const std::string& T, float& Out) { const auto R = std::from_chars(T.data(), T.data() + T.size(), Out); return R.ec == std::errc() && R.ptr == T.data() + T.size(); };
            int W = 1024, H = 768;
            if (Args[1].first)
            {
                const auto X = Args[1].second.find('x'); float fw = 0, fh = 0;
                if (X == std::string::npos || !Number(Args[1].second.substr(0, X), fw) || !Number(Args[1].second.substr(X + 1), fh) || fw < 64 || fh < 64 || fw > 2048 || fh > 2048) return "Picture: -Size is width x height, as 1024x768, each 64 to 2048";
                W = static_cast<int>(fw); H = static_cast<int>(fh);
            }
            float Yaw = 30, Pitch = 20, Distance = -1, Tx = 0, Ty = 0, Tz = 0;
            if (Args[2].first && !Number(Args[2].second, Yaw))   return "Picture: -Yaw takes a number of degrees";
            if (Args[3].first && (!Number(Args[3].second, Pitch) || Pitch < -89 || Pitch > 89)) return "Picture: -Pitch takes a number of degrees, -89 to 89";
            if (Args[4].first && (!Number(Args[4].second, Distance) || Distance <= 0)) return "Picture: -Distance takes a number above 0";
            if (Args[5].first)
            {
                const auto& T = Args[5].second; const auto A = T.find(','), B = T.find(',', A == std::string::npos ? 0 : A + 1);
                if (A == std::string::npos || B == std::string::npos || !Number(T.substr(0, A), Tx) || !Number(T.substr(A + 1, B - A - 1), Ty) || !Number(T.substr(B + 1), Tz)) return "Picture: -Target takes x,y,z";
            }
            auto* pHost   = xeditor::host::current();
            auto* pWindow = pHost ? pHost->find<xgpu::window>() : nullptr;
            auto* pGeom   = m_bHasGeom ? xresource::g_Mgr.getResource(m_GeomRef) : nullptr;
            if (!pGeom)                 return "Picture: there is no compiled model yet (CompileStatus says how the compile went)";
            if (!m_pDevice || !pWindow) return "Picture: the editor has no graphics device here";
            if (!m_pShot) m_pShot = std::make_unique<model_shot>();
            auto& Sh = *m_pShot;
            if (Sh.m_bBusy) return "Picture: the picture before this one is still being written; PictureInfo says when it is there";
            if (!Sh.m_bReady) { if (!Sh.m_Runtime.Init(*m_pDevice, true)) return "Picture: the renderer for pictures could not be made"; Sh.m_bReady = true; }
            constexpr float ToRadians = 3.14159265358979f / 180.0f;
            auto& S = Sh.m_Runtime.m_Settings;
            S.clear();
            S.m_View.setFov(35_xdeg);
            S.m_View.setAspect(static_cast<float>(W) / static_cast<float>(H));
            S.m_View.setViewport({ 0, 0, W, H });
            S.m_Angles.m_Yaw.m_Value   = Yaw * ToRadians;
            S.m_Angles.m_Pitch.m_Value = -Pitch * ToRadians;        // (the view's own pitch is negative above the horizon, as the thumbnail's -12)
            S.m_CameraTarget = xmath::fvec3(Tx, Ty, Tz);
            S.m_Distance     = Distance;
            Sh.m_bTarget = Args[5].first; Sh.m_bFit = !(Distance > 0); Sh.m_Settle = 0; Sh.m_Waited = 0;
            std::error_code Ec;
            if (Path.has_parent_path()) std::filesystem::create_directories(Path.parent_path(), Ec);
            std::filesystem::remove(Path, Ec);
            Sh.m_Path = Path.wstring(); Sh.m_pWindow = pWindow; Sh.m_WantW = W; Sh.m_WantH = H; Sh.m_bWant = true;
            Sh.m_bBusy = true;
            m_PictureLast = "being written: " + parts_text::Narrow(Sh.m_Path);
            return std::format("Picture: queued, {} x {}, yaw {:g}, pitch {:g}{}; the file appears a few frames later, or when a change that is being compiled is done (PictureInfo says when, and where the camera stood)", W, H, Yaw, Pitch, Sh.m_bFit ? std::string(", as far as shows the whole model") : std::format(", distance {:g}", Distance)) + FailedCompileNote();
        } };
        xeditor::lambda_query_cmd m_PictureInfo{ m_Undo, "PictureInfo", "What became of the last Picture: being written, written (with its file and size), or why not. Usage: PictureInfo", [this]() -> std::string
        { return "PictureInfo: " + (m_PictureLast.empty() ? std::string("no picture was asked for yet") : m_PictureLast); } };
        xeditor::lambda_query_cmd m_PreviewNotice{ m_Undo, "PreviewNotice", "What the preview window tells the person in its red band, if anything (today: that the model's last compile failed and the model shown is an older one). Usage: PreviewNotice", [this]() -> std::string
        { return "PreviewNotice: " + (m_FailedBanner.empty() ? std::string("none") : m_FailedBanner); } };
        words_text_cmd  m_PartsCheck{ m_Undo, "PartsCheck", "What the checks say about a parts file on disk, whether or not a model is made from it: good, with every part's place and size, or what to correct. It changes nothing. Usage: PartsCheck -File \"Assets/Parts/stool.xparts\"",
            { { "File", "The parts file: a full path, or one from the project's folder" } }, [this](const auto& Args) -> std::string
        {
            if (!Args[0].first || Args[0].second.empty()) return "PartsCheck: -File is missing. Usage: PartsCheck -File \"Assets/Parts/stool.xparts\"";
            bool bGood = false; return "PartsCheck: " + parts_text::CheckFile(InProject(Args[0].second), bGood);
        } };
        parts_text_cmd  m_PartsText{ m_Undo, m_Document,
            [this](const std::string& Name, std::wstring& Dest) -> std::string
            {
                if (!m_Document.m_pDescriptor) return "nothing loaded";
                auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
                if (parts_panel::IsParts(Desc.m_ImportAsset))
                {
                    if (!Name.empty()) return "this model has its parts file already; PartsText without -Name replaces its text (one Undo puts it back)";
                    Dest = PartsFilePath(Desc); return {};
                }
                if (!Desc.m_ImportAsset.empty()) return "this model is imported from a file that is not a parts file";
                if (!parts_text::GoodName(Name)) return "this model has no parts file yet, so it needs -Name: letters, digits and _";
                Dest = (std::filesystem::path(xresource_editor::g_LibMgr.m_ProjectPath) / m_PartsFolder / (parts_text::Wide(Name) + L".xparts")).wstring();
                std::error_code Ec;
                if (std::filesystem::exists(Dest, Ec)) return "a parts file of that name is there already; take another -Name";
                return {};
            },
            [this](const std::wstring& Dest) -> std::string
            {
                auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
                if (!parts_panel::IsParts(Desc.m_ImportAsset))
                {   // a new model: it is made from the file from now on (the path as the descriptor keeps it: from the project's folder, as Assets\Parts\stool.xparts)
                    std::error_code Ec;
                    Desc.m_ImportAsset = std::filesystem::relative(Dest, xresource_editor::g_LibMgr.m_ProjectPath, Ec).wstring();
                }
                m_Edit.m_bCompile = true;       // the model is made at once, as after an edit
                m_bRecenterOnReload = true;     // ... and seen whole: a stool in place of a workbench was a small thing in the picture
                return {};
            },
            [](const std::string& Typed) { return InProject(Typed); },
            [this] { m_Edit.m_bCompile = true; m_bRecenterOnReload = true; } };
        xeditor::lambda_query_cmd m_PartsTextInfo{ m_Undo, "PartsTextInfo", "What the last PartsText that worked said: where the text went and what the checks say about it. Usage: PartsTextInfo", [this]() -> std::string
        { return "PartsTextInfo: " + (m_PartsText.m_Last.empty() ? std::string("no text was put in yet") : m_PartsText.m_Last); } };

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
        void KeepPartsFile() noexcept
        {
            m_KeptFrame = ImGui::GetFrameCount();
            TakeUpCompile();
            if (!m_Document.m_pDescriptor) return;
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) { m_Parts.m_bLive = false; return; }
            m_Parts.Sync(PartsFilePath(Desc));
            if (Desc.m_bMergeAllMeshes && Desc.m_AllMeshesDetails.m_Name.empty() && m_Parts.m_Why.empty() && !m_Parts.m_Source.m_Name.empty())
            {   // a model just made from a parts file: the final mesh takes the file's own name, so it compiles without one more thing to type
                Desc.m_AllMeshesDetails.m_Name = m_Parts.m_Source.m_Name;
                m_Document.m_bDirty = true;
            }
            if (m_Parts.ApplyMaterials(Desc, &FindProjectMaterial)) { m_Document.m_bDirty = true; (void)m_Undo.Query("Compile"); }     // the model is made again with the material the file names
            m_Parts.Follow(Desc);
            if (m_Parts.WantsCompile(Desc)) (void)m_Undo.Query("Compile");     // the sliders stand somewhere else than the compiled model and nobody holds one
        }
        void DrawPartsParameters() noexcept
        {
            if (!m_Document.m_pDescriptor) return;
            auto& Desc = static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor);
            if (!parts_panel::IsParts(Desc.m_ImportAsset)) return;
            m_Parts.Sync(PartsFilePath(Desc));
            const auto Change = m_Parts.Draw(Desc, [this] { return m_Document.Snapshot(); });
            m_Parts.DrawMaterialNotes();
            if (Change != parts_panel::change::none) AfterPartsChange(Change);
            // (after the sliders: AfterPartsChange may have put the descriptor back, and Desc is not valid past that)
            if (m_Document.m_pDescriptor)
                if (const auto Run = m_Parts.DrawLamps(static_cast<xgeom_static::descriptor&>(*m_Document.m_pDescriptor)); !Run.empty())
                {
                    for (auto& Line : Run) xeditor::LogConsole(Line, xeditor::log_source::User);
                    if (Run.size() == 1) { if (auto Err = m_Undo.Execute(Run[0]); !Err.empty()) xeditor::NotifyToast(Err); }
                    else if (!xeditor::RunGroup(m_Undo, "Lamp", Run)) xeditor::NotifyToast("the lamp could not be changed: the console says why");
                }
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
        }       // the compile starts with KeepPartsFile (WantsCompile), as it does after an undo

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
            SetModelLamps(m_Preview.m_Settings);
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
            DrawFailedCompileBanner(Min, Avail);
        }

        // The same thing a Picture says, for the person at the window: the model drawn here is the last one that compiled, and when the
        // compile after it failed that is NOT the file as it stands. A red band over the top of the preview says so. (Asked a few times a
        // second, not every frame: the answer is made from the compile's log.)
        void DrawFailedCompileBanner(ImVec2 Min, ImVec2 Avail) noexcept
        {
            if (++m_FailedBannerTick >= 20 || m_FailedBannerTick < 0)
            {
                m_FailedBannerTick = 0;
                m_FailedBanner = FailedCompileNote().empty() ? std::string() : std::string("THE LAST COMPILE FAILED: this is the model of an older compile, not the file as it is now. The Log says why.");
            }
            if (m_FailedBanner.empty()) return;
            auto& DL = *ImGui::GetWindowDrawList();
            // as many lines as the window's width asks for: in a narrow window the sentence goes on below, it is not cut
            const float Wrap = std::max(Avail.x - 16.0f, 40.0f);
            const float H = ImGui::CalcTextSize(m_FailedBanner.c_str(), nullptr, false, Wrap).y + 12.0f;
            DL.AddRectFilled(Min, ImVec2(Min.x + Avail.x, Min.y + H), IM_COL32(170, 30, 30, 235));
            DL.PushClipRect(Min, ImVec2(Min.x + Avail.x, Min.y + H), true);
            DL.AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(Min.x + 8.0f, Min.y + 6.0f), IM_COL32(255, 255, 255, 255), m_FailedBanner.c_str(), nullptr, Wrap);
            DL.PopClipRect();
        }
        int         m_FailedBannerTick = -1;
        std::string m_FailedBanner;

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
