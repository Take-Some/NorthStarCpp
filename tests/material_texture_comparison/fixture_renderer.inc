// Only platform/renderer declarations. Bodies are extracted from actual sources.
struct Renderer {
    std::vector<MaterialSource> material_sources_,material_submission_scratch_;
    std::vector<MaterialSource> rigid_material_sources_;
    std::vector<SkinSource> skinned_sources_;
    std::uint64_t next_material_texture_content_id_=1;
    bool sky_enabled_=false,sky_pending_=false;
    std::size_t material_sky_index_=static_cast<std::size_t>(-1);
    MaterialSource sky_pending_source_;
    int physical_=0;
    bool material_textures_dirty_=false,skin_geometry_dirty_=false;
    std::uint64_t material_input_revision_=0,material_pipeline_revision_=0;
    static constexpr VkDeviceSize max_material_vertex_bytes_=VkDeviceSize(NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES)*sizeof(MaterialClipVertex);
    std::uint32_t skin_vertex_count_=0;
    VkDeviceSize skin_palette_floats_=0;
    struct Mesh {std::uint32_t index_count=3;float origin_radius=1.f;};
    std::unordered_map<std::uint64_t,Mesh> rigid_meshes_;
    std::vector<RigidDraw> rigid_draws_;
    std::vector<std::array<float,28>> rigid_transforms_;
    std::vector<NorthStarRigidFoliageMotion> foliage_motion_;
    bool foliage_frame_pending_=false;
    struct Contact {bool intersects_xz(float,float,float)const{return true;}} foliage_contact_;
    std::uint64_t rigid_drawn_indices_=0;
    void stage_material_batches(const NorthStarMaterialBatch*,std::uint32_t,bool);
    void set_rigid_instances(const NorthStarRigidInstance*,std::uint32_t);
    void set_skinned_material_batches(const NorthStarSkinnedMaterialBatch*,std::uint32_t);
};
