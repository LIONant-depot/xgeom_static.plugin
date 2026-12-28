#ifndef XGEOM_STATIC_DESCRIPTOR_H
#define XGEOM_STATIC_DESCRIPTOR_H
#pragma once

#include "plugins/xmaterial_instance.plugin/source/xmaterial_instance_xgpu_rsc_loader.h"
#include "plugins/xmaterial_instance.plugin/source/xmaterial_instance_import.h"
#include "xgeom_static_details.h"
#include "xgeom_static.h"                  // gi_mode

namespace xgeom_static
{
    // While this should be just a type... it also happens to be an instance... the instance of the static_geom_plugin
    // So while generating the type guid we must treat it as an instance.
    inline static constexpr auto    resource_type_guid_v = xresource::type_guid(xresource::guid_generator::Instance64FromString("GeomStatic"));
    static constexpr wchar_t        mesh_filter_v[] = L"Mesh\0 *.fbx; *.obj; *.blend; *.gltf; *.glb; *.xparts; *.xraw\0Any Thing\0 *.*\0";

    static constexpr auto gi_mode_v = std::array
    { xproperty::settings::enum_item("OFF",                 gi_mode::OFF,                "No GI: no surfels are baked, the mesh is lit by the probes and the sky only.")
    , xproperty::settings::enum_item("RECEIVE",             gi_mode::RECEIVE,            "The mesh's surfels are lit, but the rays of the GI do not see it: it neither occludes nor colors its neighbors (small props).")
    , xproperty::settings::enum_item("RECEIVE_AND_BOUNCE",  gi_mode::RECEIVE_AND_BOUNCE, "The mesh is lit and bounces its light: the rays of every mesh see it (walls, floors, big objects).")
    };

    // How the GI reaches the pixels between the vertices: the surfels' light is read at the vertices and interpolated, so a mesh with
    // vertices far apart gets them added where they are sparser than the surfels
    enum class gi_density : std::uint8_t { AS_AUTHORED, SPLIT_TRIANGLES };
    static constexpr auto gi_density_v = std::array
    { xproperty::settings::enum_item("SPLIT_TRIANGLES", gi_density::SPLIT_TRIANGLES, "Triangles with an edge longer than the surfel size are split (their neighbors too: no cracks) until every surfel has vertices to paint.")
    , xproperty::settings::enum_item("AS_AUTHORED",     gi_density::AS_AUTHORED,     "The vertices as authored: a big triangle reads the GI at its corners only.")
    };

    struct gi_settings
    {
        gi_mode             m_Mode          = gi_mode::OFF;                 // opt-in: a mesh at a wrong scale (cm) would ask the bake for millions of surfels
        gi_density          m_Density       = gi_density::AS_AUTHORED;
        float               m_SurfelSize    = 0.5f;         // the radius of a surfel, mesh units (its parents are 3x)
        bool                m_bLeakProtection = false;      // walls cut the reads (xlionrender::gi::surfel_mesh::m_bLeakProtection)
        bool                m_bPatchDefects   = false;      // a surfel for each piece of surface no surfel serves (the compile log lists them)
        XPROPERTY_DEF
        ( "gi_settings", gi_settings
        , obj_member<"Mode",        &gi_settings::m_Mode, member_enum_span<gi_mode_v>, member_help<"The GI this mesh takes part in">>
        , obj_member<"Density",     &gi_settings::m_Density, member_enum_span<gi_density_v>, member_help<"Where the GI is read: at the vertices as authored, or at vertices added where they are sparser than the surfels">>
        , obj_member<"SurfelSize",  &gi_settings::m_SurfelSize, member_ui<float>::drag_bar<0.01f, 0.05f, 10.0f>, member_help<"The radius of a GI surfel (mesh units, after the PreTranslation): smaller is finer light and more surfels to update">>
        , obj_member<"PatchDefects", &gi_settings::m_bPatchDefects, member_help<"Thin faces beside other geometry (a strip of ceiling between a beam and a wall, a frame's narrow face) that no surfel serves are defects of the model: the compile log lists them (fix the model there). On: each gets a surfel of its own (the COVERAGE view shows them yellow); off: they read no GI there (magenta)">>
        , obj_member<"LeakProtection", &gi_settings::m_bLeakProtection, member_help<"Light does not leak through walls: where a wall crosses the GI's read grid the surface on each side reads only what it sees, and the GI's rays read through the same grid (not the hit triangle's corners: a floor under a wall had corners in both rooms). Costs compile time and some GI time; off for props that have no walls">>
        )
    };
    XPROPERTY_REG(gi_settings)

