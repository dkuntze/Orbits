#include <metal_stdlib>
using namespace metal;

// packed_float3 (12 bytes) matches the tightly-packed C++ glm::vec3 layout.
// Plain float3 is 16-byte aligned and would misread these vertex/instance buffers.
struct Vertex   { packed_float3 pos; packed_float3 color; };
struct Instance { packed_float3 pos; float scale;  };
struct Uniforms { float4x4 mvp; };

struct VOut { float4 position [[position]]; float3 color; };

vertex VOut vs_main(uint vid       [[vertex_id]],
                    uint iid       [[instance_id]],
                    const device Vertex*   verts     [[buffer(0)]],
                    const device Instance* instances [[buffer(1)]],
                    constant Uniforms&     u         [[buffer(2)]]) {
    Instance inst = instances[iid];
    float3 world = float3(verts[vid].pos) * inst.scale + float3(inst.pos);
    VOut o;
    o.position = u.mvp * float4(world, 1.0);
    o.color = float3(verts[vid].color);
    return o;
}

fragment float4 fs_main(VOut in [[stage_in]]) {
    return float4(in.color, 1.0);
}
