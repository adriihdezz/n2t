# n2t-x11

Xvfb fixes the maximum framebuffer size at startup. The plugin reserves a
4096 × 4096 virtual screen and switches RandR modes to match the tab. If
either initial dimension exceeds 4096, that dimension becomes the maximum
and the other is limited to keep the same pixel budget. Larger resizes are
clamped to the virtual screen.

## Solid green video in VLC

For a single launch, try software decoding with `n2t-x11 -- vlc --avcodec-hw=none video.mp4`.
This keeps hardware acceleration available to other applications.

On Xvfb 21.1.26 with VLC 3.0.24 and an H.264 test pattern, the X root window
already contained green pixels before capture. VLC logged Intel iHD VA-API
decoding through `glconv_vaapi_drm`. Both software decoding and setting
`LIBVA_DRIVER_NAME=disabled` restored color. The latter forces a driver
lookup failure and VLC fell back to NVIDIA VDPAU on this host. Other systems
may lack that fallback. Forcing software OpenGL or disabling Xvfb's GLX
extension alone left the picture green. The plugin leaves driver selection
unchanged because disabling VA-API globally can break other applications.
