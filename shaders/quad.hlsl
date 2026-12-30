cbuffer Overlay : register(b0,space1) {
    float4 rect;
};
struct Output {
    float4 position:SV_Position;
    float2 uv:TEXCOORD0;
};
Output main(uint id:SV_VertexID) {
    Output o;
    o.uv=float2(id&1,id>>1);
    o.position=float4(rect.xy+rect.zw*o.uv,0,1);
    return o;
}
