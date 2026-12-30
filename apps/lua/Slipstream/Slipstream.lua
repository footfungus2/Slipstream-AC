-- Slipstream | session telemetry and controls. All image processing is GPU-side.
local layout = [[
uint32_t magic, version, renderW, renderH, outputW, outputH, refresh, state;
uint32_t mode, detail, sharp, hud, limit, captures, midpoints, misses;
float inputFPS, submitFPS, genFPS, gpuMs;
uint32_t seq, cmdMode, cmdDetail, cmdSharp, cmdHud, cmdLimit, save, ack;
uint32_t panelSeq;
float left, top, right, bottom;
uint32_t cutSeq, heartbeat, paused, saved, flags, sourceSeq, outputSeq;
uint32_t sceneW, sceneH, pointSource, reserved;
]]
local memory, sim, since, first = nil, ac.getSim(), 1, true
local checkMode, pointMode = 0, false
local initialMethod
local pref=ac.storage and ac.storage({useTemporal=false}) or {useTemporal=false}
local function methodOf(ini)
  if ini:get('FSR','ACTIVE',0)~=1 then return -1 end
  local id=ini:get('FSR','OLD_IMPLEMENTATION',-1)
  if id==4 then
    if ini:get('FSR','BASIC_MODE',-1)==3 then return 9 end
    if pref.useTemporal then return 8 end
  end
  return id
end
local function readMode()
  local gfx = ac.INIConfig.cspModule(ac.CSPModuleID.GraphicsAdjustments)
  initialMethod=initialMethod or methodOf(gfx)
  return gfx:get('FSR', 'ACTIVE', 0) == 1 and gfx:get('FSR', 'OLD_IMPLEMENTATION', -1) == 4
      and gfx:get('FSR', 'BASIC_MODE', -1) == 0
end
local previous = { x=0, y=0, z=0, fov=0 }
local delay = 0
local function connect()
  if memory then return end
  local ok, shared = pcall(ac.writeMemoryMappedFile, 'Slipstream.AC.v2', layout, false)
  if ok then memory = shared end
end
local function linked()
  return memory and memory.magic == 0x534C5031 and memory.version == 2
end
function script.update(dt)
  delay = math.max(0, delay - dt)
  if not memory then
    since = since + dt
    if since > 0.75 then since = 0 connect() end
  end
  if not linked() then return end
  -- Keep the active reconstruction path until the next session.
  checkMode = checkMode - dt
  if checkMode <= 0 then
    local ok, valid = pcall(readMode)
    pointMode = ok and valid
    checkMode = valid~=nil and ok and math.huge or 2
  end
  local scene = sim.renderSize
  if scene then
    memory.sceneW, memory.sceneH = math.floor(scene.x+0.5), math.floor(scene.y+0.5)
    memory.reserved = pointMode and initialMethod==8 and 1 or 0
    memory.pointSource = pointMode and 1 or 0
  end
  -- Reset interpolation after camera snaps even if both views have similar luminance.
  local look = sim.cameraLook
  local move = sim.cameraPositionDelta
  if not first then
    local angle = look.x*previous.x + look.y*previous.y + look.z*previous.z
    if angle < 0.78 or math.abs(sim.cameraFOV - previous.fov) > 14
        or (move and move.x*move.x + move.y*move.y + move.z*move.z > 900) then
      memory.cutSeq = memory.cutSeq + 1
    end
  else
    ac.log(string.format('Slipstream renderer connected. Scene %d x %d, Point %d',
      memory.sceneW, memory.sceneH, memory.pointSource))
  end
  first = false
  previous.x, previous.y, previous.z, previous.fov = look.x, look.y, look.z, sim.cameraFOV
  memory.paused = (sim.isInMainMenu or sim.isPaused) and 1 or 0
  memory.heartbeat = memory.heartbeat + 1
end

