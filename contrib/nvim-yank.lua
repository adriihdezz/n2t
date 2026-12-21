if (vim.env.N2T_SURFACE_ID or '') ~= '' and vim.o.clipboard == 'unnamedplus'
    and (vim.env.WAYLAND_DISPLAY or '') ~= '' and vim.fn.executable('wl-copy') == 1
    and vim.fn.executable('wl-paste') == 1 and vim.g.clipboard == nil then
  local osc = require('vim.ui.clipboard.osc52').copy('+')
  -- Interactive + writes arrive before TextYankPost. Leave unmatched writes to Wayland.
  local candidate, pending, active
  local function queue_candidate()
    if candidate then pending, candidate = candidate, nil end
  end
  local function flush()
    queue_candidate()
    if active or not pending then return end
    -- Serialize wl-copy so an older write cannot finish last.
    local entry = pending
    pending = nil
    vim.system({'wl-copy', '--type', 'text/plain'}, {
      stdin = table.concat(entry.lines, '\n'), stdout = false, stderr = false,
    }, vim.schedule_wrap(function(result)
      active = nil
      flush()
      if result.code ~= 0 or result.signal ~= 0 then
        vim.notify('wl-copy failed', vim.log.levels.WARN)
      end
    end))
    active = entry
  end
  local function put(lines, kind)
    queue_candidate()
    candidate = { lines = lines, kind = kind }
    vim.schedule(flush)
  end
  local function paste()
    local entry = candidate or pending or active
    if entry then return {entry.lines, entry.kind} end
    local lines = vim.fn.systemlist({'wl-paste', '--no-newline'}, '', 1)
    if vim.v.shell_error ~= 0 then
      vim.notify('wl-paste failed: ' .. (lines[1] or vim.v.shell_error), vim.log.levels.WARN)
      return 0
    end
    return lines
  end
  vim.g.clipboard = {
    name = 'n2t + Wayland',
    copy = { ['+'] = put, ['*'] = {'wl-copy', '--primary', '--type', 'text/plain'} },
    paste = { ['+'] = paste, ['*'] = {'wl-paste', '--no-newline', '--primary'} },
    cache_enabled = 1,
  }
  vim.api.nvim_create_autocmd('TextYankPost', {callback = function()
    local e, entry = vim.v.event, candidate
    if not entry or e.operator ~= 'y' or (e.regname ~= '' and e.regname ~= '+') then
      return queue_candidate()
    end
    -- The provider uses b for Ctrl-V plus width and terminates both block and line writes.
    local kind = e.regtype:sub(1, 1) == '\022' and 'b' or e.regtype
    local lines = vim.deepcopy(e.regcontents)
    if kind == 'V' or kind == 'b' then table.insert(lines, '') end
    if entry.kind == kind and vim.deep_equal(entry.lines, lines) then
      candidate = nil
      osc(lines)
    else
      queue_candidate()
    end
  end})
end
