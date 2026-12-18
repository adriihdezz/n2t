const std = @import("std");
const p = @import("n2t_proto.zig");

test "C to Lua to Zig" {
    const data = @embedFile("lua.bin");
    const header = try p.decode(p.Header, data[0..12]);
    try std.testing.expect(header.opcode == 0x0611 and header.payload_len == 4);
    const req = try p.decode(p.SessionListManaged, data[12..16]);
    try std.testing.expect(req.request_id == 42);
    const h = try p.decode(p.SessionHistoryReply, data[16..]);
    try std.testing.expect(h.revision == 0xfedcba9876543210 and h.request_id == 43);
    var out: [44]u8 = undefined;
    _ = try p.encode(&out, header);
    _ = try p.encode(out[12..], req);
    _ = try p.encode(out[16..], h);
    try std.testing.expectEqualSlices(u8, @embedFile("c.bin"), &out);
}
