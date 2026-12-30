#include "control.hpp"
#include <cstring>
#include <vector>

using namespace slip;
static void pump(){
    MSG msg;
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
}
static int run(bool legacy,bool visible){
    constexpr wchar_t winClass[]=L"Slipstream DXGI probe";
    WNDCLASSEXW wc{sizeof(wc)};
    wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=winClass;
    wc.lpfnWndProc=DefWindowProcW;
    require(RegisterClassExW(&wc)!=0,"register window");
    HWND window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,winClass,L"Slipstream test",
                  WS_POPUP,12,12,960,540,nullptr,nullptr,wc.hInstance,nullptr);
    require(window!=nullptr,"create test window");
    if(visible)ShowWindow(window,SW_SHOWNOACTIVATE);
    Ptr<IDXGIFactory2> factory;
    if(legacy){
        Ptr<IDXGIFactory> base;
        check(CreateDXGIFactory1(__uuidof(IDXGIFactory),base.out()),"CSP factory request");
        check(factory.from(base.get()),"factory v2 query");
    }else check(CreateDXGIFactory2(0,__uuidof(IDXGIFactory2),factory.out()),"create DXGI factory");
    Ptr<IDXGIAdapter1> adapter;
    for(UINT i=0;;i++){
        Ptr<IDXGIAdapter1> a;
        if(FAILED(factory->EnumAdapters1(i,a.put())))break;
        DXGI_ADAPTER_DESC1 id{};a->GetDesc1(&id);
        if(id.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
        if(id.VendorId==0x1002){adapter=std::move(a);break;}
        if(!adapter)adapter=std::move(a);
    }
    require(bool(adapter),"GPU");
    auto d=createDevice(adapter.get());
    Ptr<DC> dc;d->GetImmediateContext(dc.put());
    Ptr<IDXGISwapChain1> chain;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width=960;desc.Height=540;desc.Format=COLOR;
    desc.BufferCount=2;desc.SampleDesc.Count=1;
    desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT|DXGI_USAGE_SHADER_INPUT;
    desc.Flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    Ptr<IDXGIFactory5> factory5;
    BOOL tearing=FALSE;
    if(SUCCEEDED(factory5.from(factory.get())))
        factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,&tearing,sizeof(tearing));
    if(tearing)desc.Flags|=DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    if(!legacy){
        check(factory->CreateSwapChainForHwnd(d.get(),window,&desc,nullptr,nullptr,chain.put()),"modern creation");
    }else{
        DXGI_SWAP_CHAIN_DESC old{};
        old.BufferDesc.Width=desc.Width;old.BufferDesc.Height=desc.Height;old.BufferDesc.Format=desc.Format;
        old.SampleDesc=desc.SampleDesc;old.BufferUsage=desc.BufferUsage;old.BufferCount=desc.BufferCount;
        old.OutputWindow=window;old.Windowed=TRUE;old.SwapEffect=desc.SwapEffect;old.Flags=desc.Flags;
        Ptr<IDXGISwapChain> base;
        check(factory->CreateSwapChain(d.get(),&old,base.put()),"classic creation");
        check(chain.from(base.get()),"classic query");
    }
    Ptr<IDXGISwapChain4> sc;
    check(sc.from(chain.get()),"swap chain v4");
    Ptr<Device> seen;
    check(sc->GetDevice(__uuidof(Device),seen.out()),"original device");
    require(seen.get()==d.get(),"D3D11 device identity");
    Handle map(OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,FALSE,controlName(true)));
    require(bool(map),"no Slipstream control link");
    volatile Shared* s=static_cast<volatile Shared*>(MapViewOfFile(map.h,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
    require(s && s->magic==kSignal && s->version==kVersion,"shared ABI");
    std::printf("%s host: %ux%u -> %ux%u, %u Hz, tearing=%d\n",legacy?"Classic":"Modern",
        s->renderW,s->renderH,s->outputW,s->outputH,s->refresh,tearing);
    require(s->outputW>s->renderW && s->outputH>s->renderH,"below-native input was not scaled");
    check(sc->Present(0,DXGI_PRESENT_TEST),"test present");
    require(s->sourceSeq==0,"test present must not enqueue");
    Handle latency(sc->GetFrameLatencyWaitableObject());
    require(bool(latency),"latency event");
    check(sc->SetMaximumFrameLatency(2),"latency");
    auto command=[&](int mode,int limit=60){
        s->cmdMode=mode;s->cmdDetail=0;s->cmdSharp=25;s->cmdHud=1;
        s->cmdLimit=limit;s->save=0;
        MemoryBarrier();s->seq=s->seq+1;
    };
    auto draw=[&](int n,int w,int h){
        Ptr<Texture> surface;
        check(sc->GetBuffer(0,__uuidof(Texture),surface.out()),"get application buffer");
        D3D11_TEXTURE2D_DESC info{};surface->GetDesc(&info);
        require(int(info.Width)==w && int(info.Height)==h,"input surface size");
        DXGI_SWAP_CHAIN_DESC1 app{};
        check(sc->GetDesc1(&app),"query dimensions");
        require(int(app.Width)==w && int(app.Height)==h,"logical size");
        std::vector<uint32_t> stripe(w*h);
        double start=now(),steady=start;
        for(int i=0;i<n;i++){
            pump();
            for(int y=0;y<h;y++){
                int x=(i*6+y/2)%w;
                auto row=stripe.data()+y*w;
                for(int z=0;z<w;z++)row[z]=((z+w-x)%97<9)?0xff3dcdff:0xff352621;
            }
            dc->UpdateSubresource(surface.get(),0,nullptr,stripe.data(),w*4,0);
            UINT flags=tearing?DXGI_PRESENT_ALLOW_TEARING:0;
            if(i%2)check(sc->Present(0,flags),"Present");
            else{DXGI_PRESENT_PARAMETERS params{};check(sc->Present1(0,flags,&params),"Present1");}
            if(i==11)steady=now();
        }
        double hz=n>12?(n-12)/(now()-steady):0;
        double deadline=now()+1.2;
        // sourceSeq already excludes rejected writes. Wait for every accepted frame.
        while(s->captures<s->sourceSeq && now()<deadline){pump();Sleep(3);}
        require(s->captures==s->sourceSeq,"drain the display queue");
        UINT count=0;check(sc->GetLastPresentCount(&count),"DXGI count");
        std::printf("  mode=%u real=%u midpoint=%u dropped=%u DXGI=%u GPU=%.2f ms, %.2fs, base=%.2f / %u fps\n",
                    s->mode,s->captures,s->midpoints,s->misses,count,s->gpuMs,now()-start,hz,s->limit);
        require(s->ack==s->seq,"control response");
        require(s->state!=7,"present thread");
        return hz;
    };
    command(2);double fps60=draw(96,960,540);
    require(fps60>55 && fps60<62,"60 fps limiter");
    require(s->captures>=85 && s->midpoints>=70,"2x present count");
    uint32_t oldMid=s->midpoints;
    command(0);draw(18,960,540);
    require(s->midpoints==oldMid,"disable generation");
    check(sc->ResizeBuffers(2,800,450,DXGI_FORMAT_UNKNOWN,desc.Flags),"resize");
    command(2);draw(36,800,450);
    require(s->midpoints>=oldMid+25,"generation after resize");
    oldMid=s->midpoints;
    if(s->refresh>=48){
        command(1,30);
        double fps30=draw(46,800,450);
        require(fps30>28.5 && fps30<31,"30 fps limiter");
        require(s->midpoints>=oldMid+38 && s->state==2,"automatic generation at 30 fps");
        if(s->refresh>=58 && s->refresh<=60){
            command(1,60);draw(54,800,450);
            require(s->state==3,"automatic real frames at display rate");
        }
    }
    oldMid=s->midpoints;
    s->paused=1;s->heartbeat=s->heartbeat+1;
    command(2);draw(4,800,450);
    require(s->midpoints==oldMid && s->state==5,"paused menu");
    s->paused=0;s->heartbeat=s->heartbeat+1;
    draw(1,800,450);
    require(s->midpoints==oldMid,"reset after pause");
    draw(2,800,450);
    require(s->midpoints==oldMid+2,"resume generation");
    s->cutSeq=s->cutSeq+1;
    draw(1,800,450);
    require(s->midpoints==oldMid+2,"camera cut");
    require(s->misses<10,"frame queue");
    UINT finalPresents=0;
    check(sc->GetLastPresentCount(&finalPresents),"final DXGI present count");
    require(finalPresents>=55,"real swap chain submission count");
    require(finalPresents==s->outputSeq,"native DXGI and renderer counters disagree");
    UnmapViewOfFile(const_cast<Shared*>(s));
    sc.reset();chain.reset();
    DestroyWindow(window);UnregisterClassW(winClass,wc.hInstance);
    std::puts("PASS");return 0;
}
int main(int argc,char** argv){
    bool classic=false,visible=false;
    for(int i=1;i<argc;i++){classic|=!strcmp(argv[i],"--classic");visible|=!strcmp(argv[i],"--visible");}
    try{return run(classic,visible);}
    catch(Failure f){logFailure(stderr,f);return 1;}
    catch(...){std::fprintf(stderr,"unknown error\n");return 1;}
}
