package main

// The commands carplay-advanced.sh runs on the computer, implemented here so that nothing but this program is needed. Each does
// what the script uses of it (the flags it passes), the way POSIX / GNU tools do; anything else is refused with a clear error
// instead of being guessed at. Commands that run on the head unit go through ssh and are not handled here.

import (
	"bufio"
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path"
	"path/filepath"
	"regexp"
	"runtime"
	"strconv"
	"strings"
	"time"

	"github.com/benhoyt/goawk/interp"
	"github.com/benhoyt/goawk/parser"
	shinterp "mvdan.cc/sh/v3/interp"
	"mvdan.cc/sh/v3/syntax"
)

type cmdIO struct {
	ctx    context.Context
	in     io.Reader
	out    io.Writer
	err    io.Writer
	dir    string
	getenv func(string) string
	env    []string // exported variables, NAME=value
}

type builtin func(c *cmdIO, args []string) int

var builtins map[string]builtin

func init() {
	builtins = map[string]builtin{
		"cat": bCat, "cmp": bCmp, "od": bOd, "tr": bTr, "wc": bWc, "tee": bTee, "sed": bSed, "grep": bGrep, "awk": bAwk,
		"find": bFind, "mktemp": bMktemp, "date": bDate, "sleep": bSleep, "cp": bCp, "mv": bMv, "rm": bRm, "mkdir": bMkdir,
		"touch": bTouch, "chmod": bChmod, "head": bHead, "tail": bTail, "dirname": bDirname, "basename": bBasename,
		"uname": bUname, "id": bId, "env": bEnv, "nc": bNc, "ifconfig": bIfconfig, "sha256sum": bSha256sum, "sh": bSh,
		"ssh": bSsh,
	}
}

func (c *cmdIO) path(p string) string {
	if p == "" || filepath.IsAbs(p) || strings.HasPrefix(p, "/") && runtime.GOOS != "windows" {
		return p
	}
	if runtime.GOOS == "windows" && strings.HasPrefix(p, "/") && !strings.HasPrefix(p, "//") {
		// "/tmp/..." and the like: the script's only absolute local paths; map them under the temp folder
		if p == "/tmp" || strings.HasPrefix(p, "/tmp/") {
			return filepath.ToSlash(os.TempDir()) + strings.TrimPrefix(p, "/tmp")
		}
		return p
	}
	return filepath.ToSlash(filepath.Join(c.dir, p))
}

func (c *cmdIO) fail(name string, format string, a ...any) int {
	fmt.Fprintf(c.err, name+": "+format+"\n", a...)
	return 1
}

// open: a file argument, "-" = stdin
func (c *cmdIO) open(name string) (io.ReadCloser, error) {
	if name == "-" {
		return io.NopCloser(c.in), nil
	}
	return os.Open(c.path(name))
}

func (c *cmdIO) readAll(files []string) ([]byte, error) {
	if len(files) == 0 {
		return io.ReadAll(c.in)
	}
	var b bytes.Buffer
	for _, f := range files {
		r, err := c.open(f)
		if err != nil {
			return nil, err
		}
		_, err = io.Copy(&b, r)
		r.Close()
		if err != nil {
			return nil, err
		}
	}
	return b.Bytes(), nil
}

func bCat(c *cmdIO, args []string) int {
	if len(args) == 0 {
		args = []string{"-"}
	}
	rc := 0
	for _, f := range args {
		r, err := c.open(f)
		if err != nil {
			fmt.Fprintf(c.err, "cat: %s: %v\n", f, errors.Unwrap(err))
			rc = 1
			continue
		}
		if _, err := io.Copy(c.out, r); err != nil {
			rc = 1
		}
		r.Close()
	}
	return rc
}

func bCmp(c *cmdIO, args []string) int {
	silent := false
	var files []string
	for _, a := range args {
		if a == "-s" {
			silent = true
		} else {
			files = append(files, a)
		}
	}
	if len(files) != 2 {
		return c.fail("cmp", "usage: cmp [-s] file1 file2")
	}
	a, err := c.readAll(files[:1])
	if err != nil {
		if !silent {
			fmt.Fprintln(c.err, "cmp:", err)
		}
		return 2
	}
	b, err := c.readAll(files[1:])
	if err != nil {
		if !silent {
			fmt.Fprintln(c.err, "cmp:", err)
		}
		return 2
	}
	if bytes.Equal(a, b) {
		return 0
	}
	if !silent {
		fmt.Fprintf(c.out, "%s %s differ\n", files[0], files[1])
	}
	return 1
}