    // Hard-surface shading: face-area weighted normals, so a low-poly
    // machined part shades flat on its big faces and the chamfers take the curvature - without the author knowing about weighted normals
    struct hard_surface
    {
        bool                m_bWeightedNormals = false;     // off: the file's normals as they are
        float               m_SharpAngle       = 50.0f;     // degrees: faces further apart than this keep a hard edge
        bool                m_bBakeMasks       = false;     // the wear masks into the vertex colour (R AO, G cavity, B height; A 1)
        float               m_MaskAORadius     = 0.3f;      // meters (after the PreTranslation)
        float               m_MaskCavityRadius = 0.04f;     // meters
        bool                m_bMaskTexture     = false;     // BakeMasks into a texture (UV0) instead of the vertex colour
        int                 m_MaskTextureSize  = 0;         // texels a side; 0: by the size (512 under 1 m, 1024 under 4 m, 2048)
        float               m_GrimeRunLength   = 0.25f;     // meters: semantic grime runs below tagged parts (A of the masks); 0 off
        XPROPERTY_DEF
        ( "hard_surface", hard_surface
        , obj_member<"WeightedNormals", &hard_surface::m_bWeightedNormals, member_help<"Replace the file's normals by face-area weighted normals: at each corner the normals of the faces around it (within SharpAngle) are averaged by their area, so big flat faces stay flat and the narrow chamfers between them take the curve (a machined look on low poly). Off: the file's normals. Leave it off when the model's normal map was baked against its own normals">>
        , obj_member<"SharpAngle", &hard_surface::m_SharpAngle, member_ui<float>::drag_bar<0.5f, 1.0f, 180.0f>, member_help<"Degrees: two faces meeting at more than this angle keep a hard edge (with WeightedNormals on)">>
        , obj_member<"BakeMasks", &hard_surface::m_bBakeMasks, member_help<"Bake the wear masks into the vertex colour, for the material's wear nodes (Input: Vertex Variants, Color): R ambient occlusion over MaskAORadius (1 open, 0 enclosed), G cavity (the same over MaskCavityRadius: crevices, where dirt and rust gather), B the height within the geometry's bounds (0 bottom, 1 top: floor splash). Replaces the file's vertex colours. Off: no colour stream">>
        , obj_member<"MaskAORadius", &hard_surface::m_MaskAORadius, member_ui<float>::drag_bar<0.01f, 0.01f, 10.0f>, member_help<"Meters: how far the AO mask looks for occluders">>
        , obj_member<"MaskCavityRadius", &hard_surface::m_MaskCavityRadius, member_ui<float>::drag_bar<0.005f, 0.002f, 1.0f>, member_help<"Meters: how far the cavity mask looks (small: only tight crevices and corners)">>
        , obj_member<"MaskTexture", &hard_surface::m_bMaskTexture, member_help<"With BakeMasks: bake the masks into a texture over the model's UV0 (a virtual Texture this geometry owns, '<name> (Wear Masks)': R AO, G cavity, B height) instead of the vertex colour - far finer on low poly. The UVs must not overlap (otherwise the per-vertex bake, with a warning). The bake is cached: only a change of the geometry or of these settings bakes again. Read it in a material with a Sampler 2D + Texture node">>
        , obj_member<"MaskTextureSize", &hard_surface::m_MaskTextureSize, member_help<"Texels a side of the mask texture; 0: by the model's size (512 under 1 m, 1024 under 4 m, 2048 above)">>
        , obj_member<"GrimeRunLength", &hard_surface::m_GrimeRunLength, member_ui<float>::drag_bar<0.01f, 0.0f, 5.0f>, member_help<"Meters. Semantic grime in the masks' A channel (with BakeMasks): every part whose mesh is named like a fastener or a fitting (bolt, nut, rivet, screw, weld, flange, fitting, valve) gets a rust bleed ring and a grime run below it that fades over this length. A is 1 where clean (the Input: Wear Masks node's Runs output is 1 - A). 0: off">>
        )
    };
    XPROPERTY_REG(hard_surface)

    // What the compile checks and reports (the STATS line of the compile log, read by the smoke art gate)
    struct checks
    {
        xmath::fvec3        m_ExpectedSize     = xmath::fvec3::fromZero();     // meters, after the PreTranslation; 0 = not checked
        float               m_SizeToleranceMM  = 5.0f;
        std::uint32_t       m_MaxTriangles     = 0;         // LOD 0, the whole geometry; 0 = no budget
        XPROPERTY_DEF
        ( "checks", checks
        , obj_member<"ExpectedSize", &checks::m_ExpectedSize, member_help<"The size the model must have (meters, the bounding box after the PreTranslation). A box off by more than SizeToleranceMM on any axis is a compile warning (props define collision). 0: not checked">>
        , obj_member<"SizeToleranceMM", &checks::m_SizeToleranceMM, member_help<"Millimeters the bounding box may differ from ExpectedSize">>
        , obj_member<"MaxTriangles", &checks::m_MaxTriangles, member_help<"The triangle budget (LOD 0, the whole geometry): over it is a compile warning. 0: no budget">>
        )
    };
    XPROPERTY_REG(checks)

    struct lod
    {
        float               m_LODReduction  = 0.7f;
        float               m_ScreenArea    = 1;            // in pixels
        XPROPERTY_DEF
        ( "lod", lod
        , obj_member<"LODReduction",    &lod::m_LODReduction, member_help<"Reduction factor applied to geometry complexity for this LOD level (0.0-1.0)">>
        , obj_member<"ScreenArea",      &lod::m_ScreenArea, member_help<"Screen area coverage in pixels for this LOD level (used for LOD switching)">>
        )
    };
    XPROPERTY_REG(lod)

    struct pre_transform
    {
        xmath::fvec3        m_Scale         = xmath::fvec3::fromOne();
        xmath::fvec3        m_Rotation      = xmath::fvec3::fromZero();
        xmath::fvec3        m_Translation   = xmath::fvec3::fromZero();
        bool                m_EditorLockScale = true;       // editor only: the Scale lock toggle (editing one axis scales all three)
        bool                m_bAutoUnits    = false;        // the units of the source to meters, before Scale: on for a new descriptor (SetupNew), off for one from before it (its Scale is the user's)

