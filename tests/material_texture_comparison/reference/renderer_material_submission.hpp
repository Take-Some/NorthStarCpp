// Frozen v1 reference excerpt for the differential CPU test; not production code.
inline bool stage_material_texture(MaterialSource& target,const MaterialSource* previous,
                                   unsigned slot,NorthStarMaterialTexture const& image)
{
    if(!image.rgba8)return !previous || previous->textures[slot].empty();
    target.widths[slot]=image.width;
    target.heights[slot]=image.height;
    if(previous && previous->widths[slot]==image.width &&
       previous->heights[slot]==image.height &&
       previous->textures[slot].size()==image.data_bytes) {
        MaterialCpuTimer timer(MaterialCpuPhase::texture_compare,image.data_bytes);
        if(std::memcmp(previous->textures[slot].data(),image.rgba8,image.data_bytes)==0)return true;
    }

    MaterialCpuTimer timer(MaterialCpuPhase::texture_assign);
    diagnostics::frame_memory::assign(target.textures[slot],image.rgba8,
        image.rgba8+image.data_bytes,&NorthStarFrameMemoryCounters::texture_copy_bytes);
    return false;
}
