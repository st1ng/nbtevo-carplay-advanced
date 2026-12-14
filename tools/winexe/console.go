package main

import (
	"bufio"
	"context"
	"fmt"
	"io"
	"os"
	"strings"

	"mvdan.cc/sh/v3/expand"
	"mvdan.cc/sh/v3/interp"
)

type expandVariable = expand.Variable

// openHandler: /dev/tty is the console (the script asks its questions there), the rest as usual. It must stay an *os.File: the
// interpreter reads any other reader through a pipe fed by a goroutine, which would stay blocked on the console after the
// answer and take the next one. (The script drops the CR a Windows console adds to each answer.)
func openHandler(ctx context.Context, path string, flag int, perm os.FileMode) (io.ReadWriteCloser, error) {
	if path == "/dev/tty" {
		f, _, err := openTTYFlag(flag)
		return f, err
	}
	return interp.DefaultOpenHandler()(ctx, path, flag, perm)
}

// callHandler: "command -v X" finds this program's own commands (there is no PATH to search on Windows)
//              "trap ... 0 1 2 15": the interpreter knows EXIT only (0 = EXIT; the signals end the program anyway)
func callHandler(ctx context.Context, args []string) ([]string, error) {
	if len(args) >= 2 && args[0] == "trap" {
		out := []string{"trap"}
		i := 1
		if args[1] != "-" && !isSignal(args[1]) || len(args) > 2 {
			out = append(out, args[1])
			i = 2
		}
		n := 0
		for _, s := range args[i:] {
			if s == "0" || s == "EXIT" {
				out = append(out, "EXIT")
				n++
			}
		}
		if n == 0 {
			return []string{"true"}, nil
		}
		return out, nil
	}
	if len(args) == 3 && args[0] == "command" && args[1] == "-v" {
		name := args[2]
		if passthrough(name) {
			return args, nil
		}
		if _, ok := builtins[name]; ok {
			return []string{"echo", name}, nil
		}
		if interp.IsBuiltin(name) {
			return args, nil
		}
		return []string{"false"}, nil
	}
	return args, nil
}

func openTTY() (*os.File, func(), error) { return openTTYFlag(os.O_RDWR) }

func pause() {
	if !doubleClicked() {
		return
	}
	fmt.Fprint(os.Stderr, "\nPress Enter to close this window.")
	f, closeFn, err := openTTYFlag(os.O_RDONLY)
	if err != nil {
		return
	}
	defer closeFn()
	bufio.NewReader(f).ReadString('\n')
}

// askAction: started without arguments from Explorer (a double click): a short menu instead of the usage text
func askAction() []string {
	fmt.Println("CarPlay Advanced Settings installer")
	fmt.Println("Connect the computer to the car's OBD port with an ENET cable, ignition on.")
	fmt.Println()
	fmt.Println("  1  Install or update")
	fmt.Println("  2  Install, then restart the head unit")
	fmt.Println("  3  Status")
	fmt.Println("  4  Uninstall")
	fmt.Println("  5  Restart the head unit")
	fmt.Println("  6  Check full-screen CarPlay (read only)")
	fmt.Println("  7  Leave safe mode")
	fmt.Println("  8  Help (all options; run carplay-advanced.exe <action> [options] from a Command Prompt)")
	fmt.Println()
	fmt.Print("Choose 1-8: ")
	f, closeFn, err := openTTYFlag(os.O_RDONLY)
	if err != nil {
		return []string{"--help"}
	}
	line, _ := bufio.NewReader(f).ReadString('\n')
	closeFn()
	switch strings.TrimSpace(line) {
	case "1":
		return []string{"install"}
	case "2":
		return []string{"install", "--restart-hmi"}
	case "3":
		return []string{"status"}
	case "4":
		return []string{"uninstall"}
	case "5":
		return []string{"restart"}
	case "6":
		return []string{"check"}
	case "7":
		return []string{"safe-off", "--restart-hmi"}
	}
	return []string{"--help"}
}

func isSignal(s string) bool {
	switch s {
	case "0", "1", "2", "3", "15", "EXIT", "HUP", "INT", "QUIT", "TERM":
		return true
	}
	return false
}