        XPROPERTY_DEF
        ( "preTransform", pre_transform
        , obj_member<"AutoUnits",   &pre_transform::m_bAutoUnits, member_help<"Scale the source to meters (the engine's unit) before the Scale below: by the units the file says (FBX UnitScaleFactor; glTF is in meters), or for a file without units (OBJ) a guess from its size (a model too large for meters is in cm). The compile log says what it detected and applied. Off: the Scale alone">>
        , obj_scope<"Scale", xproperty::settings::vector3_group, member_help<"Scaling factor applied to the geometry before import">
            , obj_member<"X", &xmath::LockedScaleAxis<pre_transform, &pre_transform::m_Scale, &pre_transform::m_EditorLockScale, 0>>
            , obj_member<"Y", &xmath::LockedScaleAxis<pre_transform, &pre_transform::m_Scale, &pre_transform::m_EditorLockScale, 1>>
            , obj_member<"Z", &xmath::LockedScaleAxis<pre_transform, &pre_transform::m_Scale, &pre_transform::m_EditorLockScale, 2>>
            >
        , obj_member<"EditorLockScale", &pre_transform::m_EditorLockScale, member_flags<flags::DONT_SHOW>>
        , obj_member<"Rotation",    &pre_transform::m_Rotation, member_help<"Rotation (in degrees) applied to the geometry before import">>
        , obj_member<"Translation", &pre_transform::m_Translation, member_help<"Position offset applied to the geometry before import">>
        )
    };
    XPROPERTY_REG(pre_transform)

    struct mesh_details
    {
        std::string                 m_Name = {};
        std::vector<lod>            m_LODs = {};
        bool                        m_bGenerateLODs = true;     // (LODs empty: an automatic chain, each half the previous one)
        float                       m_DropPartSize  = 0.0f;     // meters: LOD 1 drops whole parts under it, each LOD after twice that; 0 off

        XPROPERTY_DEF
        ( "mesh_details", mesh_details
        , obj_member<"Name", &mesh_details::m_Name, member_help<"Name of the mesh">>
        , obj_member<"LODs", &mesh_details::m_LODs, member_help<"Level of Detail settings for this mesh: lower LODs are simpler for distant rendering. Empty: made automatically (see GenerateLODs)">>
        , obj_member<"GenerateLODs", &mesh_details::m_bGenerateLODs, member_help<"With no LODs listed, the compiler makes them: up to 4, each half the previous one's triangles. Off: no LODs">>
        , obj_member<"DropPartSize", &mesh_details::m_DropPartSize, member_help<"Meters. Each LOD first drops whole parts (pieces not connected to the rest: bolts, rivets, small fittings) whose size is under DropPartSize at LOD 1, twice that at LOD 2 and so on, then simplifies what is left: small parts vanish cleanly instead of melting into the surface. 0: off (simplify only)">>
        )
    };
    XPROPERTY_REG(mesh_details)

    using node_path = std::string;

    struct ungroup_mesh
    {
        node_path                   m_NodePath;         // The list of nodes that took to arrive to the mesh
        std::string                 m_MeshName;         // The actual mesh name
        mesh_details                m_MeshDetails;

        XPROPERTY_DEF
        ( "ungroup_mesh", ungroup_mesh
        , obj_member<"Node Path", &ungroup_mesh::m_NodePath, member_flags< flags::SHOW_READONLY>, member_help<"Path to the node containing this mesh (read-only, shows where it came from)">>
        , obj_member<"Mesh Name", &ungroup_mesh::m_MeshName, member_flags< flags::SHOW_READONLY>, member_help<"Name of the mesh (read-only)">>
        , obj_member<"Mesh Details", &ungroup_mesh::m_MeshDetails, member_ui_open<true>, member_help<"Edit LOD settings for this ungrouped mesh">>
        )
    };
    XPROPERTY_REG(ungroup_mesh)

    struct merge_group
    {
        std::string                 m_Name;
        std::vector<node_path>      m_NodePathList;
        mesh_details                m_MeshDetails;

        XPROPERTY_DEF
        ( "merge_group", merge_group
        , obj_member<"Name", &merge_group::m_Name, member_help<"Name for this merge group (will become the mesh name)">>
        , obj_member<"Node Path List", &merge_group::m_NodePathList, member_flags< flags::SHOW_READONLY>, member_help<"List of node paths included in this group (read-only)">>
        , obj_member<"Mesh Details", &merge_group::m_MeshDetails, member_help<"LOD settings and name for the merged mesh">>
        )
    };
    XPROPERTY_REG(merge_group)

    struct delete_entry
    {
        node_path                   m_NodePath;
        std::string                 m_MeshName;

        XPROPERTY_DEF
        ( "delete_entry", delete_entry
        , obj_member<"Node Path", &delete_entry::m_NodePath, member_flags< flags::SHOW_READONLY>, member_help<"Path to the node being deleted (empty means all meshes under this node)">>
        , obj_member<"Mesh Name", &delete_entry::m_MeshName, member_flags< flags::SHOW_READONLY>, member_help<"Specific mesh name to delete (empty means all meshes under the node)">>
        )
    };
    XPROPERTY_REG(delete_entry)

    // A parameter of a parts file (.xparts) set to something else than the file's own value: what the editor's sliders save.
    // Only the changed ones are kept, by name; a name the file no longer has is skipped by the compiler with a warning.
    struct parts_param
    {
        std::string                 m_Name;
        float                       m_Value     = 0;

        XPROPERTY_DEF
        ( "parts_param", parts_param
        , obj_member<"Name",  &parts_param::m_Name,  member_help<"The parameter's name in the parts file">>
        , obj_member<"Value", &parts_param::m_Value, member_help<"Its value for this model (the file's own value is used when it is not listed)">>
        )
    };
    XPROPERTY_REG(parts_param)

    // A material of a parts file that names one of the project's own material instances (the file's Material record, Path column):
    // the name the editor last put on the model's slot for it. The slot follows the file when the file names another one; a
    // material picked by hand on the slot stays until then.
    struct parts_material
    {
        std::string                 m_Name;
        std::string                 m_Path;

        XPROPERTY_DEF
        ( "parts_material", parts_material
        , obj_member<"Name", &parts_material::m_Name, member_help<"The material's name in the parts file">>
        , obj_member<"Path", &parts_material::m_Path, member_help<"The name of the project's material instance the parts file asked for, as it was last put on the slot">>
        )
    };
    XPROPERTY_REG(parts_material)

