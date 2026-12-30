// Reproject only real-frame history. Reject colors outside the current
// neighborhood, disocclusions and motion that doesn't round-trip.
cbuffer Setup : register(b0) {
    float4 source, view, grid, tuning, hud;
}
Texture2D<float4> history : register(t0);
Texture2D<float4> currentFrame : register(t1);
Texture2D<float4> forwardFlow : register(t2);
Texture2D<float4> reverseFlow : register(t3);
Texture2D<float> cut : register(t4);
SamplerState linearClamp : register(s0);
float3 pixelAt(float2 uv){return currentFrame.SampleLevel(linearClamp,uv,0).rgb;}
float4 temporalResolve(float4 pos : SV_Position) : SV_Target {
    float2 uv=pos.xy*view.zw;
    float3 center=pixelAt(uv);
    if(cut.Load(int3(0,0,0))>0.5 || (all(uv>=hud.xy)&&all(uv<hud.zw)))return float4(center,1);
    uint w,h; reverseFlow.GetDimensions(w,h);
    float2 scale=view.xy/(float2(w,h)*grid.x);
    float4 rev=reverseFlow.SampleLevel(linearClamp,uv*scale,0);
    float2 old=uv+rev.xy*view.zw;
    if(any(abs(old-0.5)>0.5))return float4(center,1);
    float4 fwd=forwardFlow.SampleLevel(linearClamp,old*scale,0);
    float3 prev=history.SampleLevel(linearClamp,old,0).rgb;
    float3 lo=center,hi=center,mean=0,squares=0;
    [unroll] for(int y=-1;y<=1;y++) {
        [unroll] for(int x=-1;x<=1;x++){
            float3 p=pixelAt(uv+float2(x,y)*view.zw);
            lo=min(lo,p);hi=max(hi,p);mean+=p;squares+=p*p;
        }
    }
    mean/=9;
    float3 sigma=sqrt(max(0,squares/9-mean*mean));
    float3 radius=1.35*sigma+0.004;
    float3 clipped=clamp(prev,min(center,max(lo,mean-radius)),max(center,min(hi,mean+radius)));
    float trust=1-smoothstep(0.65,3.8+0.08*length(rev.xy),length(fwd.xy+rev.xy));
    trust*=1-smoothstep(0.012,0.080,max(fwd.z,rev.z));
    trust*=1-smoothstep(0.05,0.23,dot(abs(prev-center),float3(0.28,0.6,0.12)));
    float3 still=abs(pixelAt(old)-center);
    float fixedPixel=1-smoothstep(0.004,0.04,max(still.r,max(still.g,still.b)));
    float detail=smoothstep(0.04,0.19,length(center-mean));
    trust*=1-saturate(tuning.x)*detail*fixedPixel*0.85;
    if(tuning.x>1.5){
        float3 peak=max(center,prev);
        float white=min(peak.r,min(peak.g,peak.b));
        trust*=1-smoothstep(0.52,0.77,white)*smoothstep(0.08,0.24,length(peak-lo));
    }
    return float4(lerp(center,clipped,0.72*trust),1);
}
