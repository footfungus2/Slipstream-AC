// Slipstream: native and below-native spatial reconstruction. Input is SDR game colour.
cbuffer Setup : register(b0) {
    float4 source;  // xy size, zw reciprocal size
    float4 view;
    float4 grid;    // cell size, parent cell size, pyramid lod, sharpness
    float4 tuning;
    float4 hud;
}
Texture2D<float4> image : register(t0);
Texture2D<float4> original : register(t1);
SamplerState linearClamp : register(s0);

float4 fullscreenVS(uint id : SV_VertexID) : SV_Position {
    return float4(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0, 0, 1);
}
float3 readAt(float2 pixel) {
    return image.SampleLevel(linearClamp, pixel*source.zw, 0).rgb;
}
float Y(float3 c) { return dot(c, float3(0.24,0.67,0.09)); }
float4 copyFrame(float4 pos : SV_Position) : SV_Target {
    return float4(image.Load(int3(int2(pos.xy),0)).rgb,1);
}
// CSP's fullscreen path allocates a desktop-sized DXGI buffer. In Basic / Point
// mode it replicates each render sample over one or more display pixels. Gather
// the central copy of each sample before doing any filtered reconstruction.
float4 recover(float4 pos : SV_Position) : SV_Target {
    float2 scale=tuning.zw*source.zw;
    int2 where=int2(pos.xy*scale);
    float3 center=image.Load(int3(where,0)).rgb;
    // The game draws instruments over the replicated scene. Repeated display
    // pixels from a single scene sample agree unless something was drawn over
    // them. Encode that evidence in the unused alpha of the recovered sample.
    // Integer edge rules keep rational scales (particularly 2/3) deterministic.
    uint2 src=uint2(source.xy),dst=uint2(tuning.zw),k=uint2(pos.xy);
    uint2 lo=(2*k*dst+src-1)/(2*src);
    uint2 hi=(2*(k+1)*dst+src-1)/(2*src)-1;
    float3 delta=0;
    [branch] if (any(lo!=hi) && tuning.x>0.5) {
        delta=max(abs(image.Load(int3(lo,0)).rgb-center),abs(image.Load(int3(hi,0)).rgb-center));
        [branch] if (all(lo!=hi)) {
            delta=max(delta,abs(image.Load(int3(lo.x,hi.y,0)).rgb-center));
            delta=max(delta,abs(image.Load(int3(hi.x,lo.y,0)).rgb-center));
        }
    }
    return float4(center,smoothstep(0.038,0.125,Y(delta)));
}
float overlayMask(float2 lo) {
    // Include the entire footprint of the reconstruction filter and a
    // one-sample border. Looking only at the nearest copy can remove a stroke
    // on the other side of the glyph. Nine bilinear taps cover 36 texels.
    float2 c=(lo+0.5)*source.zw;
    float m=0;
    [unroll] for (int j=-2;j<=2;j+=2) {
        [unroll] for (int i=-2;i<=2;i+=2)
            m=max(m,image.SampleLevel(linearClamp,c,0,int2(i,j)).a);
    }
    return saturate(4*m);
}
float makeLuma(float4 pos : SV_Position) : SV_Target {
    float3 rgb = image.Load(int3(int2(pos.xy), 0)).rgb;
    // A gentle toe gives the matcher signal on shaded asphalt and dark dashboards.
    float y = Y(rgb);
    return y*(1.42 - 0.42*y);
}

// A cubic reconstruction with a monotone limiter on steep edges. Four inner taps
// are reused for the sharpening envelope and a directional edge estimate.
float4 cubic(float t) {
    float u=1-t;
    return float4(-0.5*t*u*u, 1 - 2.5*t*t + 1.5*t*t*t,
                  1 - 2.5*u*u + 1.5*u*u*u, -0.5*u*t*t);
}

float4 reconstruct(float4 pos : SV_Position) : SV_Target {
    float2 p = all(source.xy==view.xy) ? pos.xy : pos.xy * (view.zw * source.xy);
    float2 lo = floor(p - 0.5) + 0.5;
    float2 f = saturate(p - lo);
    float3 a = readAt(lo), b = readAt(lo+float2(1,0));
    float3 c = readAt(lo+float2(0,1)), d = readAt(lo+1);
    float3 mn = min(min(a,b),min(c,d)), mx = max(max(a,b),max(c,d));
    float3 v;
    [branch] if (all(source.xy==view.xy)) {
        v = a;
    } else {
        float4 wx=cubic(f.x), wy=cubic(f.y);
        float3 r0 = readAt(lo+float2(-1,-1))*wx.x + readAt(lo+float2(0,-1))*wx.y
                  + readAt(lo+float2(1,-1))*wx.z + readAt(lo+float2(2,-1))*wx.w;
        float3 r1 = readAt(lo+float2(-1, 0))*wx.x + a*wx.y + b*wx.z + readAt(lo+float2(2,0))*wx.w;
        float3 r2 = readAt(lo+float2(-1, 1))*wx.x + c*wx.y + d*wx.z + readAt(lo+float2(2,1))*wx.w;
        float3 r3 = readAt(lo+float2(-1, 2))*wx.x + readAt(lo+float2(0,2))*wx.y
                  + readAt(lo+float2(1,2))*wx.z + readAt(lo+float2(2,2))*wx.w;
        v = r0*wy.x + r1*wy.y + r2*wy.z + r3*wy.w;
        // A 2x2 cell crossed by a diagonal should not spread one bright corner
        // into the opposite triangle. Change weights continuously near diagonals.
        float diffAD=abs(Y(a-d)), diffBC=abs(Y(b-c));
        float agree = abs(diffAD-diffBC);
        float mask=smoothstep(0.05,0.42,agree) * saturate(1 - 5*min(diffAD,diffBC));
        float3 acd = a + (b-a)*f.x + (c-a)*f.y + (a-b-c+d)*min(f.x,f.y);
        float3 abc = a + (b-a)*f.x + (c-a)*f.y + (a-b-c+d)*max(0, f.x+f.y-1);
        v = lerp(v, (diffAD < diffBC ? acd : abc), mask*0.44);
        v = clamp(v,mn-0.006,mx+0.006);
    }
    float3 l=readAt(p+float2(-1,0)), r=readAt(p+float2(1,0));
    float3 u=readAt(p+float2(0,-1)), t=readAt(p+float2(0,1));
    float3 low=min(mn,min(min(l,r),min(u,t)));
    float3 high=max(mx,max(max(l,r),max(u,t)));
    float range=Y(high-low);
    float highpass=Y(v-0.25*(l+r+u+t));
    float amount=grid.w * smoothstep(0.006,0.065,range) * (1-0.82*smoothstep(0.22,0.82,range));
    float3 result=saturate(clamp(v + amount*clamp(highpass,-0.11,0.11),low-0.008,high+0.008));
    [branch] if(tuning.y>0.5) {
        // CSP draws the UI after the scene transfer. A sharp change between copies
        // of a sample usually comes from a native-resolution overlay, not scenery.
        float2 uv=pos.xy*view.zw;
        float3 direct=original.Load(int3(int2(pos.xy),0)).rgb;
        float mask=saturate(tuning.x)*overlayMask(lo);
        if(all(uv>=hud.xy) && all(uv<hud.zw)) mask=1;
        result=lerp(result,direct,mask);
    }
    return float4(result,1);
}
