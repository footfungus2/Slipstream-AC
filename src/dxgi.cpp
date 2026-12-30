// Slipstream for Assetto Corsa x64. Only public DXGI factories and swap chains
// are wrapped. No process injection, instruction patches, or driver changes.
#include "swapchain.hpp"
namespace slip {
inline bool factoryId(REFIID id) {
    return id==__uuidof(IUnknown)||id==__uuidof(IDXGIObject)||id==__uuidof(IDXGIFactory)
        ||id==__uuidof(IDXGIFactory1)||id==__uuidof(IDXGIFactory2)||id==__uuidof(IDXGIFactory3)
        ||id==__uuidof(IDXGIFactory4)||id==__uuidof(IDXGIFactory5)||id==__uuidof(IDXGIFactory6)
        ||id==__uuidof(IDXGIFactory7);
}
class Factory final : public IDXGIFactory7 {
    std::atomic<ULONG> refs{1};
    Ptr<IDXGIFactory7> f;
public:
    explicit Factory(IDXGIFactory7* v):f(v){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out)override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(!factoryId(id))return f->QueryInterface(id,out);
        *out=static_cast<IDXGIFactory7*>(this);AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef()override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release()override{auto n=--refs;if(!n)delete this;return n;}
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID key,UINT n,const void* data)override{return f->SetPrivateData(key,n,data);}
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID id,const IUnknown* obj)override{return f->SetPrivateDataInterface(id,obj);}
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID id,UINT* n,void* v)override{return f->GetPrivateData(id,n,v);}
    HRESULT STDMETHODCALLTYPE GetParent(REFIID id,void** obj)override{return f->GetParent(id,obj);}
    HRESULT STDMETHODCALLTYPE EnumAdapters(UINT index,IDXGIAdapter** a)override{return f->EnumAdapters(index,a);}
    HRESULT STDMETHODCALLTYPE MakeWindowAssociation(HWND wnd,UINT flags)override{return f->MakeWindowAssociation(wnd,flags);}
    HRESULT STDMETHODCALLTYPE GetWindowAssociation(HWND* wnd)override{return f->GetWindowAssociation(wnd);}
    HRESULT STDMETHODCALLTYPE CreateSwapChain(IUnknown* dev,DXGI_SWAP_CHAIN_DESC* d,IDXGISwapChain** chain)override {
        if(d && chain){
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width=d->BufferDesc.Width;desc.Height=d->BufferDesc.Height;desc.Format=d->BufferDesc.Format;
            desc.SampleDesc=d->SampleDesc;desc.BufferUsage=d->BufferUsage;desc.BufferCount=d->BufferCount;
            desc.Scaling=DXGI_SCALING_STRETCH;desc.SwapEffect=d->SwapEffect;
            desc.AlphaMode=DXGI_ALPHA_MODE_UNSPECIFIED;desc.Flags=d->Flags;
            DXGI_SWAP_CHAIN_FULLSCREEN_DESC full{d->BufferDesc.RefreshRate,d->BufferDesc.ScanlineOrdering,d->BufferDesc.Scaling,d->Windowed};
            if(auto own=tryChain(f.get(),dev,d->OutputWindow,desc,&full,nullptr)){*chain=own;return S_OK;}
        }
        return f->CreateSwapChain(dev,d,chain);
    }
    HRESULT STDMETHODCALLTYPE CreateSoftwareAdapter(HMODULE m,IDXGIAdapter** a)override{return f->CreateSoftwareAdapter(m,a);}
    HRESULT STDMETHODCALLTYPE EnumAdapters1(UINT i,IDXGIAdapter1** a)override{return f->EnumAdapters1(i,a);}
    BOOL STDMETHODCALLTYPE IsCurrent()override{return f->IsCurrent();}
    BOOL STDMETHODCALLTYPE IsWindowedStereoEnabled()override{return f->IsWindowedStereoEnabled();}
    HRESULT STDMETHODCALLTYPE CreateSwapChainForHwnd(IUnknown* dev,HWND wnd,const DXGI_SWAP_CHAIN_DESC1* d,
        const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs,IDXGIOutput* restrictOutput,IDXGISwapChain1** out)override{
        if(d && out)if(auto own=tryChain(f.get(),dev,wnd,*d,fs,restrictOutput)){*out=own;return S_OK;}
        return f->CreateSwapChainForHwnd(dev,wnd,d,fs,restrictOutput,out);
    }
    HRESULT STDMETHODCALLTYPE CreateSwapChainForCoreWindow(IUnknown* dev,IUnknown* w,const DXGI_SWAP_CHAIN_DESC1* d,
        IDXGIOutput* o,IDXGISwapChain1** c)override{return f->CreateSwapChainForCoreWindow(dev,w,d,o,c);}
    HRESULT STDMETHODCALLTYPE GetSharedResourceAdapterLuid(HANDLE h,LUID* l)override{return f->GetSharedResourceAdapterLuid(h,l);}
    HRESULT STDMETHODCALLTYPE RegisterStereoStatusWindow(HWND wnd,UINT m,DWORD* c)override{return f->RegisterStereoStatusWindow(wnd,m,c);}
    HRESULT STDMETHODCALLTYPE RegisterStereoStatusEvent(HANDLE h,DWORD* c)override{return f->RegisterStereoStatusEvent(h,c);}
    void STDMETHODCALLTYPE UnregisterStereoStatus(DWORD c)override{f->UnregisterStereoStatus(c);}
    HRESULT STDMETHODCALLTYPE RegisterOcclusionStatusWindow(HWND wnd,UINT m,DWORD* c)override{return f->RegisterOcclusionStatusWindow(wnd,m,c);}
    HRESULT STDMETHODCALLTYPE RegisterOcclusionStatusEvent(HANDLE h,DWORD* c)override{return f->RegisterOcclusionStatusEvent(h,c);}
    void STDMETHODCALLTYPE UnregisterOcclusionStatus(DWORD c)override{f->UnregisterOcclusionStatus(c);}
    HRESULT STDMETHODCALLTYPE CreateSwapChainForComposition(IUnknown* d,const DXGI_SWAP_CHAIN_DESC1* x,IDXGIOutput* o,IDXGISwapChain1** c)override{
        return f->CreateSwapChainForComposition(d,x,o,c);
    }
    UINT STDMETHODCALLTYPE GetCreationFlags()override{return f->GetCreationFlags();}
    HRESULT STDMETHODCALLTYPE EnumAdapterByLuid(LUID l,REFIID id,void** a)override{return f->EnumAdapterByLuid(l,id,a);}
    HRESULT STDMETHODCALLTYPE EnumWarpAdapter(REFIID id,void** a)override{return f->EnumWarpAdapter(id,a);}
    HRESULT STDMETHODCALLTYPE CheckFeatureSupport(DXGI_FEATURE ftr,void* data,UINT size)override{return f->CheckFeatureSupport(ftr,data,size);}
    HRESULT STDMETHODCALLTYPE EnumAdapterByGpuPreference(UINT i,DXGI_GPU_PREFERENCE p,REFIID id,void** a)override{
        return f->EnumAdapterByGpuPreference(i,p,id,a);
    }
    HRESULT STDMETHODCALLTYPE RegisterAdaptersChangedEvent(HANDLE e,DWORD* cookie)override{return f->RegisterAdaptersChangedEvent(e,cookie);}
    HRESULT STDMETHODCALLTYPE UnregisterAdaptersChangedEvent(DWORD c)override{return f->UnregisterAdaptersChangedEvent(c);}
};