// od -An [-v] -t{x1,x4,u2,u4} [-j skip] [-N count] [file]
func bOd(c *cmdIO, args []string) int {
	typ := "o2"
	skip, count := int64(0), int64(-1)
	var files []string
	for i := 0; i < len(args); i++ {
		a := args[i]
		switch {
		case a == "-An" || a == "-v":
		case strings.HasPrefix(a, "-t"):
			typ = a[2:]
			if typ == "" && i+1 < len(args) {
				i++
				typ = args[i]
			}
		case a == "-j" || a == "-N":
			if i+1 >= len(args) {
				return c.fail("od", "%s needs a number", a)
			}
			i++
			n, err := strconv.ParseInt(args[i], 0, 64)
			if err != nil {
				return c.fail("od", "bad number %q", args[i])
			}
			if a == "-j" {
				skip = n
			} else {
				count = n
			}
		case strings.HasPrefix(a, "-j") || strings.HasPrefix(a, "-N"):
			n, err := strconv.ParseInt(a[2:], 0, 64)
			if err != nil {
				return c.fail("od", "bad number %q", a)
			}
			if a[1] == 'j' {
				skip = n
			} else {
				count = n
			}
		case strings.HasPrefix(a, "-") && a != "-":
			return c.fail("od", "option %s is not supported here", a)
		default:
			files = append(files, a)
		}
	}
	var size int
	var hex bool
	switch typ {
	case "x1":
		size, hex = 1, true
	case "x2":
		size, hex = 2, true
	case "x4":
		size, hex = 4, true
	case "u1":
		size = 1
	case "u2":
		size = 2
	case "u4":
		size = 4
	default:
		return c.fail("od", "type -t%s is not supported here", typ)
	}
	var r io.Reader
	if len(files) == 0 {
		r = c.in
	} else if len(files) == 1 {
		f, err := c.open(files[0])
		if err != nil {
			return c.fail("od", "%s: %v", files[0], err)
		}
		defer f.Close()
		if s, ok := f.(io.Seeker); ok && skip > 0 {
			if _, err := s.Seek(skip, io.SeekStart); err != nil {
				return c.fail("od", "%v", err)
			}
			skip = 0
		}
		r = f
	} else {
		return c.fail("od", "one file at most")
	}
	if skip > 0 {
		if _, err := io.CopyN(io.Discard, r, skip); err != nil {
			return 0
		}
	}
	if count >= 0 {
		r = io.LimitReader(r, count)
	}
	br := bufio.NewReaderSize(r, 1<<16)
	w := bufio.NewWriterSize(c.out, 1<<16)
	defer w.Flush()
	perLine := 16 / size
	buf := make([]byte, size)
	n := 0
	for {
		k, err := io.ReadFull(br, buf)
		if k == 0 {
			break
		}
		for j := k; j < size; j++ {
			buf[j] = 0
		}
		var v uint64
		switch size {
		case 1:
			v = uint64(buf[0])
		case 2:
			v = uint64(binary.LittleEndian.Uint16(buf))
		case 4:
			v = uint64(binary.LittleEndian.Uint32(buf))
		}
		if hex {
			fmt.Fprintf(w, " %0*x", size*2, v)
		} else {
			fmt.Fprintf(w, " %*d", []int{0, 3, 5, 0, 10}[size], v)
		}
		n++
		if n%perLine == 0 {
			w.WriteByte('\n')
		}
		if err != nil {
			break
		}
	}
	if n%perLine != 0 {
		w.WriteByte('\n')
	}
	return 0
}

// trSet expands a tr operand: ranges a-z, escapes \n \r \t \\ \NNN, classes [:digit:] [:space:] [:alpha:] [:alnum:] [:upper:]
// [:lower:] [:xdigit:]
func trSet(s string) []byte {
	var out []byte
	classes := map[string]string{
		"[:digit:]": "0123456789", "[:space:]": " \t\n\r\v\f", "[:upper:]": "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
		"[:lower:]": "abcdefghijklmnopqrstuvwxyz", "[:xdigit:]": "0123456789ABCDEFabcdef",
	}
	classes["[:alpha:]"] = classes["[:upper:]"] + classes["[:lower:]"]
	classes["[:blank:]"] = " \t"
	var pr, cn, pu strings.Builder
	for x := 0; x < 128; x++ {
		switch {
		case x >= 0x20 && x < 0x7f:
			pr.WriteByte(byte(x))
			if !(x >= '0' && x <= '9' || x >= 'a' && x <= 'z' || x >= 'A' && x <= 'Z' || x == ' ') {
				pu.WriteByte(byte(x))
			}
		default:
			cn.WriteByte(byte(x))
		}
	}
	classes["[:print:]"] = pr.String()
	classes["[:graph:]"] = pr.String()[1:]
	classes["[:cntrl:]"] = cn.String()
	classes["[:punct:]"] = pu.String()
	classes["[:alnum:]"] = classes["[:alpha:]"] + classes["[:digit:]"]
	var chars []byte
	for i := 0; i < len(s); i++ {
		matched := false
		for k, v := range classes {
			if strings.HasPrefix(s[i:], k) {
				chars = append(chars, v...)
				i += len(k) - 1
				matched = true
				break
			}
		}
		if matched {
			continue
		}
		ch := s[i]
		if ch == '\\' && i+1 < len(s) {
			i++
			switch s[i] {
			case 'n':
				ch = '\n'
			case 'r':
				ch = '\r'
			case 't':
				ch = '\t'
			case 'v':
				ch = '\v'
			case 'f':
				ch = '\f'
			case '0', '1', '2', '3', '4', '5', '6', '7':
				j := i
				v := 0
				for j < len(s) && j < i+3 && s[j] >= '0' && s[j] <= '7' {
					v = v*8 + int(s[j]-'0')
					j++
				}
				ch = byte(v)
				i = j - 1
			default:
				ch = s[i]
			}
		}
		if i+2 < len(s) && s[i+1] == '-' {
			hi := s[i+2]
			for x := int(ch); x <= int(hi); x++ {
				chars = append(chars, byte(x))
			}
			i += 2
			continue
		}
		chars = append(chars, ch)
	}
	out = append(out, chars...)
	return out
}

