-- Trusted user config. Emit one typed value per line for the native CLI.
local dir = arg[1]:match("^(.*/)") or "./"
local module, init = dir .. "?.lua", dir .. "?/init.lua"
local paths = {module, init}
for path in (package.path .. ";"):gmatch("(.-);") do
    if path ~= module and path ~= init then paths[#paths + 1] = path end
end
package.path = table.concat(paths, ";")
local cfg = dofile(arg[1])
assert(type(cfg) == "table", "expected a returned table")
local defaults = {
    apps = {},
    discover_desktop_apps = false,
}
for k, v in pairs(defaults) do
    if cfg[k] == nil then cfg[k] = v end
end
local lines = {}
local function emit(key, value, kind)
    assert(type(value) == kind, key .. " should be a " .. kind)
    lines[#lines + 1] = key .. "=" .. tostring(value) .. "\n"
end
local function id(value)
    assert(type(value) == "string" and #value <= 63 and value:match("^[a-z][a-z0-9_-]*$"),
           "invalid plugin ID")
    return value
end
local named = {}
for key in ("space tab enter esc backspace delete insert home end left right up down pageup " ..
            "pagedown kpenter kp0 kpplus kpminus"):gmatch("%S+") do named[key] = true end
for i = 1, 12 do named["f" .. i] = true end

local function chord(s, setting)
    local message = "invalid " .. setting
    assert(type(s) == "string", message)
    local mods = {}
    while true do
        local mod, rest = s:match("^(%a+)%+(.*)$")
        if not mod then
            mod, rest = s:match("^([CcMm])%-(.*)$")
            if not mod then break end
            mod = mod:lower() == "c" and "ctrl" or "alt"
        end
        mod = mod:lower()
        assert((mod == "ctrl" or mod == "alt" or mod == "shift" or mod == "super")
               and not mods[mod], message)
        mods[mod], s = true, rest
    end
    assert(named[s:lower()] or s:match("^[a-zA-Z0-9/?=-]$"), message)
    if s:match("^[A-Z?]$") then mods.shift = true end
    local key = s == "?" and "/" or s:lower()
    for _, mod in ipairs({"ctrl", "alt", "shift", "super"}) do
        if mods[mod] then key = mod .. "+" .. key end
    end
    return key
end

local function mapping(name, value)
    assert(type(name) == "string" and #name < 128 and name:find("%.") and
           name ~= "desktop.leader", "invalid mappings ID")
    local first = true
    for part in (name .. "."):gmatch("(.-)%.") do
        if first or not part:match("^[0-9]$") then id(part) end
        first = false
    end
    local setting = "mappings." .. name
    if value == false or value == "" then return emit(setting, "", "string") end
    if type(value) ~= "table" then value = {value} end
    local count, seen = 0, {}
    for _ in pairs(value) do count = count + 1 end
    assert(count > 0 and count <= 16, "invalid " .. setting)
    for i = 1, count do
        local entry = setting .. "[" .. i .. "]"
        local key = chord(value[i], entry)
        assert(not seen[key], "duplicate " .. entry)
        seen[key] = true
        emit(setting, value[i], "string")
    end
end

local function background_fps(key, fps)
    if fps == false then return emit(key, "false", "string") end
    assert(type(fps) == "number" and fps >= 0 and fps <= 60 and fps % 1 == 0, "invalid " .. key)
    emit(key, string.format("%.0f", fps), "string")
end

local function color(key, value)
    local hex = type(value) == "string" and value:match("^#?(%x+)$")
    assert(hex and (#hex == 6 or #hex == 8), "invalid " .. key)
    return hex:lower() .. (#hex == 6 and "ff" or "")
end

local color_slots = {
    tabs = "bg active_bg inactive_bg fg inactive_fg indicator border pin readonly_badge",
    term = "bg fg cursor selection_bg selection_fg palette",
    picker = "bg fg muted selected_bg selected_fg accent cursor pin status_bg",
    gui = "bg fg accent status_bg status_fg readonly_badge",
}

local function pixels(setting, v)
    assert(type(v) == "number" and v >= 0 and v % 1 == 0, "invalid " .. setting)
    -- Grid dimensions are 16-bit, including the maximum strip height.
    emit(setting, string.format("%.0f", math.min(v, 65535)), "string")
end

local function valid_utf8(s)
    local i = 1
    while i <= #s do
        local lead = s:byte(i)
        local width
        if lead < 0x80 then width = 1
        elseif lead < 0xC2 then return false
        elseif lead <= 0xDF then width = 2
        elseif lead <= 0xEF then width = 3
        elseif lead <= 0xF4 then width = 4
        else return false end
        for j = i + 1, i + width - 1 do
            local b = s:byte(j)
            if not b or b < 0x80 or b > 0xBF then return false end
        end
        -- Exclude overlong encodings, surrogates and values above U+10FFFF.
        local second = s:byte(i + 1)
        if (lead == 0xE0 and second < 0xA0) or (lead == 0xED and second >= 0xA0) or
           (lead == 0xF0 and second < 0x90) or (lead == 0xF4 and second >= 0x90) then
            return false
        end
        i = i + width
    end
    return true
end

local function plugin_colors(plugin, values)
    local key = plugin .. ".colors"
    assert(type(values) == "table", key .. " should be a table")
    local allowed, entries = {}, {}
    for name in color_slots[plugin]:gmatch("%S+") do allowed[name] = true end
    for name, value in pairs(values) do
        local field = key .. "." .. tostring(name)
        assert(allowed[name], "unknown " .. field)
        if name == "palette" then
            assert(type(value) == "table", field .. " should be a table")
            local start = value[0] ~= nil and 0 or 1
            for i in pairs(value) do
                assert(type(i) == "number" and i % 1 == 0 and i >= start and i < start + 16,
                       "invalid " .. field .. " index")
            end
            for i = 0, 15 do
                local entry = field .. "[" .. (start + i) .. "]"
                entries[#entries + 1] = "palette" .. i .. "=" .. color(entry, value[start + i])
            end
        else
            entries[#entries + 1] = name .. "=" .. color(field, value)
        end
    end
    table.sort(entries)
    emit(key, table.concat(entries, ","), "string")
end

local function app(key, value)
    id(key)
    assert(type(value) == "table", "expected a table")
    local short = value.cmd == nil
    if not short then
        local fields = {backend=true, cmd=true, name=true, env=true, persistent=true, reuse=true, width=true, height=true, background_fps=true}
        for k in pairs(value) do assert(fields[k], "invalid app field") end
    end
    local cmd = short and value or value.cmd
    local function text(s)
        return type(s) == "string" and s ~= "" and not s:find("%c")
    end
    assert(type(cmd) == "table" and #cmd > 0, "missing command")
    for k in pairs(cmd) do
        assert(type(k) == "number" and k % 1 == 0 and k >= 1 and k <= #cmd, "invalid cmd")
    end
    for i = 1, #cmd do assert(text(cmd[i]), "invalid command argument") end
    local name = short and key:gsub("^.", string.upper) or value.name
    if name == nil then name = key end
    assert(text(name), "invalid name")
    local prefix = "apps." .. key .. "."
    local backend = value.backend
    if backend == nil then backend = "wl" end
    assert(backend == "wl" or backend == "x11", "invalid backend")
    emit(prefix .. "backend", backend, "string")
    emit(prefix .. "name", name, "string")
    for _, arg in ipairs(cmd) do emit(prefix .. "cmd", arg, "string") end
    if value.persistent ~= nil then emit(prefix .. "persistent", value.persistent, "boolean") end
    emit(prefix .. "reuse", value.reuse or false, "boolean")
    for _, field in ipairs({"width", "height"}) do
        local n = value[field]
        if n ~= nil then
            assert(type(n) == "number" and n > 0 and n <= 32767 and n % 1 == 0, "invalid " .. field)
            emit(prefix .. field, string.format("%.0f", n), "string")
        end
    end
    if value.background_fps ~= nil then
        background_fps(prefix .. "background_fps", value.background_fps)
    end
    if value.env ~= nil then
        assert(type(value.env) == "table", "invalid env")
        for k, v in pairs(value.env) do
            assert(text(k) and not k:find("=") and (v == "" or text(v)), "invalid env entry")
            emit(prefix .. "env." .. k, v, "string")
        end
    end
end

for key, value in pairs(cfg) do
    if key == "apps" then
        if type(value) ~= "table" then
            io.stderr:write("n2t: apps should be a table\n")
        else
            for k, v in pairs(value) do
                local start = #lines
                local ok, err = pcall(app, k, v)
                if not ok then
                    for i = #lines, start + 1, -1 do lines[i] = nil end
                    io.stderr:write("n2t: skipping apps.", tostring(k), ": ", err, "\n")
                end
            end
        end
    elseif key == "persistent" then
        assert(type(value) == "table", "persistent should be a table of program defaults")
        for program, enabled in pairs(value) do
            id(program)
            emit("persistent." .. program, enabled, "boolean")
        end
    elseif key == "plugin_overrides" then
        assert(type(value) == "table", "plugin_overrides should be a table")
        for program, tier in pairs(value) do
            assert(tier == "standard" or tier == "user", "invalid plugin tier")
            emit("plugin_overrides." .. id(program), tier, "string")
        end
    elseif key == "viewer" then
        emit(key, id(value), "string")
    elseif key == "desktop" then
        local slots = {picker=true, overview=true, tabs=true, commands=true}
        assert(type(value) == "table", "desktop should be a table")
        for slot, program in pairs(value) do
            assert(slots[slot], "invalid desktop slot")
            emit("desktop." .. slot, id(program), "string")
        end
    elseif key == "folder_roots" then
        assert(type(value) == "table", "folder_roots should be an array of strings")
        local count = 0
        for _ in pairs(value) do count = count + 1 end
        emit(key, "", "string")
        for i = 1, count do
            local root = value[i]
            assert(type(root) == "string" and root ~= "" and not root:find("%c"),
                   "invalid folder_roots entry")
            emit("folder_root", root, "string")
        end
    elseif key == "theme" then
        assert(type(value) == "table", "theme should be a table")
        local slots = {bg=true, fg=true, cursor=true, border=true, accent=true, selection=true,
                       status_bg=true, status_fg=true, tab_bg=true, tab_active=true,
                       tab_inactive=true, tab_fg=true, tab_pin=true}
        local seen = {}
        for name, v in pairs(value) do
            local k = tostring(name):lower()
            assert(slots[k] or k:match("^base0%x$"), "unknown theme." .. k)
            assert(not seen[k], "duplicate theme." .. k)
            seen[k] = true
            emit("theme." .. k, color("theme." .. k, v), "string")
        end
    elseif key == "picker" or key == "gui" then
        assert(type(value) == "table", key .. " should be a table")
        for name, v in pairs(value) do
            if key == "picker" and name == "hosts" then
                assert(type(v) == "table", "picker.hosts should be an array of SSH hosts")
                local count, seen = 0, {}
                for _ in pairs(v) do count = count + 1 end
                assert(count <= 32, "too many picker.hosts")
                local alias = "[%w_][%w_.-]*"
                for i = 1, count do
                    local host = v[i]
                    assert(type(host) == "string" and #host <= 255 and
                           (host:match("^" .. alias .. "$") or host:match("^" .. alias .. "@" .. alias .. "$")),
                           "invalid picker.hosts entry")
                    assert(not seen[host], "duplicate picker.hosts entry")
                    seen[host] = true
                end
                emit("picker.hosts", table.concat(v, ","), "string")
            else
                assert(name == "colors", "unknown CLI setting " .. key .. "." .. tostring(name))
                plugin_colors(key, v)
            end
        end
    elseif key == "background_fps" then
        background_fps(key, value)
    elseif key == "window" or key == "tabs" then
        assert(type(value) == "table", key .. " should be a table")
        for name, v in pairs(value) do
            local setting = key .. "." .. tostring(name)
            if setting == "tabs.colors" then
                plugin_colors(key, v)
            elseif setting == "tabs.show_single" then
                emit(setting, v, "boolean")
            elseif setting == "tabs.padding" or setting == "tabs.indicator_height" then
                pixels(setting, v)
            elseif setting == "tabs.pin" then
                assert(type(v) == "string" and #v <= 16 and not v:find("%c") and valid_utf8(v),
                       "invalid " .. setting)
                emit(setting, v, "string")
            elseif setting == "tabs.position" then
                assert(v == "top" or v == "bottom", "invalid " .. setting)
                emit(setting, v, "string")
            else
                assert((name == "height" or setting == "window.width") and
                       type(v) == "number" and v > 0 and v <= 32767 and v % 1 == 0, "invalid " .. setting)
                emit(setting, string.format("%.0f", v), "string")
            end
        end
    elseif key == "term" then
        assert(type(value) == "table", "term should be a table")
        local limits = {scrollback=4294967295, cell_w=65535, cell_h=65535, font_size=256}
        for name, v in pairs(value) do
            local setting = "term." .. tostring(name)
            if name == "colors" then
                plugin_colors(key, v)
            elseif name == "padding" then
                pixels(setting, v)
            elseif limits[name] then
                local min = name == "scrollback" and 0 or 1
                assert(type(v) == "number" and v % 1 == 0 and v >= min and v <= limits[name],
                       "invalid " .. setting)
                emit(setting, string.format("%.0f", v), "string")
            elseif name == "selection" then
                assert(type(v) == "string" and v:match("^%x%x%x%x%x%x/%x%x%x%x%x%x$"),
                       "expected term.selection as RRGGBB/RRGGBB")
                emit(setting, v, "string")
            elseif name == "cursor_style" then
                assert(v == "block" or v == "beam" or v == "bar" or v == "underline", "invalid " .. setting)
                emit(setting, v, "string")
            elseif name == "font_path" or name == "shell" then
                assert(type(v) == "string" and v ~= "" and not v:find("%c"), "invalid " .. setting)
                emit(setting, v, "string")
            elseif name == "hide_mouse" or name == "cursor_blink" or name == "copy_on_select" then
                emit(setting, v, "boolean")
            else
                error("unknown CLI setting " .. setting)
            end
        end
    elseif key == "remote_persistent" or key == "discover_desktop_apps" then
        emit(key, value, "boolean")
    elseif key == "mappings" then
        assert(type(value) == "table", "mappings should be a table")
        local count = 0
        for name, keys in pairs(value) do
            count = count + 1
            assert(count <= 256, "too many mappings")
            mapping(name, keys)
        end
    elseif key == "leader" or key == "prefix" then
        if value == false then value = "" end
        if value ~= "" then chord(value, key) end
        emit(key, value, "string")
    elseif key == "timeout" then
        assert(type(value) == "number" and value >= 0 and value <= 4294967295 and value % 1 == 0,
               "timeout should be a nonnegative integer")
        emit(key, string.format("%.0f", value), "string")
    else
        error("unknown CLI setting " .. tostring(key))
    end
end
io.write(table.concat(lines))
