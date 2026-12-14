//go:build windows

package main

import (
	"os"

	"golang.org/x/sys/windows"
)

// openTTYFlag: the console itself (CONIN$ to read, CONOUT$ to write), whatever stdin and stdout are
func openTTYFlag(flag int) (*os.File, func(), error) {
	name := "CONIN$"
	if flag&(os.O_WRONLY) != 0 {
		name = "CONOUT$"
	}
	f, err := os.OpenFile(name, os.O_RDWR, 0)
	if err != nil {
		return nil, nil, err
	}
	return f, func() { f.Close() }, nil
}

var procGetConsoleProcessList = windows.NewLazySystemDLL("kernel32.dll").NewProc("GetConsoleProcessList")

// doubleClicked: the console window was made for this program alone (started from Explorer): it closes when we exit, so the
// program asks what to do and waits for Enter at the end
func doubleClicked() bool {
	if os.Getenv("CPA_DOUBLE_CLICK") == "1" {
		return true
	}
	var ids [4]uint32
	n, _, _ := procGetConsoleProcessList.Call(uintptr(unsafePointer(&ids[0])), 4)
	return n == 1
}

// setupConsole: colours (ANSI sequences) and UTF-8 output (the script prints ✓ and ✗)
func setupConsole() {
	for _, h := range []windows.Handle{windows.Stdout, windows.Stderr} {
		var mode uint32
		if windows.GetConsoleMode(h, &mode) == nil {
			windows.SetConsoleMode(h, mode|windows.ENABLE_VIRTUAL_TERMINAL_PROCESSING)
		}
	}
	windows.SetConsoleOutputCP(65001)
}
