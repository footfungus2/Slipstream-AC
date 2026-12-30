// A dense, bidirectional block matcher. Every vector is in DISPLAY pixels,
// including the coarse layers. Reference and target swap roles on the return pass.
cbuffer Setup : register(b0) {
    float4 source;
    float4 view;
    float4 grid; // block width, parent block width, mip, sharpness
    float4 tuning;
    float4 hud;
}
Texture2D<float> referenceImage : register(t0);
Texture2D<float> targetImage : register(t1);
Texture2D<float4> parent : register(t2);
RWTexture2D<float4> field : register(u0);
SamplerState linearClamp : register(s0);

struct Patch {
    float2 center;
    float2 stride;
    float4x4 value;
};
Patch capture(float2 center, float scale) {
    Patch ref;
    ref.center=center*view.zw;
    ref.stride=scale*view.zw;
    [unroll] for(int j=0;j<4;j++) {
        [unroll] for(int i=0;i<4;i++) {
            ref.value[j][i]=referenceImage.SampleLevel(linearClamp,ref.center+(float2(i,j)-1.5)*ref.stride,grid.z);
        }
    }
    return ref;
}

float cost(Patch ref,float2 v) {
    float2 q=ref.center + v*view.zw;
    float score=0;
    [unroll] for(int j=0;j<4;j++) {
        [unroll] for(int i=0;i<4;i++) {
            float z=targetImage.SampleLevel(linearClamp,q+(float2(i,j)-1.5)*ref.stride,grid.z);
            float e=abs(z-ref.value[j][i]);
            score += min(e,0.17)+0.15*e;
        }
    }
    float2 outside = max(abs(q-0.5)-0.5,0);
    return score*(1.0/16.0)+min(0.5, dot(outside*view.xy,float2(0.012,0.012)));
}

void consider(Patch ref,float2 v, float penalty,inout float best,inout float2 winner) {
    float s=cost(ref,v)+penalty;
    if (s<best) { best=s; winner=v; }
}
float2 readParent(int2 index) {
    uint w,h; parent.GetDimensions(w,h);
    return parent.Load(int3(clamp(index,0,int2(w,h)-1),0)).xy;
}

[numthreads(8,8,1)]
void matchBlocks(uint3 tid : SV_DispatchThreadID) {
    uint w,h;
    field.GetDimensions(w,h);
    if (tid.x>=w || tid.y>=h) return;
    float2 center=min((float2(tid.xy)+0.5)*grid.x,view.xy-0.5);
    float scale=exp2(grid.z);
    Patch ref=capture(center,scale);
    float zero=cost(ref,0);
    float best=zero;
    float2 winner=0;
    // Exact and nearly exact matches include most of the fixed cockpit and UI.
    [branch] if (zero > (WIDE ? 0.001 : 0.002)) {
#if WIDE
        [loop] for(int y=-6;y<=6;y++) {
            [loop] for(int x=-6;x<=6;x++) {
                float2 offset=float2(x,y);
                consider(ref, offset*scale, 0.00045*length(offset),best,winner);
            }
        }
#else
        int2 p=int2(floor(center/grid.y-0.5));
        // Competing vectors on either side of a silhouette are better hypotheses
        // than a bilinear average that might describe neither surface.
        [loop] for(uint n=0;n<4;n++) {
            float2 v=readParent(p+int2(n%2,n/2));
            consider(ref,v,0.0006+0.000008*length(v),best,winner);
        }
        float2 start=winner;
        [loop] for(uint k=0;k<9;k++) {
            float2 d=float2(k%3,k/3)-1;
            consider(ref,start+scale*d,0.00055+0.00032*dot(d,d),best,winner);
        }
#endif
        // Subpixel minimum of the local cost surface. A negative curvature
        // means the neighbour search was ambiguous, so keep the winning tap.
        float c=cost(ref,winner);
        float2 minus=float2(cost(ref,winner-float2(scale,0)),cost(ref,winner-float2(0,scale)));
        float2 plus=float2(cost(ref,winner+float2(scale,0)),cost(ref,winner+float2(0,scale)));
        float2 curve=minus+plus-2*c;
        float2 fracStep=clamp((minus-plus)*0.5/max(curve,0.0001),-0.5,0.5);
        float2 refined=winner+fracStep*scale*step(c,min(minus,plus));
        consider(ref,refined,0.00015,best,winner);
    }
    field[tid.xy]=float4(winner,best,zero);
}
