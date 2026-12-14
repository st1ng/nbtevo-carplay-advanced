package main

// ssh, as carplay-advanced.sh calls it: one login per run (the script's ControlMaster / ControlPath), every later command a new
// session on that connection. The head unit's OpenSSH 5.2 needs the old algorithms (ssh-rsa host key, SHA-1 key exchange), which
// are switched on here for this one connection. Host keys are checked against ~/.ssh/known_hosts like OpenSSH's
// StrictHostKeyChecking=accept-new: a new host is added, a changed key stops the login.

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"

	"golang.org/x/crypto/ssh"
	"golang.org/x/crypto/ssh/knownhosts"
	"golang.org/x/term"
)

var (
	sshMu      sync.Mutex
	sshClients = map[string]*ssh.Client{} // by ControlPath
)

func closeAllSSH() {
	sshMu.Lock()
	defer sshMu.Unlock()
	for k, cl := range sshClients {
		cl.Close()
		delete(sshClients, k)
	}
}

type sshArgs struct {
	opts    map[string]string
	master  bool // -N (with -f): only log in
	control string
	user    string
	host    string
	port    string
	ident   []string
	command string
}

func parseSSH(args []string) (*sshArgs, error) {
	a := &sshArgs{opts: map[string]string{}, port: "22"}
	i := 0
	for ; i < len(args); i++ {
		s := args[i]
		if !strings.HasPrefix(s, "-") || s == "-" {
			break
		}
		switch s {
		case "-o", "-O", "-p", "-i", "-l":
			if i+1 >= len(args) {
				return nil, fmt.Errorf("%s needs a value", s)
			}
			i++
			v := args[i]
			switch s {
			case "-o":
				k, val, ok := strings.Cut(v, "=")
				if !ok {
					k, val, _ = strings.Cut(v, " ")
				}
				a.opts[strings.ToLower(strings.TrimSpace(k))] = strings.TrimSpace(val)
			case "-O":
				a.control = v
			case "-p":
				a.port = v
			case "-i":
				a.ident = append(a.ident, v)
			case "-l":
				a.user = v
			}
		default:
			for _, f := range s[1:] {
				switch f {
				case 'f', 'q', 'T', 'n', '4', 'C':
				case 'N':
					a.master = true
				default:
					return nil, fmt.Errorf("option -%c is not supported here", f)
				}
			}
		}
	}
	if i >= len(args) {
		return nil, errors.New("no host")
	}
	dest := args[i]
	if u, h, ok := strings.Cut(dest, "@"); ok {
		a.user, a.host = u, h
	} else {
		a.host = dest
	}
	if p, ok := a.opts["port"]; ok {
		a.port = p
	}
	if a.user == "" {
		a.user = a.opts["user"]
	}
	if a.user == "" {
		a.user = "root"
	}
	a.command = strings.Join(args[i+1:], " ")
	return a, nil
}

func homeDir(c *cmdIO) string {
	if h := c.getenv("HOME"); h != "" {
		return h
	}
	h, _ := os.UserHomeDir()
	return h
}

