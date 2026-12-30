"""Headless regression test of the actual CSP LuaJIT panel and shared struct (requires lupa)."""
from pathlib import Path
from lupa import luajit21
s = (Path(__file__).resolve().parents[1]/'apps/lua/Slipstream/Slipstream.lua').read_text('utf8')
lua=luajit21.LuaRuntime(unpack_returned_tuples=True)
lua.execute("""
local ffi=require('ffi')
function vec2(x,y) return {x=x,y=y} end
function rgbm(...) return {...} end
script={}
sim={cameraLook={x=1,y=0,z=0},cameraPositionDelta={x=0,y=0,z=0},cameraFOV=60,renderSize=vec2(1600,900)}
ac={getSim=function() return sim end,getUI=function()return{windowSize=vec2(1920,1080)}end,
    log=function()end,writeMemoryMappedFile=function(name,layout)
      local T=ffi.typeof('struct { '..layout..' }')
      assert(ffi.sizeof(T)==176)
      assert(ffi.offsetof(T, 'ack')==108)
      assert(ffi.offsetof(T, 'heartbeat')==136)
      memory=T()
      return memory
    end}
ac.CSPModuleID={GraphicsAdjustments=1}
ac.INIConfig={cspModule=function()return {get=function(self,section,key)
  return ({ACTIVE=1,OLD_IMPLEMENTATION=4,BASIC_MODE=0})[key]
end}end}
local function nop() end
ui={Alignment={Center=1},getCursor=function()return vec2(0,0)end,
    windowPos=function()return vec2(50,100)end,windowSize=function()return vec2(366,460)end,
    availableSpaceX=function()return 366 end,
    invisibleButton=function(id,size)assert(size.x>0 and size.y>0) return id==press end,
    itemHovered=function()return false end,itemActive=function()return false end,
    pushDWriteFont=nop,popDWriteFont=nop,setCursor=nop,drawLine=nop,drawRectFilled=nop,
    dwriteDrawText=nop,dwriteDrawTextClipped=nop,drawCircleFilled=nop,dummy=nop}
""")
lua.execute(s)
lua.execute("""
script.update(0.02)
script.windowMain()
memory.magic=0x534C5031
memory.version=2
memory.mode=2
memory.sharp=30
memory.hud=1
memory.renderW=1600
memory.renderH=900
memory.outputW=1920
memory.outputH=1080
memory.refresh=60
memory.submitFPS=119.5
memory.gpuMs=1.5
script.update(.016)
assert(memory.heartbeat==1)
assert(memory.sceneW==1600 and memory.sceneH==900 and memory.pointSource==1)
for i=0,7 do memory.state=i script.windowMain() end
assert(memory.panelSeq==8)
press='##slipmode1'
script.windowMain()
assert(memory.seq==1 and memory.cmdMode==0 and memory.cmdSharp==30)
press='##slipquality2'
script.windowMain()
assert(memory.seq==2 and memory.cmdDetail==1 and memory.cmdMode==0)
press='##slipsave'
script.windowMain()
assert(memory.seq==3 and memory.save==1)
press='##sliplimit2'
script.windowMain()
assert(memory.seq==4 and memory.cmdLimit==30 and memory.save==0)
sim.isPaused=true
sim.cameraFOV=100
script.update(.016)
assert(memory.paused==1 and memory.cutSeq==1)
""")
print('PASS: LuaJIT 2.1 panel, memory layout, controls, status, pause and cut resets')

lua.execute("""
ac.FolderID={Cfg=5}
ac.getFolder=function()return 'cfg' end
local settings={ACTIVE=1,OLD_IMPLEMENTATION=4,QUALITY_LINEAR=-1,BASIC_MODE=0,CUSTOM_PIXEL_DENSITY=0.83333333}
ac.INIConfig.load=function(path)
  assert(path=='cfg/extension/graphics_adjustments.ini')
  return {get=function(_,section,k) return settings[k] end,
    setAndSave=function(_,section,k,v)
      assert(section=='FSR')
      settings[k]=tonumber(v)
    end}
end
press='##slipup' script.windowMain()
for i,v in ipairs({0.83333333,0.75,0.66666667,1}) do
  press='##slipscale'..i script.windowMain()
  press='##slipsave' script.windowMain()
  assert(math.abs(settings.CUSTOM_PIXEL_DENSITY-v)<0.00001)
end
for _,id in ipairs({5,7,4}) do
  press='##slipmethod'..id script.windowMain()
  press='##slipsave' script.windowMain()
  assert(settings.OLD_IMPLEMENTATION==id)
  if id~=4 then
    local key=id==5 and 'FSR2' or 'FSR3'
    assert(settings['QUALITY_'..key]==-1 and settings['SHARPEN_'..key]==0)
  end
end
press='##slipmethod8' script.windowMain()
press='##slipsave' script.windowMain()
assert(settings.BASIC_MODE==0 and settings.CUSTOM_PIXEL_DENSITY<1)
press='##slipmethod9' script.windowMain()
for i,v in ipairs({1.1,1.25,1.5}) do
  press='##slipscale'..(4+i) script.windowMain()
  press='##slipsave' script.windowMain()
  assert(settings.BASIC_MODE==3 and settings.CUSTOM_PIXEL_DENSITY==v)
end
press='##slipmethod4' script.windowMain()
press='##slipsave' script.windowMain()
assert(settings.BASIC_MODE==0)
settings.OLD_IMPLEMENTATION=3
press='##slipscale2' script.windowMain()
press='##slipsave' script.windowMain()
assert(settings.CUSTOM_PIXEL_DENSITY==1)
for i=1,110 do script.update(0.22) script.windowMain() end
""")
print('PASS: both tabs, all four preset writes, foreign profile guard and graph wraparound')

