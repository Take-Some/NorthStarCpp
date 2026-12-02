using namespace fixture_types;
static unsigned checks=0;
#define CHECK(value) do {++checks;if(!(value))throw std::runtime_error(std::string("check failed: ")+#value+" at "+std::to_string(__LINE__));}while(false)
using Pixel=std::array<std::uint8_t,4>;
static const std::array<NorthStarMaterialVertex,3> triangle{{
    {0,0,1,0,1,0,0,0},{1,0,1,0,1,0,1,0},{0,1,1,0,1,0,0,1}}};

void reset_profile(bool enabled=true) {
    material_cpu_profile()=MaterialCpuProfile{};
    material_cpu_profile().enabled=enabled;
    texture_memcmp_calls=texture_memcmp_bytes=clock_calls=0;
}
MaterialTextureComparisonStats stats(MaterialTextureSubmission route=MaterialTextureSubmission::ordinary) {
    return material_cpu_profile().texture_submissions[static_cast<unsigned>(route)];
}
NorthStarMaterialBatch batch(Pixel const* pixel=nullptr) {
    NorthStarMaterialBatch result;
    result.vertices=triangle.data();result.vertex_count=3;
    if(pixel)result.textures[0]={pixel->data(),1,1,4};
    return result;
}
template<class T> bool equal_bytes(const std::vector<T>& a,const std::vector<T>& b) {
    return a.size()==b.size() && (a.empty() || !std::memcmp(a.data(),b.data(),a.size()*sizeof(T)));
}
bool equal_sources(const std::vector<MaterialSource>& a,const std::vector<MaterialSource>& b,bool ids=false) {
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i) {
        const auto& x=a[i];const auto& y=b[i];
        if(!equal_bytes(x.vertices,y.vertices) || x.vertex_revision!=y.vertex_revision ||
           x.tint!=y.tint || x.textures!=y.textures || x.widths!=y.widths || x.heights!=y.heights ||
           x.roughness!=y.roughness || x.metallic!=y.metallic || x.unlit!=y.unlit ||
           x.shading_model!=y.shading_model || x.rigid_foliage_wind!=y.rigid_foliage_wind ||
           x.rigid_interactive_grass!=y.rigid_interactive_grass || x.sky_cloud_fields!=y.sky_cloud_fields ||
           x.blend_mode!=y.blend_mode || x.alpha_cutoff!=y.alpha_cutoff || x.variant_prefix!=y.variant_prefix ||
           (ids && x.texture_content_ids!=y.texture_content_ids))return false;
    }
    return true;
}
void valid_ids(std::vector<MaterialSource> const& sources) {
    std::map<std::uint64_t,std::tuple<std::uint32_t,std::uint32_t,std::vector<std::uint8_t>>> proofs;
    for(const auto& source:sources)for(unsigned slot=0;slot<5;++slot) {
        const auto id=source.texture_content_ids[slot];
        if(source.textures[slot].empty())CHECK(id==0);
        if(!id)continue;
        auto value=std::make_tuple(source.widths[slot],source.heights[slot],source.textures[slot]);
        const auto [it,inserted]=proofs.try_emplace(id,value);
        CHECK(inserted || it->second==value);
    }
}
void same_pointer_changes_and_aliases() {
    candidate::Renderer optimized;
    reference::Renderer original;
    Pixel pixel{10,20,30,255};
    std::array<NorthStarMaterialBatch,3> input{batch(&pixel),batch(&pixel),batch(&pixel)};
    reset_profile(false);
    optimized.stage_material_batches(input.data(),3,true);
    original.stage_material_batches(input.data(),3,true);
    valid_ids(optimized.material_sources_);
    CHECK(optimized.material_sources_[0].texture_content_ids[0]!=0);
    reset_profile();
    optimized.stage_material_batches(input.data(),3,true);
    CHECK(texture_memcmp_calls==1 && texture_memcmp_bytes==4);
    CHECK(stats().calls==1 && stats().spans==3 && stats().unique_spans==1);
    CHECK(stats().repeated_spans==2 && stats().repeated_span_bytes==8);
    CHECK(stats().full_compares==1 && stats().cache_hits==2 && stats().cache_hit_bytes==8);
    original.stage_material_batches(input.data(),3,true);
    CHECK(equal_sources(optimized.material_sources_,original.material_sources_));
    for(const auto& spare:optimized.material_submission_scratch_)
        for(const auto id:spare.texture_content_ids)CHECK(id==0);
    pixel.back()^=19; // Same address and dimensions, including a last-byte change.
    optimized.material_textures_dirty_=original.material_textures_dirty_=false;
    reset_profile();
    optimized.stage_material_batches(input.data(),3,true);
    CHECK(texture_memcmp_calls==1 && stats().different_hits==2);
    original.stage_material_batches(input.data(),3,true);
    CHECK(equal_sources(optimized.material_sources_,original.material_sources_));
    CHECK(optimized.material_textures_dirty_ && original.material_textures_dirty_);
    for(const auto& source:optimized.material_sources_)CHECK(source.textures[0].back()==pixel.back());
    valid_ids(optimized.material_sources_);
    // Every invocation validates anew; no cached pointer result survives this call.
    reset_profile();optimized.stage_material_batches(input.data(),3,true);
    CHECK(texture_memcmp_calls==1 && stats().different_hits==0 && stats().cache_hits==2);
    for(auto& material:optimized.material_sources_)material.texture_content_ids[0]=0;
    reset_profile();optimized.stage_material_batches(input.data(),3,true);
    CHECK(texture_memcmp_calls==3 && stats().cache_hits==0 && stats().unknown_previous==3);
}
void unequal_previous_and_distinct_input_addresses() {
    candidate::Renderer renderer;
    Pixel a{1,2,3,4},b{1,2,3,5};
    std::array<NorthStarMaterialBatch,2> input{batch(&a),batch(&b)};
    renderer.stage_material_batches(input.data(),2,true);
    CHECK(renderer.material_sources_[0].texture_content_ids[0]!=renderer.material_sources_[1].texture_content_ids[0]);
    input[1]=batch(&a);
    reset_profile();renderer.stage_material_batches(input.data(),2,true);
    CHECK(texture_memcmp_calls==2 && stats().cache_hits==0 && stats().repeated_spans==1);
    CHECK(renderer.material_sources_[1].textures[0].back()==4);
    valid_ids(renderer.material_sources_);
    reset_profile();renderer.stage_material_batches(input.data(),2,true);
    CHECK(texture_memcmp_calls==1 && stats().cache_hits==1);
    b=a;input[1]=batch(&b); // Equal current contents at DIFFERENT host addresses.
    reset_profile();renderer.stage_material_batches(input.data(),2,true);
    CHECK(texture_memcmp_calls==2 && stats().cache_hits==0 && stats().unique_spans==2);
    input[0].textures[0]={};
    renderer.stage_material_batches(input.data(),2,true);
    CHECK(renderer.material_sources_[0].textures[0].empty());
    CHECK(renderer.material_sources_[0].texture_content_ids[0]==0);
    valid_ids(renderer.material_sources_);
}
void dimensions_slots_and_late_failure() {
    candidate::Renderer renderer;
    std::array<std::uint8_t,8> pixels{1,2,3,4,5,6,7,8};
    std::array<NorthStarMaterialBatch,3> input{batch(),batch(),batch()};
    for(auto& entry:input)entry.textures[0]={pixels.data(),2,1,8};
    input[1].textures[0]={pixels.data(),1,2,8};
    input[2].textures[1]=input[2].textures[0]; // Same raw span may safely cross slots.
    renderer.stage_material_batches(input.data(),3,true);
    reset_profile();renderer.stage_material_batches(input.data(),3,true);
    CHECK(texture_memcmp_calls==2 && stats().cache_hits==2 && stats().unique_spans==2);
    auto active=renderer.material_sources_;
    const auto revision=renderer.material_input_revision_,next_id=renderer.next_material_texture_content_id_;
    const auto dirty=renderer.material_textures_dirty_;
    auto invalid=triangle;invalid[2].v=std::numeric_limits<float>::quiet_NaN();
    input[2].vertices=invalid.data();
    bool caught=false;
    try {renderer.stage_material_batches(input.data(),3,true);}catch(const std::invalid_argument&) {caught=true;}
    CHECK(caught && equal_sources(active,renderer.material_sources_,true));
    CHECK(renderer.material_input_revision_==revision && renderer.material_textures_dirty_==dirty);
    CHECK(renderer.next_material_texture_content_id_==next_id);
    input[2].vertices=triangle.data();input[2].textures[0].data_bytes=7;
    caught=false;
    try {renderer.stage_material_batches(input.data(),3,true);}catch(const std::invalid_argument&) {caught=true;}
    CHECK(caught && equal_sources(active,renderer.material_sources_,true));
    CHECK(renderer.next_material_texture_content_id_==next_id);
    input[2].textures[0].data_bytes=8;
    auto changed=pixels;changed.back()^=17;input[1].textures[0].rgba8=changed.data();
    frame_memory::fail_texture_assignment=true;caught=false;
    try {renderer.stage_material_batches(input.data(),3,true);}catch(const std::bad_alloc&) {caught=true;}
    frame_memory::fail_texture_assignment=false;
    CHECK(caught && equal_sources(active,renderer.material_sources_,true));
    CHECK(renderer.next_material_texture_content_id_==next_id);
    renderer.stage_material_batches(input.data(),3,true);
    CHECK(renderer.material_sources_[1].textures[0].back()==changed.back());
    valid_ids(renderer.material_sources_);
}
void bounded_fallbacks() {
    constexpr auto count=MaterialTextureComparisons::capacity+2;
    std::vector<Pixel> pixels(count);
    std::vector<NorthStarMaterialBatch> input;
    for(std::size_t i=0;i<count;++i) {
        pixels[i]={static_cast<std::uint8_t>(i),1,2,255};input.push_back(batch(&pixels[i]));
    }
    candidate::Renderer span_full;
    span_full.stage_material_batches(input.data(),static_cast<std::uint32_t>(count),true);
    reset_profile();span_full.stage_material_batches(input.data(),static_cast<std::uint32_t>(count),true);
    CHECK(stats().untracked_spans==2 && stats().full_compares==count && stats().cache_hits==0);
    CHECK(stats().unique_spans+stats().untracked_spans==stats().spans);
    CHECK(span_full.material_sources_.back().texture_content_ids[0]==0);
    valid_ids(span_full.material_sources_);

    // Seed valid distinct owned-content identities to exceed the PAIR table with
    // one current input span. IDs are a private invariant, not externally supplied.
    candidate::Renderer pair_full;
    reference::Renderer pair_reference;
    pair_full.material_sources_=span_full.material_sources_;
    for(std::size_t i=0;i<count;++i)pair_full.material_sources_[i].texture_content_ids[0]=i+1;
    pair_full.material_sources_.back().textures[0]=pair_full.material_sources_[count-2].textures[0];
    pair_full.material_sources_.back().texture_content_ids[0]=count-1;
    pair_full.next_material_texture_content_id_=1000;
    pair_reference.material_sources_=pair_full.material_sources_;
    for(auto& entry:input)entry=batch(&pixels[0]);
    reset_profile();pair_full.stage_material_batches(input.data(),static_cast<std::uint32_t>(count),true);
    CHECK(stats().pair_overflow==2 && stats().full_compares==count && stats().cache_hits==0);
    pair_reference.stage_material_batches(input.data(),static_cast<std::uint32_t>(count),true);
    CHECK(equal_sources(pair_full.material_sources_,pair_reference.material_sources_));
    valid_ids(pair_full.material_sources_);
    reset_profile();pair_full.stage_material_batches(input.data(),static_cast<std::uint32_t>(count),true);
    CHECK(stats().full_compares==1 && stats().cache_hits==count-1);

    candidate::Renderer exhausted;
    exhausted.next_material_texture_content_id_=std::numeric_limits<std::uint64_t>::max();
    std::array<NorthStarMaterialBatch,3> aliases{batch(&pixels[0]),batch(&pixels[0]),batch(&pixels[1])};
    exhausted.stage_material_batches(aliases.data(),3,true);
    CHECK(exhausted.next_material_texture_content_id_==0);
    CHECK(exhausted.material_sources_[0].texture_content_ids[0]==std::numeric_limits<std::uint64_t>::max());
    CHECK(exhausted.material_sources_[2].texture_content_ids[0]==0);
    reset_profile();exhausted.stage_material_batches(aliases.data(),3,true);
    CHECK(stats().id_exhaustion==2 && stats().full_compares==2 && stats().cache_hits==1);
    reset_profile();exhausted.stage_material_batches(aliases.data(),3,true);
    CHECK(stats().full_compares==3 && stats().cache_hits==0);
    valid_ids(exhausted.material_sources_);
}
void disabled_clock_and_counters() {
    candidate::Renderer renderer;
    Pixel pixel{1,2,3,4};auto input=batch(&pixel);
    reset_profile(false);
    renderer.stage_material_batches(&input,1,true);
    renderer.stage_material_batches(&input,1,true);
    pixel[3]^=7;renderer.stage_material_batches(&input,1,true);
    material_cpu_profile_end_frame();
    CHECK(clock_calls==0 && stats().calls==0 && stats().spans==0);
    CHECK(texture_memcmp_calls==2 && renderer.material_sources_[0].textures[0][3]==pixel[3]);
}
void rigid_and_skin_actual_routes() {
    candidate::Renderer renderer;
    reference::Renderer original;
    renderer.rigid_meshes_.emplace(1,candidate::Renderer::Mesh{});
    original.rigid_meshes_.emplace(1,reference::Renderer::Mesh{});
    Pixel pixel{10,20,30,255};
    std::array<NorthStarRigidInstance,2> input{};
    for(unsigned i=0;i<input.size();++i) {
        input[i].mesh_key=1;input[i].entity_id=10+i;input[i].index_count=3;
        input[i].world[0]=input[i].world[5]=input[i].world[10]=input[i].world[15]=1;
        input[i].material=batch(&pixel);input[i].material.roughness=.3f+float(i)*.4f;
        input[i].material.reserved=NORTHSTARCPP_RIGID_MATERIAL_TAG|7u|(128u<<8u);
    }
    reset_profile(false);renderer.set_rigid_instances(input.data(),2);original.set_rigid_instances(input.data(),2);
    reset_profile();renderer.set_rigid_instances(input.data(),2);
    CHECK(texture_memcmp_calls==1 && stats(MaterialTextureSubmission::rigid).cache_hits==1);
    original.set_rigid_instances(input.data(),2);
    CHECK(equal_sources(renderer.rigid_material_sources_,original.rigid_material_sources_));
    CHECK(equal_bytes(renderer.rigid_transforms_,original.rigid_transforms_));
    CHECK(equal_bytes(renderer.rigid_draws_,original.rigid_draws_));
    CHECK(renderer.rigid_material_sources_[0].rigid_foliage_wind && renderer.rigid_material_sources_[0].rigid_interactive_grass);
    auto active=renderer.rigid_material_sources_;const auto counter=renderer.next_material_texture_content_id_;
    input[1].index_count=2;bool caught=false;
    try {renderer.set_rigid_instances(input.data(),2);}catch(const std::invalid_argument&) {caught=true;}
    CHECK(caught && equal_sources(active,renderer.rigid_material_sources_,true));
    CHECK(renderer.next_material_texture_content_id_==counter);
    input[1]=input[0];reset_profile();renderer.set_rigid_instances(input.data(),2);
    CHECK(renderer.rigid_material_sources_.size()==1 && stats(MaterialTextureSubmission::rigid).spans==1);
    CHECK(stats(MaterialTextureSubmission::rigid).cache_hits==0); // Existing material batching remains effective.

    std::array<NorthStarSkinMaterialVertex,3> vertices{};
    for(auto& v:vertices) {v.nz=1;v.z=1;v.weights[0]=1;}
    std::array<float,16> palette{};palette[0]=palette[5]=palette[10]=palette[15]=1;
    std::array<NorthStarSkinnedMaterialBatch,2> skin{};
    for(auto& s:skin) {
        s.material.material=batch(&pixel);s.vertices=vertices.data();s.vertex_count=3;
        s.palette=palette.data();s.joint_count=1;
    }
    renderer.set_skinned_material_batches(skin.data(),2);original.set_skinned_material_batches(skin.data(),2);
    reset_profile();renderer.set_skinned_material_batches(skin.data(),2);
    CHECK(texture_memcmp_calls==1 && stats(MaterialTextureSubmission::skin).cache_hits==1);
    original.set_skinned_material_batches(skin.data(),2);
    for(unsigned i=0;i<2;++i) {
        CHECK(equal_sources({renderer.skinned_sources_[i].material},{original.skinned_sources_[i].material}));
        CHECK(equal_bytes(renderer.skinned_sources_[i].vertices,original.skinned_sources_[i].vertices));
        CHECK(renderer.skinned_sources_[i].palette==original.skinned_sources_[i].palette);
    }
    const auto old_skin=renderer.skinned_sources_;const auto old_counter=renderer.next_material_texture_content_id_;
    skin[1].material.blend_mode=1;caught=false;
    try {renderer.set_skinned_material_batches(skin.data(),2);}catch(const std::invalid_argument&) {caught=true;}
    CHECK(caught && renderer.next_material_texture_content_id_==old_counter);
    for(unsigned i=0;i<2;++i)CHECK(equal_sources({old_skin[i].material},{renderer.skinned_sources_[i].material},true));
    skin[1].material.blend_mode=0;
    pixel[0]^=51;reset_profile();renderer.set_skinned_material_batches(skin.data(),2);
    CHECK(stats(MaterialTextureSubmission::skin).different_hits==1 && texture_memcmp_calls==1);
    CHECK(renderer.skinned_sources_[1].material.textures[0][0]==pixel[0]);
    // The enabled report prints bounded topology and actual hits by API route.
    renderer.set_rigid_instances(input.data(),2);
    auto ordinary=batch(&pixel);renderer.stage_material_batches(&ordinary,1,true);
    material_cpu_profile().frames=29;material_cpu_profile_end_frame();
    CHECK(stats().calls==0 && stats(MaterialTextureSubmission::skin).spans==0);
}
void randomized_differential() {
    candidate::Renderer optimized;
    reference::Renderer original;
    std::array<std::array<std::uint8_t,32>,16> pool{};
    for(unsigned p=0;p<pool.size();++p)for(unsigned b=0;b<32;++b)pool[p][b]=std::uint8_t(p*13u+b);
    std::uint32_t random=0x5ca1ab1eu;
    auto next=[&] {random^=random<<13u;random^=random>>17u;random^=random<<5u;return random;};
    std::vector<NorthStarMaterialBatch> inputs(12,batch());
    reset_profile(false);
    for(unsigned frame=0;frame<600;++frame) {
        if((frame%3u)==0u)pool[next()%pool.size()][next()%32u]^=std::uint8_t(next());
        for(auto& input:inputs) {
            input.roughness=float(next()%11u)/10.f;
            for(unsigned slot=0;slot<3;++slot) {
                const auto pick=next()%20u;
                input.textures[slot]=pick<16?NorthStarMaterialTexture{pool[pick].data(),8,1,32}:NorthStarMaterialTexture{};
            }
        }
        optimized.material_textures_dirty_=original.material_textures_dirty_=false;
        optimized.stage_material_batches(inputs.data(),static_cast<std::uint32_t>(inputs.size()),true);
        original.stage_material_batches(inputs.data(),static_cast<std::uint32_t>(inputs.size()),true);
        CHECK(equal_sources(optimized.material_sources_,original.material_sources_));
        CHECK(optimized.material_textures_dirty_==original.material_textures_dirty_);
        CHECK(optimized.material_input_revision_==original.material_input_revision_);
        valid_ids(optimized.material_sources_);
    }
    CHECK(clock_calls==0);
}
int main() {
    try {
        same_pointer_changes_and_aliases();
        unequal_previous_and_distinct_input_addresses();
        dimensions_slots_and_late_failure();
        bounded_fallbacks();
        disabled_clock_and_counters();
        rigid_and_skin_actual_routes();
        randomized_differential();
        std::cout<<"{\"status\":\"pass\",\"assertions\":"<<checks
            <<",\"randomized_frames\":600,\"fixed_cache_capacity\":"<<MaterialTextureComparisons::capacity
            <<",\"context_bytes\":"<<sizeof(MaterialTextureComparisons)
            <<",\"tests\":[\"same_pointer_mutation_each_invocation\",\"prior_unequal_contents\","
              "\"distinct_current_addresses\",\"dimensions_slots_and_clear\",\"late_validation_and_OOM_atomicity\","
              "\"span_and_pair_capacity_fallback\",\"identity_exhaustion_no_wrap\","
              "\"zero_clocks_and_counters_disabled\",\"actual_ordinary_rigid_skin_routes\",\"randomized_v1_differential\"]}\n";
        return 0;
    }catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
