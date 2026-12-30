#pragma once
#include "control.hpp"
#include "renderer.hpp"

namespace slip {
struct Slot {
    Ptr<Texture> src,dst;
    Ptr<IDXGIKeyedMutex> writer,reader;
    Ptr<SRV> view;
    double stamp=0;
    UINT sync=0,flags=0;
    bool active=false,reset=false,paused=false;
    Settings settings;
    void init(Device* game, Device* output,Size size,DXGI_FORMAT format){
        auto desc=imageDesc(size,format,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET);
        desc.MiscFlags=D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX|D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        check(game->CreateTexture2D(&desc,nullptr,src.put()),"shared source");
        Ptr<IDXGIResource1> resource;
        check(resource.from(src.get()),"shared resource interface");
        Handle h;
        check(resource->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ|DXGI_SHARED_RESOURCE_WRITE,
              nullptr,&h.h),"shared image handle");
        Ptr<ID3D11Device1> out;
        check(out.from(output),"presentation device");
        check(out->OpenSharedResource1(h.h,__uuidof(Texture),dst.out()),"open shared source");
        check(writer.from(src.get()),"source mutex");
        check(reader.from(dst.get()),"presentation mutex");
        check(output->CreateShaderResourceView(dst.get(),nullptr,view.put()),"shared image view");
    }
};

// Use a separate immediate context and a bounded ring. Only the final provided
// game image is copied. No game shader state is modified or read back to the CPU.
struct Resources {
    static constexpr unsigned count=3;
    Ptr<Texture> canvas;
    Slot slots[count];
    Renderer renderer;
    GpuTimer timer;
    Size input{},output{};
    void init(Device* game,Device* display,Size source,Size target,DXGI_FORMAT fmt,UINT usage){
        input=source;output=target;
        UINT bind=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        if(usage&DXGI_USAGE_UNORDERED_ACCESS)bind|=D3D11_BIND_UNORDERED_ACCESS;
        auto d=imageDesc(source,fmt,bind);
        check(game->CreateTexture2D(&d,nullptr,canvas.put()),"game render surface");
        for(auto& slot:slots)slot.init(game,display,input,fmt);
        renderer.init(display,source,target);
        renderer.warmup();
        timer.init(display);
    }
};
struct Counter {
    double previous=0,printAt=0;
    uint32_t base=0,mid=0,total=0,frames=0,tween=0,lastDropped=0;
    void note(Controls& ctl,UINT hz,uint32_t state,uint32_t dropped,double ms){
        auto s=ctl.s;
        if(s){
            s->state=state;s->captures=frames;s->midpoints=tween;
            s->misses=dropped;s->outputSeq=frames+tween;
        }
        double t=now();
        if(!previous){previous=t;printAt=t;return;}
        double dt=t-previous;
        if(dt<0.75)return;
        float render=float(base/dt),send=float(total/dt),synthetic=float(mid/dt);
        if(s){s->inputFPS=render;s->submitFPS=send;s->genFPS=synthetic;s->gpuMs=float(ms);}
        if(t-printAt>3.0 || dropped!=lastDropped){
            log("real=%.1f fps   mid=%.1f fps   submitted=%.1f fps   GPU=%.2f ms   display=%u Hz   state=%u   dropped=%u   total=%u+%u",
                render,synthetic,send,ms,hz,state,dropped,frames,tween);
            lastDropped=dropped;printAt=t;
        }
        base=mid=total=0;previous=t;
    }
};

