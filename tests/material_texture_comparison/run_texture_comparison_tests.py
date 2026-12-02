#!/usr/bin/env python3
"""Run actual comparison helper and three actual API bodies through CPU seams."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
CANDIDATE = HERE.parents[1]
REL = Path('engine/northstarcpp/modules/render/vulkan')
OLD_TESTS = HERE
BASELINE = HERE / 'reference'


def strip_includes(text):
    return '\n'.join(line for line in text.splitlines()
                     if not line.startswith(('#pragma once', '#include "', '#include <northstarcpp/'))) + '\n'


def block(text, anchor):
    start = text.index(anchor)
    pos = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[pos] == '{') - (text[pos] == '}')
        pos += 1
    return text[start:pos]


def build_source():
    private = (CANDIDATE / REL / 'renderer_private.hpp').read_text()
    support = (OLD_TESTS / 'fixture_support.hpp').read_text()
    support = support.replace('geometry_copy_bytes=0,texture_copy_bytes=0;',
                              'geometry_copy_bytes=0,texture_copy_bytes=0,palette_copy_bytes=0;')
    support = support.replace('inline bool fail_geometry_growth=false;',
                              'inline bool fail_geometry_growth=false,fail_texture_assignment=false;')
    support = support.replace('    const auto count=static_cast<std::size_t>(last-first);',
        '    if(fail_texture_assignment && field==&NorthStarFrameMemoryCounters::texture_copy_bytes)throw std::bad_alloc();\n'
        '    const auto count=static_cast<std::size_t>(last-first);')
    support += r'''
#include <chrono>
constexpr std::uint32_t NORTHSTARCPP_SKIN_MAX_JOINTS=256;
constexpr std::uint32_t NORTHSTARCPP_RIGID_MATERIAL_TAG=0x52460000u;
constexpr std::uint32_t NORTHSTARCPP_RIGID_MATERIAL_ALPHA_MASK=1u;
constexpr std::uint32_t NORTHSTARCPP_RIGID_MATERIAL_FOLIAGE_WIND=2u;
constexpr std::uint32_t NORTHSTARCPP_RIGID_MATERIAL_INTERACTIVE_GRASS=4u;
constexpr unsigned NORTHSTARCPP_RIGID_MATERIAL_ALPHA_SHIFT=8u;
struct NorthStarMaterialBatchV2 {
 NorthStarMaterialBatch material;const char* graph_hlsl_defines=nullptr;
 std::uint32_t graph_hlsl_bytes=0,blend_mode=0;float alpha_cutoff=.5f,opacity=1.f;
 std::uint32_t reserved[2]{};
};
struct NorthStarSkinMaterialVertex {float x,y,z,nx,ny,nz,u,v;std::uint16_t joints[8];float weights[8];};
struct NorthStarSkinnedMaterialBatch {
 NorthStarMaterialBatchV2 material;const NorthStarSkinMaterialVertex* vertices=nullptr;
 std::uint32_t vertex_count=0;const float* palette=nullptr;std::uint32_t joint_count=0;
};
struct NorthStarRigidInstance {
 std::uint64_t mesh_key=0,entity_id=0;std::uint32_t first_index=0,index_count=0;
 float world[16]{};NorthStarMaterialBatch material;
};
struct NorthStarRigidFoliageMotion {
 std::uint64_t mesh_key=0,entity_id=0;std::uint32_t first_index=0,reserved=0;
 float bend_anchor[4]{},gradient_height[4]{},response[4]{};
};
inline std::uint64_t texture_memcmp_calls=0,texture_memcmp_bytes=0,clock_calls=0;
inline int texture_memcmp(const void* a,const void* b,std::size_t n) {
 ++texture_memcmp_calls;texture_memcmp_bytes+=n;return std::memcmp(a,b,n);
}
struct CountingClock {
 using time_point=std::chrono::steady_clock::time_point;
 static time_point now() {++clock_calls;return std::chrono::steady_clock::now();}
};
'''
    structs = '\n'.join(block(private, 'struct ' + name + ' {') + ';'
                        for name in ['MaterialClipVertex', 'MaterialSource', 'SkinSource', 'RigidDraw'])
    source = support + '\nnamespace fixture_types {\n' + structs + '\n}\n'
    for name in ['renderer_texture_comparison.hpp', 'renderer_material_cpu_profile.hpp',
                 'renderer_material_submission.hpp']:
        text = strip_includes((CANDIDATE / REL / name).read_text())
        text = text.replace('namespace northstarcpp::render::vulkan {', 'namespace fixture_types {')
        text = text.replace('using Clock=std::chrono::steady_clock;', 'using Clock=CountingClock;')
        text = text.replace('std::memcmp(previous->textures[slot].data(),image.rgba8,image.data_bytes)',
                            'texture_memcmp(previous->textures[slot].data(),image.rgba8,image.data_bytes)')
        source += '\n' + text
    original_helper = (BASELINE / 'renderer_material_submission.hpp').read_text()
    original_helper = block(original_helper, 'inline bool stage_material_texture(')
    original_helper = original_helper.replace('stage_material_texture(', 'baseline_stage_material_texture(')
    original_helper = original_helper.replace('std::memcmp(', 'texture_memcmp(')
    source += '\nnamespace fixture_types {\n' + original_helper + '\n}\n'
    renderer = (HERE / 'fixture_renderer.inc').read_text()
    for tag, root in [('candidate', CANDIDATE / REL), ('reference', BASELINE)]:
        mats = (root / 'systems/materials/renderer_materials.cpp').read_text()
        rigid = (root / 'systems/materials/renderer_rigid_instances.cpp').read_text()
        skin = (root / 'systems/materials/renderer_skin.cpp').read_text()
        keys = rigid[rigid.index('struct RigidMaterialKey {'):rigid.index('} // namespace')]
        methods = '\n'.join([block(mats, 'void Renderer::stage_material_batches('),
                              block(rigid, 'void Renderer::set_rigid_instances('),
                              block(skin, 'void Renderer::set_skinned_material_batches(')])
        if tag == 'reference':
            methods = methods.replace('stage_material_texture(', 'baseline_stage_material_texture(')
        source += ('\nnamespace ' + tag + ' {\nusing namespace fixture_types;\n'
                   'constexpr std::uint32_t max_instances=1\'000\'000;\n'
                   'constexpr std::uint32_t max_skin_vertices=NORTHSTARCPP_RENDER_MATERIAL_MAX_VERTICES;\n'
                   + keys + renderer + methods + '\n}\n')
    return source + '\n' + (HERE / 'texture_comparison_cases.cpp').read_text()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--sanitize', action='store_true')
    ap.add_argument('--report', type=Path)
    args = ap.parse_args()
    source = build_source()
    with tempfile.TemporaryDirectory(prefix='wildfrontier-texture-compare-') as tmp:
        tu = Path(tmp) / 'test.cpp'
        exe = Path(tmp) / 'test'
        tu.write_text(source)
        # Existing rigid QA printf has an unrelated legacy integer format mismatch;
        # it is not exercised with the env flag and is not changed by this patch.
        command = ['g++', '-std=c++17', '-O1' if args.sanitize else '-O2', '-Wall', '-Wextra',
                   '-Werror', '-Wno-format', '-pedantic', str(tu), '-o', str(exe)]
        if args.sanitize:
            command += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode:
            print(result.stdout + result.stderr)
            raise SystemExit(result.returncode)
        env = dict(os.environ)
        env.pop('NORTHSTARCPP_TRACE_VULKAN_MATERIALS', None)
        env.pop('NORTHSTARCPP_QA_RENDER_BREAKDOWN', None)
        if args.sanitize:
            env['ASAN_OPTIONS'] = 'detect_leaks=0'
        result = subprocess.run([str(exe)], capture_output=True, text=True, env=env)
        print(result.stdout, end='')
        print(result.stderr, end='')
        if result.returncode:
            raise SystemExit(result.returncode)
        report = json.loads(result.stdout)
        report.update({'actual_source_execution': True,
                       'actual_api_bodies': ['stage_material_batches', 'set_rigid_instances', 'set_skinned_material_batches'],
                       'differential_reference': 'exact v1 before snapshot, full texture comparisons',
                       'sanitizers': args.sanitize, 'leak_sanitizer_enabled': False,
                       'generated_translation_unit_sha256': hashlib.sha256(source.encode()).hexdigest(),
                       'limitations': ['CPU submission logic only; no native engine/GPU validation.',
                                       'Vulkan handles, mesh residency and contact broad phase are deterministic test seams.',
                                       'Texture memcmp and clock wrappers count real calls; comparisons still execute std::memcmp.',
                                       'This test does not predict actual live duplicate-span frequency or FPS.']})
        if args.report:
            args.report.parent.mkdir(parents=True, exist_ok=True)
            args.report.write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
