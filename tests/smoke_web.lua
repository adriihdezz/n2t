-- The fixture runs in a separate process while the viewer blocks on frames.
local socket=require("socket")
if not build then
    local listen=assert(socket.bind("127.0.0.1",0))
    local _,port=listen:getsockname()
    local f=assert(io.open(arg[1],"w"))
    f:write(port)
    f:close()
    local page=[=[<!doctype html><body style="margin:0;min-height:calc(100vh + 40px);background:#1264be"
        onclick="document.body.style.background='#238147'">
        <div style="position:absolute;top:40px;width:100%;height:40px;background:#d48328"></div></body>]=]
    while true do
        local client=assert(listen:accept())
        client:settimeout(.5)
        local line=client:receive()
        if line then
            repeat line=client:receive() until not line or line==""
            client:send("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nContent-Length: "..#page.."\r\n\r\n"..page)
        end
        client:close()
    end
end
local p=dofile("tests/smoke_common.lua")

local function color(v,rgb)
    local deadline=socket.gettime()+15
    local matched=false
    repeat
        local kind,msg,id=receive(v)
        if kind=="raster_tile" and msg.x==0 and msg.y==0 then
            matched=msg.pixels:sub(1,3)==rgb
        elseif kind=="frame_commit" then
            v:send("frame_ack",id,msg.sequence,1)
            if matched then return id end
        end
    until socket.gettime()>=deadline
    error("color never displayed")
end

local http=spawn("lua","tests/smoke_web.lua",tmp.."/port")
local url="http://127.0.0.1:"..until_true(2,function() return tonumber(read(tmp.."/port") or "") end).."/"
for _,mode in ipairs{"tiles","shm","prompt"} do
    local path=tmp.."/"..mode
    setenv("N2T_WEB_CACHE_DIR",path.."-profile")
    local srv=server(path)
    local v=viewer(path,p.cap.RASTER_TILE|p.cap.DRAW_LIST,"web-test",15)
    local args={build.."/n2t-web","--connect","unix://"..path}
    if mode=="tiles" then table.insert(args,"--no-shm") end
    if mode~="prompt" then table.insert(args,url) end
    local web=spawn(table.unpack(args))
    local session=until_true(10,function()
        v:send("session_list")
        local k,msg=receive(v)
        assert(k=="session_list_reply")
        if #msg.sessions>0 then return p.unpack("session_info",msg.sessions) end
        socket.sleep(.04)
    end)
    v:send("session_attach",session.session_id,0)
    if mode=="prompt" then
        local prompt
        repeat
            local kind,msg,id=receive(v)
            if kind=="draw_list" then prompt=id end
            if kind=="frame_commit" then
                assert(prompt==id)
                v:send("frame_ack",id,msg.sequence,1)
                v:send("pointer_event",id,30,30,0,p.pointer_action.MOVE,0)
                v:send("text_input",id,url)
                v:send("key_event",id,0x70028,0,p.key_action.PRESS)
            end
        until kind=="frame_commit"
    end
    local id=color(v,"\x12\x64\xbe")
    v:send("focus_event",id,1)
    if mode=="prompt" then
        v:send("scroll_event",id,0,-1,0)
        color(v,"\xd4\x83\x28")
        v:send("scroll_event",id,0,1,0)
        color(v,"\x12\x64\xbe")
    end
    local action=p.pointer_action
    for _,a in ipairs{action.MOVE,action.PRESS,action.RELEASE} do
        v:send("pointer_event",id,30,30,a==action.MOVE and 0 or 1,a,0)
    end
    color(v,"\x23\x81\x47")
    -- Let short-lived Chromium utilities exit before checking stderr.
    if mode=="tiles" then socket.sleep(3) end
    v:send("scroll_event",id,0,-1,0)
    color(v,"\xd4\x83\x28")
    v:send("scroll_event",id,0,1,0)
    color(v,"\x23\x81\x47")
    print("web",mode,"paint, click and scroll passed")
    finish(web)
    v:close()
    finish(srv)
end
finish(http)
