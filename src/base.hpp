#pragma once
#ifndef WINVER
# define WINVER 0x0A00
# define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <cmath>
#include <algorithm>
#include <utility>
#include <atomic>
#include <new>

namespace slip {
// Narrow, move-only COM owner. put() is only for [out] parameters.
template<class T> struct Ptr {
    T* p=nullptr;
    Ptr()=default;
    explicit Ptr(T* obj):p(obj) { if(p) p->AddRef(); }
    Ptr(const Ptr&)=delete;
    Ptr& operator=(const Ptr&)=delete;
    Ptr(Ptr&& r) noexcept:p(std::exchange(r.p,nullptr)) {}
    Ptr& operator=(Ptr&& r) noexcept { if(this!=&r){reset();p=std::exchange(r.p,nullptr);} return *this; }
    ~Ptr(){reset();}
    void reset(){ if(auto old=std::exchange(p,nullptr)) old->Release(); }
    T* get() const {return p;}
    T* detach(){return std::exchange(p,nullptr);}
    T** put(){ reset(); return &p; }
    void** out(){return reinterpret_cast<void**>(put());}
    T* operator->()const{return p;}
    explicit operator bool() const{return p!=nullptr;}
    template<class U> HRESULT from(U* other){
        return other ? other->QueryInterface(__uuidof(T),out()) : E_POINTER;
    }
};

struct Handle {
    HANDLE h=nullptr;
    Handle()=default;
    explicit Handle(HANDLE in):h(in){}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    ~Handle(){reset();}
    void reset(HANDLE next=nullptr){if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h);h=next;}
    explicit operator bool()const{return h&&h!=INVALID_HANDLE_VALUE;}
};
struct Failure { HRESULT code; const char *where; };
inline void check(HRESULT hr,const char* what){if(FAILED(hr))throw Failure{hr,what};}
inline void require(bool v,const char* what){if(!v)throw Failure{E_FAIL,what};}
inline void logFailure(FILE *file,Failure err){
    std::fprintf(file,"%s (HRESULT 0x%08lX)\n",err.where,static_cast<unsigned long>(err.code));
}
inline double now(){
    static const double scale=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return 1.0/f.QuadPart;}();
    LARGE_INTEGER v; QueryPerformanceCounter(&v);return v.QuadPart*scale;
}
inline UINT ceiling(UINT n,UINT d){return (n+d-1)/d;}
inline bool sdr(DXGI_FORMAT format){
    return format==DXGI_FORMAT_R8G8B8A8_UNORM || format==DXGI_FORMAT_B8G8R8A8_UNORM;
}
struct Size {
    UINT x{},y{};
    bool operator==(const Size& rhs)const {return x==rhs.x && y==rhs.y;}
};
struct Settings {
    int mode=1; // 0 real only, 1 adaptive, 2 force 2x
    int detail=0; // 0 = normal, 1 = fine
    int sharpen=30;
    int hudLock=1;
    int maxBase=0;
    bool temporal=false;
    Size scene{};
    float panel[4]={};
};
using Device=ID3D11Device;
using DC=ID3D11DeviceContext;
using Texture=ID3D11Texture2D;
using SRV=ID3D11ShaderResourceView;
using RTV=ID3D11RenderTargetView;
using UAV=ID3D11UnorderedAccessView;
using PS=ID3D11PixelShader;
using CS=ID3D11ComputeShader;
constexpr auto COLOR=DXGI_FORMAT_R8G8B8A8_UNORM;
inline D3D11_TEXTURE2D_DESC imageDesc(Size n, DXGI_FORMAT fmt, UINT bind){
    D3D11_TEXTURE2D_DESC d{};
    d.Width=n.x; d.Height=n.y;
    d.Format=fmt; d.MipLevels=1; d.ArraySize=1; d.SampleDesc.Count=1;
    d.Usage=D3D11_USAGE_DEFAULT; d.BindFlags=bind;
    return d;
}
inline Ptr<Device> createDevice(IDXGIAdapter* adapter){
    Ptr<Device> d;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL actual{};
    check(D3D11CreateDevice(adapter,D3D_DRIVER_TYPE_UNKNOWN,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
              levels,2,D3D11_SDK_VERSION,d.put(),&actual,nullptr),"D3D11 device on the selected GPU");
    return d;
}
inline DXGI_ADAPTER_DESC adapterInfo(Device *dev){
    Ptr<IDXGIDevice> dxgi; Ptr<IDXGIAdapter> adapter; DXGI_ADAPTER_DESC desc{};
    check(dxgi.from(dev),"IDXGIDevice");
    check(dxgi->GetAdapter(adapter.put()),"app adapter");
    check(adapter->GetDesc(&desc),"adapter info");
    return desc;
}
} // namespace slip
