//go:build !windows

package main

import "os"

func openTTYFlag(flag int) (*os.File, func(), error) {
	f, err := os.OpenFile("/dev/tty", flag, 0)
	if err != nil {
		return nil, nil, err
	}
	return f, func() { f.Close() }, nil
}

func doubleClicked() bool { return os.Getenv("CPA_DOUBLE_CLICK") == "1" }

func setupConsole() {}