func bTr(c *cmdIO, args []string) int {
	del, squeeze, comp := false, false, false
	var sets []string
	for _, a := range args {
		if len(a) > 1 && a[0] == '-' && len(sets) == 0 && strings.Trim(a[1:], "dsc") == "" {
			del = del || strings.Contains(a, "d")
			squeeze = squeeze || strings.Contains(a, "s")
			comp = comp || strings.Contains(a, "c")
			continue
		}
		sets = append(sets, a)
	}
	var in1 [256]bool
	if len(sets) == 0 {
		return c.fail("tr", "missing operand")
	}
	for _, b := range trSet(sets[0]) {
		in1[b] = true
	}
	if comp {
		for i := range in1 {
			in1[i] = !in1[i]
		}
	}
	data, err := io.ReadAll(c.in)
	if err != nil {
		return 1
	}
	var out []byte
	switch {
	case del && !squeeze:
		for _, b := range data {
			if !in1[b] {
				out = append(out, b)
			}
		}
	case squeeze && !del && len(sets) == 1:
		for i, b := range data {
			if in1[b] && i > 0 && data[i-1] == b {
				continue
			}
			out = append(out, b)
		}
	case len(sets) == 2 && !del && !comp:
		from, to := trSet(sets[0]), trSet(sets[1])
		var m [256]int
		for i := range m {
			m[i] = -1
		}
		for i, b := range from {
			t := to[len(to)-1]
			if i < len(to) {
				t = to[i]
			}
			m[b] = int(t)
		}
		var sq [256]bool
		if squeeze {
			for _, b := range to {
				sq[b] = true
			}
		}
		for _, b := range data {
			if m[b] >= 0 {
				b = byte(m[b])
			}
			if squeeze && sq[b] && len(out) > 0 && out[len(out)-1] == b {
				continue
			}
			out = append(out, b)
		}
	default:
		return c.fail("tr", "this combination of options is not supported here")
	}
	c.out.Write(out)
	return 0
}

func bWc(c *cmdIO, args []string) int {
	mode := ""
	var files []string
	for _, a := range args {
		switch a {
		case "-c", "-l", "-w":
			mode = a[1:]
		default:
			if strings.HasPrefix(a, "-") && a != "-" {
				return c.fail("wc", "option %s is not supported here", a)
			}
			files = append(files, a)
		}
	}
	count := func(b []byte) int {
		switch mode {
		case "c":
			return len(b)
		case "l":
			return bytes.Count(b, []byte{'\n'})
		case "w":
			return len(bytes.Fields(b))
		}
		return 0
	}
	if mode == "" {
		return c.fail("wc", "-c, -l or -w is needed here")
	}
	if len(files) == 0 {
		b, err := io.ReadAll(c.in)
		if err != nil {
			return 1
		}
		fmt.Fprintf(c.out, "%8d\n", count(b))
		return 0
	}
	for _, f := range files {
		b, err := c.readAll([]string{f})
		if err != nil {
			return c.fail("wc", "%s: %v", f, err)
		}
		fmt.Fprintf(c.out, "%8d %s\n", count(b), f)
	}
	return 0
}

func bTee(c *cmdIO, args []string) int {
	flag := os.O_CREATE | os.O_WRONLY | os.O_TRUNC
	ws := []io.Writer{c.out}
	for _, a := range args {
		if a == "-a" {
			flag = os.O_CREATE | os.O_WRONLY | os.O_APPEND
			continue
		}
		f, err := os.OpenFile(c.path(a), flag, 0o644)
		if err != nil {
			return c.fail("tee", "%s: %v", a, err)
		}
		defer f.Close()
		ws = append(ws, f)
	}
	io.Copy(io.MultiWriter(ws...), c.in)
	return 0
}

// breToGo turns a POSIX basic regular expression into Go syntax; ere: an extended one (mostly the same as Go's)
func breToGo(re string, ere bool) string {
	var b strings.Builder
	inBracket := false
	for i := 0; i < len(re); i++ {
		ch := re[i]
		if inBracket {
			if ch == ']' && !strings.HasSuffix(b.String(), "[") && !strings.HasSuffix(b.String(), "[^") {
				inBracket = false
			}
			if ch == '\\' {
				b.WriteString(`\\`)
				continue
			}
			if ch == '[' && i+1 < len(re) && re[i+1] == ':' {
				if j := strings.Index(re[i:], ":]"); j > 0 {
					b.WriteString(re[i : i+j+2])
					i += j + 1
					continue
				}
			}
			b.WriteByte(ch)
			continue
		}
		switch {
		case ch == '[':
			inBracket = true
			b.WriteByte(ch)
		case ch == '\\' && i+1 < len(re):
			i++
			n := re[i]
			if !ere && strings.IndexByte("(){}|+?", n) >= 0 {
				b.WriteByte(n)
			} else {
				b.WriteByte('\\')
				b.WriteByte(n)
			}
		case !ere && strings.IndexByte("(){}|+?", ch) >= 0:
			b.WriteByte('\\')
			b.WriteByte(ch)
		case !ere && ch == '*' && (i == 0 || re[i-1] == '^' && i == 1):
			b.WriteString(`\*`)
		default:
			b.WriteByte(ch)
		}
	}
	return b.String()
}

func splitLines(data []byte) []string {
	if len(data) == 0 {
		return nil
	}
	s := string(data)
	s = strings.TrimSuffix(s, "\n")
	return strings.Split(s, "\n")
}

