Texture2D image:register(t0,space2);
SamplerState linearSampler:register(s0,space2);
float4 main(float4 position:SV_Position,float2 uv:TEXCOORD0):SV_Target {
    return image.Sample(linearSampler,uv);
}