local function send(which, value, persist)
  if not linked() then return end
  local m = memory
  if m.seq == m.ack then
    m.cmdMode, m.cmdDetail, m.cmdSharp, m.cmdHud, m.cmdLimit = m.mode,m.detail,m.sharp,m.hud,m.limit
  end
  if which == 'mode' then m.cmdMode = value end
  if which == 'quality' then m.cmdDetail = value end
  if which == 'sharp' then m.cmdSharp = value end
  if which == 'hud' then m.cmdHud = value end
  if which == 'limit' then m.cmdLimit = value end
  m.save = persist and 1 or 0
  m.seq = m.seq + 1
  delay = persist and 2.5 or 0
end


-- CSP supplies the title bar and translucent window surface.
local white=rgbm(0.98,0.98,0.98,1)
local dim=rgbm(0.77,0.77,0.77,1)
local accent=rgbm(0.81,0.04,0.04,1)
local gray=rgbm(0.31,0.31,0.31,0.86)
local hover=rgbm(0.4,0.4,0.4,1)
local dark=rgbm(0.08,0.08,0.08,0.48)
local green=rgbm(0.55,1,0.21,1)
local blue=rgbm(0.13,0.61,1,1)
local amber=rgbm(1,0.6,0.12,1)
local states={[0]='Off','Starting','2× active','Auto · real','Background','Paused','Hidden','Error'}
local x0,y0,w
local function pt(x,y) return vec2(x0+x,y0+y) end
local function rect(x,y,b,h,c) ui.drawRectFilled(pt(x,y),pt(x+b,y+h),c,0) end
local function txt(x,y,t,c,n) ui.dwriteDrawText(t,n or 12,pt(x,y),c or white) end
local function button(id,x,y,b,t,on)
  ui.setCursor(pt(x,y))
  local hit=ui.invisibleButton('##slip'..id,vec2(b,22))
  rect(x,y,b,22,on and accent or ui.itemHovered() and hover or gray)
  ui.dwriteDrawTextClipped(t,12,pt(x,y),pt(x+b,y+22),ui.Alignment.Center,ui.Alignment.Center,false,white)
  return hit
end
local function row(y,title,key,values,names,current)
  txt(10,y+3,title)
  local b=(w-121)/#values
  for i,v in ipairs(values) do
    if button(key..i,113+(i-1)*b,y,b-2,names[i],current==v) then send(key,v) end
  end
end
local rates={'0.83333333','0.75','0.66666667','1','1.1','1.25','1.5'}
local names={'Quality','Balanced','Performance','Native','110%','125%','150%'}
local function profile(r)
  for i,v in ipairs(rates) do if math.abs(r-tonumber(v))<0.005 then return i end end
end
local tab,choice,saved,message=1,nil,nil,nil
local function config()
  return ac.INIConfig.load(ac.getFolder(ac.FolderID.Cfg)..'/extension/graphics_adjustments.ini')
end
local method,storedMethod=4,4
local methods={[4]='Spatial',[8]='Temporal',[9]='SSAA',[5]='FSR 2',[7]='FSR 3.1'}
-- Keep existing CSP profiles untouched until the user explicitly chooses a scale.
local function compatible(ini)
  local id=methodOf(ini)
  local q=id==5 and 'QUALITY_FSR2' or id==7 and 'QUALITY_FSR3' or 'QUALITY_LINEAR'
  local basic=ini:get('FSR','BASIC_MODE',-1)
  return methods[id] and (id==5 or id==7 or basic==0 or basic==3)
    and ini:get('FSR',q,0)==-1
end
local needsSetup,armed=false,false
local function persistScale()
  local cfg=config()
  local function read(k) return cfg:get('FSR',k,-99) end
  if not compatible(cfg) and not armed then return false end
  if not methods[method] or not rates[choice] then return false end
  local function write(k,v)
    if read(k)~=tonumber(v) then
      cfg:setAndSave('FSR',k,tostring(v))
      cfg=config()
      assert(math.abs(read(k)-tonumber(v))<0.00001)
    end
  end
  if method==5 or method==7 then
    local suffix=method==5 and 'FSR2' or 'FSR3'
    write('QUALITY_'..suffix,-1)
    write('SHARPEN_'..suffix,0)
  end
  if method~=5 and method~=7 then write('QUALITY_LINEAR',-1) end
  write('CUSTOM_PIXEL_DENSITY',rates[choice])
  write('BASIC_MODE',method==9 and 3 or 0)
  write('OLD_IMPLEMENTATION',method>=8 and 4 or method)
  write('ACTIVE',1)
  pref.useTemporal=method==8
  return true