func bGrep(c *cmdIO, args []string) int {
	var pats []string
	ere, inv, cnt, quiet, fixed, ign := false, false, false, false, false, false
	var files []string
	noMore := false
	for i := 0; i < len(args); i++ {
		a := args[i]
		if !noMore && a == "--" {
			noMore = true
			continue
		}
		if !noMore && len(a) > 1 && a[0] == '-' {
			if a == "-e" {
				if i+1 >= len(args) {
					return c.fail("grep", "-e needs a pattern")
				}
				i++
				pats = append(pats, args[i])
				continue
			}
			for _, f := range a[1:] {
				switch f {
				case 'E':
					ere = true
				case 'v':
					inv = true
				case 'c':
					cnt = true
				case 'q':
					quiet = true
				case 's':
				case 'F':
					fixed = true
				case 'i':
					ign = true
				default:
					return c.fail("grep", "option -%c is not supported here", f)
				}
			}
			continue
		}
		if pats == nil {
			pats = []string{a}
			continue
		}
		files = append(files, a)
	}
	if pats == nil {
		return c.fail("grep", "no pattern")
	}
	var res []*regexp.Regexp
	for _, p := range pats {
		for _, line := range strings.Split(p, "\n") {
			var g string
			if fixed {
				g = regexp.QuoteMeta(line)
			} else {
				g = breToGo(line, ere)
			}
			if ign {
				g = "(?i)" + g
			}
			re, err := regexp.Compile(g)
			if err != nil {
				fmt.Fprintf(c.err, "grep: bad pattern %q: %v\n", line, err)
				return 2
			}
			res = append(res, re)
		}
	}
	data, err := c.readAll(files)
	if err != nil {
		if !quiet {
			fmt.Fprintln(c.err, "grep:", err)
		}
		return 2
	}
	n := 0
	w := bufio.NewWriter(c.out)
	defer w.Flush()
	for _, line := range splitLines(data) {
		m := false
		for _, re := range res {
			if re.MatchString(line) {
				m = true
				break
			}
		}
		if m != inv {
			n++
			if quiet {
				return 0
			}
			if !cnt {
				w.WriteString(line)
				w.WriteByte('\n')
			}
		}
	}
	if cnt {
		fmt.Fprintf(w, "%d\n", n)
	}
	if n == 0 {
		return 1
	}
	return 0
}

// sed: -n, -e, and the script forms the installer uses: "Np", "N,Mp", "N,$p", "s/re/rep/[g]" (also with any delimiter), "Nq"
type sedCmd struct {
	from, to int // line range (0 = none; to -1 = $)
	op       byte
	re       *regexp.Regexp
	rep      string
	global   bool
}

func parseSed(s string, ere bool) ([]sedCmd, error) {
	var cmds []sedCmd
	i := 0
	num := func() int {
		j := i
		for j < len(s) && s[j] >= '0' && s[j] <= '9' {
			j++
		}
		if j == i {
			return 0
		}
		v, _ := strconv.Atoi(s[i:j])
		i = j
		return v
	}
	for i < len(s) {
		for i < len(s) && (s[i] == ' ' || s[i] == ';' || s[i] == '\n' || s[i] == '\t') {
			i++
		}
		if i >= len(s) {
			break
		}
		var cmd sedCmd
		cmd.from = num()
		cmd.to = cmd.from
		if cmd.from > 0 && i < len(s) && s[i] == ',' {
			i++
			if i < len(s) && s[i] == '$' {
				cmd.to = -1
				i++
			} else {
				cmd.to = num()
			}
		}
		if i >= len(s) {
			return nil, fmt.Errorf("missing command in %q", s)
		}
		cmd.op = s[i]
		i++
		switch cmd.op {
		case 'p', 'q', 'd':
		case 's':
			if i >= len(s) {
				return nil, fmt.Errorf("bad s command in %q", s)
			}
			d := s[i]
			i++
			var fields []string
			var cur strings.Builder
			for len(fields) < 2 {
				if i >= len(s) {
					return nil, fmt.Errorf("unterminated s command in %q", s)
				}
				ch := s[i]
				if ch == '\\' && i+1 < len(s) {
					if s[i+1] == d {
						cur.WriteByte(d)
					} else {
						cur.WriteByte(ch)
						cur.WriteByte(s[i+1])
					}
					i += 2
					continue
				}
				if ch == d {
					fields = append(fields, cur.String())
					cur.Reset()
					i++
					continue
				}
				cur.WriteByte(ch)
				i++
			}
			for i < len(s) && s[i] != ';' && s[i] != '\n' {
				if s[i] == 'g' {
					cmd.global = true
				} else if s[i] != ' ' {
					return nil, fmt.Errorf("s flag %q is not supported here", s[i])
				}
				i++
			}
			re, err := regexp.Compile(breToGo(fields[0], ere))
			if err != nil {
				return nil, err
			}
			cmd.re = re
			rep := strings.ReplaceAll(fields[1], "$", "$$")
			var rb strings.Builder
			for k := 0; k < len(rep); k++ {
				switch {
				case rep[k] == '\\' && k+1 < len(rep) && rep[k+1] >= '0' && rep[k+1] <= '9':
					rb.WriteString("${" + string(rep[k+1]) + "}")
					k++
				case rep[k] == '\\' && k+1 < len(rep) && rep[k+1] == 'n':
					rb.WriteByte('\n')
					k++
				case rep[k] == '\\' && k+1 < len(rep):
					rb.WriteByte(rep[k+1])
					k++
				case rep[k] == '&':
					rb.WriteString("${0}")
				default:
					rb.WriteByte(rep[k])
				}
			}
			cmd.rep = rb.String()
		default:
			return nil, fmt.Errorf("command %q is not supported here", string(cmd.op))
		}
		cmds = append(cmds, cmd)
	}
	return cmds, nil
}

