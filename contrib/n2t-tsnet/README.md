# n2t-tsnet

`n2t-tsnet` is an optional standalone sidecar that forwards a tailnet TCP port to the local `n2t-server` Unix socket. It embeds Tailscale as a separate node and leaves the C build independent of Go.

The [desktop migration](../../docs/product.md#remote-use-and-collaboration) keeps this adapter at the transport boundary. The destination host owns sessions and supplies desktop policy. The sidecar only forwards traffic. Deployment examples here use the current server executable.

## Offline build

Use Go 1.27.4 and a populated Go module cache containing `tailscale.com` v1.106.3 and the dependencies pinned in `go.mod` and `go.sum`. Run the following from this directory.

```sh
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/n2t-tsnet.XXXXXXXX")
GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off \
  GOCACHE="$build_dir/cache" GOTMPDIR="$build_dir" TMPDIR="$build_dir" \
  go build -mod=readonly -o "$build_dir/n2t-tsnet" .
```

## Deployment

Run the sidecar as the same user as `n2t-server`, which checks the Unix peer's UID on Linux. For a live deployment, first authorize the sidecar node in your tailnet. On first run, supply `TS_AUTHKEY` in the environment or follow the login URL logged by tsnet. Keep `-state-dir` private and persistent to reuse the node identity. Assign each independent instance its own state directory.

```sh
n2t-server
```

In another shell, run the built binary.

```sh
/path/to/n2t-tsnet -hostname n2t-tsnet -port 7420 \
  -state-dir "$HOME/.config/n2t-tsnet"
```

The socket defaults to `$XDG_RUNTIME_DIR/n2t.sock` when set and `/tmp/n2t-<uid>.sock` otherwise. If the server uses a custom socket path, pass the same `-socket` path to the sidecar. The default hostname and TCP port are `n2t-tsnet` and `7420`. With `-state-dir` omitted, tsnet uses the user's config directory and the executable name.

From a tailnet client with access to the sidecar port, use the node's Tailscale IP or its MagicDNS name if enabled.

```sh
n2t-gui --connect tcp://n2t-tsnet:7420
```

Restrict access to the port with tailnet grants or ACLs. The sidecar forwards raw n2t streams, and the Unix socket sees the sidecar's local UID for every remote peer. Use the TCP client transport, which omits the shared-memory capability. The relay carries bytes only and cannot forward Unix file descriptors or shared-memory attachments.

The GUI offers `REMOTE_REPLAY` (`0x0200`) over TCP. Other viewers can offer the same hint alongside `ZSTD` in HELLO. The server tries adaptive Zstd on the relay's Unix leg only when both bits are negotiated. Otherwise replay stays raw. The sidecar forwards the handshake unchanged.

## Local integration test

On Linux with unprivileged user and network namespaces, run this from the sidecar directory. It requires the native server build dependencies and cached Go modules, including those for Tailscale's DERP server.

```sh
(
  set -eu
  work=$(mktemp -d)
  trap 'rm -rf "$work"' EXIT
  make -C ../.. N2T_SERVER_ONLY=1 BUILD_DIR="$work/build" "$work/build/n2t-server"
  GOTOOLCHAIN=local GOPROXY=off GOSUMDB=off GOWORK=off \
    go test -buildvcs=false -mod=readonly -tags localtailnet -c -o "$work/test"
  env -i PATH="$PATH" HOME="$work" TMPDIR="$work" TS_NO_LOGS_NO_SUPPORT=true \
    N2T_TEST_SERVER="$work/build/n2t-server" unshare -Urn sh -ec '
      ip link set lo up
      exec "$HOME/test" -test.run "^TestLocalTailnet$" -test.v -test.timeout 45s'
)
```

Two temporary tsnet nodes use local control and DERP servers with only loopback available. A plugin on the Unix socket commits a 32×32 RGBA tile before the viewer attaches through the sidecar. With `ZSTD` and `REMOTE_REPLAY`, the test decompresses the replay and checks every pixel. After reconnecting with `ZSTD` alone, it checks the same pixels arrive uncompressed.

Both connections check the handshake, ping reply, surface metadata and frame commit, then half-close and wait for EOF. The plugin holds one of two server slots, so reconnecting verifies that the first viewer’s slot was released. The test does not exercise production login, ACLs or WAN failures.