end
-- Release checks run only on an explicit click. No game state is sent.
local installedVersion = '1.0.0'
local repository = 'footfungus2/Slipstream-AC'
local releases = 'https://github.com/'..repository..'/releases'
local check = {status='Ready to check GitHub.', pending=false, elapsed=0, id=0, cooldown=0}

local function versionParts(v)
  if type(v)~='string' or #v>24 then return end
  local a,b,c=v:match('^v?(%d+)%.(%d+)%.(%d+)$')
  if a then return {tonumber(a),tonumber(b),tonumber(c)} end
end

local function newer(tag)
  local a,b=versionParts(tag),versionParts(installedVersion)
  if not a then return nil end
  for i=1,3 do
    if a[i]~=b[i] then return a[i]>b[i] end
  end
  return false
end

local function checkRelease()
  if check.pending or check.cooldown>0 then return end
  check.id=check.id+1
  local id=check.id
  check.pending,check.elapsed,check.cooldown=true,0,5
  check.status,check.tag,check.error='Checking GitHub…',nil,false
  local function failed(msg)
    check.pending,check.error,check.status=false,true,msg
  end
  local function done(err,res)
    if id~=check.id or not check.pending then return end
    if (err and err~='') or not res then return failed('Offline or unavailable. Try again later.') end
    if res.status==404 then return failed('No public release found.') end
    if res.status==429 or res.status==403 then
      check.cooldown=60
      return failed('GitHub limited requests. Try again later.')
    end
    if res.status~=200 or type(res.body)~='string' or #res.body>1048576 then
      return failed('Could not read the release. Try again later.')
    end
    local ok,data=pcall(function() return JSON.parse(res.body) end)
    if not ok or type(data)~='table' or data.draft~=false or data.prerelease~=false then
      return failed('No stable release details available.')
    end
    local update=newer(data.tag_name)
    if update==nil then return failed('Unrecognized version. See GitHub releases.') end
    check.pending=false
    check.tag=update and data.tag_name or nil
    check.status=update and ('Available  '..data.tag_name) or 'Up to date.'
  end
  local ok=pcall(function()
    web.get('https://api.github.com/repos/'..repository..'/releases/latest',
      {['User-Agent']='Slipstream-AC',Accept='application/vnd.github+json'},done)
  end)
  if not ok then failed('Web access unavailable. See GitHub releases.') end
end

local function tickCheck(dt)
  check.cooldown=math.max(0,check.cooldown-dt)
  if not check.pending then return end
  check.elapsed=check.elapsed+dt
  if check.elapsed>=15 then
    check.pending,check.error,check.status=false,true,'Request timed out. Try again.'
  end
end

local function updates()
  txt(10,163,'Slipstream  v'..installedVersion,white,16)
  txt(10,190,check.status,check.error and amber or check.tag and green or dim)
  local caption=check.pending and 'Checking…' or check.cooldown>0 and
    ('Check again in '..math.ceil(check.cooldown)..'s') or 'Check for updates'
  if button('check',10,219,w-20,caption,false) then checkRelease() end
  if button('releases',10,247,w-20,check.tag and 'View update on GitHub' or 'Open GitHub releases',check.tag~=nil) then
    -- Never follow a URL from the response.
    local url=check.tag and (releases..'/tag/'..check.tag) or releases
    if not pcall(function() os.openURL(url) end) then
      check.status,check.error='Open GitHub releases in your browser.',true
    end
  end
  txt(10,281,'Checks run on request. No automatic installs.',dim)
  txt(10,307,'Close the game. Drag Slipstream-AC.zip into',white)
  txt(10,325,'Content Manager and install the update.',white)