func bSed(c *cmdIO, args []string) int {
	quiet, ere := false, false
	var scripts, files []string
	for i := 0; i < len(args); i++ {
		a := args[i]
		switch {
		case a == "-n":
			quiet = true
		case a == "-E" || a == "-r":
			ere = true
		case a == "-e":
			if i+1 >= len(args) {
				return c.fail("sed", "-e needs a script")
			}
			i++
			scripts = append(scripts, args[i])
		case strings.HasPrefix(a, "-") && a != "-":
			return c.fail("sed", "option %s is not supported here", a)
		default:
			if scripts == nil {
				scripts = []string{a}
			} else {
				files = append(files, a)
			}
		}
	}
	var cmds []sedCmd
	for _, s := range scripts {
		cs, err := parseSed(s, ere)
		if err != nil {
			return c.fail("sed", "%v", err)
		}
		cmds = append(cmds, cs...)
	}
	data, err := c.readAll(files)
	if err != nil {
		return c.fail("sed", "%v", err)
	}
	w := bufio.NewWriter(c.out)
	defer w.Flush()
	endsNL := len(data) > 0 && data[len(data)-1] == '\n'
	lines := splitLines(data)
	for n, line := range lines {
		ln := n + 1
		deleted := false
		stop := false
		for _, cmd := range cmds {
			if cmd.from > 0 && (ln < cmd.from || cmd.to >= 0 && ln > cmd.to) {
				continue
			}
			switch cmd.op {
			case 'p':
				w.WriteString(line + "\n")
			case 'd':
				deleted = true
			case 'q':
				stop = true
			case 's':
				if cmd.global {
					line = cmd.re.ReplaceAllString(line, cmd.rep)
				} else if loc := cmd.re.FindStringSubmatchIndex(line); loc != nil {
					var dst []byte
					dst = cmd.re.ExpandString(dst, cmd.rep, line, loc)
					line = line[:loc[0]] + string(dst) + line[loc[1]:]
				}
			}
			if deleted {
				break
			}
		}
		if !quiet && !deleted {
			w.WriteString(line)
			if ln < len(lines) || endsNL {
				w.WriteByte('\n')
			}
		}
		if stop {
			break
		}
	}
	return 0
}

func bAwk(c *cmdIO, args []string) int {
	var vars []string
	var prog string
	var files []string
	fs := ""
	for i := 0; i < len(args); i++ {
		a := args[i]
		switch {
		case a == "-v" && i+1 < len(args):
			i++
			k, v, ok := strings.Cut(args[i], "=")
			if !ok {
				return c.fail("awk", "bad -v %q", args[i])
			}
			vars = append(vars, k, v)
		case a == "-F" && i+1 < len(args):
			i++
			fs = args[i]
		case strings.HasPrefix(a, "-F") && len(a) > 2:
			fs = a[2:]
		case prog == "" && !strings.HasPrefix(a, "-"):
			prog = a
		default:
			files = append(files, a)
		}
	}
	p, err := parser.ParseProgram([]byte(prog), nil)
	if err != nil {
		return c.fail("awk", "%v", err)
	}
	cfg := &interp.Config{Stdin: c.in, Output: c.out, Error: c.err, Vars: vars, Args: files, Environ: envPairs(c.env),
		NoExec: true, NewlineOutput: interp.RawNewlineMode} // goawk writes \r\n on Windows by default: $(awk ...) would end in \r
	if fs != "" {
		cfg.Vars = append(cfg.Vars, "FS", fs)
	}
	if len(files) > 0 {
		var abs []string
		for _, f := range files {
			abs = append(abs, c.path(f))
		}
		cfg.Args = abs
	}
	st, err := interp.ExecProgram(p, cfg)
	if err != nil {
		return c.fail("awk", "%v", err)
	}
	return st
}

func envPairs(env []string) []string {
	var out []string
	for _, kv := range env {
		k, v, ok := strings.Cut(kv, "=")
		if ok {
			out = append(out, k, v)
		}
	}
	return out
}

func bFind(c *cmdIO, args []string) int {
	var roots []string
	typ := ""
	for i := 0; i < len(args); i++ {
		switch args[i] {
		case "-type":
			if i+1 >= len(args) {
				return c.fail("find", "-type needs f or d")
			}
			i++
			typ = args[i]
		default:
			if strings.HasPrefix(args[i], "-") {
				return c.fail("find", "%s is not supported here", args[i])
			}
			roots = append(roots, args[i])
		}
	}
	rc := 0
	for _, root := range roots {
		err := filepath.WalkDir(c.path(root), func(p string, d os.DirEntry, err error) error {
			if err != nil {
				rc = 1
				return nil
			}
			ok := typ == "" || typ == "f" && d.Type().IsRegular() || typ == "d" && d.IsDir()
			if ok {
				rel, _ := filepath.Rel(c.path(root), p)
				fmt.Fprintln(c.out, path.Join(root, filepath.ToSlash(rel)))
			}
			return nil
		})
		if err != nil {
			rc = 1
		}
	}
	return rc
}

