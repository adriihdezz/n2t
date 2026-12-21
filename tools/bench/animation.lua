-- Serve only the fixture on an ephemeral loopback port.
local socket = require("socket")
local listener = assert(socket.bind("127.0.0.1", 0))
local _, port = listener:getsockname()
local page = [[<!doctype html><style>body{margin:0;overflow:hidden}</style>
<canvas id="scene"></canvas><script>
const ctx = scene.getContext('2d', {alpha:false});
let red = false, frame = 0;
onkeydown = e => {
    if (e.key === 'r' || e.key === 'g') red = e.key === 'r';
};
function draw() {
    if (scene.width !== innerWidth || scene.height !== innerHeight) {
        scene.width = innerWidth;
        scene.height = innerHeight;
    }
    const w = scene.width, h = scene.height;
    const gradient = ctx.createLinearGradient(0,0,w,h);
    gradient.addColorStop(0, 'hsl(' + frame * 3 + ',70%,40%)');
    gradient.addColorStop(1, 'hsl(' + (frame * 3 + 120) + ',70%,55%)');
    ctx.fillStyle = gradient;
    ctx.fillRect(0,0,w,h);
    // Red/green acknowledge input. Blue identifies successive animation frames.
    ctx.fillStyle = 'rgb(' + (red ? '255,0,' : '0,255,') + (frame++ % 256) + ')';
    ctx.fillRect(w/2-80,h/2-80,160,160);
    requestAnimationFrame(draw);
}
draw();
</script>]]
local ready = assert(io.open("port.tmp","w"))
ready:write(port)
ready:close()
assert(os.rename("port.tmp","port"))
while true do
    local client = assert(listener:accept())
    client:settimeout(1)
    repeat local line = client:receive() until not line or line == ""
    client:send("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nContent-Length: " .. #page .. "\r\n\r\n" .. page)
    client:close()
end