end

local history,head,count,elapsed={},0,0,1
local update=script.update
function script.update(dt)
  update(dt)
  tickCheck(dt)
  if not linked() then return end
  elapsed=elapsed+dt
  if elapsed>=0.2 then
    elapsed=0
    head=head%90+1
    history[head]={memory.inputFPS,memory.submitFPS}
    count=math.min(count+1,90)
  end
end
local function chart()
  rect(10,59,w-20,54,dark)
  rect(10,86,w-20,1,gray)
  local peak=60
  for i=1,count do peak=math.max(peak,history[i][2]) end
  for k=2,1,-1 do
    local prev
    for i=1,count do
      local v=history[(head-count+i-1)%90+1][k]
      local q=pt(w-12-(count-i)*(w-24)/89,110-math.min(1,v/peak)*48)
      if prev then ui.drawLine(prev,q,k==1 and amber or blue,1.4) end
      prev=q
    end
  end
end
local function scaling(m)
  local sw=m.sceneW>0 and m.sceneW or m.renderW
  local sh=m.sceneH>0 and m.sceneH or m.renderH
  local current=profile(sw/math.max(1,m.outputW))
  if not choice then
    local ok,v=pcall(function()
      local ini=config()
      storedMethod=methodOf(ini)
      needsSetup=not compatible(ini)
      method=methods[storedMethod] and storedMethod or 4
      return profile(ini:get('FSR','CUSTOM_PIXEL_DENSITY',0))
    end)
    saved=ok and v or current
    needsSetup=needsSetup or not ok or not v
    choice=needsSetup and 1 or saved
    if method==9 and choice<5 then choice=6
    elseif method~=9 and choice>=5 or method==8 and choice==4 then choice=1 end
  end
  local bw=(w-18)/5
  for i,v in ipairs({4,8,9,5,7}) do
    if button('method'..v,10+(i-1)*bw,153,bw-2,methods[v],method==v) then
      method=v message=nil armed=false
      if v==9 and choice<5 then choice=6
      elseif v==8 and choice>=4 then choice=1
      elseif v~=9 and choice>=5 then choice=4 end
    end
  end
  txt(10,180,string.format('Now   %s   %d × %d  →  %d × %d',methods[initialMethod] or (initialMethod==-1 and 'Game' or 'CSP'),sw,sh,m.outputW,m.outputH),dim)
  local ids=method==9 and {5,6,7} or method==8 and {1,2,3} or {1,2,3,4}
  local b=(w-18)/#ids
  for j,i in ipairs(ids) do
    if button('scale'..i,10+(j-1)*b,203,b-2,names[i],i==choice) then choice=i message=nil armed=false end
  end
  local r=tonumber(rates[choice])
  txt(10,231,string.format(method==9 and 'Selected   %d × %d    /    Lanczos' or 'Selected   %d × %d    /    %.2f× ratio',2*math.floor(m.outputW*r/2+0.5),2*math.floor(m.outputH*r/2+0.5),1/r))
  local changed=choice~=saved or method~=storedMethod
  local status=changed and (method==7 and 'Save for restart. CSP may download FSR 3.1.' or 'Save to apply next session.') or
      ((current~=choice or initialMethod~=method) and 'Restart the session to apply.' or 'Active   ·   Sharpness changes live')
  if not changed and initialMethod==8 and method==8 and m.flags~=1 then status='Temporal waiting for low-resolution input' end
  if needsSetup then status='Save to set up CSP scaling for the next session.' end
  if armed then status='This will replace the current CSP scaling settings.' end
  txt(10,254,message or status,(message or armed) and amber or dim)
  txt(10,290,'Sharpness')
  local b2=w-174
  ui.setCursor(pt(113,287))
  ui.invisibleButton('##slipsharp',vec2(b2,22))
  local v=tonumber(m.sharp)
  if ui.itemActive() then
    v=math.max(0,math.min(100,math.floor((ui.mouseLocalPos().x-x0-113)*100/b2+0.5)))
    if v~=m.sharp then send('sharp',v) end
  end
  rect(113,295,b2,5,dark)
  rect(113,295,b2*v/100,5,accent)
  rect(111+b2*v/100,290,5,15,white)
  txt(w-49,290,v..'%')
