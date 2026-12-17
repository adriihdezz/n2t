# Research proposals for n2t after M7

**Trace the delayed picker first.** In the [post-review retest](product.md#responsiveness-and-failures), delayed SSH took **794.58 ms** to reach selection in Running and **1,704.73 ms** to show the first Overview preview. Both improved on [initial M7](paper/n2t-paper.typ), but each retest measured only one launch. Trace each step and repeat the comparison.

These are proposed [ROADMAP](../ROADMAP.md) checks, not measured improvements. Start with 1 and use its results to decide 2. Run 3 and 4 independently on replayable workloads. Require 5 before extending desktop authority, and 6 before exposing local clipboard data. Keep 7 offline.

**Comparison protocol.** Reproduce the M7 measurements with the [benchmark drivers](../tools/bench/README.md) first, then alternate baseline and prototype on the same host for 30 paired launches per profile. Publish raw samples, median, p95 and failures. Separate fresh SSH from a warm control connection. Keep Unix and unshaped pipe SSH as controls. Report bytes in each direction per action and CPU per viewer. Confirm promising results on a real WAN and physical display. Xvfb readback, decoded commit and physical presentation are different endpoints.

## 1. Locate serialized work and missed display frames

[X-Trace: A Pervasive Network Tracing Framework](https://www.usenix.org/legacy/events/nsdi07/tech/full_papers/fonseca/fonseca.pdf)

Rodrigo Fonseca, George Porter, Randy H. Katz, Scott Shenker and Ion Stoica · NSDI 2007. The proceedings PDF and [session record](https://www.usenix.org/conference/nsdi-07/presentation/x-trace-pervasive-network-tracing-framework) include Stoica, who is missing from the USENIX BibTeX export.

X-Trace propagates a task identifier across layers and reconstructs causal edges. A parent waiting for a child should not be charged again for the child's elapsed time.

- [ ] **Check** — In the benchmark, correlate each launch with SSH process starts, [manager requests](../tools/cli/native/manager.cpp), destination work, [window presentation and scoped viewer startup](../tools/cli/native/tabs.cpp), first commit and first selectable row or preview. Use local monotonic durations and request ordering across hosts. Count encrypted bytes separately from framed bytes.
- [ ] **Change** — Also trace first input after idle through [SDL dispatch, ACK and present](../gui/main.c). In the retest, 92% of the gap between the fastest and slowest after-idle groups fell between `SDL_RenderPresent` and Xvfb pixel detection, suggesting host scheduling variance. If completed frames wait in the event loop, try presenting at the next complete desktop boundary before draining another batch. Compare visible p95, idle CPU and throughput. Earlier presentation may increase redraws. Tracing itself saves no time. Compare trace-off runs and record only opaque trial IDs, timings, counts and operation names.

## 2. Shorten managed picker startup

[Network File System (NFS) Version 4 Minor Version 1 Protocol](https://www.rfc-editor.org/rfc/rfc8881.html#section-16.2)

D. Noveck (editor) and C. Lever · IETF RFC 8881, 2020.

NFS COMPOUND executes an ordered sequence in one RPC and stops on error. Earlier success can survive later failure. The useful idea for n2t is moving a known dependency to the destination without promising atomicity.

- [ ] **Check** — Count actual `_rpc` calls before `_view` for All, Running and Overview. The earlier [command dispatch](../tools/cli/native/command.cpp) started All separately. The current [window path](../tools/cli/native/tabs.cpp) requests a window and session snapshot with `start` for an empty bundled picker. Count fallback `list` and `present` requests when fields are absent. Compare with [Connect's existing SSH master](../tools/cli/native/connect.cpp).
- [ ] **Compare** — Combined startup is implemented. Run 30 paired launches per profile against the earlier separate start and presentation calls. Verify that All starts once and Running reuses the initial window. Keep the scoped viewer connection and old-peer path. Expect one fewer serialized exchange per merged pair, possibly an SSH setup too. Measure time to selection and preview separately. Test failure after creation and lost replies for orphan windows or duplicate leases. Never retry an ambiguous mutation blindly.

## 3. Diff full draw lists against an acknowledged base (prefer Zstd prefix over VCDIFF)

[Zstandard Compression (RFC 8878)](https://www.rfc-editor.org/rfc/rfc8878) · [The VCDIFF Generic Differencing and Compression Data Format (RFC 3284)](https://www.rfc-editor.org/rfc/rfc3284.html)

Yann Collet and Murray Kucherawy · IETF RFC 8878, 2021; D. Korn, J. MacDonald, J. Mogul and K. Vo · IETF RFC 3284, 2002.

`n2t` already links `libzstd` and retains the previous committed frame. Passing the last acknowledged payload via `ZSTD_CCtx_refPrefix` / `ZSTD_DCtx_refPrefix` (with `ZSTD_c_enableLongDistanceMatching`) yields inter-frame delta compression *plus* entropy coding in ~15 lines of C with zero new dependencies, making it a stronger primary candidate than adding a separate VCDIFF codec.

- [ ] **Check** — Replay consecutive uncompressed DRAW payloads for typing, scrolling, picker filtering and resize. Compare `ZSTD_CCtx_refPrefix` (with LDM) and VCDIFF against the smaller of raw and standalone Zstd, including CPU and retained bytes per viewer. [M7 echo](../tools/bench/README.md#terminal-echo) already fell from 11,408.5 to 1,110.77 downstream bytes/key with compression. Measure the managed picker separately.
- [ ] **Change** — Only if prefix-delta beats standalone Zstd at acceptable p95, prototype negotiated delivery using the [raster base eligibility rule](../server/n2t_server.c). Keep a full committed scene. Require the exact acknowledged base for that attachment and surface, validate output length, and send a full frame on uncertain state, resize or reconnect. Verify decoded hashes and unchanged rows after skipped commits and reattach. Sending changed rows alone previously lost content (ROADMAP B3–B4).

## 4. Pace replaceable previews per viewer

[Salsify: Low-Latency Network Video through Tighter Integration between a Video Codec and a Transport Protocol](https://www.usenix.org/conference/nsdi18/presentation/fouladi)

Sadjad Fouladi, John Emmons, Emre Orbay, Catherine Wu, Riad S. Wahby and Keith Winstein · NSDI 2018.

Salsify uses transport feedback to choose a frame that fits current capacity or skip it while preserving decoder state. For n2t the choice is when to enqueue a replaceable preview. TCP still controls congestion.

- [ ] **Check** — Extend [blocked fanout](../tools/bench/README.md#path-fanout-and-replay) with animated visible previews and foreground typing. Vary one viewer's rate and introduce stalls. Log queued bytes, ACK intervals, preview age and both viewers' key-to-visible p95. SDL acknowledges commits before presentation, so ACK timing alone cannot measure responsiveness.
- [ ] **Change** — Compare existing [credit and replay limits](../server/n2t_server.c) with deferring unsent previews when estimated drain time exceeds one preview interval. Keep only the newest complete state and bound deferral once credit returns. Preserve ordered control, foreground commits and partially written frames. Expect less queueing on constrained links. Reject if previews starve, catch-up bytes erase the gain, final hashes differ or the fast viewer slows.

## 5. Limit what a replacement desktop component can do

[Capsicum: Practical Capabilities for UNIX](https://www.usenix.org/conference/usenixsecurity10/capsicum-practical-capabilities-unix)

Robert N. M. Watson, Jonathan Anderson, Ben Laurie and Kris Kennaway · USENIX Security 2010.

Capsicum restricts access to global namespaces and lets a process delegate a descriptor with fewer rights. Apply this reduction of authority to the existing [session grants](rfc/n2t-protocol.typ). Protocol feature bits alone convey no authority.

- [ ] **Check** — Give an external Overview only scoped LIST, WATCH and preview VIEW. Exercise two desktops sharing one app. Revoke a visible preview while delivery is queued, replace the launch under the same name and reconnect. Assert zero subsequent private deliveries, focus changes, resizes, input, lifecycle changes or extra interactive viewers.
- [ ] **Change** — If current grants need broader access, prototype a server-owned reference bound to connection, desktop, launch and allowed operations. Derive only subsets and recheck at delivery. Compare with direct grant checks for state per preview and restart complexity. Prefer direct checks if equivalent. This limits compositor authority within the protocol. Same-user executable isolation still requires an OS boundary.

## 6. Authorize clipboard transfers at the gesture

[Design of the EROS Trusted Window System](https://www.usenix.org/conference/13th-usenix-security-symposium/design-eros-trusted-window-system)

Jonathan S. Shapiro, John Vanderburgh, Eric Northup and David Chizmadia · USENIX Security 2004.

EROS ties transfer authority to a user action the window system can observe. The [SDL viewer](../gui/main.c) has clipboard synchronization for direct sessions and routes desktop events separately. Extending automatic synchronization to every layer would blur the user's intended recipient.

- [ ] **Check** — Use distinct synthetic clipboard markers on two viewers. Test paste while opening a modal, switching focus, reconnecting and receiving a delayed reply. Require exactly one delivery to the intended writable target and zero to previews, spectators or the other desktop.
- [ ] **Change** — Prototype explicit local paste of bounded UTF-8 text with a one-use authorization tied to the current desktop focus generation and launch. Reject stale generations at the server. Keep local clipboard writes under separate local policy. Expect fewer accidental transfers and no background clipboard traffic for this path. A stale focus may require a second gesture. Compare with existing committed-text input before adding any opcode, including multiline paste and IME duplicate checks.

## 7. Estimate the safe limit of speculative echo

[Tolerating Latency in Replicated State Machines Through Client Speculation](https://www.usenix.org/conference/nsdi-09/tolerating-latency-replicated-state-machines-through-client-speculation)

Benjamin Wester, James Cowling, Edmund B. Nightingale, Peter M. Chen, Jason Flinn and Barbara Liskov · NSDI 2009.

Speculation can overlap waiting with reversible work. The paper's output-commit rule matters more here than prediction accuracy. Pixels already seen cannot be rolled back. This adds a safety criterion to the existing Mosh reference.

- [ ] **Check** — Replay synthetic delayed input offline against authoritative frames. Measure exact matches, possible milliseconds saved and wrong visible characters for plain editing, no-echo prompts, IME composition, consumed shortcuts, focus loss and concurrent writers. Median compressed delayed echo to decoded commit was 43.5 ms in initial M7 and 43.124 ms in the retest. These medians bound the typical wait that speculation could hide before commit.
- [ ] **Change** — Trial speculative glyph preparation off-screen only for explicitly eligible committed text. Reveal it only on a matching authoritative draw. Discard on mismatch, focus change or disconnect. Exclude sensitive or unknown contexts and never replay input. This can save rendering work after arrival but leaves the network wait intact. Drop it if the CPU cost exceeds the measured presentation gain. A generic viewer cannot infer safe echo from past terminal output.

## 8. Gate terminal commits on synchronized output

[Synchronized Output (DEC Private Mode 2026)](https://gist.github.com/christianparpart/d8a62cc1ab659194337d73e399004036)

Christian Parpart · Contour / Ghostty terminal specification.

TUIs such as Neovim, `htop`, `btop` and `lazygit` bracket multi-line screen redraws with `CSI ? 2026 h` / `CSI ? 2026 l`. Ghostty's VT core already tracks mode 2026, but `plugins/term` currently commits intermediate frames whenever the PTY poll fires, causing torn frames and extra SSH commits.

- [ ] **Check** — Record commit counts and partial-frame captures during rapid Neovim/TUI redraws over local Unix and delayed SSH.
- [ ] **Change** — Defer `n2t_client_frame_commit` in [plugins/term/main.c](../plugins/term/main.c) while mode 2026 is active, bounded by a safety timeout (e.g. 20–50 ms) so a misbehaving app can never freeze the display. Compare commit count, downstream bytes and visual tearing.

## 9. Eliminate head-of-line blocking and enable roaming with QUIC

[QUIC (RFC 9000)](https://www.rfc-editor.org/rfc/rfc9000) · [An Unreliable Datagram Extension to QUIC (RFC 9221)](https://www.rfc-editor.org/rfc/rfc9221)

Jana Iyengar and Martin Thomson · IETF RFC 9000, 2021; Tommy Pauly, Eric Kinnear and David Schinazi · IETF RFC 9221, 2022.

Over SSH/TCP, a single lost packet stalls foreground typing behind background Overview previews and raster tiles, and Wi-Fi/network handoffs tear down the connection. QUIC provides independent multiplexed streams, 0-RTT connection migration, and congestion-controlled unreliable datagrams (RFC 9221) suited to replaceable preview thumbnails.

- [ ] **Check** — Measure foreground key-to-visible p95 under 1–3% packet loss while 4+ Overview previews or a raster app (`n2t-web`/`n2t-pdf`) stream over TCP/SSH vs. an independent-stream prototype.
- [ ] **Change** — Evaluate a QUIC transport sidecar (paralleling `contrib/n2t-tsnet`) mapping control/input, foreground draw lists, and replaceable previews onto separate streams/datagrams, while keeping SSH stdio as the zero-setup fallback.

## 10. Sandbox untrusted plugins without namespaces using Landlock LSM

[Landlock: Unprivileged Access Control](https://www.kernel.org/doc/html/latest/userspace-api/landlock.html)

Mickaël Salaün · Linux Kernel Documentation (Linux 5.13+, ABI v1–v4+).

Landlock is Linux's practical, unprivileged, stackable counterpart to Capsicum. Unlike `bwrap`, it requires neither root nor user namespaces (so it works inside unprivileged containers and restricted distros) and lets parser/UI plugins self-restrict filesystem and TCP access before touching untrusted input.

- [ ] **Check** — Audit filesystem and network access needed by `n2t-image`, `n2t-pdf`, `n2t-tabs`, `n2t-picker` and `n2t-commands` after opening their inherited sockets and target files.
- [ ] **Change** — Add an optional self-sandboxing helper in `libn2t` that applies a minimal Landlock ruleset (`landlock_create_ruleset` / `landlock_restrict_self`) when the kernel supports it, complementing existing `bwrap` isolation.

## 11. Visually separate host trust domains in the compositor

[Qubes OS GUI Virtualization Architecture](https://www.qubes-os.org/doc/gui/)

Joanna Rutkowska and Rafal Wojtczuk · Qubes OS Project.

Qubes prevents remote or untrusted apps from spoofing trusted local prompts by rendering window decorations and per-domain color borders exclusively in the trusted GUI domain.

- [ ] **Check** — Audit how `n2t-tabs` and `n2t-picker` visually distinguish local tabs from remote SSH/tailnet tabs and read-only spectator views.
- [ ] **Change** — Add compositor-owned host/trust-domain color badges (configurable via `theme` in `cli.lua`) on the tab strip and Overview headers so users can tell local, remote and read-only surfaces apart at a glance.

## 12. Close presentation-latency blind spots and accelerate raster scrolling

[Wayland Presentation Time Protocol (`wp_presentation`)](https://wayland.app/protocols/presentation-time) · [THINC (SOSP 2005)](https://www.cs.columbia.edu/~nieh/pubs/sosp2005_thinc.pdf) · [RFB CopyRect (RFC 6143)](https://www.rfc-editor.org/rfc/rfc6143)

Wayland Project; Ricardo A. Baratto, Leonard N. Kim and Jason Nieh · SOSP 2005; Tristan Richardson and John Levine · IETF RFC 6143, 2011.

In M7 retests, 92% of after-idle latency variance occurred after `SDL_RenderPresent`. `wp_presentation` exposes exact display scanout timestamps on Wayland. For pixel-heavy apps (`n2t-web`, `n2t-pdf`), THINC/RFB-style `CopyRect` scroll blits avoid re-encoding unchanged pixels on scroll.

- [ ] **Check** — Capture `wp_presentation` feedback timestamps alongside X-Trace spans on physical Hyprland, and measure scroll bandwidth on `n2t-pdf` and `n2t-web` with dirty tiles alone vs. `CopyRect` + exposed edge strip.
- [ ] **Change** — Only if scroll bandwidth dominates WAN usage, add a bounded `CopyRect` blit operation to raster updates, retaining full-tile fallback on resize or uncertain base.

## Bibliography

See [docs/paper/refs.bib](paper/refs.bib) for `xtrace`, `nfsv41`, `vcdiff`, `zstd`, `salsify`, `capsicum`, `eros-window`, `client-speculation`, `quic`, `quic-datagram`, `landlock`, `qubes-gui`, `dec-2026`, `wp-presentation`, `thinc` and `rfb`.