struct Pacer {
    Handle timer;
    void init(){
        timer.reset(CreateWaitableTimerExW(nullptr,nullptr,0x2,TIMER_ALL_ACCESS));
        if(!timer)timer.reset(CreateWaitableTimerW(nullptr,FALSE,nullptr));
    }
    void until(double target){
        double seconds=target-now();
        if(seconds<=0.00005 || seconds>0.05)return;
        if(timer){
            LARGE_INTEGER due{};due.QuadPart=-LONGLONG(seconds*10000000.);
            if(SetWaitableTimer(timer.h,&due,0,nullptr,nullptr,FALSE)){
                WaitForSingleObject(timer.h,52);return;
            }
        }
        if(seconds>0.001) Sleep(DWORD(seconds*1000.));
    }
};
struct Presenter {
    HWND window=nullptr;
    Monitor monitor;
    Controls ctl;
    Ptr<Device> game,display;
    Ptr<DC> sourceDC;
    Ptr<IDXGISwapChain4> native;
    Ptr<RTV> back;
    DXGI_SWAP_CHAIN_DESC1 appDesc{};
    Handle thread,ready,capacity,halt;
    Pacer limitTimer,midTimer;
    std::atomic<HRESULT> fault{S_OK};
    std::atomic<uint32_t> dropped{0};
    std::atomic<UINT> pending{0};
    Resources* r=nullptr;
    unsigned write=0,read=0;
    uint32_t sourceSeq=0;
    double nextCapture=0;
    int scheduledLimit=0;
    Counter stats;
    bool testHost=false;
    Presenter()=default;
    Presenter(const Presenter&)=delete;
    ~Presenter(){
        stop();
        if(stats.frames)log("Session end. %u real and %u midpoint presents succeeded, %u captures dropped.",stats.frames,stats.tween,dropped.load());
        back.reset();
        delete r;
    }
    void prepare(Device* dev,HWND wnd,const DXGI_SWAP_CHAIN_DESC1& desc){
        game=Ptr<Device>(dev);
        game->GetImmediateContext(sourceDC.put());
        appDesc=desc;
        window=wnd;
        ctl.load();
        monitor.read(wnd);
        Ptr<IDXGIDevice> dxgi;
        Ptr<IDXGIAdapter> adapter;
        check(dxgi.from(dev),"DXGI game device");
        check(dxgi->GetAdapter(adapter.put()),"game GPU");
        DXGI_ADAPTER_DESC info{};
        check(adapter->GetDesc(&info),"GPU details");
        char gpu[256]{};
        WideCharToMultiByte(CP_UTF8,0,info.Description,-1,gpu,sizeof(gpu),nullptr,nullptr);
        log("Slipstream 1.4.0 / Direct3D 11. GPU %s, %04X:%04X, %llu MiB. Desktop %ux%u %u Hz.",
            gpu,info.VendorId,info.DeviceId,(unsigned long long)(info.DedicatedVideoMemory>>20),
            monitor.desktop.x,monitor.desktop.y,monitor.hz);
        wchar_t name[1024]{};
        GetModuleFileNameW(nullptr,name,1024);
        const auto exe=wcsrchr(name,L'\\');
        testHost=exe && !_wcsicmp(exe+1,L"SlipstreamProbe.exe");
        display=createDevice(adapter.get());
        require(display.get()!=dev,"separate presentation device");
        auto other=adapterInfo(display.get());
        require(other.AdapterLuid.HighPart==info.AdapterLuid.HighPart &&
                other.AdapterLuid.LowPart==info.AdapterLuid.LowPart,"same display GPU");
        r=new Resources;
        auto in=Size{desc.Width,desc.Height};
        r->init(dev,display.get(),in,monitor.output(wnd,in,ctl),desc.Format,desc.BufferUsage);
        log("Input %ux%u, output %ux%u. Mode=%d, detail=%d, sharpen=%d, limit=%d.",
            r->input.x,r->input.y,r->output.x,r->output.y,ctl.cfg.mode,ctl.cfg.detail,ctl.cfg.sharpen,ctl.cfg.maxBase);
        limitTimer.init();midTimer.init();
    }
    void attach(IDXGISwapChain1* real){
        check(native.from(real),"DXGI 1.5 swap chain");
        ctl.connect(testHost);
        start();
    }
    void start(){
        Ptr<Texture> t;
        check(native->GetBuffer(0,__uuidof(Texture),t.out()),"presentation back buffer");
        check(display->CreateRenderTargetView(t.get(),nullptr,back.put()),"presentation output");
        if(appDesc.Flags&DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)native->SetMaximumFrameLatency(2);
        ctl.dimensions(r->input,r->output,monitor.hz);
        fault.store(S_OK);pending.store(0);
        write=read=0;nextCapture=0;scheduledLimit=0;
        ready.reset(CreateSemaphoreW(nullptr,0,Resources::count,nullptr));
        capacity.reset(CreateSemaphoreW(nullptr,Resources::count,Resources::count,nullptr));
        halt.reset(CreateEventW(nullptr,TRUE,FALSE,nullptr));
        require(ready && capacity && halt,"frame queue events");
        thread.reset(CreateThread(nullptr,0,&threadMain,this,0,nullptr));
        require(bool(thread),"presentation worker");
        log("Presentation ready.");
    }
    void stop(){
        if(!thread)return;
        SetEvent(halt.h);
        DWORD own=GetCurrentThreadId();
        if(own==GetWindowThreadProcessId(window,nullptr)){
            // Present can send a synchronous window message. Service sent messages
            // during teardown without consuming any queued game input.
            while(MsgWaitForMultipleObjects(1,&thread.h,FALSE,50,QS_SENDMESSAGE)!=WAIT_OBJECT_0){
                MSG msg;PeekMessageW(&msg,nullptr,0,0,PM_NOREMOVE);
            }
        }else WaitForSingleObject(thread.h,INFINITE);
        thread.reset();
        back.reset();
        if(r){r->renderer.dc()->ClearState();r->renderer.dc()->Flush();}
    }
    static DWORD WINAPI threadMain(void* object){
        Presenter* self=static_cast<Presenter*>(object);
        HRESULT error=S_OK;
        try { self->run(); }
        catch(Failure f){
            log("Presentation stopped at %s, error %08lX.",f.where,(unsigned long)f.code);
            error=f.code;
        } catch(...){error=E_FAIL;log("Unhandled error on presentation worker.");}
        if(FAILED(error)){
            self->fault.store(error);
            if(self->ctl.s)self->ctl.s->state=7;
            SetEvent(self->halt.h);
        }
        return 0;
    }
    HRESULT submit(UINT sync,UINT flags){
        if(FAILED(fault.load()))return fault.load();
        if(flags&DXGI_PRESENT_TEST)return IsIconic(window)?DXGI_STATUS_OCCLUDED:S_OK;
        if(!r || !thread)return DXGI_ERROR_INVALID_CALL;
        HWND fg=GetForegroundWindow();
        DWORD pid=0;if(fg)GetWindowThreadProcessId(fg,&pid);
        bool active=testHost || (pid==GetCurrentProcessId() && !IsIconic(window));
        ctl.update(active,now());
        bool fast=(flags&DXGI_PRESENT_DO_NOT_WAIT)!=0;
        int cap=(active && !fast) ? ctl.cfg.maxBase:0;
        if(cap!=scheduledLimit){nextCapture=0;scheduledLimit=cap;}
        if(cap && nextCapture)limitTimer.until(nextCapture);
        HANDLE gates[]={halt.h,capacity.h};
        DWORD wait=WaitForMultipleObjects(2,gates,FALSE,fast?0:45);
        if(wait!=WAIT_OBJECT_0+1){
            if(FAILED(fault.load()))return fault.load();
            if(fast)return DXGI_ERROR_WAS_STILL_DRAWING;
            dropped.fetch_add(1);ctl.reset=true;return S_OK;
        }
        auto& slot=r->slots[write];
        HRESULT hr=slot.writer->AcquireSync(0,fast?0:35);
        if(hr!=S_OK) {
            ReleaseSemaphore(capacity.h,1,nullptr);
            if(hr==HRESULT(WAIT_TIMEOUT)){
                if(fast)return DXGI_ERROR_WAS_STILL_DRAWING;
                dropped.fetch_add(1);ctl.reset=true;return S_OK;
            }
            return FAILED(hr)?hr:E_FAIL;
        }
        sourceDC->CopyResource(slot.src.get(),r->canvas.get());
        hr=slot.writer->ReleaseSync(1);
        sourceDC->Flush();
        if(FAILED(hr)){ReleaseSemaphore(capacity.h,1,nullptr);return hr;}
        slot.stamp=now();slot.active=active;slot.paused=ctl.paused;
        if(cap){
            // Advance an absolute deadline, so timer overshoot and GPU copy
            // overhead do not accumulate. Rebase after any substantial stall
            // instead of submitting a burst of short frames to catch up.
            const double interval=1.0/cap;
            if(!nextCapture || std::abs(slot.stamp-nextCapture)>interval*0.20)
                nextCapture=slot.stamp;
            nextCapture+=interval;
        }
        slot.reset=ctl.reset || (flags&DXGI_PRESENT_RESTART);ctl.reset=false;
        slot.sync=sync;
        slot.flags=sync?0:(flags&DXGI_PRESENT_ALLOW_TEARING);
        slot.settings=ctl.cfg;
        write=(write+1)%Resources::count;
        sourceSeq++;
        if(ctl.s)ctl.s->sourceSeq=sourceSeq;
        pending.fetch_add(1);
        ReleaseSemaphore(ready.h,1,nullptr);
        return S_OK;
    }
    void run(){
        HANDLE signals[]={halt.h,ready.h};
        double previous=0,period=1.0/60,realTime=0;
        bool previousGood=false,adaptive=false;
        bool first=true,firstMid=true;
        auto& render=r->renderer;
        while(WaitForMultipleObjects(2,signals,FALSE,INFINITE)==WAIT_OBJECT_0+1){
            pending.fetch_sub(1);
            auto& slot=r->slots[read];
            HRESULT got=slot.reader->AcquireSync(1,150);
            unsigned tries=0;
            while(got==HRESULT(WAIT_TIMEOUT) && ++tries<20){
                if(WaitForSingleObject(halt.h,0)==WAIT_OBJECT_0)return;
                got=slot.reader->AcquireSync(1,150);
            }
            if(got!=S_OK)throw Failure{FAILED(got)?got:DXGI_ERROR_WAIT_TIMEOUT,"acquire game frame"};
            if(WaitForSingleObject(halt.h,0)==WAIT_OBJECT_0){slot.reader->ReleaseSync(0);return;}
            Settings opts=slot.settings;
            UINT sync=slot.sync,flags=slot.flags;
            double delta=slot.stamp-previous;
            bool good=slot.active && !slot.paused;
            bool timing=previous>0 && delta>=0.002 && delta<=0.075;
            if(timing){
                double clipped=std::clamp(delta,period*0.55,period*1.6);
                period=0.78*period+0.22*clipped;
            }else period=opts.maxBase ? 1.0/opts.maxBase : 1.0/60;
            double rate=1.0/period;
            if(rate<monitor.hz*0.88 && rate>28)adaptive=true;
            if(rate>monitor.hz*0.98 || rate<24)adaptive=false;
            bool want=opts.mode==2 || (opts.mode==1 && adaptive);
            bool interpolate=want && good && previousGood && !slot.reset && timing && sync<=1;
            uint32_t state=!opts.mode?0:!slot.active?4:slot.paused?5:!want?3:interpolate?2:1;
            const bool stabilize=opts.temporal && good && previousGood && !slot.reset && timing;
            previous=slot.stamp; previousGood=good;
            // Once ingest is queued, the shared input can be returned to the
            // producer. The rest of interpolation uses private local textures.
            r->timer.begin(render.dc());
            render.ingest(slot.view.get(),opts);
            check(slot.reader->ReleaseSync(0),"return input");
            read=(read+1)%Resources::count;
            ReleaseSemaphore(capacity.h,1,nullptr);
            if(interpolate || stabilize){
                render.interpolate(interpolate?back.get():nullptr,stabilize);
                if(!interpolate)render.real(back.get());
            }
            else {render.skip();render.real(back.get());}
            r->timer.end(render.dc());
            if(interpolate){
                if(!sync && realTime && pending.load()==0){
                    double next=realTime+period*0.42;
                    if(next>now())render.dc()->Flush();
                    midTimer.until(next);
                }
                double showTime=now();
                HRESULT hr=native->Present(sync,flags);
                check(hr,"present interpolated frame");
                if(hr==S_OK){
                    stats.mid++;stats.total++;stats.tween++;
                    if(firstMid){log("First generated midpoint submitted.");firstMid=false;}
                }
                render.real(back.get());
                if(!sync){
                    render.dc()->Flush();
                    // Capped delay avoids a long hold after a sporadic slow frame.
                    double windowTime=std::min(period*0.50,0.020);
                    if(pending.load()>1)windowTime*=0.4;
                    midTimer.until(showTime+windowTime);
                }
            }
            realTime=now();
            HRESULT hr=native->Present(sync,flags);
            check(hr,"present real frame");
            if(hr==S_OK){
                stats.base++;stats.total++;stats.frames++;
                if(first){log("First real frame submitted, sync=%u flags=0x%X.",sync,flags);first=false;}
            }else {state=6;previousGood=false;}
            stats.note(ctl,monitor.hz,state,dropped.load(),r->timer.ms);
        }
    }
};
} // namespace slip
