// Slipstream midpoint synthesis. Only the two real frames are kept in history.
// Motion fields map A to B and B to A, respectively, at the source endpoints.
cbuffer Setup : register(b0) {
    float4 source;
    float4 view;
    float4 grid;
    float4 tuning; // x = stationary detail protection
    float4 hud;    // normalized bounds of the in-game panel
}
Texture2D<float4> frameA : register(t0);
Texture2D<float4> frameB : register(t1);
Texture2D<float4> forwardField : register(t2);
Texture2D<float4> backwardField : register(t3);
Texture2D<float> cutFlag : register(t4);
RWTexture2D<float> cutResult : register(u0);
SamplerState linearClamp : register(s0);

float distanceRGB(float3 a,float3 b) {
    return dot(abs(a-b),float3(0.29,0.55,0.16));
}
float3 A(float2 p) { return frameA.SampleLevel(linearClamp,p,0).rgb; }
float3 B(float2 p) { return frameB.SampleLevel(linearClamp,p,0).rgb; }
float4 F(float2 p) { return forwardField.SampleLevel(linearClamp,p,0); }
float4 R(float2 p) { return backwardField.SampleLevel(linearClamp,p,0); }
float2 flowUV(float2 uv) {
    uint w,h; forwardField.GetDimensions(w,h);
    return uv*view.xy/(float2(w,h)*grid.x);
}
#if CUT_PASS
groupshared float2 change[256];
[numthreads(16,16,1)]
void detectCut(uint i : SV_GroupIndex, uint3 t : SV_GroupThreadID) {
    float2 uv=(float2(t.xy)+0.5)/16;
    float4 match=F(flowUV(uv));
    change[i]=float2(distanceRGB(A(uv),B(uv)),match.z);
    GroupMemoryBarrierWithGroupSync();
    [unroll] for(uint stride=128;stride>0;stride>>=1) {
        if(i<stride) change[i]+=change[i+stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if(i==0) {
        float2 m=change[0]/256;
        cutResult[int2(0,0)]=(m.x>0.37 || (m.x>0.135 && m.y>0.051) || m.y>0.104) ? 1 : 0;
    }
}
#endif
struct Proposal {
    float3 color;
    float score;
};
Proposal project(float2 uv,float2 motion) {
    float2 halfDelta=motion*view.zw*0.5;
    float2 a=uv-halfDelta,b=uv+halfDelta;
    float3 first=A(a),second=B(b);
    float4 fa=F(flowUV(a)),rb=R(flowUV(b));
    float2 disagreement=float2(length(fa.xy-motion),length(rb.xy+motion));
    float norm=1/(2.5 + 0.13*length(motion));
    float2 loss=saturate(norm*disagreement) + 4.0*float2(fa.z,rb.z);
    if (any(abs(a-0.5)>0.5)) loss.x+=2;
    if (any(abs(b-0.5)>0.5)) loss.y+=2;
    float delta=distanceRGB(first,second);
    float bias=clamp((loss.x-loss.y)*1.6,-0.5,0.5);
    Proposal p;
    p.color=lerp(first,second,0.5+bias);
    p.score = delta + min(0.28,0.085*(loss.x+loss.y)) + 0.2*min(loss.x,loss.y);
    return p;
}

float4 midpoint(float4 pos : SV_Position) : SV_Target {
    float2 uv=pos.xy*view.zw;
    float3 rawB=B(uv);
    [branch] if (cutFlag.Load(int3(0,0,0))>0.5 ||
        (all(uv>=hud.xy) && all(uv<hud.zw))) return float4(rawB,1);
    float3 rawA=A(uv);
    float4 vf=F(flowUV(uv)),vb=R(flowUV(uv));
    float same=distanceRGB(rawA,rawB);
    // Invert each endpoint field by a fixed-point step about t = 1/2.
    float2 f=F(flowUV(uv-vf.xy*view.zw*0.5)).xy;
    float2 b=-R(flowUV(uv-vb.xy*view.zw*0.5)).xy;
    float2 mean=0.5*(f+b);
    float gap=length(f-b);
    Proposal one=project(uv,lerp(mean,f,saturate(gap*0.65)));
    Proposal two=project(uv,lerp(mean,b,saturate(gap*0.65)));
    float w=saturate(0.5+12*(one.score-two.score));
    float3 interpolated=lerp(one.color,two.color,w);
    float score=min(one.score,two.score);
    // For occlusions with no plausible correspondence, keep a single endpoint
    // instead of leaving two translucent outlines.
    float fallback=smoothstep(0.135,0.36,score);
    float stationary=(1-smoothstep(0.002,0.032,same))*(1-smoothstep(0.005,0.036,max(vf.w,vb.w)));
    // Fixed overlays can be much thinner than a motion cell. Protect individual
    // high-contrast pixels if they also remained unchanged between real frames.
    float2 dx=float2(view.z,0),dy=float2(0,view.w);
    float3 localMean=0.25*(B(uv-dx)+B(uv+dx)+B(uv-dy)+B(uv+dy));
    float contrast=distanceRGB(rawB,localMean);
    float detail= (1-smoothstep(0.005,0.042,same))*smoothstep(0.028,0.16,contrast)*saturate(tuning.x);
    float keep=max(max(stationary,detail),fallback);
    // Names are baked into the image. Prefer current pixels for bright narrow
    // strokes at both endpoints and at the predicted midpoint.
    [branch] if(tuning.x>1.5){
        float3 peak=max(max(rawA,rawB),max(one.color,two.color));
        float white=min(peak.r,min(peak.g,peak.b));
        [branch] if(white>0.36){
            float3 bg=min(min(B(uv-2*dx),B(uv+2*dx)),min(B(uv-2*dy),B(uv+2*dy)));
            float edge=white-dot(bg,float3(0.29,0.55,0.16));
            float stroke=smoothstep(0.36,0.54,white)*smoothstep(0.14,0.34,edge);
            keep=max(keep,stroke);
        }
    }
    return float4(lerp(interpolated,rawB,keep),1);
}