func hostKeyCallback(c *cmdIO, a *sshArgs) ssh.HostKeyCallback {
	strict := strings.ToLower(a.opts["stricthostkeychecking"])
	if strict == "no" {
		return ssh.InsecureIgnoreHostKey()
	}
	file := a.opts["userknownhostsfile"]
	if file == "" {
		file = filepath.Join(homeDir(c), ".ssh", "known_hosts")
	}
	return func(hostname string, remote net.Addr, key ssh.PublicKey) error {
		if _, err := os.Stat(file); err == nil {
			cb, err := knownhosts.New(file)
			if err != nil {
				return fmt.Errorf("cannot read %s: %v", file, err)
			}
			err = cb(hostname, remote, key)
			if err == nil {
				return nil
			}
			var ke *knownhosts.KeyError
			if !errors.As(err, &ke) {
				return err
			}
			for _, w := range ke.Want {
				if w.Key.Type() == key.Type() {
					return fmt.Errorf("THE HOST KEY OF %s HAS CHANGED (%s line %d). If the head unit was replaced or reflashed, "+
						"remove that line and try again", hostname, w.Filename, w.Line)
				}
			}
		}
		// new host (or no key of this type yet): accept-new, as the script asks for
		if strict == "yes" {
			return fmt.Errorf("host key of %s is not known", hostname)
		}
		os.MkdirAll(filepath.Dir(file), 0o700)
		f, err := os.OpenFile(file, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
		if err != nil {
			return nil // could not record it: the login goes on, as OpenSSH does with a warning
		}
		defer f.Close()
		fmt.Fprintln(f, knownhosts.Line([]string{knownhosts.Normalize(hostname)}, key))
		return nil
	}
}

// askPassword: the password from the script's askpass helper (SSH_ASKPASS_REQUIRE=force: CPA_ASKPASS_PASSWORD), else typed
func askPassword(c *cmdIO, a *sshArgs, prompt string) (string, error) {
	if c.getenv("SSH_ASKPASS_REQUIRE") == "force" {
		if p := c.getenv("CPA_ASKPASS_PASSWORD"); p != "" {
			return p, nil
		}
	}
	if strings.EqualFold(a.opts["batchmode"], "yes") {
		return "", errors.New("no password in batch mode")
	}
	tty, closeTTY, err := openTTY()
	if err != nil {
		return "", fmt.Errorf("no terminal to ask for the password: %v", err)
	}
	defer closeTTY()
	fmt.Fprint(os.Stderr, prompt)
	pw, err := term.ReadPassword(int(tty.Fd()))
	fmt.Fprintln(os.Stderr)
	if err != nil {
		// not a console (redirected): read a line
		line, err2 := bufio.NewReader(tty).ReadString('\n')
		if err2 != nil && line == "" {
			return "", err
		}
		return strings.TrimRight(line, "\r\n"), nil
	}
	return string(pw), nil
}

func authMethods(c *cmdIO, a *sshArgs) []ssh.AuthMethod {
	var methods []ssh.AuthMethod
	keys := a.ident
	if len(keys) == 0 {
		for _, n := range []string{"id_ed25519", "id_ecdsa", "id_rsa"} {
			keys = append(keys, filepath.Join(homeDir(c), ".ssh", n))
		}
	}
	var signers []ssh.Signer
	for _, k := range keys {
		b, err := os.ReadFile(k)
		if err != nil {
			continue
		}
		if s, err := ssh.ParsePrivateKey(b); err == nil {
			signers = append(signers, s)
		}
	}
	prefs := strings.ToLower(a.opts["preferredauthentications"])
	if len(signers) > 0 && (prefs == "" || strings.Contains(prefs, "publickey")) {
		methods = append(methods, ssh.PublicKeys(signers...))
	}
	var once sync.Once
	var pw string
	var pwErr error
	get := func() (string, error) {
		once.Do(func() { pw, pwErr = askPassword(c, a, fmt.Sprintf("%s@%s's password: ", a.user, a.host)) })
		return pw, pwErr
	}
	ki := ssh.KeyboardInteractive(func(name, instruction string, questions []string, echos []bool) ([]string, error) {
		ans := make([]string, len(questions))
		for i := range questions {
			p, err := get()
			if err != nil {
				return nil, err
			}
			ans[i] = p
		}
		return ans, nil
	})
	pass := ssh.PasswordCallback(get)
	if prefs == "" {
		methods = append(methods, pass, ki)
	} else {
		for _, p := range strings.Split(prefs, ",") {
			switch strings.TrimSpace(p) {
			case "keyboard-interactive":
				methods = append(methods, ki)
			case "password":
				methods = append(methods, pass)
			}
		}
	}
	tries := 1
	if n, err := strconv.Atoi(a.opts["numberofpasswordprompts"]); err == nil && n > 0 {
		tries = n
	}
	_ = tries
	return methods
}

func dialSSH(c *cmdIO, a *sshArgs) (*ssh.Client, error) {
	timeout := 30 * time.Second
	if s, err := strconv.Atoi(a.opts["connecttimeout"]); err == nil && s > 0 {
		timeout = time.Duration(s) * time.Second
	}
	all := func(sup, ins []string) []string { return append(append([]string{}, sup...), ins...) }
	sa, ia := ssh.SupportedAlgorithms(), ssh.InsecureAlgorithms()
	cfg := &ssh.ClientConfig{
		User:              a.user,
		Auth:              authMethods(c, a),
		HostKeyCallback:   hostKeyCallback(c, a),
		HostKeyAlgorithms: all(sa.HostKeys, ia.HostKeys),
		Timeout:           timeout,
		Config: ssh.Config{
			KeyExchanges: all(sa.KeyExchanges, ia.KeyExchanges),
			Ciphers:      all(sa.Ciphers, ia.Ciphers),
			MACs:         all(sa.MACs, ia.MACs),
		},
	}
	return ssh.Dial("tcp", net.JoinHostPort(a.host, a.port), cfg)
}

func bSsh(c *cmdIO, args []string) int {
	if extra := strings.Fields(c.getenv("CPA_SSH_OPTS")); false && len(extra) > 0 {
		_ = extra // the script passes CPA_SSH_OPTS itself
	}
	a, err := parseSSH(args)
	if err != nil {
		return c.fail("ssh", "%v", err)
	}
	key := a.opts["controlpath"]
	if a.control != "" { // -O exit / check
		sshMu.Lock()
		cl := sshClients[key]
		if a.control == "exit" && cl != nil {
			cl.Close()
			delete(sshClients, key)
		}
		sshMu.Unlock()
		if cl == nil {
			return 255
		}
		return 0
	}
	sshMu.Lock()
	cl := sshClients[key]
	sshMu.Unlock()
	if cl == nil {
		cl, err = dialSSH(c, a)
		if err != nil {
			fmt.Fprintf(c.err, "ssh: %s: %v\n", a.host, cleanSSHError(err))
			return 255
		}
		if key != "" {
			sshMu.Lock()
			sshClients[key] = cl
			sshMu.Unlock()
		} else {
			defer cl.Close()
		}
	}
	if a.master {
		return 0
	}
	sess, err := cl.NewSession()
	if err != nil {
		fmt.Fprintf(c.err, "ssh: %v\n", err)
		return 255
	}
	defer sess.Close()
	sess.Stdout, sess.Stderr = c.out, c.err
	stdin, err := sess.StdinPipe()
	if err != nil {
		return 255
	}
	// a terminal is not forwarded: no head unit command reads from it, and a copy left blocked on the console would take the
	// answer to the installer's next question
	if f, ok := c.in.(*os.File); ok && term.IsTerminal(int(f.Fd())) {
		stdin.Close()
	} else {
		go func() {
			io.Copy(stdin, c.in)
			stdin.Close()
		}()
	}
	done := make(chan error, 1)
	go func() { done <- sess.Run(a.command) }()
	select {
	case err = <-done:
	case <-c.ctx.Done():
		sess.Signal(ssh.SIGTERM)
		sess.Close()
		return 143
	}
	if err == nil {
		return 0
	}
	var ee *ssh.ExitError
	if errors.As(err, &ee) {
		return ee.ExitStatus()
	}
	return 255
}

func cleanSSHError(err error) string {
	s := err.Error()
	if strings.Contains(s, "unable to authenticate") {
		return "login refused (wrong password?)"
	}
	return s
}