HMODULE systemDXGI(){
    static HMODULE real=[](){
        wchar_t path[MAX_PATH+32]{};
        UINT n=GetSystemDirectoryW(path,MAX_PATH);
        if(n==0 || n>=MAX_PATH)return HMODULE{};
        wcscat(path,L"\\dxgi.dll");
        HMODULE dll=nullptr;
        if(GetModuleHandleExW(0,path,&dll) && dll!=module)return dll;
        dll=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(dll && dll!=module)return dll;
        // Some application loaders only support the original absolute-path
        // LoadLibrary contract. Do not perform any unqualified DLL search.
        dll=LoadLibraryW(path);
        return dll!=module?dll:HMODULE{};
    }();
    return real;
}
HRESULT makeFactory(int version,UINT flags,REFIID id,void** out){
    const bool enabledHere=isEnabled();
    const char* name=version==0?"CreateDXGIFactory":version==1?"CreateDXGIFactory1":"CreateDXGIFactory2";
    static std::atomic<unsigned> attempts{};
    if(enabledHere && attempts++<4)log("Request %s factory %08lX.",name,(unsigned long)id.Data1);
    HRESULT hr=version==2?CreateDXGIFactory2(flags,id,out):version==1?CreateDXGIFactory1(id,out):CreateDXGIFactory(id,out);
    if(FAILED(hr))log("Windows %s returned 0x%08lX",name,(unsigned long)hr);
    if(FAILED(hr) || !out || !*out || !factoryId(id) || !enabledHere)return hr;
    IUnknown* obj=static_cast<IUnknown*>(*out);
    Ptr<IDXGIFactory7> f;
    if(SUCCEEDED(f.from(obj))){
        if(auto proxy=new(std::nothrow) Factory(f.get())){
            *out=static_cast<IDXGIFactory7*>(proxy);obj->Release();
            static std::atomic<unsigned> count{};
            if(count++<3)log("Factory ready via %s.",name);
        }
    }else log("Windows DXGI 1.6 factory unavailable. Game uses its normal output.");
    return hr;
}
} // namespace slip

extern "C" BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH)slip::module=module;
    return TRUE;
}
extern "C" HRESULT WINAPI slipFactory(REFIID id,void** out){return slip::makeFactory(0,0,id,out);}
extern "C" HRESULT WINAPI slipFactory1(REFIID id,void** out){return slip::makeFactory(1,0,id,out);}
extern "C" HRESULT WINAPI slipFactory2(UINT flags,REFIID id,void** out){return slip::makeFactory(2,flags,id,out);}

// Forward the remaining system DXGI exports with their original x64 ABI.
extern "C" HRESULT WINAPI slipUnavailable(){return E_NOTIMPL;}
extern "C" FARPROC WINAPI slipSystemExport(const char* name){
    auto lib=slip::systemDXGI();
    auto address=lib && lib!=slip::module ? GetProcAddress(lib,name):nullptr;
    return address ? address : reinterpret_cast<FARPROC>(slipUnavailable);
}