end
local function draw()
  if not linked() then
    txt(10,12,'Waiting for Slipstream',white,16)
    txt(10,42,'Check Mods in CM and turn off exclusive fullscreen.',dim)
    return
  end
  local m=memory
  local pos,sz,screen=ui.windowPos(),ui.windowSize(),ac.getUI().windowSize
  if screen.x>0 and screen.y>0 then
    m.left,m.top=pos.x/screen.x,pos.y/screen.y
    m.right,m.bottom=(pos.x+sz.x)/screen.x,(pos.y+sz.y)/screen.y
    m.panelSeq=m.panelSeq+1
  end
  txt(10,5,'FPS',white,17)
  txt(49,5,string.format('%.1f',m.inputFPS),green,17)
  txt(w-113,8,states[m.state] or 'Waiting',m.state==2 and green or white,13)
  txt(10,34,string.format('Real  %.0f',m.inputFPS),amber)
  txt(96,34,string.format('Submitted  %.0f',m.submitFPS),blue)
  txt(w-113,34,string.format('GPU  %.2f ms',m.gpuMs),dim)
  chart()
  if button('fg',10,122,121,'Frame generation',tab==1) then tab=1 armed=false end
  if button('up',133,122,88,'Upscaling',tab==2) then tab=2 end
  if button('updates',223,122,63,'Updates',tab==3) then tab=3 armed=false end
  txt(w-44,125,m.refresh..' Hz',dim)
  rect(10,144,w-20,1,gray)
  if tab==3 then updates() return end
  if tab==1 then
    row(157,'Generation','mode',{0,1,2},{'Off','Auto','2×'},m.mode)
    row(186,'Motion detail','quality',{0,1},{'Standard','Fine'},m.detail)
    row(215,'HUD protection','hud',{0,1,2},{'Off','On','Names'},m.hud)
    row(244,'Base FPS limit','limit',{0,30,60,72,90},{'Off','30','60','72','90'},m.limit)
    txt(10,277,string.format('%d × %d   →   %d × %d',m.sceneW>0 and m.sceneW or m.renderW,m.sceneH>0 and m.sceneH or m.renderH,m.outputW,m.outputH))
    txt(10,298,string.format('%.0f generated / s',m.genFPS),dim)
    txt(w-114,298,'Ctrl + Shift + G',dim)
  else scaling(m) end
  local label=delay>0 and (m.saved==1 and 'Saved' or m.saved==2 and 'Write failed' or 'Saving…') or 'Save settings'
  if tab==2 and needsSetup then label=armed and 'Confirm CSP scaling' or 'Set up CSP scaling' end
  if button('save',10,325,w-20,label,tab==2 and armed) then
    if tab==2 and choice and (needsSetup or choice~=saved or method~=storedMethod) then
      if needsSetup and not armed then armed=true message=nil return end
      local ok,done=pcall(persistScale)
      if not ok or not done then
        needsSetup=true armed=false delay=0
        message=ok and 'CSP changed. Review and set up scaling again.' or 'Check CSP Graphics Adjustments and file access.'
        return
      end
      needsSetup=false armed=false
      saved=choice storedMethod=method message=nil
    end
    send(nil,nil,true)
  end
end
function script.windowMain()
  local p=ui.getCursor()
  x0,y0,w=p.x,p.y,math.max(332,ui.availableSpaceX())
  ui.pushDWriteFont('Segoe UI')
  draw()
  ui.popDWriteFont()
  ui.setCursor(pt(0,355))
  ui.dummy(vec2(1,1))
end
