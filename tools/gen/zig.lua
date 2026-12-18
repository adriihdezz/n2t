local function camel(name)
    return (name:lower():gsub("^%l",string.upper):gsub("_(%l)",string.upper))
end

return function(s)
    local lines, tests = {}, {}
    local function emit(line) lines[#lines+1]=line end
    emit("// "..s.banner)
    emit('const std = @import("std");\n')
    emit('pub const MAGIC = "'..s.magic..'";')
    for _,c in ipairs(s.constants) do emit("pub const "..c[1].." = "..c[2]..";") end
    local widths = {client_role="u8",cap="u64",resize_policy="u8",key_action="u8",pointer_action="u8"}
    for _,enum in ipairs(s.enums) do
        emit("\npub const "..camel(enum.name).." = enum("..(widths[enum.name] or "u16")..") {")
        for _,e in ipairs(enum.entries) do emit("    "..e.name.." = "..tonumber(e.opcode)..",") end
        emit("};")
    end
    for _,r in ipairs(s.records) do
        local name, args = camel(r.name), {}
        emit("\npub const "..name.." = struct {")
        for _,f in ipairs(r.fields) do
            local k,t = f[1],f[2]
            local slice = t=="string" or t=="bytes"
            emit("    "..k..": "..(slice and "[]const u8" or t)..",")
            local value = slice and '"test"' or k=="magic" and "MAGIC_U32" or
                t:match("^i") and "-2" or t=="f32" and "1.5" or "1"
            table.insert(args,"."..k.." = "..value)
        end
        if r.op then
            local key = r.draw and "draw_opcode" or "opcode"
            emit("    pub const "..key.." = "..camel(key).."."..r.op..";")
        end
        emit("};")
        local body = #args>0 and " "..table.concat(args,", ").." " or ""
        table.insert(tests,"    try roundTrip("..name.."{"..body.."});")
    end
    return {["n2t_proto.zig"]=table.concat(lines,"\n").."\n\n"..s.template("codec.zig")..
        table.concat(tests,"\n").."\n}\n"}
end
