#pragma once
#include "base.hpp"
#include <cstdarg>

namespace slip {
constexpr unsigned kSignal=0x534C5031; // SLP1
constexpr unsigned kVersion=2;
inline const wchar_t* controlName(bool probe){
    if(!probe)return L"Local\\Slipstream.AC.v2";
    static wchar_t probeName[80]{};
    swprintf(probeName,80,L"Local\\Slipstream.Probe.v2.%lu",GetCurrentProcessId());
    return probeName;
}
inline HMODULE module{};
inline wchar_t basePath[1024]{},iniPath[1100]{},logPath[1100]{};
inline SRWLOCK logLock=SRWLOCK_INIT;
inline INIT_ONCE pathOnce=INIT_ONCE_STATIC_INIT;
inline bool enabled=false,defaultsOnly=false;
inline BOOL CALLBACK discover(PINIT_ONCE,void*,void**){
    wchar_t exe[1024]{};
    if(!GetModuleFileNameW(nullptr,exe,1024))return TRUE;
    const wchar_t *name=wcsrchr(exe,L'\\');
    if(!name || (_wcsicmp(name+1,L"acs.exe")!=0 &&
                 _wcsicmp(name+1,L"SlipstreamProbe.exe")!=0))return TRUE;
    auto n=GetModuleFileNameW(module,basePath,1024);
    if(!n || n>=1024)return TRUE;
    auto slash=wcsrchr(basePath,L'\\');
    if(!slash)return TRUE;
    *slash=0;
    swprintf(iniPath,1100,L"%ls\\Slipstream\\settings.ini",basePath);
    swprintf(logPath,1100,L"%ls\\Slipstream\\session.log",basePath);
    if(GetFileAttributesW(iniPath)==INVALID_FILE_ATTRIBUTES){
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)return TRUE;
        // The ZIP owns defaults.ini. Only create the user's file if absent,
        // including when two instances start at the same time.
        wchar_t defaults[1100]{};
        swprintf(defaults,1100,L"%ls\\Slipstream\\defaults.ini",basePath);
        DWORD attr=GetFileAttributesW(defaults);
        if(attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_DIRECTORY))return TRUE;
        if(!CopyFileW(defaults,iniPath,TRUE) && GetFileAttributesW(iniPath)==INVALID_FILE_ATTRIBUTES){
            // A read-only game folder can still run with bundled defaults.
            // Let the panel report failed saves instead of writing to them.
            defaultsOnly=true;
            wcscpy(iniPath,defaults);
        }
    }
    enabled=GetPrivateProfileIntW(L"Display",L"Enabled",1,iniPath)!=0;
    if(enabled){
        wchar_t old[1100]{};
        swprintf(old,1100,L"%ls\\Slipstream\\previous.log",basePath);
        MoveFileExW(logPath,old,MOVEFILE_REPLACE_EXISTING);
    }
    return TRUE;
}
inline bool isEnabled(){InitOnceExecuteOnce(&pathOnce,discover,nullptr,nullptr);return enabled;}
inline void log(const char* fmt,...){
    if(!enabled)return;
    SYSTEMTIME t{};GetLocalTime(&t);
    char message[1500]="";
    int i=snprintf(message,sizeof(message),"%02u:%02u:%02u.%03u  ",t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    va_list va; va_start(va,fmt);
    vsnprintf(message+i,sizeof(message)-i-2,fmt,va);
    va_end(va);
    size_t n=strlen(message);message[n++]='\r';message[n++]='\n';
    AcquireSRWLockExclusive(&logLock);
    Handle out(CreateFileW(logPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
        OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(out){DWORD sent;WriteFile(out.h,message,DWORD(n),&sent,nullptr);}
    ReleaseSRWLockExclusive(&logLock);
}
inline int pref(const wchar_t* key,int def,int low,int high) {
    int n=int(GetPrivateProfileIntW(L"Display",key,def,iniPath));
    return std::clamp(n,low,high);
}
inline bool setPref(const wchar_t* key,int n){
    if(defaultsOnly)return false;
    wchar_t text[24];swprintf(text,24,L"%d",n);
    return WritePrivateProfileStringW(L"Display",key,text,iniPath)!=FALSE;
}

// Both the native renderer and CSP run in the same user session. Keep this ABI
// strictly flat with 32-bit members and explicit field order in Slipstream.lua.
struct Shared {
    uint32_t magic,version,renderW,renderH,outputW,outputH,refresh,state;
    uint32_t mode,detail,sharp,hud,limit,captures,midpoints,misses;
    float inputFPS,submitFPS,genFPS,gpuMs;
    uint32_t seq,cmdMode,cmdDetail,cmdSharp,cmdHud,cmdLimit,save,ack;
    uint32_t panelSeq;
    float left,top,right,bottom;
    uint32_t cutSeq,heartbeat,paused,saved,flags,sourceSeq,outputSeq;
    uint32_t sceneW,sceneH,pointSource,reserved;
};
static_assert(sizeof(Shared)==44*4);

struct Controls {
    Settings cfg;
    Handle map;
    volatile Shared* s=nullptr;
    uint32_t lastPanel=0,lastCut=0,lastHeartbeat=0;
    double panelTime=-1,liveTime=-1;
    bool prevKey=false,protectMenus=true,scale=true,reset=false,paused=false;
    int requestedW=0,requestedH=0;
    Size input{},output{};
    ~Controls(){
        if(s){s->magic=0;UnmapViewOfFile(const_cast<Shared*>(s));}
    }
    void load(){
        cfg.mode=pref(L"Mode",1,0,2);
        cfg.detail=pref(L"Detail",0,0,1);
        cfg.sharpen=pref(L"Sharpness",30,0,100);
        cfg.hudLock=pref(L"HudLock",1,0,2);
        cfg.maxBase=pref(L"BaseLimit",0,0,240);
        if(cfg.maxBase<30)cfg.maxBase=0;
        protectMenus=pref(L"ProtectMenus",1,0,1)!=0;
        scale=pref(L"ScaleToDisplay",1,0,1)!=0;
        requestedW=pref(L"OutputWidth",0,0,7680);requestedH=pref(L"OutputHeight",0,0,4320);
    }
    void connect(bool probe){
        map.reset(CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Shared),
                                     controlName(probe)));
        if(map)s=static_cast<volatile Shared*>(MapViewOfFile(map.h,FILE_MAP_ALL_ACCESS,0,0,sizeof(Shared)));
        if(!s){log("CSP controls unavailable. Ctrl+Shift+G is still active.");return;}
        memset(const_cast<Shared*>(s),0,sizeof(Shared));
        s->version=kVersion;
        publish(); MemoryBarrier(); s->magic=kSignal;
    }
    void publish(){
        if(s){s->mode=cfg.mode;s->detail=cfg.detail;s->sharp=cfg.sharpen;s->hud=cfg.hudLock;s->limit=cfg.maxBase;}
    }
    void dimensions(Size a,Size b,UINT hz) {
        input=a;output=b;cfg.scene={};
        if(s){s->renderW=a.x;s->renderH=a.y;s->outputW=b.x;s->outputH=b.y;s->refresh=hz;}
    }
    bool save(){
        return setPref(L"Mode",cfg.mode) && setPref(L"Detail",cfg.detail)
            && setPref(L"Sharpness",cfg.sharpen) && setPref(L"HudLock",cfg.hudLock)
            && setPref(L"BaseLimit",cfg.maxBase);
    }
    void update(bool focus, double time){
        bool key=focus && (GetAsyncKeyState(VK_CONTROL)&0x8000) &&
            (GetAsyncKeyState(VK_SHIFT)&0x8000) && (GetAsyncKeyState('G')&0x8000);
        if(key && !prevKey){
            // From the default Auto mode, one press always selects forced 2x.
            cfg.mode=cfg.mode==2 ? 0 : 2;
            log("Hotkey: mode %d",cfg.mode);
            publish();
        }
        prevKey=key;
        if(!s)return;
        uint32_t cmd=s->seq;
        if(cmd!=s->ack){
            MemoryBarrier();
            cfg.mode=std::clamp(int(s->cmdMode),0,2);
            cfg.detail=s->cmdDetail==1;
            cfg.sharpen=std::clamp(int(s->cmdSharp),0,100);
            cfg.hudLock=s->cmdHud<=2?int(s->cmdHud):1;
            cfg.maxBase=std::clamp(int(s->cmdLimit),0,240);
            if(cfg.maxBase<30)cfg.maxBase=0;
            publish();
            s->saved=s->save ? (save()?1:2):0;
            MemoryBarrier();s->ack=cmd;
        }
        if(s->panelSeq!=lastPanel){
            lastPanel=s->panelSeq;
            panelTime=time;
            cfg.panel[0]=s->left; cfg.panel[1]=s->top;
            cfg.panel[2]=s->right;cfg.panel[3]=s->bottom;
        }
        if(time-panelTime>0.12) for(float& f:cfg.panel)f=0;
        if(s->heartbeat!=lastHeartbeat){
            if(!lastHeartbeat)log("CSP panel online. Scene %ux%u, point mode=%u.",s->sceneW,s->sceneH,s->pointSource);
            lastHeartbeat=s->heartbeat;liveTime=time;
        }
        Size scene{};
        if(scale && input==output && s->pointSource==1 && s->sceneW>=64 && s->sceneH>=64 &&
           s->sceneW<output.x && s->sceneH<output.y && time-liveTime<1.5){
            scene={s->sceneW,s->sceneH};
        }
        bool temporal=scene.x && s->reserved==1;
        if(temporal!=cfg.temporal){
            cfg.temporal=temporal;reset=true;
            log("Slipstream temporal reconstruction %s.",temporal?"enabled":"disabled");
        }
        s->flags=temporal?1:0;
        if(!(scene==cfg.scene)){
            cfg.scene=scene;reset=true;
            s->renderW=scene.x?scene.x:input.x;s->renderH=scene.y?scene.y:input.y;
            log("Reconstruction %ux%u -> %ux%u, CSP input=%s.",s->renderW,s->renderH,
                output.x,output.y,scene.x?"point":"direct");
        }
        paused=protectMenus && (time-liveTime<0.4) && s->paused!=0;
        if(s->cutSeq!=lastCut){lastCut=s->cutSeq;reset=true;}
    }
};
struct Monitor {
    Size desktop{};
    UINT hz=60;
    void read(HWND wnd){
        MONITORINFOEXW info{}; info.cbSize=sizeof(info);
        if(GetMonitorInfoW(MonitorFromWindow(wnd,MONITOR_DEFAULTTOPRIMARY),&info)){
            desktop={UINT(info.rcMonitor.right-info.rcMonitor.left),UINT(info.rcMonitor.bottom-info.rcMonitor.top)};
            DEVMODEW mode{};mode.dmSize=sizeof(mode);
            if(EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)){
                if(mode.dmDisplayFrequency>=24 && mode.dmDisplayFrequency<=1000) hz=mode.dmDisplayFrequency;
                desktop={mode.dmPelsWidth,mode.dmPelsHeight};
            }
        }
    }
    Size output(HWND wnd,Size input,const Controls& ctl)const{
        if(!ctl.scale || input.y==0 || !desktop.x)return input;
        Size target=desktop;
        if(ctl.requestedW && ctl.requestedH)target={UINT(ctl.requestedW),UINT(ctl.requestedH)};
        RECT area{}; GetClientRect(wnd,&area);
        bool isDisplay=UINT(area.right)>=desktop.x-4 && UINT(area.bottom)>=desktop.y-4;
        // Do not enlarge a normal window or stretch a mismatched aspect ratio.
        if(!ctl.requestedW && !isDisplay && (GetWindowLongPtrW(wnd,GWL_STYLE)&WS_CAPTION))return input;
        if(target.x<=input.x || target.y<=input.y || target.y>4320 || target.x>7680)return input;
        double ratio=double(target.x)*input.y/(double(target.y)*input.x);
        return (ratio>0.984 && ratio<1.016)?target:input;
    }
};
} // namespace slip