    // A material of the source file, addressed by its name ("MaterialDetailsList[G:key]/...", key = NameKey(name), xproperty::keyed_vector): the instance
    // assigned to it stays with it when the source file adds, removes or reorders its materials
    struct material_details
    {
        std::uint64_t               m_Key       = 0;            // NameKey(m_Name): its address (the path's; written by its Name)
        std::string                 m_Name;
        int                         m_RefCount  = 0;
        xrsc::material_instance_ref m_Instance  = {};           // saved here; the MaterialInstance list (by place) is what the editor shows and edits

        static std::uint64_t NameKey( std::string_view Name ) noexcept { return xmaterial_instance::import::MaterialKey(Name); }

        XPROPERTY_DEF
        ( "material_details", material_details
        , obj_member<"Name", +[](material_details& O, bool bRead, std::string& V) { if (bRead) V = O.m_Name; else { O.m_Name = V; O.m_Key = NameKey(V); } }
            , member_flags< flags::SHOW_READONLY>, member_help<"Name of the material (read-only)">>
        , obj_member<"RefCount", &material_details::m_RefCount, member_flags< flags::SHOW_READONLY>, member_help<"Number of times this material is used in the current descriptor configuration (read-only)">>
        , obj_member<"Instance", &material_details::m_Instance, member_flags< flags::DONT_SHOW>, member_help<"The material instance assigned to this material (saved here; edited in the MaterialInstance list)">>
        )
    };
    XPROPERTY_REG(material_details)

    //------------------------------------------------------------------------------------------------
    // HELPFUL FUNCTIONS
    //------------------------------------------------------------------------------------------------

    inline
    std::vector<std::string> SplitNodePath(std::string_view path) noexcept
    {
        std::vector<std::string> parts;
        std::string token;
        for (char c : path)
        {
            if (c == '/')
            {
                parts.push_back(std::move(token));
                token.clear();
            }
            else
            {
                token += c;
            }
        }
        if (!token.empty()) parts.push_back(std::move(token));
        return parts;
    }

    inline
    bool IsNodePrefixOf(std::string_view prefix, std::string_view full) noexcept
    {
        if (prefix.empty() && full.empty()) return true;
        if (prefix.empty()) return true;
        if (full.empty()) return false;
        if (!full.starts_with(prefix)) return false;
        size_t len = prefix.size();
        return len == full.size() || full[len] == '/';
    }

    inline
    std::string NodePathToString(const node_path& nodepath) noexcept
    {
        return nodepath;
    }

    //------------------------------------------------------------------------------------------------
    // DESCRIPTOR
    //------------------------------------------------------------------------------------------------
    struct descriptor : xresource_pipeline::descriptor::base
    {
        using parent = xresource_pipeline::descriptor::base;

        void SetupFromSource(std::string_view FileName) override
        {
        }

        std::string SuggestedName() const noexcept override { return NameOfFile(m_ImportAsset); }

        void SetupNew() noexcept override
        {
            m_PreTranslation.m_bAutoUnits = true;
        }

        void Validate(std::vector<std::string>& Errors) const noexcept override
        {
            //
            // Make sure tha the user has enter a file to import
            //
            if ( m_ImportAsset.empty() )
            {
                Errors.push_back(std::format("You have forgotten to fill the ImportMesh field which is required"));
            }

            //
            // Make sure all the group have valid names
            //
            if ( m_bMergeAllMeshes == false )
            {
                std::vector<std::string> Names;

                for( auto& Group : m_MergeGroupList)
                {
                    if ( Group.m_MeshDetails.m_Name.empty() )
                    {
                        Errors.push_back(std::format("Please enter tha valid MESH name for merge group {}", Group.m_MeshDetails.m_Name));
                    }
                }

                // Make sure group don't repeat mesh names
                for ( int i=0; i< m_MergeGroupList.size(); ++i )
                {
                    Names.push_back(m_MergeGroupList[i].m_MeshDetails.m_Name);

                    for (int j = i+1; j < m_MergeGroupList.size(); ++j)
                    {
                        if (m_MergeGroupList[i].m_MeshDetails.m_Name == m_MergeGroupList[j].m_MeshDetails.m_Name )
                        {
                            Errors.push_back(std::format("Please keep your mesh names unique because group {} and group {} are using {} as their mesh names", m_MergeGroupList[i].m_Name, m_MergeGroupList[j].m_Name, m_MergeGroupList[j].m_MeshDetails.m_Name));
                        }
                    }
                }

                // Double check the ungroup meshes: each needs a mesh name (the compiler renames the mesh to it); repeated names are found below, with all
                // the others (sorted: this runs every frame, and an import can have thousands of meshes)
                std::size_t nUnnamed = 0;
                for ( int i=0; i<m_UngroupMeshList.size(); i++)
                {
                    if (m_UngroupMeshList[i].m_MeshDetails.m_Name.empty())
                    {
                        if (nUnnamed++ == 0) Errors.push_back(std::format("Please enter a valid MESH name for ungroup mesh {}", m_UngroupMeshList[i].m_MeshName));
                        continue;
                    }
                    Names.push_back(m_UngroupMeshList[i].m_MeshDetails.m_Name);
                }
                if (nUnnamed > 1) Errors.push_back(std::format("{} more ungroup meshes have no MESH name", nUnnamed - 1));

                // Group names together
                std::sort(Names.begin(), Names.end());

                // Finally for a global name collision check
                for (std::size_t i = 0; i + 1 < Names.size(); i++)
                {
                    int iCollisions = 0;
                    for ( std::size_t j=i+1; j < Names.size() && Names[i] == Names[j]; j++ ) iCollisions++;

                    if (iCollisions)
                    {
                        Errors.push_back(std::format("Cross referencing names I found {} collisions with mesh name {}", iCollisions, Names[i]));
                        i += iCollisions;
                    }
                }
            }
            else
            {
                if ( m_AllMeshesDetails.m_Name.empty())
                {
                    Errors.push_back(std::format("You have forgotten to enter the name of the final mesh"));
                }
            }

            m_ImportMaterials.Validate(Errors);

        }

