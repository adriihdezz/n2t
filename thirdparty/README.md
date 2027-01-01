# Vendored C headers

These headers come from Hugo Coto Flórez's local checkouts. Paths are relative
to `~/code/`. The revisions identify the upstream originals. Only `conf.h` has
a local change. Its `Conf_get_len` uses `lua_rawlen` on Lua 5.2+ and retains
`lua_objlen` on Lua 5.1 and LuaJIT.

| Local source | Repository and revision | License |
| --- | --- | --- |
| `flag.h/flag.h` | [flag.h @ b1ced83](https://github.com/hugoocoto/flag.h/blob/b1ced83/flag.h) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `conf.h/conf.h` | [conf @ aebb7da](https://github.com/hugoocoto/conf/blob/aebb7da/conf.h) | MIT or public domain (Unlicense) |
| `cum.h/cum.h` | [cum.h @ 35f209b](https://github.com/hugoocoto/cum.h/blob/35f209b/cum.h) | Public domain (Unlicense) |
| `find/fstr.h` | [fstr @ d90e8ad](https://github.com/hugoocoto/fstr/blob/d90e8ad/fstr.h) | zlib |

Each header retains its original notice. [fstr.LICENSE](fstr.LICENSE) is a
verbatim copy of the separate `find/license` file.

## Unicode

[utf8proc 2.12.0](https://github.com/JuliaStrings/utf8proc/tree/v2.12.0) is
vendored unmodified in `utf8proc/` with its [license](utf8proc/LICENSE.md).
Compile only `utf8proc.c`. It includes the Unicode data tables directly.

## QR codes

The CLI uses Project Nayuki's [QR Code generator v1.8.0](https://github.com/nayuki/QR-Code-generator/tree/v1.8.0/c)
(commit `720f62bddb7226106071d4728c292cb1df519ceb`). The files `qrcodegen.c`
and `qrcodegen.h` in `qrcodegen/` are unmodified copies from upstream's `c/`
directory. [qrcodegen/LICENSE](qrcodegen/LICENSE) reproduces the opening MIT
license comment from both files verbatim.
