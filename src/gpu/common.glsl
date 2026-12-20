#extension GL_EXT_ray_query : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require

layout(local_size_x=32) in;
struct Vertex { vec4 p, glow; };
struct Box { vec4 lo, hi; };
struct Job { vec4 a,b,c; uvec4 data; };
layout(binding=0) uniform accelerationStructureEXT scene;
layout(std430,binding=1) readonly buffer Vertices { Vertex vertex[]; };
layout(std430,binding=2) readonly buffer Indices { uint indexData[]; };
layout(std430,binding=3) readonly buffer Boxes { Box box[]; };
layout(std430,binding=4) readonly buffer Jobs { Job job[]; };
layout(std430,binding=5) buffer Results { uvec4 result[]; };
layout(push_constant) uniform Params {
    uint count, paths, bounces, boxes;
    uint first, end, hasGround;
    float ground, distanceLimit, strength;
    uint limitQueries, queryLimit;
} params;

// Same point and path streams as math3.h and trace.h. Hardware intersections
// and transcendental functions can differ in their least significant bits.
uint64_t mix64(uint64_t x) {
    x+=0x9e3779b97f4a7c15ul;
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ul;
    x=(x^(x>>27))*0x94d049bb133111ebul;
    return x^(x>>31);
}
float random01(uint64_t key) { return float(mix64(key)>>40)*(1./16777216.); }
vec3 diffuse(vec3 n, uint64_t key) {
    float z=sqrt(1.-random01(key));
    float phi=6.28318530718*random01(key^0x19bf83d739afe821ul);
    vec3 ref=abs(n.y)<.9 ? vec3(0,1,0) : vec3(1,0,0);
    vec3 t=normalize(cross(ref,n)), b=cross(n,t);
    return n*z+(t*cos(phi)+b*sin(phi))*sqrt(max(0.,1.-z*z));
}
vec3 offsetPoint(vec3 p,vec3 n) {
    vec3 v=abs(p);
    float mag=max(max(v.x,v.y),max(v.z,1.));
    return p+n*max(1e-5,2.384185791015625e-7*mag);
}
bool traceScene(vec3 p, vec3 d, float limit, out float dist, out uvec3 ids, out vec2 uv, uint flags) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q,scene,gl_RayFlagsOpaqueEXT|flags,255,p,0.,d,limit);
    while(rayQueryProceedEXT(q)) {}
    if(rayQueryGetIntersectionTypeEXT(q,true)==gl_RayQueryCommittedIntersectionNoneEXT) return false;
    dist=rayQueryGetIntersectionTEXT(q,true);
    uint k=3u*uint(rayQueryGetIntersectionPrimitiveIndexEXT(q,true));
    ids=uvec3(indexData[k],indexData[k+1],indexData[k+2]);
    uv=rayQueryGetIntersectionBarycentricsEXT(q,true);
    return true;
}