        int findMaterial(std::string_view Name)
        {
            for (auto& E : m_MaterialDetailsList)
                if (E.m_Name == Name) return static_cast<int>(&E - m_MaterialDetailsList.data());
            return -1;
        }

        bool isNodeInGroup(const node_path& nodepath) const
        {
            for (const auto& mg : m_MergeGroupList)
            {
                for (const auto& n : mg.m_NodePathList)
                {
                    if (IsNodePrefixOf(n, nodepath))
                        return true;
                }
            }
            return false;
        }

        bool isNodeInDeleteList(const node_path& nodepath) const
        {
            for (const auto& e : m_DeleteEntryList)
            {
                if (!e.m_MeshName.empty()) continue;
                if (IsNodePrefixOf(e.m_NodePath, nodepath))
                    return true;
            }
            return false;
        }

        bool isMeshInDeleteList(const node_path& nodepath, std::string_view MeshName) const
        {
            for (const auto& e : m_DeleteEntryList)
            {
                if (e.m_MeshName.empty())
                {
                    if (IsNodePrefixOf(e.m_NodePath, nodepath))
                        return true;
                }
                else
                {
                    if (e.m_NodePath == nodepath && e.m_MeshName == MeshName)
                        return true;
                }
            }
            return false;
        }

        std::pair<merge_group*, int> findMergeGroupFromNode(const node_path& nodepath)
        {
            for (auto& mg : m_MergeGroupList)
            {
                for (int i = 0; i < mg.m_NodePathList.size(); ++i)
                {
                    if (mg.m_NodePathList[i] == nodepath)
                    {
                        return { &mg, i };
                    }
                }
            }
            return {};
        }

        int findUngroupMesh(const node_path& nodepath, std::string_view MeshName) const
        {
            for (int i = 0; i < m_UngroupMeshList.size(); ++i)
            {
                if (m_UngroupMeshList[i].m_NodePath == nodepath && m_UngroupMeshList[i].m_MeshName == MeshName)
                    return i;
            }
            return -1;
        }

        void AddNodeInGroupList(merge_group& Group, const node_path& nodepath)
        {
            //
            // Make sure to remove it from any other group first
            //
            for (auto& g : m_MergeGroupList)
            {
                for (int i = 0; i < g.m_NodePathList.size(); ++i)
                {
                    if (g.m_NodePathList[i] == nodepath)
                    {
                        g.m_NodePathList.erase(g.m_NodePathList.begin() + i);
                        --i;
                    }
                }
            }

            //
            // Make sure that any meshes inside the ungroup section are removed
            //
            RemoveAllNodeMeshesFromUngroupList(nodepath);

            //
            // Add entry into new group
            //
            Group.m_NodePathList.push_back(nodepath);
        }

        void RemoveNodeFromGroup(merge_group& Group, int iNode, const details& Details)
        {
            //
            // Add meshes into unorder group
            //
            auto vecPath = SplitNodePath(Group.m_NodePathList[iNode]);
            auto DetailPair = Details.findNode(vecPath);
            assert(DetailPair.first);

            std::function<void(const details::node&, const node_path&)> Recursize = [&](const details::node& Node, const node_path& cpath)
            {
                // If this node is mark as deleted then we should skip everything...
                if (isNodeInDeleteList(cpath))
                    return;

                // Add all the meshes
                for (auto idx : Node.m_MeshList)
                {
                    m_UngroupMeshList.push_back({ cpath, Details.m_MeshList[idx].m_Name });
                }

                // Include children
                for (auto& c : Node.m_Children)
                {
                    node_path new_cpath = cpath.empty() ? c.m_Name : cpath + "/" + c.m_Name;
                    Recursize(c, new_cpath);
                }
            };
            Recursize(*DetailPair.first, Group.m_NodePathList[iNode]);

            //
            // Remove the Node from the actual group
            //
            Group.m_NodePathList.erase(Group.m_NodePathList.begin() + iNode);
        }

        void RemoveAllNodeMeshesFromUngroupList(const node_path& nodepath)
        {
            for (int i = 0; i < m_UngroupMeshList.size(); ++i)
            {
                if (IsNodePrefixOf(nodepath, m_UngroupMeshList[i].m_NodePath))
                {
                    m_UngroupMeshList.erase(m_UngroupMeshList.begin() + i);
                    --i;
                }
            }
        }

        void AddAllNodeMeshesToUngroupList(const node_path& nodepath, const details& Details)
        {
            //
            // Add meshes into unorder group
            //
            auto vecPath = SplitNodePath(nodepath);
            auto Pair = Details.findNode(vecPath);
            assert(Pair.first);

            std::function<void(const details::node&, const node_path&)> Recursize = [&](const details::node& Node, const node_path& cpath)
            {
                // Add all the meshes
                for (auto idx : Node.m_MeshList)
                {
                    m_UngroupMeshList.push_back({ cpath, Details.m_MeshList[idx].m_Name });
                }

                // Include children
                for (auto& c : Node.m_Children)
                {
                    node_path new_cpath = cpath.empty() ? c.m_Name : cpath + "/" + c.m_Name;
                    Recursize(c, new_cpath);
                }
            };
            Recursize(*Pair.first, nodepath);
        }