func bMktemp(c *cmdIO, args []string) int {
	dir := false
	tmpl := ""
	for _, a := range args {
		if a == "-d" {
			dir = true
		} else {
			tmpl = a
		}
	}
	if tmpl == "" {
		tmpl = "/tmp/tmp.XXXXXX"
	}
	full := c.path(tmpl)
	base := strings.TrimRight(filepath.Base(full), "X")
	parent := filepath.Dir(full)
	if err := os.MkdirAll(parent, 0o755); err != nil {
		return c.fail("mktemp", "%v", err)
	}
	var name string
	if dir {
		d, err := os.MkdirTemp(parent, base+"*")
		if err != nil {
			return c.fail("mktemp", "%v", err)
		}
		name = d
	} else {
		f, err := os.CreateTemp(parent, base+"*")
		if err != nil {
			return c.fail("mktemp", "%v", err)
		}
		name = f.Name()
		f.Close()
	}
	fmt.Fprintln(c.out, filepath.ToSlash(name))
	return 0
}

func strftime(f string, t time.Time) string {
	var b strings.Builder
	for i := 0; i < len(f); i++ {
		if f[i] != '%' || i+1 >= len(f) {
			b.WriteByte(f[i])
			continue
		}
		i++
		switch f[i] {
		case 'Y':
			fmt.Fprintf(&b, "%04d", t.Year())
		case 'm':
			fmt.Fprintf(&b, "%02d", int(t.Month()))
		case 'd':
			fmt.Fprintf(&b, "%02d", t.Day())
		case 'e':
			fmt.Fprintf(&b, "%2d", t.Day())
		case 'H':
			fmt.Fprintf(&b, "%02d", t.Hour())
		case 'M':
			fmt.Fprintf(&b, "%02d", t.Minute())
		case 'S':
			fmt.Fprintf(&b, "%02d", t.Second())
		case 'b':
			b.WriteString(t.Format("Jan"))
		case 's':
			fmt.Fprintf(&b, "%d", t.Unix())
		case 'z':
			b.WriteString(t.Format("-0700"))
		case 'Z':
			b.WriteString(t.Format("MST"))
		case '%':
			b.WriteByte('%')
		default:
			b.WriteByte('%')
			b.WriteByte(f[i])
		}
	}
	return b.String()
}

func bDate(c *cmdIO, args []string) int {
	t := time.Now()
	f := "%a %b %e %H:%M:%S %Z %Y"
	for _, a := range args {
		if strings.HasPrefix(a, "+") {
			f = a[1:]
		} else if a == "-u" {
			t = t.UTC()
		} else {
			return c.fail("date", "%s is not supported here", a)
		}
	}
	f = strings.ReplaceAll(f, "%a", t.Format("Mon"))
	fmt.Fprintln(c.out, strftime(f, t))
	return 0
}

func bSleep(c *cmdIO, args []string) int {
	if len(args) != 1 {
		return c.fail("sleep", "one number")
	}
	s, err := strconv.ParseFloat(args[0], 64)
	if err != nil {
		return c.fail("sleep", "bad number %q", args[0])
	}
	select {
	case <-time.After(time.Duration(s * float64(time.Second))):
	case <-c.ctx.Done():
		return 1
	}
	return 0
}

func copyFile(from, to string) error {
	if st, err := os.Stat(to); err == nil && st.IsDir() {
		to = filepath.Join(to, filepath.Base(from))
	}
	in, err := os.Open(from)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.Create(to)
	if err != nil {
		return err
	}
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		return err
	}
	return out.Close()
}

func bCp(c *cmdIO, args []string) int {
	var files []string
	for _, a := range args {
		if strings.HasPrefix(a, "-") {
			return c.fail("cp", "option %s is not supported here", a)
		}
		files = append(files, c.path(a))
	}
	if len(files) < 2 {
		return c.fail("cp", "missing destination")
	}
	dst := files[len(files)-1]
	if len(files) > 2 {
		if st, err := os.Stat(dst); err != nil || !st.IsDir() {
			return c.fail("cp", "%s is not a folder", dst)
		}
	}
	rc := 0
	for _, f := range files[:len(files)-1] {
		if err := copyFile(f, dst); err != nil {
			fmt.Fprintln(c.err, "cp:", err)
			rc = 1
		}
	}
	return rc
}

func bMv(c *cmdIO, args []string) int {
	if len(args) != 2 {
		return c.fail("mv", "usage: mv from to")
	}
	from, to := c.path(args[0]), c.path(args[1])
	if st, err := os.Stat(to); err == nil && st.IsDir() {
		to = filepath.Join(to, filepath.Base(from))
	}
	if runtime.GOOS == "windows" {
		os.Remove(to) // rename does not replace on every Windows file system
	}
	if err := os.Rename(from, to); err != nil {
		return c.fail("mv", "%v", err)
	}
	return 0
}

func bRm(c *cmdIO, args []string) int {
	rec, force := false, false
	rc := 0
	for _, a := range args {
		if len(a) > 1 && a[0] == '-' {
			rec = rec || strings.ContainsAny(a, "rR")
			force = force || strings.Contains(a, "f")
			continue
		}
		p := c.path(a)
		var err error
		if rec {
			err = os.RemoveAll(p)
		} else {
			err = os.Remove(p)
		}
		if err != nil && !(force && errors.Is(err, os.ErrNotExist)) {
			fmt.Fprintln(c.err, "rm:", err)
			rc = 1
		}
	}
	return rc
}

