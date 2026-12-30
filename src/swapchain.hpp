#pragma once
#include "presenter.hpp"
#include <memory>

namespace slip {
inline std::atomic<bool> mainChain{false};
inline bool swapId(REFIID id) {
    return id==__uuidof(IUnknown) || id==__uuidof(IDXGIObject) || id==__uuidof(IDXGIDeviceSubObject)
        || id==__uuidof(IDXGISwapChain) || id==__uuidof(IDXGISwapChain1)
        || id==__uuidof(IDXGISwapChain2) || id==__uuidof(IDXGISwapChain3) || id==__uuidof(IDXGISwapChain4);
}

class Chain final: public IDXGISwapChain4 {
    std::atomic<ULONG> refs{1};
    Presenter p;
    IDXGISwapChain4* sc()const{return p.native.get();}
    bool primary=false;
public:
    ~Chain(){if(primary)mainChain.store(false);}
    void open(IDXGIFactory7* factory,Device* dev,HWND wnd,DXGI_SWAP_CHAIN_DESC1 desc,IDXGIOutput* restrictOutput){
        p.prepare(dev,wnd,desc);
        DXGI_SWAP_CHAIN_DESC1 output=desc;
        output.Width=p.r->output.x;output.Height=p.r->output.y;
        output.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        output.BufferCount=std::clamp<UINT>(desc.BufferCount,2,4);
        output.Scaling=DXGI_SCALING_STRETCH;
        output.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        output.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
        output.Flags &= (DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING|DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
        Ptr<IDXGISwapChain1> real;
        check(factory->CreateSwapChainForHwnd(p.display.get(),wnd,&output,nullptr,restrictOutput,real.put()),
              "create display swap chain");
        p.attach(real.get());
        primary=true;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out)override{
        if(!out)return E_POINTER;
        *out=nullptr;
        if(!swapId(id))return E_NOINTERFACE;
        *out=static_cast<IDXGISwapChain4*>(this); AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release()override{auto n=--refs;if(!n)delete this;return n;}
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID key,UINT size,const void* data)override{return sc()->SetPrivateData(key,size,data);}
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID id,const IUnknown* obj)override{return sc()->SetPrivateDataInterface(id,obj);}
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID id,UINT* n,void* v)override{return sc()->GetPrivateData(id,n,v);}
    HRESULT STDMETHODCALLTYPE GetParent(REFIID id,void** obj)override{return sc()->GetParent(id,obj);}
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID id,void** obj)override{return p.game->QueryInterface(id,obj);}
    HRESULT STDMETHODCALLTYPE Present(UINT sync,UINT flags)override{return p.submit(sync,flags);}
    HRESULT STDMETHODCALLTYPE GetBuffer(UINT index,REFIID id,void** obj)override{
        if(!obj)return E_POINTER;
        *obj=nullptr;
        if(index!=0 || !p.r)return DXGI_ERROR_INVALID_CALL;
        return p.r->canvas->QueryInterface(id,obj);
    }
    HRESULT STDMETHODCALLTYPE SetFullscreenState(BOOL fs,IDXGIOutput*)override{
        return fs?DXGI_ERROR_NOT_CURRENTLY_AVAILABLE:S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFullscreenState(BOOL* fs,IDXGIOutput** target)override{return sc()->GetFullscreenState(fs,target);}
    HRESULT STDMETHODCALLTYPE GetDesc(DXGI_SWAP_CHAIN_DESC* d)override{
        HRESULT hr=sc()->GetDesc(d);
        if(SUCCEEDED(hr)){
            d->BufferDesc.Width=p.appDesc.Width;d->BufferDesc.Height=p.appDesc.Height;
            d->BufferDesc.Format=p.appDesc.Format;
            d->BufferCount=p.appDesc.BufferCount;d->BufferUsage=p.appDesc.BufferUsage;
            d->Flags=p.appDesc.Flags;d->SwapEffect=p.appDesc.SwapEffect;
        }
        return hr;
    }
    HRESULT STDMETHODCALLTYPE ResizeBuffers(UINT count,UINT w,UINT h,DXGI_FORMAT fmt,UINT flags)override{
        if(fmt==DXGI_FORMAT_UNKNOWN)fmt=p.appDesc.Format;
        if(!sdr(fmt))return DXGI_ERROR_UNSUPPORTED;
        RECT area{};GetClientRect(p.window,&area);
        if(!w)w=UINT(std::max<LONG>(0,area.right));
        if(!h)h=UINT(std::max<LONG>(0,area.bottom));
        if(w<64 || h<64 || w>7680 || h>4320)return DXGI_ERROR_INVALID_CALL;
        if(!count)count=p.appDesc.BufferCount;
        auto changed=p.appDesc;
        changed.Width=w;changed.Height=h;changed.BufferCount=count;changed.Format=fmt;changed.Flags=flags;
        log("Resize requested: %ux%u format=%u.",w,h,UINT(fmt));
        try {
            p.stop();
            p.monitor.read(p.window);
            std::unique_ptr<Resources> next(new Resources);
            Size input{w,h};
            next->init(p.game.get(),p.display.get(),input,p.monitor.output(p.window,input,p.ctl),fmt,changed.BufferUsage);
            UINT f=flags&(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING|DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
            HRESULT hr=sc()->ResizeBuffers(std::clamp(count,2u,4u),next->output.x,next->output.y,fmt,f);
            if(FAILED(hr)){
                // The original display buffer is still valid. Build a fresh input
                // ring since one or more old slots might have been queued.
                auto previous=std::make_unique<Resources>();
                previous->init(p.game.get(),p.display.get(),p.r->input,p.r->output,p.appDesc.Format,p.appDesc.BufferUsage);
                previous->canvas=std::move(p.r->canvas);
                delete p.r;p.r=previous.release();
                p.start();return hr;
            }
            delete p.r;p.r=next.release();p.appDesc=changed;p.start();
            return S_OK;
        }catch(Failure err){log("Resize failed: %s 0x%08lX",err.where,(unsigned long)err.code);p.fault=err.code;return err.code;}
        catch(...){p.fault=E_OUTOFMEMORY;return E_OUTOFMEMORY;}
    }
    HRESULT STDMETHODCALLTYPE ResizeTarget(const DXGI_MODE_DESC* desc)override{return sc()->ResizeTarget(desc);}
    HRESULT STDMETHODCALLTYPE GetContainingOutput(IDXGIOutput** o)override{return sc()->GetContainingOutput(o);}
    HRESULT STDMETHODCALLTYPE GetFrameStatistics(DXGI_FRAME_STATISTICS* stats)override{return sc()->GetFrameStatistics(stats);}
    HRESULT STDMETHODCALLTYPE GetLastPresentCount(UINT* n)override{return sc()->GetLastPresentCount(n);}
    HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_SWAP_CHAIN_DESC1* d)override{if(!d)return E_POINTER;*d=p.appDesc;return S_OK;}
    HRESULT STDMETHODCALLTYPE GetFullscreenDesc(DXGI_SWAP_CHAIN_FULLSCREEN_DESC* d)override{return sc()->GetFullscreenDesc(d);}
    HRESULT STDMETHODCALLTYPE GetHwnd(HWND* w)override{return sc()->GetHwnd(w);}
    HRESULT STDMETHODCALLTYPE GetCoreWindow(REFIID id,void** w)override{return sc()->GetCoreWindow(id,w);}
    HRESULT STDMETHODCALLTYPE Present1(UINT sync,UINT flags,const DXGI_PRESENT_PARAMETERS*)override{return p.submit(sync,flags);}
    BOOL STDMETHODCALLTYPE IsTemporaryMonoSupported()override{return sc()->IsTemporaryMonoSupported();}
    HRESULT STDMETHODCALLTYPE GetRestrictToOutput(IDXGIOutput** o)override{return sc()->GetRestrictToOutput(o);}
    HRESULT STDMETHODCALLTYPE SetBackgroundColor(const DXGI_RGBA* c)override{return sc()->SetBackgroundColor(c);}
    HRESULT STDMETHODCALLTYPE GetBackgroundColor(DXGI_RGBA* c)override{return sc()->GetBackgroundColor(c);}
    HRESULT STDMETHODCALLTYPE SetRotation(DXGI_MODE_ROTATION rot)override{return sc()->SetRotation(rot);}
    HRESULT STDMETHODCALLTYPE GetRotation(DXGI_MODE_ROTATION* rot)override{return sc()->GetRotation(rot);}
    HRESULT STDMETHODCALLTYPE SetSourceSize(UINT w,UINT h)override{
        if(w==p.appDesc.Width && h==p.appDesc.Height)return S_OK;
        return sc()->SetSourceSize(w,h);
    }
    HRESULT STDMETHODCALLTYPE GetSourceSize(UINT* w,UINT* h)override{
        if(!w || !h)return E_POINTER;
        *w=p.appDesc.Width;*h=p.appDesc.Height;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetMaximumFrameLatency(UINT n)override{return sc()->SetMaximumFrameLatency(n);}
    HRESULT STDMETHODCALLTYPE GetMaximumFrameLatency(UINT* n)override{return sc()->GetMaximumFrameLatency(n);}
    HANDLE STDMETHODCALLTYPE GetFrameLatencyWaitableObject()override{return sc()->GetFrameLatencyWaitableObject();}
    HRESULT STDMETHODCALLTYPE SetMatrixTransform(const DXGI_MATRIX_3X2_F* m)override{return sc()->SetMatrixTransform(m);}
    HRESULT STDMETHODCALLTYPE GetMatrixTransform(DXGI_MATRIX_3X2_F* m)override{return sc()->GetMatrixTransform(m);}
    UINT STDMETHODCALLTYPE GetCurrentBackBufferIndex()override{return 0;}
    HRESULT STDMETHODCALLTYPE CheckColorSpaceSupport(DXGI_COLOR_SPACE_TYPE c,UINT* flags)override{return sc()->CheckColorSpaceSupport(c,flags);}
    HRESULT STDMETHODCALLTYPE SetColorSpace1(DXGI_COLOR_SPACE_TYPE c)override{return sc()->SetColorSpace1(c);}
    HRESULT STDMETHODCALLTYPE ResizeBuffers1(UINT n,UINT w,UINT h,DXGI_FORMAT fmt,UINT flags,const UINT*,IUnknown* const*)override{
        return ResizeBuffers(n,w,h,fmt,flags);
    }
    HRESULT STDMETHODCALLTYPE SetHDRMetaData(DXGI_HDR_METADATA_TYPE t,UINT n,void* data)override{return sc()->SetHDRMetaData(t,n,data);}
};

inline Chain* tryChain(IDXGIFactory7* real,IUnknown* input,HWND wnd,DXGI_SWAP_CHAIN_DESC1 desc,
                       const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen,IDXGIOutput* bound){
    if(!wnd || !input || mainChain.load())return nullptr;
    RECT area{};GetClientRect(wnd,&area);
    if(!desc.Width)desc.Width=UINT(std::max<LONG>(0,area.right));
    if(!desc.Height)desc.Height=UINT(std::max<LONG>(0,area.bottom));
    if(desc.Width<600 || desc.Height<340)return nullptr;
    log("DXGI window: %ux%u format=%u effect=%u flags=0x%X samples=%u fullscreen=%d.",
        desc.Width,desc.Height,UINT(desc.Format),UINT(desc.SwapEffect),desc.Flags,desc.SampleDesc.Count,
        fullscreen && !fullscreen->Windowed);
    if(desc.Stereo || !sdr(desc.Format) || desc.SampleDesc.Count!=1 || (fullscreen && !fullscreen->Windowed)
       || desc.Width>7680 || desc.Height>4320 || !(desc.BufferUsage&DXGI_USAGE_RENDER_TARGET_OUTPUT)
       || desc.Flags&(DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED | DXGI_SWAP_CHAIN_FLAG_RESTRICTED_CONTENT |
                      DXGI_SWAP_CHAIN_FLAG_GDI_COMPATIBLE | DXGI_SWAP_CHAIN_FLAG_DISPLAY_ONLY)) {
        log("Unsupported window, passing through unchanged. Use a single SDR screen with exclusive fullscreen off."); return nullptr;
    }
    Ptr<Device> game;
    if(FAILED(game.from(input)) || game->GetFeatureLevel()<D3D_FEATURE_LEVEL_11_0)return nullptr;
    if(mainChain.exchange(true))return nullptr;
    try {
        auto chain=std::make_unique<Chain>();
        chain->open(real,game.get(),wnd,desc,bound);
        return chain.release();
    }catch(Failure err){log("Keeping original display. %s failed: 0x%08lX.",err.where,(unsigned long)err.code);}
    catch(...){log("Keeping original display. Allocation failed.");}
    mainChain=false;
    return nullptr;
}
} // namespace slip
