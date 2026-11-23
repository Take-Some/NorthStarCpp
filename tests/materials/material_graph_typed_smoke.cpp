// Material Graph typed node/operator regression — no renderer or GPU required.
#include <northstarcpp/material.hpp>
#include "../../engine/northstarcpp/modules/material/material_expression_registry.hpp"
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool truth,char const* message) {
    if(!truth)throw std::runtime_error(message);
}
void accepted(std::string const& source,std::string const& name) {
    auto const result=northstarcpp::compile_material_graph(source);
    require(result.find("#define NS_GRAPH_")!=std::string::npos,
            "Typed compiler produced no HLSL binding");
    require(result.find("float4(")!=std::string::npos,
            "Typed compiler must preserve float4 shader ABI");
    std::cout<<"PASS "<<name<<"\n";
}
void rejected(std::string const& source,std::string const& contains,
              std::string const& name) {
    try {
        (void)northstarcpp::compile_material_graph(source);
    }catch(std::exception const& e) {
        require(std::string(e.what()).find(contains)!=std::string::npos,
                "Compiler rejected graph without node-specific diagnostic");
        std::cout<<"PASS "<<name<<"\n";
        return;
    }
    throw std::runtime_error("Typed compiler accepted an invalid graph: "+name);
}
} // namespace
void extended_expression_registry_smoke() {
    using namespace northstarcpp::material_expressions;
    require(find("smoothstep") && find("cross") &&
            width(find("texture")->output)==4,
            "Shared Material Expression registry is incomplete");
    accepted(R"({"nodes":[
        {"id":"v","op":"vector2","value":[0.25,0.75]},
        {"id":"l","op":"length","a":"v"}],
        "outputs":{"roughness":"l"}})","Length / Vector2 -> Scalar");
    accepted(R"({"nodes":[
        {"id":"a","op":"vector3","value":[1,0,0]},
        {"id":"b","op":"vector3","value":[0,1,0]},
        {"id":"d","op":"distance","a":"a","b":"b"},
        {"id":"c","op":"cross","a":"a","b":"b"}],
        "outputs":{"roughness":"d","normal":"c"}})",
        "Distance Scalar / Cross Vector3");
    accepted(R"({"nodes":[
        {"id":"low","op":"scalar","value":0.2},
        {"id":"high","op":"scalar","value":0.8},
        {"id":"x","op":"vector3","value":[0.1,0.5,0.9]},
        {"id":"s","op":"step","a":"low","b":"x"},
        {"id":"t","op":"smoothstep","a":"low","b":"high","t":"s"}],
        "outputs":{"base_color":"t"}})",
        "Step / Smoothstep typed broadcasting");
    rejected(R"({"nodes":[
        {"id":"v","op":"scalar","value":1},
        {"id":"bad","op":"length","a":"v"}],
        "outputs":{"roughness":"bad"}})",
        "Material Graph node bad:","Length rejects scalar");
    rejected(R"({"nodes":[
        {"id":"v","op":"vector2","value":[0,1]},
        {"id":"bad","op":"cross","a":"v","b":"v"}],
        "outputs":{"normal":"bad"}})",
        "Material Graph node bad:","Cross requires vector3");
    rejected(R"({"nodes":[{"id":"bad","op":"unregistered_node"}],
        "outputs":{"base_color":"bad"}})",
        "Unknown Material Expression","Unknown operations rejected");
}
int main() {
    try {extended_expression_registry_smoke();}
    catch(std::exception const& e) {
        std::cerr<<"Expression registry: FAIL: "<<e.what()<<"\n";
        return 1;
    }
    try {
        accepted(R"({
            "nodes":[
              {"id":"v","op":"vector2","value":[0.25,0.75]},
              {"id":"s","op":"scalar","value":0.5},
              {"id":"sum","op":"add","a":"v","b":"s"},
              {"id":"promote","op":"cast","a":"sum","to":"vector4"}
            ],
            "outputs":{"base_color":"promote"}})","Vector2 + Scalar / Cast");
        accepted(R"({
            "nodes":[
              {"id":"v","op":"vector3","value":[0.2,0.4,0.8]},
              {"id":"n","op":"normalize","a":"v"},
              {"id":"d","op":"dot","a":"n","b":"v"},
              {"id":"component","op":"component","a":"v","component":"z"}
            ],
            "outputs":{"roughness":"d","metallic":"component"}})",
            "Vector3 Normalize / Dot / Component");
        accepted(R"({
            "nodes":[
              {"id":"base","op":"parameter","parameter":"uv"},
              {"id":"rgba","op":"cast","a":"base","to":"vector4"}
            ],
            "outputs":{"base_color":"rgba"}})","UV Vector2 -> Color4");
        accepted(R"({
            "nodes":[{"id":"base","op":"color","value":[1,0,0,1]}],
            "outputs":{"base_color":"base"}})","Legacy color graph");
        rejected(R"({
            "nodes":[
              {"id":"a","op":"vector2","value":[0.1,0.2]},
              {"id":"b","op":"vector3","value":[0.1,0.2,0.3]},
              {"id":"bad_add","op":"add","a":"a","b":"b"}
            ],"outputs":{"base_color":"bad_add"}})",
            "Material Graph node bad_add:","Mismatched vector widths");
        rejected(R"({
            "nodes":[
              {"id":"a","op":"vector2","value":[0.1,0.2]},
              {"id":"b","op":"vector3","value":[0.1,0.2,0.3]},
              {"id":"bad_dot","op":"dot","a":"a","b":"b"}
            ],"outputs":{"roughness":"bad_dot"}})",
            "Material Graph node bad_dot:","Mismatched Dot dimensions");
        rejected(R"({
            "nodes":[
              {"id":"a","op":"vector2","value":[0.1,0.2]},
              {"id":"bad_mask","op":"component","a":"a","component":"z"}
            ],"outputs":{"roughness":"bad_mask"}})",
            "Material Graph node bad_mask:","Component outside source width");
        rejected(R"({
            "nodes":[
              {"id":"s","op":"scalar","value":1},
              {"id":"bad_norm","op":"normalize","a":"s"}
            ],"outputs":{"emissive":"bad_norm"}})",
            "Material Graph node bad_norm:","Normalize of scalar");
        rejected(R"({
            "nodes":[
              {"id":"bad_cast","op":"cast","a":"bad_cast","to":"vector4"}
            ],"outputs":{"base_color":"bad_cast"}})",
            "directed cycle","Directed cycle");
        rejected(R"({
            "nodes":[{"id":"bad_vec","op":"vector2","value":[1,2,3]}],
            "outputs":{"base_color":"bad_vec"}})",
            "Vector2 requires exactly two","Invalid vector literal");
        // Node previews use the real compiler with a temporary output.
        // Even disconnected expressions are legal previews; the original
        // YMAT graph and all authored output pins must remain unchanged.
        std::string const graph=R"({
            "nodes":[
              {"id":"color","op":"color","value":[0.8,0.2,0.1,1]},
              {"id":"scalar","op":"scalar","value":0.35},
              {"id":"mix","op":"multiply","a":"color","b":"scalar"}
            ],
            "outputs":{"base_color":"color","roughness":"scalar"}})";
        auto preview=northstarcpp::material_graph_node_preview_document(
            graph,"mix");
        auto hlsl=northstarcpp::compile_material_graph(preview);
        require(hlsl.find("NS_GRAPH_BASE")!=std::string::npos &&
                hlsl.find("NS_GRAPH_ROUGH")==std::string::npos &&
                hlsl.find("float4 ns_g0=float4(0.28000000")!=std::string::npos,
                "GPU preview must compile only the isolated expression");
        // A disconnected, missing Material Function must not invalidate an
        // otherwise valid selected expression: preview only its DAG closure.
        auto const disconnected=R"({
            "nodes":[
              {"id":"source","op":"color","value":[0.2,0.4,0.6,1]},
              {"id":"wanted","op":"saturate","a":"source"},
              {"id":"orphan","op":"function",
               "path":"MaterialFunctions/DoesNotExist.material-function.json",
               "output":"result","inputs":{"color":"source"}}
            ],
            "outputs":{"base_color":"orphan"}})";
        auto const partial=northstarcpp::material_graph_node_preview_document(
            disconnected,"wanted");
        require(partial.find("DoesNotExist")==std::string::npos &&
                partial.find("\"orphan\"")==std::string::npos &&
                partial.find("\"wanted\"")!=std::string::npos,
                "Preview retained an unrelated Material Function");
        auto const debugHlsl=northstarcpp::compile_material_graph_with_functions(
            partial,[](std::string const&) ->std::string {
                throw std::runtime_error("Unrelated function loaded");
            });
        require(debugHlsl.find("NS_GRAPH_BASE")!=std::string::npos,
                "Isolated preview failed to compile its dependency closure");
        require(graph.find("\"roughness\"")!=std::string::npos,
                "Node preview unexpectedly modified the authored graph");
        try {
            (void)northstarcpp::material_graph_node_preview_document(
                graph,"missing");
            throw std::runtime_error("Unknown preview node accepted");
        }catch(std::invalid_argument const& e) {
            require(std::string(e.what()).find("unknown node")!=
                        std::string::npos,
                    "Invalid node preview had the wrong diagnostic");
        }
        std::cout<<"Material Graph node isolation for GPU: PASS\n";
        // Nine real outputs are consumed by the shared GPU material macros.
        // AO, clearcoat and sheen map to GBuffer V2 auxiliary RGB channels;
        // the classic forward-only path intentionally uses defaults.
        auto const extended=northstarcpp::compile_material_graph(R"({
            "nodes":[{"id":"v","op":"scalar","value":0.5}],
            "outputs":{
              "base_color":"v","roughness":"v","metallic":"v",
              "emissive":"v","opacity":"v","ambient_occlusion":"v",
              "clearcoat":"v","sheen":"v"
            }
        })");
        require(extended.find("NS_GRAPH_AO(p)")!=std::string::npos &&
                extended.find("NS_GRAPH_CLEARCOAT(p)")!=std::string::npos &&
                extended.find("NS_GRAPH_SHEEN(p)")!=std::string::npos,
                "Extended GBuffer V2 graph outputs not compiled");
        std::cout<<"Material Graph extended GBuffer V2 outputs: PASS\n";
        rejected(R"({
            "nodes":[{"id":"bad_normal","op":"scalar","value":0.5}],
            "outputs":{"normal":"bad_normal"}
        })","Material Graph node bad_normal: Normal output requires",
            "Normal output rejects scalar width");
        accepted(R"({
            "nodes":[{"id":"n","op":"vector3","value":[0.5,0.5,1.0]}],
            "outputs":{"normal":"n"}
        })","Typed tangent-space Normal vector3");
        // Production authoring can now handle 256 nodes and a graph
        // document over the former 32-KiB boundary. This is NOT a claim
        // that every 256-node expression fits GPU shader code budgets.
        auto buildLargeGraph=[](int count,int padding)->std::string {
            std::string result="{\"nodes\":[";
            for(int i=0;i<count;++i) {
                if(i)result+=",";
                result+="{\"id\":\"g"+std::to_string(i)+
                    "\",\"op\":\"scalar\",\"value\":0.5,\"editor_note\":\""+
                    std::string(std::size_t(padding),'a')+"\"}";
            }
            return result+"],\"outputs\":{\"base_color\":\"g0\"}}";
        };
        auto const large=buildLargeGraph(
            int(northstarcpp::material_graph_limits::max_nodes),150);
        require(large.size()>32768 &&
                large.size()<northstarcpp::material_graph_limits::max_source_bytes,
                "Large graph QA fixture does not cross old 32 KiB threshold");
        accepted(large,"256 nodes and >32 KiB JSON");
        rejected(buildLargeGraph(
            int(northstarcpp::material_graph_limits::max_nodes)+1,10),
            "node count","257 nodes rejected");
        rejected(buildLargeGraph(200,800),
            "CPU budget","128 KiB input rejected");
        std::cout<<"Material Graph unified CPU authoring budgets: PASS\n";
        // SSA/CSE: different authored IDs sharing equivalent typed
        // expressions must not produce duplicated GPU computations.
        auto const shared=northstarcpp::compile_material_graph(R"({
          "nodes":[
            {"id":"a","op":"parameter","parameter":"uv"},
            {"id":"b","op":"parameter","parameter":"uv"},
            {"id":"sum1","op":"add","a":"a","b":"a"},
            {"id":"sum2","op":"add","a":"b","b":"b"},
            {"id":"result","op":"multiply","a":"sum1","b":"sum2"}],
          "outputs":{"base_color":"result","emissive":"sum2"}
        })");
        auto const ssa_begin=shared.find("#define NS_GRAPH_EXEC(p) ");
        require(ssa_begin==0,"SSA execution macro is missing");
        unsigned temp_count=0;
        for(std::size_t from=0;(from=shared.find("float4 ns_g",from))!=std::string::npos;from+=10)
            ++temp_count;
        require(temp_count==3,
            "Structural CSE did not merge equivalent literals and operations");
        // Repeated diamond expansion formerly grew ~2^30 and failed 8192
        // expression byte validation; SSA must remain linear.
        std::string diamond=R"({"nodes":[{"id":"v0","op":"color","value":[0.2,0.4,0.6,1]})";
        for(int i=1;i<=30;++i) {
            auto const prev="v"+std::to_string(i-1);
            diamond+=",{\"id\":\"v"+std::to_string(i)+
                "\",\"op\":\"add\",\"a\":\""+prev+
                "\",\"b\":\""+prev+"\"}";
        }
        diamond+="],\"outputs\":{\"base_color\":\"v30\"}}";
        auto const diamondHlsl=northstarcpp::compile_material_graph(diamond);
        require(diamondHlsl.size()<8192,
            "SSA failed to linearize repeated diamond dependencies");
        // A real 256-node connected DAG is valid now, not merely a JSON
        // file with 256 disconnected scalar literals.
        std::string chain=R"({"nodes":[{"id":"g0","op":"parameter","parameter":"uv"})";
        for(int i=1;i<256;++i) {
            chain+=",{\"id\":\"g"+std::to_string(i)+
                "\",\"op\":\"one_minus\",\"a\":\"g"+
                std::to_string(i-1)+"\"}";
        }
        chain+="],\"outputs\":{\"roughness\":\"g255\"}}";
        auto const chainHlsl=northstarcpp::compile_material_graph(chain);
        require(chainHlsl.find("ns_g255")!=std::string::npos,
            "256-node connected graph was truncated");
        // Full literal folding + backward dead-code elimination should
        // remove every constant operand replaced by the final value.
        auto const folded=northstarcpp::compile_material_graph(R"({
            "nodes":[
              {"id":"a","op":"scalar","value":3},
              {"id":"b","op":"scalar","value":4},
              {"id":"sum","op":"add","a":"a","b":"b"},
              {"id":"result","op":"multiply","a":"sum","b":"b"}
            ],"outputs":{"roughness":"result"}})");
        require(folded.find("float4 ns_g0=float4(28.00000000")!=
                    std::string::npos &&
                folded.find("float4 ns_g1=")==std::string::npos,
                "Constant folding and backward DCE did not emit one value");
        // Commutative operands with different source order must share one
        // nonconstant expression, without reordering nested FP operations.
        auto const commutative=northstarcpp::compile_material_graph(R"({
            "nodes":[
              {"id":"uv","op":"parameter","parameter":"uv"},
              {"id":"rough","op":"parameter","parameter":"roughness"},
              {"id":"ab","op":"add","a":"uv","b":"rough"},
              {"id":"ba","op":"add","a":"rough","b":"uv"}
            ],"outputs":{"base_color":"ab","roughness":"ba"}})");
        auto const ab=commutative.find("#define NS_GRAPH_BASE(p) (ns_g2)");
        auto const ba=commutative.find("#define NS_GRAPH_ROUGH(p) (ns_g2)");
        require(ab!=std::string::npos && ba!=std::string::npos &&
                commutative.find("float4 ns_g3=")==std::string::npos,
                "Commutative CSE failed to reuse an existing SSA value");
        std::cout<<"Material Graph constant folding, DCE, commutative CSE: PASS\n";
        std::cout<<"Material Graph typed SSA, structural CSE, diamond DAG: PASS\n";
        // Texture Sample: new RGBA/R/G/B/A output references are typed
        // without changing legacy bare node ID semantics.
        auto const textureChannels=R"({
            "nodes":[{"id":"tex","op":"texture","slot":"base_color"}],
            "outputs":{"base_color":"tex.rgba","roughness":"tex.r",
                "metallic":"tex.g","opacity":"tex.a","emissive":"tex.b"}
        })";
        auto const textureHlsl=
            northstarcpp::compile_material_graph(textureChannels);
        require(textureHlsl.find(".x")!=std::string::npos &&
                textureHlsl.find(".y")!=std::string::npos &&
                textureHlsl.find(".z")!=std::string::npos &&
                textureHlsl.find(".w")!=std::string::npos &&
                textureHlsl.find("#define NS_GRAPH_BASE(p)")!=std::string::npos,
                "Texture Sample typed channel outputs did not lower to SSA");
        auto const previewChannel=northstarcpp::material_graph_node_preview_document(
            textureChannels,"tex.r");
        require(previewChannel.find("tex.r")!=std::string::npos,
                "Material Graph selected texture channel GPU preview invalid");
        rejected(R"({"nodes":[{"id":"tex","op":"texture","slot":"normal"}],
                   "outputs":{"roughness":"tex.q"}})",
                 "Invalid Texture Sample output","Unknown output rejected");
        rejected(R"({"nodes":[{"id":"n","op":"scalar","value":1}],
                   "outputs":{"roughness":"n.r"}})",
                 "has no texture source","Non-texture channel rejected");
        std::cout<<"Texture Sample RGBA/R/G/B/A typed SSA: PASS\n";
        std::cout<<"Material Graph typed shader ABI: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"Material Graph typed shader ABI: FAIL: "<<e.what()<<"\n";
        return 1;
    }
}