func bMkdir(c *cmdIO, args []string) int {
	parents := false
	rc := 0
	for _, a := range args {
		if a == "-p" {
			parents = true
			continue
		}
		var err error
		if parents {
			err = os.MkdirAll(c.path(a), 0o755)
		} else {
			err = os.Mkdir(c.path(a), 0o755)
		}
		if err != nil {
			fmt.Fprintln(c.err, "mkdir:", err)
			rc = 1
		}
	}
	return rc
}

func bTouch(c *cmdIO, args []string) int {
	rc := 0
	for _, a := range args {
		p := c.path(a)
		f, err := os.OpenFile(p, os.O_CREATE|os.O_WRONLY, 0o644)
		if err != nil {
			fmt.Fprintln(c.err, "touch:", err)
			rc = 1
			continue
		}
		f.Close()
		now := time.Now()
		os.Chtimes(p, now, now)
	}
	return rc
}

func bChmod(c *cmdIO, args []string) int {
	if len(args) < 2 {
		return c.fail("chmod", "usage: chmod mode file")
	}
	m, err := strconv.ParseUint(args[0], 8, 32)
	if err != nil {
		return 0 // symbolic modes: nothing to do for this program's use
	}
	for _, a := range args[1:] {
		os.Chmod(c.path(a), os.FileMode(m)) // only the read-only bit means anything on Windows
	}
	return 0
}

func headTailArgs(args []string) (int, []string, bool) {
	n := 10
	var files []string
	for i := 0; i < len(args); i++ {
		a := args[i]
		switch {
		case a == "-n" && i+1 < len(args):
			i++
			v, err := strconv.Atoi(args[i])
			if err != nil {
				return 0, nil, false
			}
			n = v
		case len(a) > 1 && a[0] == '-' && a[1] >= '0' && a[1] <= '9':
			v, err := strconv.Atoi(a[1:])
			if err != nil {
				return 0, nil, false
			}
			n = v
		default:
			files = append(files, a)
		}
	}
	return n, files, true
}

func bHead(c *cmdIO, args []string) int {
	n, files, ok := headTailArgs(args)
	if !ok {
		return c.fail("head", "bad arguments")
	}
	data, err := c.readAll(files)
	if err != nil {
		return c.fail("head", "%v", err)
	}
	lines := splitLines(data)
	if n < len(lines) {
		lines = lines[:n]
	}
	for _, l := range lines {
		fmt.Fprintln(c.out, l)
	}
	return 0
}

func bTail(c *cmdIO, args []string) int {
	n, files, ok := headTailArgs(args)
	if !ok {
		return c.fail("tail", "bad arguments")
	}
	data, err := c.readAll(files)
	if err != nil {
		return c.fail("tail", "%v", err)
	}
	lines := splitLines(data)
	if n < len(lines) {
		lines = lines[len(lines)-n:]
	}
	for _, l := range lines {
		fmt.Fprintln(c.out, l)
	}
	return 0
}

func bDirname(c *cmdIO, args []string) int {
	if len(args) != 1 {
		return c.fail("dirname", "one path")
	}
	p := filepath.ToSlash(args[0])
	d := path.Dir(strings.TrimRight(p, "/"))
	if vol := filepath.VolumeName(p); vol != "" && (d == vol || d == ".") && len(p) > len(vol) {
		d = vol + "/"
	}
	fmt.Fprintln(c.out, d)
	return 0
}

func bBasename(c *cmdIO, args []string) int {
	if len(args) < 1 {
		return c.fail("basename", "one path")
	}
	b := path.Base(filepath.ToSlash(args[0]))
	if len(args) > 1 {
		b = strings.TrimSuffix(b, args[1])
	}
	fmt.Fprintln(c.out, b)
	return 0
}

func bUname(c *cmdIO, args []string) int {
	host, _ := os.Hostname()
	sys := map[string]string{"windows": "Windows", "darwin": "Darwin", "linux": "Linux"}[runtime.GOOS]
	if sys == "" {
		sys = runtime.GOOS
	}
	if len(args) == 0 || args[0] == "-s" {
		fmt.Fprintln(c.out, sys)
	} else if args[0] == "-n" {
		fmt.Fprintln(c.out, host)
	} else if args[0] == "-m" {
		fmt.Fprintln(c.out, runtime.GOARCH)
	} else {
		fmt.Fprintln(c.out, sys, host)
	}
	return 0
}

func bId(c *cmdIO, args []string) int {
	if len(args) == 1 && args[0] == "-u" {
		fmt.Fprintln(c.out, os.Getuid())
		return 0
	}
	return c.fail("id", "only -u is supported here")
}

// env NAME=value ... command args: the command with those variables added (only commands of this program)
func bEnv(c *cmdIO, args []string) int {
	extra := map[string]string{}
	i := 0
	for ; i < len(args); i++ {
		k, v, ok := strings.Cut(args[i], "=")
		if !ok || k == "" {
			break
		}
		extra[k] = v
	}
	if i >= len(args) {
		for _, kv := range c.env {
			fmt.Fprintln(c.out, kv)
		}
		return 0
	}
	sub := *c
	base := c.getenv
	sub.getenv = func(k string) string {
		if v, ok := extra[k]; ok {
			return v
		}
		return base(k)
	}
	sub.env = append([]string{}, c.env...)
	for k, v := range extra {
		sub.env = append(sub.env, k+"="+v)
	}
	return runCommand(&sub, args[i:])
}