        void AddNodeInDeleteList(const node_path& nodepath, const details& Details)
        {
            auto Pair = findMergeGroupFromNode(nodepath);

            // If it is in a group remove it!
            if (Pair.first) RemoveNodeFromGroup(*Pair.first, Pair.second, Details);
            RemoveAllNodeMeshesFromUngroupList(nodepath);

            // Make sure it does not exists in the DeleteList
            if (isNodeInDeleteList(nodepath))
                return;

            // OK simply add it
            m_DeleteEntryList.push_back({ nodepath });

            //
            // Recompute the material references
            //
            RecomputeMaterialReferences(Details);
        }

        void RemoveNodeFromDeleteList(const node_path& nodepath, const details& Details)
        {
            //
            // Remove the Node from the undeleted list
            //
            for (int i = 0; i < m_DeleteEntryList.size(); ++i)
            {
                auto& t = m_DeleteEntryList[i];
                if (t.m_MeshName.empty() && t.m_NodePath == nodepath)
                {
                    m_DeleteEntryList.erase(m_DeleteEntryList.begin() + i);
                    --i;
                }
            }

            //
            // Re-add all the Node meshes to the ungroup-list
            //
            if (!isNodeInGroup(nodepath))
            {
                AddAllNodeMeshesToUngroupList(nodepath, Details);
            }

            //
            // Recompute the material references
            //
            RecomputeMaterialReferences(Details);
        }

        void RecomputeMaterialReferences(const details& Details)
        {
            // clear out all the references
            for (auto& m : m_MaterialDetailsList) m.m_RefCount = 0;

            // Start adding references...
            std::function<void(const details::node&, const node_path&)> Recursize = [&](const details::node& Node, const node_path& cpath)
                {
                    // If this node is mark as deleted then we should skip everything...
                    if (isNodeInDeleteList(cpath))
                        return;

                    // Add all the meshes
                    for (auto idx : Node.m_MeshList)
                    {
                        for (auto MatIdx : Details.m_MeshList[idx].m_MaterialList)
                        {
                            auto Index = findMaterial(Details.m_MaterialList[MatIdx]);
                            m_MaterialDetailsList[Index].m_RefCount++;
                        }
                    }

                    // Include children
                    for (auto& c : Node.m_Children)
                    {
                        node_path new_cpath = cpath.empty() ? c.m_Name : cpath + "/" + c.m_Name;
                        Recursize(c, new_cpath);
                    }
                };
            Recursize(Details.m_RootNode, Details.m_RootNode.m_Name);
        }


        inline std::vector<std::string> MergeWithDetails(xgeom_static::details& Details, xresource::instance_guid Owner);

        // The material slots with the import on take the imported instances, see xmaterial_instance::import::SyncSlots
        bool SyncMaterialSlots(xresource::instance_guid Owner) noexcept
        {
            std::vector<std::string> Names;
            for (auto& M : m_MaterialDetailsList) Names.push_back(M.m_Name);
            return xmaterial_instance::import::SyncSlots(m_ImportMaterials, Owner, Names, m_MaterialInstRefList);
        }

        std::wstring                                m_ImportAsset           = {};
        pre_transform                               m_PreTranslation        = {};
        bool                                        m_bMergeAllMeshes       = true;
        mesh_details                                m_AllMeshesDetails      = {};
        xproperty::keyed_vector<material_details, &material_details::m_Key> m_MaterialDetailsList = {};     // by material name
        std::vector<xrsc::material_instance_ref>    m_MaterialInstRefList   = {};       // per material, by place: what the editor and the import edit (not saved: each entry keeps its own)

        // Saved: each material keeps its instance (m_MaterialInstRefList by place is copied in). Read: back into m_MaterialInstRefList - a file of the old
        // form kept them there, by place, and its materials by place too: they pair as they are
        xerr Serialize(bool isReading, std::wstring_view FileName, xproperty::settings::context& Context) noexcept override
        {
            if (not isReading)
            {
                xmaterial_instance::import::SlotsToMaterials(m_MaterialDetailsList, m_MaterialInstRefList);
                return xresource_pipeline::descriptor::base::Serialize(false, FileName, Context);
            }
            m_MaterialInstRefList.clear();
            if (auto Err = xresource_pipeline::descriptor::base::Serialize(true, FileName, Context); Err) return Err;
            xmaterial_instance::import::SlotsFromMaterials(m_MaterialDetailsList, m_MaterialInstRefList);
            return {};
        }
        std::vector<ungroup_mesh>                   m_UngroupMeshList       = {};
        std::vector<merge_group>                    m_MergeGroupList        = {};
        std::vector<delete_entry>                   m_DeleteEntryList       = {};
        gi_settings                                 m_GI                    = {};
        hard_surface                                m_HardSurface           = {};
        checks                                      m_Checks                = {};
        std::vector<parts_param>                    m_PartsParams           = {};       // a parts file's parameters that differ from the file (the sliders)
        std::vector<parts_material>                 m_PartsMaterials        = {};       // a parts file's materials that name a material instance of the project, as last put on their slots
        xmaterial_instance::import::settings        m_ImportMaterials       = {};

