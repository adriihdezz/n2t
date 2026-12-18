vim.opt.shortmess:append("I")
vim.opt.laststatus = 0
vim.opt.showmode = false
vim.opt.ruler = false
vim.opt.swapfile = false
vim.opt.guicursor = "n:block"
local lines = { "B00000 counter = 0" }
for i = 1, 150 do
  lines[#lines + 1] = ("local item_%03d = { enabled = true, count = %d }"):format(i, i)
end
vim.api.nvim_buf_set_lines(0, 0, -1, false, lines)
local frame = 0
vim.keymap.set("n", "<F5>", function()
  frame = frame + 1
  vim.api.nvim_buf_set_lines(0, 0, 1, false, {
    ("B%05d counter = %d"):format(frame, frame),
  })
end)
