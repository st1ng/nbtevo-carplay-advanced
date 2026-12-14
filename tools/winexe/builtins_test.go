package main

import (
	"bytes"
	"context"
	"os"
	"strings"
	"testing"
)

// Text from the builtins ends lines with \n alone on every system: the script compares $(...) results with numbers and
// names, and a \r left by a Windows-style line end made "114\r" differ from "114" (issue #76: goawk writes \r\n on Windows
// unless told not to).
func TestBuiltinsWriteUnixNewlines(t *testing.T) {
	ls := "-rwxr-xr-x  1 0  0  114 Dec 13 11:56 /bin/start_screen.sh\n"
	cases := []struct {
		name string
		args []string
		in   string
		want string
	}{
		{"awk", []string{"{print $5}"}, ls, "114\n"},
		{"awk", []string{"-F", ":", "{print $2; print $1}"}, "a:b\n", "b\na\n"},
		{"sed", []string{"s/114/115/"}, ls, strings.Replace(ls, "114", "115", 1)},
		{"grep", []string{"start"}, ls, ls},
		{"tr", []string{"-s", " "}, "a  b\n", "a b\n"},
	}
	for _, tc := range cases {
		var out, errb bytes.Buffer
		c := &cmdIO{ctx: context.Background(), in: strings.NewReader(tc.in), out: &out, err: &errb, dir: t.TempDir(),
			getenv: os.Getenv}
		if rc := builtins[tc.name](c, tc.args); rc != 0 {
			t.Fatalf("%s %q: status %d, %s", tc.name, tc.args, rc, errb.String())
		}
		if out.String() != tc.want {
			t.Errorf("%s %q: got %q, want %q", tc.name, tc.args, out.String(), tc.want)
		}
	}
}