# Exercise the public releases interface without making network requests.
lua.execute("""
local requests,shown,opened,callback=0,{},nil,nil
ui.dwriteDrawText=function(text) shown[text]=true end
local function click(id)
  shown={}
  press='##slip'..id
  script.windowMain()
  press=nil
end
web={get=function(url,headers,cb)
  assert(url:match('^https://api%.github%.com/repos/footfungus2/Slipstream%-AC/releases/latest$'))
  assert(headers['User-Agent']=='Slipstream-AC')
  requests=requests+1
  callback=cb
end}
os.openURL=function(url) opened=url end
JSON={parse=function(tag)
  if tag=='bad' then error('Invalid JSON') end
  return {tag_name=tag,prerelease=tag=='v5.0.0',draft=tag=='v6.0.0',html_url='https://example.org'}
end}
click('updates')
assert(requests==0 and shown['Slipstream  v1.0.0'])
click('check') click('check')
assert(requests==1)
local function finish(code,tag)
  callback(nil,{status=code,body=tag})
  click('none')
end
finish(200,'v1.10.0')
assert(shown['Available  v1.10.0'] and not opened)
click('releases')
assert(opened:match('^https://github%.com/footfungus2/Slipstream%-AC/releases/tag/v1%.10%.0$'))
for _,v in ipairs({'v1.0.0','1.0.0','v0.99.99'}) do
  script.update(6) click('check') finish(200,v)
  assert(shown['Up to date.'])
end
for _,v in ipairs({'bad','v5.0.0','v6.0.0','v1.9.0-beta','v7.8.9/../../','v2..1'}) do
  script.update(6) click('check') finish(200,v) click('releases')
  assert(opened:match('Slipstream%-AC/releases$') and not shown['Up to date.'])
end
script.update(6) click('check') finish(404,'')
assert(shown['No public release found.'])
script.update(6) click('check') finish(429,'')
local before=requests
script.update(10) click('check')
assert(requests==before)
script.update(51) click('check')
assert(requests==before+1)
local stale=callback
script.update(16) click('none')
assert(shown['Request timed out. Try again.'])
click('check') stale(nil,{status=200,body='v3.0.0'})
finish(200,'v1.0.1')
assert(shown['Available  v1.0.1'])
script.update(6) click('check') callback('offline') click('none')
assert(shown['Offline or unavailable. Try again later.'])
""")
print('PASS: manual checks, release versions, fixed GitHub links, timeouts and API errors')

# Simulate a new AC user with no installer-generated FSR section.
lua.execute(s)
lua.execute("""
local fresh={}
ac.INIConfig.load=function()
  return {get=function(_,section,k,default) return fresh[k] or default end,
    setAndSave=function(_,section,k,v)
      assert(section=='FSR')
      fresh[k]=tonumber(v)
    end}
end
script.update(1)
memory.magic=0x534C5031 memory.version=2
memory.outputW=1920 memory.outputH=1080 memory.renderW=1920 memory.renderH=1080
local function hit(id) press='##slip'..id script.windowMain() end
hit('up') hit('scale3') hit('fg') hit('save')
assert(next(fresh)==nil)
hit('up') hit('save')
assert(next(fresh)==nil)
hit('save')
assert(fresh.ACTIVE==1 and fresh.OLD_IMPLEMENTATION==4 and fresh.BASIC_MODE==0)
assert(fresh.QUALITY_LINEAR==-1 and math.abs(fresh.CUSTOM_PIXEL_DENSITY-2/3)<0.00001)
""")
print('PASS: fresh ZIP profile requires explicit setup and creates 720p performance settings')