        XPROPERTY_VDEF
        ( "GeomStatic", descriptor
            , obj_member<"ImportAsset",         &descriptor::m_ImportAsset, member_ui<std::wstring>::file_dialog<mesh_filter_v, true, 1>, member_help<"Source mesh file to import (FBX or OBJ format)">>
            , obj_member<"PreTranslation",      &descriptor::m_PreTranslation, member_help<"Transform applied to the geometry before processing (scale, rotate, translate)">>
            , obj_member<"bMergeAllMeshes",     &descriptor::m_bMergeAllMeshes, member_help<"When enabled, all meshes are merged into a single mesh; when disabled, use Merge Group List and Ungroup Mesh List to organize">>
            , obj_member<"AllMeshesDetails",    &descriptor::m_AllMeshesDetails, member_ui_open<true>, member_dynamic_flags < +[](const descriptor& O)
            {
                xproperty::flags::type Flags = {};
                Flags.m_bDontShow = !O.m_bMergeAllMeshes;
                return Flags;
            }>
            , member_help<"Settings for the single merged mesh when bMergeAllMeshes is enabled"
            >>
            , obj_member < "Merge Group List", &descriptor::m_MergeGroupList, member_dynamic_flags < +[](const descriptor& O)
            {
                xproperty::flags::type Flags = {};
                Flags.m_bDontShow = O.m_bMergeAllMeshes;
                return Flags;
            }>
            , member_help<"List of mesh groups to merge separately; each group becomes its own mesh with its own LOD settings"
            >>
            , obj_member < "Ungroup Mesh List", &descriptor::m_UngroupMeshList, member_dynamic_flags < +[](const descriptor& O)
            {
                xproperty::flags::type Flags = {};
                Flags.m_bDontShow = O.m_bMergeAllMeshes;
                return Flags;
            }>
            , member_help<"Meshes that are not in any group; these will be imported individually with their original hierarchy preserved"
            >>
            , obj_member<"HardSurface",         &descriptor::m_HardSurface, member_ui_open<true>, member_help<"Shading for hard-surface models (machines, props): weighted normals">>
            , obj_member<"PartsParameters",     &descriptor::m_PartsParams, member_flags<flags::DONT_SHOW>, member_help<"For a parts file (.xparts): the parameters set to something else than the file's own value. Edited with the sliders above the list">>
            , obj_member<"PartsMaterials",      &descriptor::m_PartsMaterials, member_flags<flags::DONT_SHOW>, member_help<"For a parts file (.xparts): the materials that name a material instance of the project, as the editor last put them on the slots">>
            , obj_member<"Checks",              &descriptor::m_Checks, member_help<"Size and triangle budget the compile checks (warnings in the compile log; every compile logs a STATS line)">>
            , obj_member<"GI",                  &descriptor::m_GI, member_ui_open<true>, member_help<"The surfel GI of this geometry: baked here, read by xLIONRender's renderer">>
            , obj_member<"Deleted List",       &descriptor::m_DeleteEntryList,                                     member_help<"List of nodes and meshes marked for deletion; these will not be included in the compiled geometry">>
            , obj_member<"MaterialDetailsList", &descriptor::m_MaterialDetailsList, member_flags<flags::DONT_SHOW>, member_help<"List of materials used by this geometry with usage counts (hidden by default)">>
            , obj_member<"ImportMaterials",     &descriptor::m_ImportMaterials, member_ui_open<true>, member_help<"Import the materials and textures of the model (generated, virtual resources) instead of assigning every material instance by hand">>
            , obj_member<"MaterialInstance",    &descriptor::m_MaterialInstRefList, member_flags<flags::DONT_SAVE>, member_ui_open<true>, member_array_size_readonly<>, member_help<"References to material instances assigned to this geometry">>
        )
    };
    XPROPERTY_VREG(descriptor)

    //--------------------------------------------------------------------------------------

    struct factory final : xresource_pipeline::factory_base
    {
        using xresource_pipeline::factory_base::factory_base;

        std::unique_ptr<xresource_pipeline::descriptor::base> CreateDescriptor(void) const noexcept override
        {
            return std::make_unique<descriptor>();
        };

        xresource::type_guid ResourceTypeGUID(void) const noexcept override
        {
            return resource_type_guid_v;
        }

        const char* ResourceTypeName(void) const noexcept override
        {
            return "GeomStatic";
        }

        const xproperty::type::object& ResourceXPropertyObject(void) const noexcept override
        {
            return *xproperty::getObjectByType<descriptor>();
        }
    };

    inline static factory g_Factory{};

