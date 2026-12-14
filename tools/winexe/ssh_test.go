package main

// The ssh command against a server that offers only what the head unit's OpenSSH 5.2 offers: an ssh-rsa host key (SHA-1
// signatures), diffie-hellman-group14-sha1 / group1-sha1, aes128-ctr and hmac-sha1, password and keyboard-interactive login.
// Commands run with the computer's /bin/sh, as the test installer's stand-in head unit does.

import (
	"bytes"
	"context"
	"crypto/rand"
	"crypto/rsa"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"sync/atomic"
	"testing"

	"golang.org/x/crypto/ssh"
)

type fakeUnit struct {
	addr   string
	logins atomic.Int32
	ln     net.Listener
}

func newHostKey(t *testing.T) ssh.Signer {
	k, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	s, err := ssh.NewSignerFromKey(k)
	if err != nil {
		t.Fatal(err)
	}
	// the host signs with ssh-rsa (SHA-1) only, as OpenSSH 5.2 does
	as, err := ssh.NewSignerWithAlgorithms(s.(ssh.AlgorithmSigner), []string{ssh.KeyAlgoRSA})
	if err != nil {
		t.Fatal(err)
	}
	return as
}

func startUnit(t *testing.T, password string, key ssh.Signer) *fakeUnit {
	if runtime.GOOS == "windows" {
		t.Skip("the stand-in head unit runs commands with /bin/sh")
	}
	u := &fakeUnit{}
	cfg := &ssh.ServerConfig{
		PasswordCallback: func(c ssh.ConnMetadata, p []byte) (*ssh.Permissions, error) {
			if c.User() == "root" && string(p) == password {
				u.logins.Add(1)
				return nil, nil
			}
			return nil, fmt.Errorf("wrong password")
		},
		Config: ssh.Config{
			KeyExchanges: []string{ssh.InsecureKeyExchangeDH14SHA1, ssh.InsecureKeyExchangeDH1SHA1},
			Ciphers:      []string{"aes128-ctr", "aes256-ctr"},
			MACs:         []string{"hmac-sha1"},
		},
		ServerVersion: "SSH-2.0-OpenSSH_5.2",
	}
	cfg.AddHostKey(key)
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	u.ln = ln
	u.addr = ln.Addr().String()
	t.Cleanup(func() { ln.Close() })
	go func() {
		for {
			nc, err := ln.Accept()
			if err != nil {
				return
			}
			go u.serve(nc, cfg)
		}
	}()
	return u
}

func (u *fakeUnit) serve(nc net.Conn, cfg *ssh.ServerConfig) {
	_, chans, reqs, err := ssh.NewServerConn(nc, cfg)
	if err != nil {
		nc.Close()
		return
	}
	go ssh.DiscardRequests(reqs)
	for nch := range chans {
		if nch.ChannelType() != "session" {
			nch.Reject(ssh.UnknownChannelType, "no")
			continue
		}
		ch, in, err := nch.Accept()
		if err != nil {
			continue
		}
		go func() {
			defer ch.Close()
			for req := range in {
				if req.Type != "exec" {
					req.Reply(false, nil)
					continue
				}
				var p struct{ Cmd string }
				ssh.Unmarshal(req.Payload, &p)
				req.Reply(true, nil)
				cmd := exec.Command("/bin/sh", "-c", p.Cmd)
				cmd.Stdin, cmd.Stdout, cmd.Stderr = ch, ch, ch.Stderr()
				code := 0
				if err := cmd.Run(); err != nil {
					if ee, ok := err.(*exec.ExitError); ok {
						code = ee.ExitCode()
					} else {
						code = 127
					}
				}
				ch.SendRequest("exit-status", false, ssh.Marshal(struct{ C uint32 }{uint32(code)}))
				return
			}
		}()
	}
}

type runResult struct {
	rc       int
	out, err string
}

func runSSH(t *testing.T, home string, env map[string]string, stdin string, args ...string) runResult {
	var out, errb bytes.Buffer
	c := &cmdIO{ctx: context.Background(), in: strings.NewReader(stdin), out: &out, err: &errb, dir: home}
	c.getenv = func(k string) string {
		if k == "HOME" {
			return home
		}
		return env[k]
	}
	rc := bSsh(c, args)
	return runResult{rc, out.String(), errb.String()}
}

func hostPort(addr string) (string, string) {
	h, p, _ := net.SplitHostPort(addr)
	return h, p
}

