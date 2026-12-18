local p = require("protocol.n2t_proto")
local socket = require("socket")

function read(path)
    local f=io.open(path,"rb")
    if not f then return end
    local data=f:read("a")
    f:close()
    return data
end
function write(path,data)
    local f=assert(io.open(path,"wb"))
    assert(f:write(data))
    assert(f:close())
end
function until_true(seconds,check)
    local deadline=socket.gettime()+seconds
    repeat
        local result=check()
        if result then return result end
        socket.sleep(.01)
    until socket.gettime()>=deadline
    error("timed out waiting for fixture")
end
function server(path)
    local child=spawn(build.."/n2t-server","--socket",path)
    until_true(2,function() return os.rename(path,path) end)
    return child
end
function viewer(path,caps,name,timeout)
    local v=p.connect_unix(path)
    v.sock:settimeout(timeout or 5)
    v:handshake(p.client_role.VIEWER,caps|p.cap.SHARING,name)
    return v
end
function receive(v)
    local kind,m,h=v:recv()
    assert(kind,"unexpected EOF")
    if kind=="error" then error(m.message.." (code "..m.code..")") end
    return kind,m,h.target_id
end
return p