    //--------------------------------------------------------------------------------------
    inline
        std::vector<std::string> descriptor::MergeWithDetails(xgeom_static::details& Details, xresource::instance_guid Owner)
    {
        std::vector<std::string> Messages;

        //------------------------------------------------------------------------------------------
        // Try to remove entries from our list base on the new state of details...
        //------------------------------------------------------------------------------------------

        //
        // Merge with Merge-Group-List
        //
        for (auto& g : m_MergeGroupList)
        {
            for (int i = 0; i < g.m_NodePathList.size(); ++i)
            {
                auto vec = SplitNodePath(g.m_NodePathList[i]);
                if (auto Pair = Details.findNode(vec); Pair.first)
                {
                    // Great we still have the node...
                }
                else
                {
                    Messages.push_back(std::format("WARNING: Failed to find a node [{}] We will have to remove it from the Merge group list", g.m_NodePathList[i]));

                    // We no longer have this node!
                    g.m_NodePathList.erase(g.m_NodePathList.begin() + i);
                    --i;
                }
            }
        }

        //
        // Merge the Ungroup mesh list
        //
        for (int i = 0; i < m_UngroupMeshList.size(); ++i)
        {
            auto vec = SplitNodePath(m_UngroupMeshList[i].m_NodePath);
            if (auto Pair = Details.findMesh(vec, m_UngroupMeshList[i].m_MeshName); Pair.first)
            {
                // Great we still have our mesh!
            }
            else
            {

                // OK can we find if the mesh still exist at all...
                if (int Idx = Details.findMesh(m_UngroupMeshList[i].m_MeshName); Idx == -1)
                {
                    Messages.push_back(std::format("WARNING: Failed to find a mesh [{}] who used to be in this node [{}]. The mesh have been completly removed. We will remove from the ungrouped mesh list."
                        , m_UngroupMeshList[i].m_MeshName, m_UngroupMeshList[i].m_NodePath));
                }
                else
                {
                    Messages.push_back(std::format("WARNING: Failed to find a mesh [{}] who used to be in this node [{}]. We will remove from the ungrouped mesh list."
                        , m_UngroupMeshList[i].m_MeshName, m_UngroupMeshList[i].m_NodePath));
                }

                // Remove it from our list
                m_UngroupMeshList.erase(m_UngroupMeshList.begin() + i);
                --i;
            }
        }

        //
        // Merge Meshes to be deleted...
        //
        for (int i = 0; i < m_DeleteEntryList.size(); ++i)
        {
            // Check the case where we are deleting nodes
            if (not m_DeleteEntryList[i].m_NodePath.empty() && m_DeleteEntryList[i].m_MeshName.empty())
            {
                auto vec = SplitNodePath(m_DeleteEntryList[i].m_NodePath);
                if (auto Pair = Details.findNode(vec); Pair.first)
                {
                    // Great we still have the node
                }
                else
                {
                    Messages.push_back(std::format("WARNING: We not longer found node [{}] we will remove it from the Delte Entry List."
                        , m_DeleteEntryList[i].m_NodePath));

                    // We do not have the node so we will remove it from our list
                    m_DeleteEntryList.erase(m_DeleteEntryList.begin() + i);
                    --i;
                }
            }
            // Check the case where we are deleting meshes
            else if (not m_DeleteEntryList[i].m_NodePath.empty() && not m_DeleteEntryList[i].m_MeshName.empty())
            {
                auto vec = SplitNodePath(m_DeleteEntryList[i].m_NodePath);
                if (auto Pair = Details.findMesh(vec, m_DeleteEntryList[i].m_MeshName); Pair.first)
                {
                    // Great we still have the mesh
                }
                else
                {
                    Messages.push_back(std::format("WARNING: Failed to find a mesh [{}] who used to be in this node [{}]. We will remove from the delete entry list."
                        , m_DeleteEntryList[i].m_MeshName, m_DeleteEntryList[i].m_NodePath));

                    // We do not have the node so we will remove it from our list
                    m_DeleteEntryList.erase(m_DeleteEntryList.begin() + i);
                    --i;
                }
            }
            // Check the case where we are deleteting all the mesh references
            else if (m_DeleteEntryList[i].m_NodePath.empty() && not m_DeleteEntryList[i].m_MeshName.empty())
            {
                if (auto idx = Details.findMesh(m_DeleteEntryList[i].m_MeshName); idx != -1)
                {
                    // Great we still removing all these meshes
                }
                else
                {
                    Messages.push_back(std::format("WARNING: Failed to find a mesh [{}] so We will remove from the delete entry list.", m_DeleteEntryList[i].m_MeshName));

                    // We do not have the node so we will remove it from our list
                    m_DeleteEntryList.erase(m_DeleteEntryList.begin() + i);
                    --i;
                }
            }
            else
            {
                // We should not have such case...
                m_DeleteEntryList.erase(m_DeleteEntryList.begin() + i);
                --i;
            }
        }

        //------------------------------------------------------------------------------------------
        // Try to add any new mesh from details that is currently not in our list of ungroup meshes
        //------------------------------------------------------------------------------------------
        {
            std::function<void(const details::node&, const node_path&)> Recurse = [&](const details::node& Node, const node_path& parent_path)
                {
                    node_path new_path = parent_path.empty() ? Node.m_Name : parent_path + "/" + Node.m_Name;

                    // This path is already part of the group so just skip everything
                    if (findMergeGroupFromNode(new_path).first != nullptr)
                        return;

                    // Add meshes from this node
                    for (auto idx : Node.m_MeshList)
                    {
                        if (findUngroupMesh(new_path, Details.m_MeshList[idx].m_Name) == -1)
                        {
                            // OK we do not have this mesh...
                            // Check if we may have mark it for deletion if not it must be a new mesh
                            if (!isMeshInDeleteList(new_path, Details.m_MeshList[idx].m_Name))
                                m_UngroupMeshList.push_back({ new_path, Details.m_MeshList[idx].m_Name });
                        }
                        else
                        {
                            // We have this mesh alreay... so nothing to do...
                        }
                    }

                    // OK let the children add meshes if they need
                    for (auto& c : Node.m_Children)
                    {
                        Recurse(c, new_path);
                    }
                };

            //
            // Add all the ungroup meshes into our list
            //
            node_path parent_path;
            Recurse(Details.m_RootNode, parent_path);
        }

        //---------------------------------------------------------------------------------------------
        // Update the materials
        //---------------------------------------------------------------------------------------------

        // First remove any materials no longer in used
        for (int i = 0; i < m_MaterialDetailsList.size(); ++i)
        {
            if (Details.findMaterial(m_MaterialDetailsList[i].m_Name) == -1)
            {
                m_MaterialDetailsList.erase(m_MaterialDetailsList.begin() + i);
                m_MaterialInstRefList.erase(m_MaterialInstRefList.begin() + i);
                --i;
            }
        }

        // Add all new Materials if we have to...
        for (auto& E : Details.m_MaterialList)
        {
            if (auto Index = findMaterial(E); Index == -1)
            {
                m_MaterialDetailsList.emplace_back(material_details{ .m_Key = material_details::NameKey(E), .m_Name = E });
                m_MaterialInstRefList.emplace_back();
            }
        }

        // Recompute material references
        RecomputeMaterialReferences(Details);

        // The imported instances go in the slots nobody has assigned
        SyncMaterialSlots(Owner);

        // The merged mesh is named after the file it comes from (the user may rename it): an empty name was an error (Tomas 2026-11-27)
        if (m_bMergeAllMeshes && m_AllMeshesDetails.m_Name.empty() && !m_ImportAsset.empty()) m_AllMeshesDetails.m_Name = NameOfFile(m_ImportAsset);

        return Messages;
    }
}
#endif

