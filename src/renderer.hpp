#pragma once
#include "base.hpp"
#include "shaders.hpp"

namespace slip {
struct Image {
    Size size{};
    Ptr<Texture> tex;
    Ptr<SRV> read;
    Ptr<RTV> paint;
    Ptr<UAV> write;
    void init(Device* d,Size n,DXGI_FORMAT fmt,bool unordered=false,UINT levels=1) {
        size=n;
        auto desc=imageDesc(n,fmt,D3D11_BIND_SHADER_RESOURCE |
          (unordered?D3D11_BIND_UNORDERED_ACCESS:D3D11_BIND_RENDER_TARGET));
        desc.MipLevels=levels;
        if(levels>1) desc.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
        check(d->CreateTexture2D(&desc,nullptr,tex.put()),"image allocation");
        check(d->CreateShaderResourceView(tex.get(),nullptr,read.put()),"image input view");
        if(unordered) check(d->CreateUnorderedAccessView(tex.get(),nullptr,write.put()),"flow output view");
        else check(d->CreateRenderTargetView(tex.get(),nullptr,paint.put()),"image render view");
    }
};

struct Constants {
    float source[4];
    float view[4];
    float grid[4];
    float tuning[4];
    float hud[4];
};
static_assert(sizeof(Constants)==80);
struct Stage {
    Image fwd,rev;
    int level=0;
    UINT cell=0;
};
class Renderer {
    Ptr<Device> dev;
    Ptr<DC> context;
    Ptr<ID3D11VertexShader> vertex;
    Ptr<ID3D11SamplerState> sampler;
    Ptr<ID3D11Buffer> constants;
    Ptr<PS> resolve,copy,mono,middle,recover,temporal;
    Ptr<CS> wide,local,cut;
    Size source{},view{};
    Constants data{};
    Image frames[2],luma[2],flag,recovered,history[2];
    bool accumulated=false;
    Stage stages[5];
    int index=0,last=3;
    bool lumaValid=false;
    template<size_t N> void pixel(const unsigned char (&blob)[N],Ptr<PS>& shader){
        check(dev->CreatePixelShader(blob,N,nullptr,shader.put()),"pixel shader");
    }
    template<size_t N> void compute(const unsigned char (&blob)[N],Ptr<CS>& shader){
        check(dev->CreateComputeShader(blob,N,nullptr,shader.put()),"compute shader");
    }
    void commit(){
        context->UpdateSubresource(constants.get(),0,nullptr,&data,0,0);
    }
    void draw(PS* ps,RTV* rtv,SRV* a,SRV* b=nullptr,SRV* c=nullptr,SRV* e=nullptr,SRV* f=nullptr){
        SRV *resources[]={a,b,c,e,f};
        context->PSSetShaderResources(0,5,resources);
        context->OMSetRenderTargets(1,&rtv,nullptr);
        context->PSSetShader(ps,nullptr,0);
        context->Draw(3,0);
        SRV* clear[5]={};
        context->PSSetShaderResources(0,5,clear);
        context->OMSetRenderTargets(0,nullptr,nullptr);
    }
    void dispatch(CS* shader,Image& dest,SRV* a,SRV* b,SRV* c=nullptr,SRV* e=nullptr){
        SRV* resources[]={a,b,c,e};
        context->CSSetShaderResources(0,4,resources);
        context->CSSetUnorderedAccessViews(0,1,&dest.write.p,nullptr);
        context->CSSetShader(shader,nullptr,0);
        context->Dispatch(ceiling(dest.size.x,8),ceiling(dest.size.y,8),1);
        UAV* noWrite=nullptr;
        SRV* noRead[4]={};
        context->CSSetUnorderedAccessViews(0,1,&noWrite,nullptr);
        context->CSSetShaderResources(0,4,noRead);
    }
    void buildLuma(int i){
        draw(mono.get(),luma[i].paint.get(),frames[i].read.get());
        context->GenerateMips(luma[i].read.get());
    }
    void bind(){
        D3D11_VIEWPORT vp={0,0,float(view.x),float(view.y),0,1};
        context->RSSetViewports(1,&vp);
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.get(),nullptr,0);
        context->PSSetSamplers(0,1,&sampler.p);
        context->PSSetConstantBuffers(0,1,&constants.p);
        context->CSSetSamplers(0,1,&sampler.p);
        context->CSSetConstantBuffers(0,1,&constants.p);
    }
public:
    void init(Device* d,Size input,Size output){
        source=input; view=output;
        require(view.x>=64 && view.y>=64 && source.x && source.y,"image dimensions");
        dev=Ptr<Device>(d);
        d->GetImmediateContext(context.put());
        check(d->CreateVertexShader(blobs::triangle,sizeof(blobs::triangle),nullptr,vertex.put()),"vertex shader");
        pixel(blobs::resolve,resolve); pixel(blobs::copy,copy); pixel(blobs::luma,mono);
        pixel(blobs::recover,recover);
        pixel(blobs::middle,middle); pixel(blobs::temporal,temporal);
        compute(blobs::matchWide,wide); compute(blobs::matchLocal,local); compute(blobs::cut,cut);
        D3D11_SAMPLER_DESC sample{};
        sample.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sample.AddressU=sample.AddressV=sample.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sample.MaxLOD=D3D11_FLOAT32_MAX;
        sample.ComparisonFunc=D3D11_COMPARISON_NEVER;
        sample.MaxAnisotropy=1;
        check(d->CreateSamplerState(&sample,sampler.put()),"linear sampler");
        D3D11_BUFFER_DESC buf{};
        buf.ByteWidth=sizeof(Constants); buf.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        check(d->CreateBuffer(&buf,nullptr,constants.put()),"pass constants");
        for(auto &i:frames)i.init(d,view,COLOR);
        for(auto &i:luma)i.init(d,view,DXGI_FORMAT_R8_UNORM,false,5);
        for(int i=0;i<5;i++){
            Stage& s=stages[i];
            s.level=4-i; s.cell=4u<<s.level;
            Size n={ceiling(view.x,s.cell),ceiling(view.y,s.cell)};
            s.fwd.init(d,n,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
            s.rev.init(d,n,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        }
        flag.init(d,{1,1},DXGI_FORMAT_R32_FLOAT,true);
        data={{float(source.x),float(source.y),1.f/source.x,1.f/source.y},
              {float(view.x),float(view.y),1.f/view.x,1.f/view.y},{},{},{}};
        lumaValid=false;
        index=0;
        bind();
    }
    // Called only on our dedicated presentation context. acs.exe's D3D state is never cleared.
    void ingest(SRV* input,const Settings& opts){
        index^=1;
        data.grid[3]=std::clamp(opts.sharpen,0,100)*0.01f;
        data.tuning[0]=float(opts.hudLock);
        Size n=source;
        bool packed=(source==view && opts.scene.x>=64 && opts.scene.y>=64 &&
                      opts.scene.x<view.x && opts.scene.y<view.y);
        if(packed){
            n=opts.scene;
            if(!(n==recovered.size)){
                Image next;
                next.init(dev.get(),n,COLOR);
                recovered=std::move(next);
            }
        }
        data.source[0]=float(n.x);data.source[1]=float(n.y);
        data.source[2]=1.f/n.x;data.source[3]=1.f/n.y;
        data.tuning[1]=float(packed);
        data.tuning[2]=float(source.x);data.tuning[3]=float(source.y);
        for(int i=0;i<4;i++)data.hud[i]=opts.panel[i];
        last=opts.detail ? 4:3;
        bind();
        commit();
        if(packed){
            D3D11_VIEWPORT small{0,0,float(n.x),float(n.y),0,1};
            context->RSSetViewports(1,&small);
            draw(recover.get(),recovered.paint.get(),input);
            bind();
            draw(resolve.get(),frames[index].paint.get(),recovered.read.get(),input);
        }else draw((view==source && !opts.sharpen)?copy.get():resolve.get(),frames[index].paint.get(),input);
    }
    void skip(){ lumaValid=false; accumulated=false; }
    void warmup(){
        // Trigger deferred shader compilation during setup. Never show this pass.
        Image empty,target;
        empty.init(dev.get(),source,COLOR);
        target.init(dev.get(),view,COLOR);
        const float color[4]={0,0,0,1};
        context->ClearRenderTargetView(empty.paint.get(),color);
        Settings defaults;
        ingest(empty.read.get(),defaults);
        ingest(empty.read.get(),defaults);
        interpolate(target.paint.get());
        real(target.paint.get());
        context->Flush();
        skip();
    }
    void interpolate(RTV* out,bool stabilize=false){
        int other=index^1;
        if(!lumaValid) buildLuma(other);
        buildLuma(index);
        lumaValid=true;
        SRV* a=luma[other].read.get(),*b=luma[index].read.get();
        for(int i=0;i<=last;i++){
            Stage& s=stages[i];
            data.grid[0]=float(s.cell);
            data.grid[1]=float(s.cell*2);
            data.grid[2]=float(s.level);
            commit();
            CS* match=i==0?wide.get():local.get();
            dispatch(match,s.fwd,a,b,i==0?nullptr:stages[i-1].fwd.read.get());
            dispatch(match,s.rev,b,a,i==0?nullptr:stages[i-1].rev.read.get());
        }
        auto f=stages[last].fwd.read.get(),r=stages[last].rev.read.get();
        a=frames[other].read.get(); b=frames[index].read.get();
        dispatch(cut.get(),flag,a,b,f,r);
        if(stabilize){
            if(!history[0].tex)for(auto& item:history)item.init(dev.get(),view,COLOR);
            auto prev=accumulated?history[other].read.get():a;
            draw(temporal.get(),history[index].paint.get(),prev,b,f,r,flag.read.get());
            if(accumulated)a=prev;
            b=history[index].read.get();
        }
        accumulated=stabilize;
        if(out)draw(middle.get(),out,a,b,f,r,flag.read.get());
    }
    void real(RTV* out){draw(copy.get(),out,accumulated?history[index].read.get():frames[index].read.get());}
    const Image& latest() const{return frames[index];}
    const Image& forward()const{return stages[last].fwd;}
    const Image& cutFlag()const{return flag;}
    DC* dc()const{return context.get();}
};

// Read timestamp results a few frames late. No CPU wait and no readback of game pixels.
struct GpuTimer {
    struct Sample {
        Ptr<ID3D11Query> disjoint,start,finish;
        bool pending=false;
    };
    Sample slots[8];
    int next=0;
    bool active=false,enabled=false;
    double ms=0;
    void init(Device* d){
        D3D11_QUERY_DESC times{D3D11_QUERY_TIMESTAMP,0}, freq{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
        for(auto& s:slots){
            if(FAILED(d->CreateQuery(&times,s.start.put())) ||
               FAILED(d->CreateQuery(&times,s.finish.put())) ||
               FAILED(d->CreateQuery(&freq,s.disjoint.put())))return;
        }
        enabled=true;
    }
    void begin(DC* dc){
        if(!enabled) return;
        auto& s=slots[next];
        if(s.pending){
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT freq{};
            UINT64 b=0,e=0;
            const DWORD f=D3D11_ASYNC_GETDATA_DONOTFLUSH;
            if(dc->GetData(s.disjoint.get(),&freq,sizeof(freq),f)!=S_OK ||
               dc->GetData(s.start.get(),&b,sizeof(b),f)!=S_OK ||
               dc->GetData(s.finish.get(),&e,sizeof(e),f)!=S_OK) return;
            if(!freq.Disjoint && freq.Frequency && e>b){
                double value=1000.0*double(e-b)/freq.Frequency;
                ms=ms==0? value : (ms*0.9+value*0.1);
            }
            s.pending=false;
        }
        dc->Begin(s.disjoint.get());
        dc->End(s.start.get());
        active=true;
    }
    void end(DC* dc){
        if(!active)return;
        auto& s=slots[next];
        dc->End(s.finish.get());
        dc->End(s.disjoint.get());
        active=false;
        s.pending=true;
        next=(next+1)%8;
    }
};
} // namespace slip