func TestSSHLikeTheScript(t *testing.T) {
	u := startUnit(t, "pw & for tests", newHostKey(t))
	home := t.TempDir()
	h, p := hostPort(u.addr)
	sock := filepath.Join(home, "ssh")
	ask := map[string]string{"SSH_ASKPASS_REQUIRE": "force", "CPA_ASKPASS_PASSWORD": "pw & for tests"}
	// the master login, as master_login does it
	r := runSSH(t, home, ask, "", "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=keyboard-interactive,password",
		"-o", "NumberOfPasswordPrompts=1", "-o", "StrictHostKeyChecking=accept-new", "-o", "ControlMaster=yes",
		"-o", "ControlPath="+sock, "-o", "HostKeyAlgorithms=+ssh-rsa", "-o", "ConnectTimeout=15", "-p", p, "-fN", "root@"+h)
	if r.rc != 0 {
		t.Fatalf("master login: rc %d: %s", r.rc, r.err)
	}
	kh, err := os.ReadFile(filepath.Join(home, ".ssh", "known_hosts"))
	if err != nil || !strings.Contains(string(kh), "ssh-rsa ") {
		t.Fatalf("host key not recorded: %v %q", err, kh)
	}
	remote := func(stdin string, cmd string) runResult {
		return runSSH(t, home, nil, stdin, "-o", "LogLevel=ERROR", "-o", "ControlPath="+sock, "-o", "BatchMode=yes", "root@"+h, cmd)
	}
	// upload with cat, read back, exit status
	data := strings.Repeat("binary\x00\xff data\n", 50000)
	f := filepath.Join(home, "up.bin")
	if r := remote(data, "cat > "+f); r.rc != 0 {
		t.Fatalf("upload: %d %s", r.rc, r.err)
	}
	if r := remote("", "cat "+f); r.rc != 0 || r.out != data {
		t.Fatalf("read back: rc %d, %d bytes", r.rc, len(r.out))
	}
	if r := remote("", "echo to-err >&2; exit 7"); r.rc != 7 || r.err != "to-err\n" {
		t.Fatalf("exit status: %+v", r)
	}
	if r := remote("", "uname -n >/dev/null; echo ok"); r.out != "ok\n" {
		t.Fatalf("command: %+v", r)
	}
	if n := u.logins.Load(); n != 1 {
		t.Fatalf("%d logins, want one", n)
	}
	// -O exit closes the connection; a later command logs in again (batch mode: no password, so it fails)
	if r := runSSH(t, home, nil, "", "-o", "ControlPath="+sock, "-O", "exit", "root@"+h); r.rc != 0 {
		t.Fatalf("-O exit: %+v", r)
	}
	if r := remote("", "true"); r.rc != 255 {
		t.Fatalf("after exit: %+v", r)
	}
}

func TestSSHWrongPasswordAndChangedKey(t *testing.T) {
	u := startUnit(t, "right", newHostKey(t))
	home := t.TempDir()
	h, p := hostPort(u.addr)
	login := func(pw string, addr string) runResult {
		h, p := hostPort(addr)
		return runSSH(t, home, map[string]string{"SSH_ASKPASS_REQUIRE": "force", "CPA_ASKPASS_PASSWORD": pw}, "",
			"-o", "StrictHostKeyChecking=accept-new", "-o", "ControlPath="+filepath.Join(home, "s"), "-p", p, "-fN", "root@"+h)
	}
	if r := login("wrong", u.addr); r.rc != 255 || !strings.Contains(r.err, "wrong password") {
		t.Fatalf("wrong password: %+v", r)
	}
	if r := login("right", u.addr); r.rc != 0 {
		t.Fatalf("right password: %+v", r)
	}
	// another head unit on the same address and port: its key differs, the login stops
	u.ln.Close()
	ln, err := net.Listen("tcp", net.JoinHostPort(h, p))
	if err != nil {
		t.Skip("port not free again:", err)
	}
	ln.Close()
	u2 := startUnitOn(t, net.JoinHostPort(h, p), "right", newHostKey(t))
	closeAllSSH()
	if r := login("right", u2.addr); r.rc != 255 || !strings.Contains(r.err, "HAS CHANGED") {
		t.Fatalf("changed key: %+v", r)
	}
}

func startUnitOn(t *testing.T, addr, password string, key ssh.Signer) *fakeUnit {
	// as startUnit, on a given address
	u := startUnit(t, password, key)
	u.ln.Close()
	ln, err := net.Listen("tcp", addr)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { ln.Close() })
	u.ln, u.addr = ln, addr
	cfgUnit := u
	go func() {
		for {
			nc, err := ln.Accept()
			if err != nil {
				return
			}
			go cfgUnit.serve(nc, serverConfig(cfgUnit, password, key))
		}
	}()
	return u
}

func serverConfig(u *fakeUnit, password string, key ssh.Signer) *ssh.ServerConfig {
	cfg := &ssh.ServerConfig{
		PasswordCallback: func(c ssh.ConnMetadata, p []byte) (*ssh.Permissions, error) {
			if string(p) == password {
				u.logins.Add(1)
				return nil, nil
			}
			return nil, fmt.Errorf("wrong password")
		},
		Config: ssh.Config{KeyExchanges: []string{ssh.InsecureKeyExchangeDH14SHA1}, Ciphers: []string{"aes128-ctr"},
			MACs: []string{"hmac-sha1"}},
	}
	cfg.AddHostKey(key)
	return cfg
}

var _ = io.EOF
