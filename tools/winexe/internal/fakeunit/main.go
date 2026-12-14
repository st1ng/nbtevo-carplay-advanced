// fakeunit: an SSH server for tests/test_installer.py that offers only what the head unit's OpenSSH 5.2 offers (ssh-rsa host key,
// SHA-1 key exchange, hmac-sha1) and runs every command through the test's stand-in (-exec <program> <command>), so that
// carplay-advanced.exe's own SSH client is tested against the test's fake head unit. Prints the port it listens on.
package main

import (
	"crypto/rand"
	"crypto/rsa"
	"flag"
	"fmt"
	"net"
	"os"
	"os/exec"

	"golang.org/x/crypto/ssh"
)

func main() {
	pw := flag.String("password", "", "root password")
	prog := flag.String("exec", "/bin/sh", "runs <prog> -c <command> (or <prog> <command> with -arg)")
	logins := flag.String("logins", "", "file: one line per successful login")
	flag.Parse()
	k, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		panic(err)
	}
	s, _ := ssh.NewSignerFromKey(k)
	hk, _ := ssh.NewSignerWithAlgorithms(s.(ssh.AlgorithmSigner), []string{ssh.KeyAlgoRSA})
	cfg := &ssh.ServerConfig{
		PasswordCallback: func(c ssh.ConnMetadata, p []byte) (*ssh.Permissions, error) {
			if c.User() == "root" && string(p) == *pw {
				if *logins != "" {
					if f, err := os.OpenFile(*logins, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o644); err == nil {
						fmt.Fprintln(f, "login")
						f.Close()
					}
				}
				return nil, nil
			}
			return nil, fmt.Errorf("wrong password")
		},
		Config: ssh.Config{
			KeyExchanges: []string{ssh.InsecureKeyExchangeDH14SHA1, ssh.InsecureKeyExchangeDH1SHA1},
			Ciphers:      []string{"aes128-ctr"},
			MACs:         []string{"hmac-sha1"},
		},
		ServerVersion: "SSH-2.0-OpenSSH_5.2",
	}
	cfg.AddHostKey(hk)
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		panic(err)
	}
	fmt.Println(ln.Addr().(*net.TCPAddr).Port)
	os.Stdout.Sync()
	for {
		nc, err := ln.Accept()
		if err != nil {
			return
		}
		go serve(nc, cfg, *prog)
	}
}

func serve(nc net.Conn, cfg *ssh.ServerConfig, prog string) {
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
				cmd := exec.Command(prog, "root@unit", p.Cmd)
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
