#!/bin/sh
# Builds carplay-advanced.exe (Windows, x86-64; Windows on ARM runs it emulated) at the top of the repository, next to
# carplay-advanced.sh and plugin/. The build is reproducible: same Go version and go.sum, same file.
set -eu
cd "$(dirname "$0")"
GOOS=windows GOARCH=amd64 CGO_ENABLED=0 go build -trimpath -buildvcs=false -ldflags '-s -w -buildid=' -o ../../carplay-advanced.exe .
echo "carplay-advanced.exe built ($(go env GOVERSION), $(wc -c < ../../carplay-advanced.exe | tr -d ' ') bytes)"
# what the test (tests/test_installer.py, ExeBuildTest) rebuilds and compares with, when it has the same Go
sum=$( (sha256sum ../../carplay-advanced.exe 2>/dev/null || shasum -a 256 ../../carplay-advanced.exe) | cut -d' ' -f1)
echo "$(go env GOVERSION) $sum" > BUILT_WITH
