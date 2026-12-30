#include "renderer.hpp"
#include <vector>
#include <array>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace slip;
struct Pixel {uint8_t r,g,b,a;};
struct Bitmap {
    Size size;
    std::vector<Pixel> bits;
    explicit Bitmap(Size n):size(n),bits(n.x*n.y){}
    Pixel& at(int x,int y){return bits[y*size.x+x];}
    const Pixel& at(int x,int y)const{return bits[y*size.x+x];}
    void dump(const char* name)const{
        FILE *f=std::fopen(name,"wb"); if(!f)return;
        std::fprintf(f,"P6\n%u %u\n255\n",size.x,size.y);
        for(auto i:bits)std::fwrite(&i,3,1,f);
        std::fclose(f);
    }
};
uint8_t byteValue(double u){return uint8_t(std::clamp(int(std::round(u)),0,255));}
double distance(Pixel a,Pixel b){
    return (abs(int(a.r)-b.r)+abs(int(a.g)-b.g)+abs(int(a.b)-b.b))/3.0;
}
Pixel checker(double x,double y) {
    double asphalt=105+28*std::sin(x*0.038+y*0.024)+18*std::sin(y*0.052)+13*std::cos(x*0.203+y*0.123)
           +14*std::sin(x*0.399+y*0.13)+16*std::cos(y*0.313);
    if (int(x+0.37*y+5000)%103<6 || int(y+0.23*x+5000)%117<4)
        return {244,243,222,255};
    if (int(x+5000)%173<33 && int(y+5000)%101<27)
        return {231,78,36,255};
    return {byteValue(asphalt+6),byteValue(asphalt+14),byteValue(asphalt+19),255};
}
Bitmap scene(Size n,double scale,int dx,int dy,bool ui=false) {
    Bitmap b(n);
    for(UINT y=0;y<n.y;y++)for(UINT x=0;x<n.x;x++){
        double u=(x+0.5)*scale-dx,v=(y+0.5)*scale-dy;
        auto c=checker(u,v);
        if(ui && x>=80 && x<245 && y>=55 && y<110){
            c={18,22,26,255};
            if(y>=65 && y<98 && (x-80)%12<4)c={246,248,252,255};
        }
        b.at(x,y)=c;
    }
    return b;
}
double compare(const Bitmap& a,const Bitmap& b,int margin=0){
    require(a.size==b.size,"readback size");
    double sum=0;int count=0;
    for(int y=margin;y<int(a.size.y)-margin;y++)for(int x=margin;x<int(a.size.x)-margin;x++){
        sum+=distance(a.at(x,y),b.at(x,y));count++;
    }
    return sum/count;
}
// A non-rigid test with a changing scale, camera yaw, a foreground object
// crossing against the background motion and a fixed instrument panel.
// Render the reference midpoint analytically, with no derived flow data.
Bitmap approach(Size size,double time){
    Bitmap img(size);
    for(unsigned y=0;y<size.y;y++)for(unsigned x=0;x<size.x;x++){
        double u=x+0.5-size.x*0.5,v=y+0.5-size.y*0.41;
        double rate=0.032+std::max(0.0,v)*0.00031;
        double angle=time*0.015;
        double xx=(u*std::cos(angle)-v*std::sin(angle)-time*16.5)/(1.0+rate*time);
        double yy=(v*std::cos(angle)+u*std::sin(angle))/(1.0+rate*time);
        auto c=checker(xx+800,yy+440);
        double dx=(u-55+time*31)/(1.0+0.04*time),dy=(v-6-time*4)/(1.0+0.04*time);
        if(std::abs(dx)<92 && std::abs(dy)<48){
            Pixel o=checker(dx+320,dy+270);
            c={o.b,byteValue(o.g*0.65),byteValue(o.r*0.38),255};
            if(std::abs(dx)>87 || std::abs(dy)>43)c={225,67,12,255};
        }
        if(y>size.y*0.8+0.0003*u*u) {
            c={20,22,26,255};
            if(std::abs(u)<80 && (x%15)<4 && y>=size.y-44 && y<size.y-20)c={255,183,21,255};
        }
        img.at(x,y)=c;
    }
    return img;
}
template<typename F> void readback(Device* dev,DC* dc,const Image& image,F visit){
    auto d=imageDesc(image.size,DXGI_FORMAT_UNKNOWN,0);
    image.tex->GetDesc(&d);
    d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    d.Usage=D3D11_USAGE_STAGING;d.MiscFlags=0;
    Ptr<Texture> stage;
    check(dev->CreateTexture2D(&d,nullptr,stage.put()),"readback allocation");
    dc->CopyResource(stage.get(),image.tex.get());
    D3D11_MAPPED_SUBRESOURCE mem{};
    check(dc->Map(stage.get(),0,D3D11_MAP_READ,0,&mem),"readback map");
    for(UINT y=0;y<d.Height;y++)visit(y,static_cast<const uint8_t*>(mem.pData)+y*mem.RowPitch);
    dc->Unmap(stage.get(),0);
}
struct Case {
    Renderer render;
    Image source,output;
    Settings options{};
    Device* device;
    Size input,view;
    Case(Device* d,Size in,Size out):device(d),input(in),view(out){
        source.init(d,in,COLOR);output.init(d,out,COLOR);
        render.init(d,in,out);options.sharpen=0;
    }
    void send(const Bitmap& data){
        require(data.size==input,"input image size");
        render.dc()->UpdateSubresource(source.tex.get(),0,nullptr,data.bits.data(),input.x*4,0);
        render.ingest(source.read.get(),options);
    }
    Bitmap read(){
        Bitmap b(view);
        readback(device,render.dc(),output,[&](UINT y,const uint8_t* bytes){
            std::memcpy(&b.at(0,y),bytes,view.x*4);
        });
        return b;
    }
    float cut(){
        float flag=0;
        readback(device,render.dc(),render.cutFlag(),[&](UINT,const uint8_t* row){std::memcpy(&flag,row,4);});
        return flag;
    }
};
double hudError(const Bitmap& img,const Bitmap& expected) {
    double sum=0;int count=0;
    for(int y=60;y<140;y++) for(int x=100;x<380;x++){
        sum+=distance(img.at(x,y),expected.at(x,y));
        count++;
    }
    return sum/count;
}
void verifyProfile(Device* dev,Size low,Size full){
    Case direct(dev,low,full),packed(dev,full,full);
    packed.options.scene=low;
    packed.options.sharpen=direct.options.sharpen=30;
    Bitmap input=scene(low,double(full.x)/low.x,0,0),carrier(full);
    for(UINT y=0;y<full.y;y++)for(UINT x=0;x<full.x;x++)
        carrier.at(x,y)=input.at(((2*x+1)*low.x)/(2*full.x),((2*y+1)*low.y)/(2*full.y));
    direct.send(input);direct.render.real(direct.output.paint.get());
    auto expected=direct.read();
    auto show=[&](){
        packed.send(carrier);packed.render.real(packed.output.paint.get());
        return packed.read();
    };
    auto clean=show();
    double difference=compare(expected,clean);
    std::printf("%ux%u -> %ux%u, point vs direct MAE: %.5f\n",low.x,low.y,full.x,full.y,difference);
    require(difference<0.2,"fullscreen point recovery");
    // Add a native-resolution readout after point scaling. Different line
    // weights, widths, spacing, colors and slanted strokes exercise HUD masking.
    for(UINT y=60;y<140;y++)for(UINT x=100;x<380;x++){
        auto& pixel=carrier.at(x,y);
        pixel={17,23,27,255};
        int u=(x-100)%21,v=(y-60)%40;
        if(((u>=3 && u<5) || (u>=13 && u<14) || ((v%13)<2 && u>=3 && u<14)) && v>=5 && v<33)
            pixel={235,244,253,255};
        if((x+y)%53<2)pixel={248,119,56,255};
    }
    auto guarded=show();
    packed.options.hudLock=0;
    auto plain=show();
    packed.options.panel[0]=100.f/full.x;packed.options.panel[1]=60.f/full.y;
    packed.options.panel[2]=380.f/full.x;packed.options.panel[3]=140.f/full.y;
    auto protectedPanel=show();
    double raw=hudError(plain,carrier),guard=hudError(guarded,carrier),panel=hudError(protectedPanel,carrier);
    std::printf("  Native overlay MAE: %.3f unguarded, %.3f protected, %.3f panel\n",raw,guard,panel);
    require(guard<raw*0.33 && panel<0.01,"native overlay protection");
    // The window changes from frame to frame. The midpoint must use the
    // fresh native pixel even if motion estimation would shift the numbers.
    for(UINT y=60;y<140;y++) for(UINT x=100;x<380;x++)
        carrier.at(x,y)={(uint8_t)(x%256),uint8_t(y),17,255};
    packed.render.skip();packed.send(carrier);packed.render.interpolate(packed.output.paint.get());
    require(hudError(packed.read(),carrier)<0.01,"generated panel pixels");
}
void verify(Device* d,bool dump){
    // True halfway images are generated separately at t = 0.5. The score is
    // mean absolute per-channel error on the common, non-disoccluded interior.
    Size n{640,360};
    Case c(d,n,n);
    auto still=scene(n,1,0,0);
    c.send(still);c.render.real(c.output.paint.get());
    double mae=compare(still,c.read());
    std::printf("Native copy MAE: %.5f\n",mae);require(mae<0.01,"native copy mismatch");
    c.send(still);c.render.interpolate(c.output.paint.get());
    mae=compare(still,c.read());std::printf("Stationary pair MAE: %.5f\n",mae);
    require(mae<0.06,"stationary pair");
    int failed=0;
    for(auto move:std::array<std::array<int,2>,5>{{{8,0},{24,0},{-18,10},{42,-16},{64,0}}}){
        int x=move[0],y=move[1];
        auto next=scene(n,1,x,y);
        auto truth=scene(n,1,x/2,y/2);
        c.send(still); c.render.skip();c.send(next);
        c.render.interpolate(c.output.paint.get());
        auto middle=c.read();
        double base=compare(truth,next,72),interp=compare(truth,middle,72);
        std::printf("Motion %+3d,%+3d: hold %.3f  midpoint %.3f  improvement %.1f%%  cut=%.0f\n",
            x,y,base,interp,100*(1-interp/base),c.cut());
        if(dump && x==24){
            still.dump("A.ppm");middle.dump("mid.ppm");next.dump("B.ppm");truth.dump("truth.ppm");
        }
        if(interp>base*0.57 || c.cut()!=0)failed++;
    }
    auto stationary=scene(n,1,0,0,true),end=scene(n,1,32,0,true);
    c.send(stationary);c.render.skip();c.send(end);c.render.interpolate(c.output.paint.get());
    auto mid=c.read();double ui=0;int samples=0;
    for(int y=61;y<104;y++)for(int x=88;x<236;x++){ui+=distance(mid.at(x,y),end.at(x,y));samples++;}
    std::printf("Fixed HUD MAE: %.3f\n",ui/samples);
    require(ui/samples<0.6,"stationary HUD");
    auto labelA=still,labelB=still;
    for(int y=80;y<110;y++)for(int x=100;x<270;x++){
        labelA.at(x,y)=labelB.at(x,y)={42,42,42,255};
        if(y>=88 && y<102){
            if(x>=112 && x<208 && (x-112)%8<2)labelA.at(x,y)={235,235,235,255};
            if(x>=133 && x<229 && (x-133)%8<2)labelB.at(x,y)={235,235,235,255};
        }
    }
    for(int mode:{1,2}){
        c.options.hudLock=mode;
        c.send(labelA);c.render.skip();c.send(labelB);c.render.interpolate(c.output.paint.get());
        auto frame=c.read(); double err=0;
        for(int y=88;y<102;y++)for(int x=112;x<229;x++)err+=distance(frame.at(x,y),labelB.at(x,y));
        std::printf("Moving label mode %d MAE %.3f\n",mode,err/(14*117));
        if(mode==2)require(err/(14*117)<2,"moving white strokes");
    }
    c.options.hudLock=1;
    auto a=approach(n,-0.5),b=approach(n,0.5),truth=approach(n,0.0);
    Bitmap mix(n);
    for(size_t i=0;i<mix.bits.size();i++){
        auto x=a.bits[i],y=b.bits[i];
        mix.bits[i]={byteValue((x.r+y.r)*0.5),byteValue((x.g+y.g)*0.5),byteValue((x.b+y.b)*0.5),255};
    }
    for(int fine : {0,1}){
        c.options.detail=fine;
        c.send(a);c.render.skip();c.send(b);c.render.interpolate(c.output.paint.get());
        auto estimate=c.read();
        double hold=compare(truth,b,10),blend=compare(truth,mix,10),generated=compare(truth,estimate,10);
        std::printf("Yaw, zoom and independent motion (%s): hold %.3f, average %.3f, midpoint %.3f\n",
                    fine?"fine":"standard",hold,blend,generated);
        if(dump){
            truth.dump("reference.ppm");mix.dump("blend.ppm");
            estimate.dump(fine?"fine.ppm":"standard.ppm");
        }
        require(!c.cut() && generated<blend*0.8 && generated<hold*0.65,"mixed motion quality");
    }
    c.options.detail=0;
    Bitmap black(n),white(n);for(auto& a:white.bits)a={255,255,255,255};
    c.send(black);c.render.skip();c.send(white);c.render.interpolate(c.output.paint.get());
    mae=compare(white,c.read());
    std::printf("Hard cut: %.0f, destination MAE: %.3f\n",c.cut(),mae);
    require(c.cut()>0.5 && mae<0.05,"scene cut guard");
    require(!failed,"motion quality target");
    Size low{640,360},high{960,540};
    Case scaled(d,low,high);
    auto small=scene(low,1.5,0,0);
    auto target=scene(high,1,0,0);
    scaled.options.sharpen=30;
    scaled.send(small);scaled.render.real(scaled.output.paint.get());
    auto result=scaled.read();
    Bitmap nearest(high);
    for(UINT y=0;y<high.y;y++)for(UINT x=0;x<high.x;x++)
        nearest.at(x,y)=small.at(int((x+0.5)/1.5),int((y+0.5)/1.5));
    mae=compare(target,result,4);
    auto raw=compare(target,nearest,4);
    std::printf("Upscale 640x360 -> 960x540: nearest MAE %.3f, Slipstream MAE %.3f\n",raw,mae);
    require(mae<raw && mae<10,"spatial reconstruction quality");
    if(dump)result.dump("upscaled.ppm");
    Case packed(d,high,high);
    packed.options.sharpen=30;packed.options.scene=low;
    packed.send(nearest);packed.render.real(packed.output.paint.get());
    double difference=compare(result,packed.read(),4);
    std::printf("Fullscreen CSP point vs. direct input MAE: %.5f\n",difference);
    packed.options.hudLock=0;
    packed.send(nearest);packed.render.real(packed.output.paint.get());
    std::printf("  HUD guard disabled: %.5f\n",compare(result,packed.read(),4));
    require(difference<0.2,"CSP point source reconstruction");
    for(Size lowPreset : {Size{1600,900},Size{1440,810},Size{1280,720}})
        verifyProfile(d,lowPreset,{1920,1080});
    Case temporal(d,low,high);
    temporal.options.sharpen=0;
    temporal.send(small); temporal.render.skip();
    temporal.render.real(temporal.output.paint.get());
    auto clean=temporal.read();
    for(int i=0;i<3;i++){
        temporal.send(small);temporal.render.interpolate(nullptr,true);
        temporal.render.real(temporal.output.paint.get());
        require(compare(clean,temporal.read(),4)<1,"temporal stationary stability");
    }
    temporal.send(scene(low,1.5,24,0));temporal.render.interpolate(temporal.output.paint.get(),true);
    temporal.render.real(temporal.output.paint.get());
    require(compare(scene(high,1,24,0),temporal.read(),50)<15,"temporal moving scene");
    scaled.options.detail=1;
    scaled.send(scene(low,1.5,24,0)); scaled.render.interpolate(scaled.output.paint.get());
    auto expected=scene(high,1,12,0);
    double both=compare(expected,scaled.read(),50);
    std::printf("Combined fine motion and upscale MAE: %.3f\n",both);
    require(both<14,"combined path");
    check(d->GetDeviceRemovedReason(),"GPU status");
}
void benchmark(Device* d,Size input,Size output,bool fine){
    Case c(d,input,output);c.options.detail=fine;c.options.sharpen=30;
    Image images[3];
    for(int i=0;i<3;i++){
        images[i].init(d,input,COLOR);
        auto pic=scene(input,double(output.x)/input.x,18*i,4*i);
        c.render.dc()->UpdateSubresource(images[i].tex.get(),0,nullptr,pic.bits.data(),input.x*4,0);
    }
    auto sample=[&](int i){
        c.render.ingest(images[i%3].read.get(),c.options);
        if(i)c.render.interpolate(c.output.paint.get());
        c.render.real(c.output.paint.get());
    };
    for(int i=0;i<8;i++)sample(i);
    c.read();
    double begin=now();
    for(int i=1;i<=48;i++)sample(i);
    c.read();double elapsed=(now()-begin)*1000/48;
    std::printf("GPU pipeline %ux%u -> %ux%u, %s, 48 pairs: %.3f ms/pair incl. one readback\n",
            input.x,input.y,output.x,output.y,fine?"fine":"standard",elapsed);
    require(elapsed<100,"excessive processing time");
}
int main(int argc,char** argv){
    try{
        Ptr<IDXGIFactory1> factory;
        check(CreateDXGIFactory1(__uuidof(IDXGIFactory1),factory.out()),"get factory");
        Ptr<IDXGIAdapter1> selected;
        for(UINT i=0;;i++){
            Ptr<IDXGIAdapter1> a;
            if(FAILED(factory->EnumAdapters1(i,a.put())))break;
            DXGI_ADAPTER_DESC1 id{};a->GetDesc1(&id);
            if(id.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
            if(id.VendorId==0x1002){selected=std::move(a);break;}
            if(!selected)selected=std::move(a);
        }
        require(bool(selected),"no hardware adapter");
        Ptr<Device> dev=createDevice(selected.get());
        auto desc=adapterInfo(dev.get());
        char name[256]{};
        WideCharToMultiByte(CP_UTF8,0,desc.Description,-1,name,sizeof(name),nullptr,nullptr);
        std::printf("GPU: %s (%04X:%04X)\n",name,desc.VendorId,desc.DeviceId);
        bool dump=argc>1 && !strcmp(argv[1],"--dump");
        verify(dev.get(),dump);
        benchmark(dev.get(),{1600,900},{1920,1080},false);
        benchmark(dev.get(),{1280,720},{1920,1080},true);
        std::puts("PASS");return 0;
    }catch(Failure err){logFailure(stderr,err);return 1;}
    catch(...){std::fprintf(stderr,"Unexpected error\n");return 1;}
}
