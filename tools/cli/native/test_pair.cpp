#include "qrcodegen.h"
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#ifdef __linux__
extern char **environ;
#endif

namespace
{
namespace fs = std::filesystem;
using std::string;
using Args = std::vector<string>;

#define REQUIRE(condition)                                                                         \
    do {                                                                                           \
        if (!(condition))                                                                          \
            throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #condition);           \
    } while (0)

// RFC 8032 section 7.1, TEST 3 public key in OpenSSH format. Fingerprint from ssh-keygen -lf.
constexpr char ssh_key[] =
    "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIPxRzY5iGKGjjaR+0AIw8FgIFu0TujMDrF3rkRVIkIAl test\n";
constexpr char fingerprint[] = "SHA256:s3Z2A+mldeflHo5TMMEUA7MlkMg96xvtqH9DGLHHZmE";

// Alice's X25519 key from RFC 7748 section 6.1.
constexpr char scalar[] = "77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a";
constexpr char pin[] = "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a";
constexpr char psk[] = "b20000112233445566778899aabbccddeeffffeeddccbbaa9988776655443322";

void write_file(const fs::path &path, const string &data)
{
    std::ofstream file(path, std::ios::binary);
    file << data;
    file.close();
    REQUIRE(file.good());
    REQUIRE(chmod(path.c_str(), 0600) == 0);
}

string read_file(const fs::path &path)
{
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    return {std::istreambuf_iterator<char>(file), {}};
}

string unhex(const string &hex)
{
    string raw;
    for (size_t i = 0; i < hex.size(); i += 2)
        raw += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    return raw;
}

struct Sandbox {
    fs::path root;
    Sandbox()
    {
        auto pattern = (fs::temp_directory_path() / "n2t-test-pair-XXXXXX").string();
        REQUIRE(mkdtemp(pattern.data()));
        root = pattern;
    }
    ~Sandbox()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

struct Result {
    int status;
    string out, err;
};

Result run(const fs::path &binary, const fs::path &root, const Args &args, const string &input = {},
           int executable = -1)
{
    write_file(root / "stdin", input);
    Args command{binary.string(), "pair"};
    command.insert(command.end(), args.begin(), args.end());
    std::vector<char *> argv;
    for (auto &arg : command)
        argv.push_back(arg.data());
    argv.push_back(nullptr);

    pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (pid == 0) {
        alarm(10);
        if (chdir(root.c_str()) || setenv("HOME", root.c_str(), 1) ||
            setenv("XDG_CONFIG_HOME", root.c_str(), 1) ||
            setenv("XDG_RUNTIME_DIR", root.c_str(), 1) ||
            setenv("XDG_STATE_HOME", root.c_str(), 1) || setenv("PREFIX", root.c_str(), 1) ||
            !freopen("stdin", "rb", stdin) || !freopen("stdout", "wb", stdout) ||
            !freopen("stderr", "wb", stderr))
            _exit(126);
#ifdef __linux__
        if (executable >= 0) {
            fexecve(executable, argv.data(), environ);
            _exit(127);
        }
#else
        (void)executable;
#endif
        execv(binary.c_str(), argv.data());
        _exit(127);
    }
    int status;
    pid_t completed;
    do {
        completed = waitpid(pid, &status, 0);
    } while (completed < 0 && errno == EINTR);
    REQUIRE(completed == pid && WIFEXITED(status));
    REQUIRE(WEXITSTATUS(status) != 126 && WEXITSTATUS(status) != 127);
    return {WEXITSTATUS(status), read_file(root / "stdout"), read_file(root / "stderr")};
}

void redacted(const string &text, const Args &secrets)
{
    for (const auto &secret : secrets)
        REQUIRE(!secret.empty() && text.find(secret) == string::npos);
}

void rejected(const Result &result, const Args &secrets = {})
{
    REQUIRE(result.status != 0 && result.out.empty() && !result.err.empty());
    redacted(result.err, secrets);
}

void startup(const fs::path &binary, const fs::path &root)
{
#ifdef __linux__
    // Both /proc/self/exe and argv[0] must fail to resolve at process startup.
    const string marker = "private-executable-path-marker";
    auto deleted = root / marker;
    REQUIRE(fs::copy_file(binary, deleted));
    int fd = open(deleted.c_str(), O_RDONLY | O_CLOEXEC);
    REQUIRE(fd >= 0);
    REQUIRE(fs::remove(deleted));
    auto result = run(deleted, root, {"--uri", "--host", marker}, {}, fd);
    REQUIRE(close(fd) == 0);
    rejected(result, {marker, "n2t://pair?"});
    REQUIRE(result.err.find("cannot locate n2t") != string::npos);
    auto log = root / "n2t/n2t.log";
    if (fs::exists(log))
        redacted(read_file(log), {marker});
#else
    (void)binary;
    (void)root;
#endif
}

void qr_matches(const Result &result, const string &uri, const string &summary)
{
    REQUIRE(result.status == 0 && result.err.empty());
    redacted(result.out, {"n2t://pair?", psk});
    uint8_t scratch[qrcodegen_BUFFER_LEN_MAX], code[qrcodegen_BUFFER_LEN_MAX];
    REQUIRE(qrcodegen_encodeText(uri.c_str(), scratch, code, qrcodegen_Ecc_MEDIUM,
                                 qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                                 qrcodegen_Mask_AUTO, true));

    // Check each terminal cell against the two modules it represents.
    constexpr char start[] = "\033[30;47m", end[] = "\033[0m\n";
    constexpr const char *blocks[] = {" ", "▀", "▄", "█"};
    constexpr int quiet = 4;
    const int size = qrcodegen_getSize(code);
    size_t pos = 0;
    auto module = [&](int x, int y) {
        return x >= quiet && x < size + quiet && y >= quiet && y < size + quiet &&
               qrcodegen_getModule(code, x - quiet, y - quiet);
    };
    for (int y = 0; y < size + 2 * quiet; y += 2) {
        REQUIRE(result.out.compare(pos, sizeof start - 1, start) == 0);
        pos += sizeof start - 1;
        for (int x = 0; x < size + 2 * quiet; ++x) {
            string block = blocks[module(x, y) + 2 * module(x, y + 1)];
            REQUIRE(result.out.compare(pos, block.size(), block) == 0);
            pos += block.size();
        }
        REQUIRE(result.out.compare(pos, sizeof end - 1, end) == 0);
        pos += sizeof end - 1;
    }
    REQUIRE(result.out.substr(pos) == summary);
}

void ssh_tests(const fs::path &binary, const fs::path &root)
{
    const string host = "fe80::1%eth0", user = "dev+ops@lab&=#%2B";
    const Args base{"--host", host, "--user", user, "--hostkey", fingerprint};
    Args args = base;
    args.push_back("--json");
    auto json = run(binary, root, args);
    REQUIRE(json.status == 0 && json.err.empty());
    REQUIRE(json.out == string("{\"host\":\"fe80::1%eth0\",\"hostkey\":\"") + fingerprint +
                            "\",\"port\":22,\"transport\":\"ssh\",\"user\":\"dev+ops@lab&=#%2B\"}\n");

    // Offline SSH URIs have exactly six fields.
    const string expected = "n2t://pair?v=1&transport=ssh&host=fe80%3A%3A1%25eth0&port=22"
                            "&user=dev%2Bops%40lab%26%3D%23%252B"
                            "&hostkey=SHA256%3As3Z2A%2BmldeflHo5TMMEUA7MlkMg96xvtqH9DGLHHZmE";
    args.back() = "--uri";
    auto uri = run(binary, root, args);
    REQUIRE(uri.status == 0 && uri.out == expected + "\n" && uri.err.empty());
    args.back() = "--no-enroll";
    qr_matches(run(binary, root, args), expected,
               "SSH [fe80::1%eth0]:22\nUser: " + user + "\nHost key fingerprint: " + fingerprint + "\n");

    // Match the Termux fallback without consulting or replacing a real system key.
    if (!fs::exists("/etc/ssh/ssh_host_ed25519_key.pub")) {
        fs::create_directories(root / "etc/ssh");
        write_file(root / "etc/ssh/ssh_host_ed25519_key.pub", ssh_key);
        args = {"--host", host, "--user", user, "--uri"};
        auto fallback = run(binary, root, args);
        REQUIRE(fallback.status == 0 && fallback.out == expected + "\n" && fallback.err.empty());
    }

    for (auto bad_host : {"256.0.0.1", "127.00.0.1", "a..b", "bad-.lab", "host/path",
                          "1::2::3", "fe80::1%", "fe80::1%bad/zone"}) {
        args = base;
        args[1] = bad_host;
        rejected(run(binary, root, args), {bad_host, fingerprint});
    }
    for (auto invalid : {Args{"--port", "+22"}, Args{"--port", "65536"},
                         Args{"--port", "000022"}, Args{"--uri", "--json"},
                         Args{"--host", "duplicate-host-marker"}, Args{"--psk-stdin"},
                         Args{"--psk-hex", psk}, Args{"--unknown=unexpected-marker"}}) {
        args = base;
        args.insert(args.end(), invalid.begin(), invalid.end());
        rejected(run(binary, root, args), {fingerprint, psk, "unexpected-marker", "duplicate-host-marker"});
    }
    for (const auto &bad_user : {string("-root"), string("bad\nuser"), string(256, 'x')}) {
        args = base;
        args[3] = bad_user;
        rejected(run(binary, root, args), {bad_user, fingerprint});
    }
    args = base;
    args[5] += "=";
    rejected(run(binary, root, args), {fingerprint});
}

void enrollment_tests(const fs::path &binary, const fs::path &root)
{
    // Independent phone implementation. Read the actual QR without a token export or test hook.
    constexpr char script[] = R"python(
import contextlib, fcntl, hmac, os, pathlib, re, signal, socket, stat, subprocess, sys
from urllib.parse import parse_qsl, urlsplit

binary, fingerprint, public = sys.argv[1:]
home = pathlib.Path.cwd()
keys = home / '.ssh/authorized_keys'
key = public.split(' test')[0].encode() + b' n2t-android'
address = '127.0.0.1'
os.umask(0)

def decode(stream):
    # shortcut: only version 11-M, update the layout if the fixture changes size.
    rows = []
    for line in stream:
        if line.startswith('SSH '):
            break
        assert line.startswith('\033[30;47m') and line.endswith('\033[0m\n')
        cells = [' ▀▄█'.index(c) for c in line[8:-5]]
        rows.extend([[c & 1 for c in cells], [c >> 1 for c in cells]])
    qr = [row[4:-4] for row in rows[4:65]]
    assert len(qr) == 61 and all(len(row) == 61 for row in qr)
    mask = (qr[8][2]*4 + qr[8][3]*2 + qr[8][4]) ^ 5
    bits = ''
    # Stop before the parity bytes. Skip format, timing and alignment marks.
    for right in range(60, 8, -2):
        for y in (range(60, -1, -1) if right % 4 == 0 else range(61)):
            for x in (right, right-1):
                if y == 6 or (x >= 50 and y < 6) or (x >= 53 and y < 9):
                    continue
                if any(abs(x-i) <= 2 and abs(y-j) <= 2 for i, j in
                       [(30,6), (30,30), (30,54), (54,30), (54,54)]):
                    continue
                product = x*y % 2 + x*y % 3
                pattern = [(x+y)%2, y%2, x%3, (x+y)%3, (x//3+y//2)%2,
                           product, product%2, ((x+y)%2+x*y%3)%2][mask]
                bits += str(qr[y][x] ^ (pattern == 0))
    # Five interleaved blocks, the last four with one extra byte each.
    raw = [bits[i:i+8] for i in range(0, 254*8, 8)]
    raw.insert(250, '')
    data = ''.join(''.join(raw[i::5]) for i in range(5))
    assert data[:4] == '0100'
    size = int(data[4:20], 2)
    return bytes(int(data[i:i+8], 2) for i in range(20, 20+8*size, 8)).decode()

@contextlib.contextmanager
def pairing(*args):
    command = [binary, 'pair', '--host', address, '--user', 'alice', '--hostkey', fingerprint]
    with subprocess.Popen(command + list(args), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          encoding='utf-8', stdin=subprocess.DEVNULL) as proc:
        try:
            try:
                uri = urlsplit(decode(proc.stdout))
            except AssertionError:
                if proc.poll() is not None:
                    print(proc.stderr.read(), file=sys.stderr)
                raise
            fields = dict(parse_qsl(uri.query, strict_parsing=True))
            token = fields.pop('enroll_token')
            port = int(fields.pop('enroll_port'))
            assert uri.scheme == 'n2t' and uri.netloc == 'pair'
            assert fields == dict(v='1', transport='ssh', host=address, port='22',
                                  user='alice', hostkey=fingerprint)
            assert 0 < port <= 65535 and re.fullmatch('[a-f0-9]{64}', token)
            nonces = set()
            def attempt(line=key, wrong=False, uppercase=False):
                with socket.create_connection((address, port), timeout=2) as sock:
                    nonce = sock.makefile('rb').readline(66)
                    assert re.fullmatch(b'[0-9a-f]{64}\n', nonce) and nonce not in nonces
                    nonces.add(nonce)
                    secret = bytes(32) if wrong else bytes.fromhex(token)
                    mac = hmac.digest(secret, b'n2t-enroll-v1\n'+nonce+line, 'sha256')
                    signature = mac.hex().encode()
                    if uppercase:
                        signature = signature.upper()
                    sock.sendall(signature+b' '+line+b'\n')
                    return sock.makefile('rb').read()
            yield proc, attempt
            proc.wait(timeout=3)
            output, error = proc.stdout.read(), proc.stderr.read()
            assert token not in output+error and 'n2t://pair?' not in output+error
            if proc.returncode == 0:
                assert 'Paired! Key added to ' in output and not error
            else:
                assert 'Paired!' not in output
        finally:
            if proc.poll() is None:
                proc.kill()

for invalid in ([b'restrict '+key, key+b'\r', key+b'\n'+key],
                [key.replace(b'AAAA', b'BAAA', 1), key.replace(b'AAAA', b'!!!!', 1),
                 key.replace(b'n2t-android', b'n2t-android\x00')]):
    with pairing() as (proc, attempt):
        for line in invalid:
            assert attempt(line) == b''
    assert proc.returncode == 1 and not keys.exists()

with pairing() as (proc, attempt):
    assert attempt(uppercase=True) == b''
    assert attempt(b'x'*446) == b''  # Maximum sized frame.
    assert attempt(key.replace(b'n2t-android', b'n2t-desktop')) == b''
assert proc.returncode == 1 and not keys.exists()
with pairing() as (proc, attempt):
    for _ in range(3):
        assert attempt(wrong=True) == b''
assert proc.returncode == 1 and not keys.exists()
with pairing() as (proc, attempt):
    assert attempt(wrong=True) == b'' and not keys.exists()
    assert attempt() == b'OK\n'
assert proc.returncode == 0 and keys.read_bytes() == key+b'\n'
assert stat.S_IMODE(keys.parent.stat().st_mode) == 0o700
assert stat.S_IMODE(keys.stat().st_mode) == 0o600

custom = home / 'custom'
os.umask(0o077)
for prefix in (b'', b'from="127.0.0.1",command="echo \\"a b\\""  '):
    original = prefix+key.split(b' n2t-')[0]+b' old name\n'
    custom.write_bytes(original)
    with pairing('--authorized-keys', str(custom)) as (proc, attempt):
        assert attempt() == b'OK\n'
    assert proc.returncode == 0 and custom.read_bytes() == original
original = b'# '+key+b'\n# no trailing newline'
custom.write_bytes(original)
with pairing('--authorized-keys', str(custom)) as (proc, attempt):
    assert attempt() == b'OK\n'
assert proc.returncode == 0 and custom.read_bytes() == original+b'\n'+key+b'\n'
with custom.open() as locked:
    fcntl.flock(locked, fcntl.LOCK_EX)
    with pairing('--authorized-keys', str(custom)) as (proc, attempt):
        assert attempt() == b''
    assert proc.returncode == 1
link = home / 'link'
link.symlink_to(custom)
with pairing('--authorized-keys', str(link)) as (proc, attempt):
    assert attempt() == b''
assert proc.returncode == 1 and custom.read_bytes() == original+b'\n'+key+b'\n'
with pairing() as (proc, attempt):
    proc.send_signal(signal.SIGINT)
assert proc.returncode == 130
)python";
    pid_t pid = fork();
    REQUIRE(pid >= 0);
    if (!pid) {
        if (chdir(root.c_str()) || setenv("HOME", root.c_str(), 1) ||
            setenv("XDG_CONFIG_HOME", root.c_str(), 1) || setenv("XDG_STATE_HOME", root.c_str(), 1) ||
            setenv("XDG_RUNTIME_DIR", root.c_str(), 1))
            _exit(126);
        execlp("python3", "python3", "-I", "-c", script, binary.c_str(), fingerprint, ssh_key, nullptr);
        _exit(127);
    }
    int status;
    REQUIRE(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

void tcp_tests(const fs::path &binary, const fs::path &root)
{
    const string config_psk(64, 'a');
    auto config = root / "server-config.lua";
    write_file(config, "return {Config={server={tcp_bind='desk.local',tcp_port=7420,"
                       "crypto_key_path='key',psk_hex='" + config_psk + "'}}}\n");
    const Args base{"--tcp", "--config", config.string()};
    const string expected = string("n2t://pair?v=1&transport=tcp&host=desk.local&port=7420&pin=") +
                            pin + "&psk=" + psk;
    for (const auto &key : {unhex(scalar), unhex(pin) + unhex(scalar)}) {
        write_file(root / "key", key);
        auto json = run(binary, root, {"--tcp", "--config", config.string(), "--json"});
        REQUIRE(json.status == 0 && json.err.empty());
        REQUIRE(json.out == string("{\"host\":\"desk.local\",\"pin\":\"") + pin +
                                "\",\"port\":7420,\"transport\":\"tcp\"}\n");
        redacted(json.out, {"n2t://pair?", psk, config_psk, scalar});
    }

    Args args = base;
    args.push_back("--psk-stdin");
    qr_matches(run(binary, root, args, string(psk) + "\n"), expected,
               string("TCP desk.local:7420\nPublic pin: ") + pin +
                   "\nWarning: This QR code contains a reusable secret. Keep it private.\n");
    args.push_back("--uri");
    auto uri = run(binary, root, args, string(psk) + "\r\n");
    REQUIRE(uri.status == 0 && uri.out == expected + "\n");
    REQUIRE(uri.err.find("private") != string::npos && uri.err.find("PSK") != string::npos);
    redacted(uri.err, {"n2t://pair?", psk, config_psk, scalar});

    for (const auto &invalid : {string(), string(psk) + "0\n", string(64, 'z') + "\n"}) {
        auto result = run(binary, root, args, invalid);
        rejected(result, {"n2t://pair?", psk, config_psk, string(64, 'z')});
        REQUIRE(result.err.find("64 hexadecimal digits") != string::npos);
    }
    args = base;
    args.push_back("--json");
    for (const auto &invalid : {string(31, 'x'), string(32, '\0') + unhex(scalar)}) {
        write_file(root / "key", invalid);
        rejected(run(binary, root, args), {"n2t://pair?", psk, config_psk, scalar});
    }

    for (const string bind : {"", "tcp_bind='127.0.0.1'"}) {
        write_file(config, "return {Config={server={" + bind + "}}}\n");
        auto result = run(binary, root, {"--tcp", "--config", config.string(), "--json", "--pin", pin});
        rejected(result);
        REQUIRE(result.err.find(bind.empty() ? "no Config.server.tcp_bind" : "loopback") != string::npos);
    }

    write_file(config, "print('" + config_psk + "')\nerror('" + config_psk + "')\n");
    auto invalid_config = run(binary, root, args);
    rejected(invalid_config, {config_psk, config.string()});
    REQUIRE(invalid_config.err.find("cannot load server config") != string::npos);

    auto log = root / "n2t/n2t.log";
    if (fs::exists(log))
        redacted(read_file(log), {"n2t://pair?", psk, config_psk, scalar});
}
} // namespace

int main(int argc, char **argv)
{
    try {
        REQUIRE(argc == 2 && fs::path(argv[1]).is_absolute());
        const fs::path binary = argv[1];
        Sandbox box;
        startup(binary, box.root);
        ssh_tests(binary, box.root);
        tcp_tests(binary, box.root);
        enrollment_tests(binary, box.root);
        std::cout << "Pairing CLI tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "test_pair: " << error.what() << '\n';
        return 1;
    }
}