// nc -z [-G secs | -w secs] host port: is the TCP port open?
func bNc(c *cmdIO, args []string) int {
	timeout := 5 * time.Second
	zero := false
	var rest []string
	for i := 0; i < len(args); i++ {
		switch args[i] {
		case "-z":
			zero = true
		case "-G", "-w":
			if i+1 < len(args) {
				i++
				if s, err := strconv.Atoi(args[i]); err == nil {
					timeout = time.Duration(s) * time.Second
				}
			}
		default:
			rest = append(rest, args[i])
		}
	}
	if !zero || len(rest) != 2 {
		return c.fail("nc", "only nc -z host port is supported here")
	}
	conn, err := net.DialTimeout("tcp", net.JoinHostPort(rest[0], rest[1]), timeout)
	if err != nil {
		return 1
	}
	conn.Close()
	return 0
}

// ifconfig: the computer's IPv4 addresses, one "inet a.b.c.d" line each (the script looks for a 169.254 one)
func bIfconfig(c *cmdIO, args []string) int {
	ifs, err := net.Interfaces()
	if err != nil {
		return 1
	}
	for _, i := range ifs {
		addrs, _ := i.Addrs()
		fmt.Fprintf(c.out, "%s:\n", i.Name)
		for _, a := range addrs {
			if ipn, ok := a.(*net.IPNet); ok && ipn.IP.To4() != nil {
				fmt.Fprintf(c.out, "\tinet %s\n", ipn.IP)
			}
		}
	}
	return 0
}

func bSha256sum(c *cmdIO, args []string) int {
	if len(args) == 0 {
		args = []string{"-"}
	}
	rc := 0
	for _, f := range args {
		r, err := c.open(f)
		if err != nil {
			fmt.Fprintln(c.err, "sha256sum:", err)
			rc = 1
			continue
		}
		h := sha256.New()
		io.Copy(h, r)
		r.Close()
		fmt.Fprintf(c.out, "%x  %s\n", h.Sum(nil), f)
	}
	return rc
}

// sh -n file: the syntax check the script makes of itself (sh, not ksh: the computer has no ksh)
func bSh(c *cmdIO, args []string) int {
	if len(args) == 2 && args[0] == "-n" {
		f, err := os.Open(c.path(args[1]))
		if err != nil {
			return c.fail("sh", "%v", err)
		}
		defer f.Close()
		if _, err := syntax.NewParser(syntax.Variant(syntax.LangBash)).Parse(f, args[1]); err != nil {
			fmt.Fprintln(c.err, err)
			return 2
		}
		return 0
	}
	return c.fail("sh", "only sh -n <file> runs on this computer")
}

// passthrough: commands handed to the computer's own programs (tests on macOS/Linux: their stand-in ssh, uname, nc)
func passthrough(name string) bool {
	for _, n := range strings.Fields(os.Getenv("CPA_HOST_CMDS")) {
		if n == name || n == "all" {
			return true
		}
	}
	return false
}

func runCommand(c *cmdIO, args []string) int {
	traceCmd(args[0])
	if passthrough(args[0]) {
		return runHost(c, args)
	}
	if b, ok := builtins[args[0]]; ok {
		return b(c, args[1:])
	}
	fmt.Fprintf(c.err, "%s: this program does not include that command (carplay-advanced.exe runs only what the installer needs)\n", args[0])
	return 127
}

func runHost(c *cmdIO, args []string) int {
	p, err := exec.LookPath(args[0])
	if err != nil {
		fmt.Fprintf(c.err, "%s: not found\n", args[0])
		return 127
	}
	cmd := exec.CommandContext(c.ctx, p, args[1:]...)
	cmd.Stdin, cmd.Stdout, cmd.Stderr, cmd.Dir, cmd.Env = c.in, c.out, c.err, c.dir, c.env
	if err := cmd.Run(); err != nil {
		var ee *exec.ExitError
		if errors.As(err, &ee) {
			return ee.ExitCode()
		}
		return 127
	}
	return 0
}

func traceCmd(name string) {
	if t := os.Getenv("CPA_TRACE"); t != "" {
		if f, err := os.OpenFile(t, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o644); err == nil {
			fmt.Fprintln(f, name)
			f.Close()
		}
	}
}

func execMiddleware(next shinterp.ExecHandlerFunc) shinterp.ExecHandlerFunc {
	return func(ctx context.Context, args []string) error {
		hc := shinterp.HandlerCtx(ctx)
		c := &cmdIO{ctx: ctx, in: hc.Stdin, out: hc.Stdout, err: hc.Stderr, dir: filepath.ToSlash(hc.Dir)}
		if c.in == nil {
			c.in = strings.NewReader("")
		}
		c.getenv = func(k string) string { return hc.Env.Get(k).String() }
		hc.Env.Each(func(name string, vr expandVariable) bool {
			if vr.Exported && vr.Set {
				c.env = append(c.env, name+"="+vr.String())
			}
			return true
		})
		rc := runCommand(c, args)
		if rc == 0 {
			return nil
		}
		return shinterp.ExitStatus(rc)
	}
}
