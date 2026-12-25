package main

import (
	"errors"
	"fmt"
	"hash/fnv"
	"unsafe"

	"golang.org/x/sys/windows"
)

// onlyOne is false when an agent for this display already runs: the display keeps one link, so two would push each other out
// again and again.
func onlyOne(url string) (free func(), ok bool) {
	h := fnv.New64a()
	h.Write([]byte(url))
	name, _ := windows.UTF16PtrFromString(fmt.Sprintf(`Local\desk-monitor-pc-agent-%x`, h.Sum64()))
	m, err := windows.CreateMutex(nil, false, name)
	free = func() {
		if m != 0 {
			windows.CloseHandle(m)
		}
	}
	if errors.Is(err, windows.ERROR_ALREADY_EXISTS) {
		free()
		return func() {}, false
	}
	return free, true
}

// doubleClicked says that Windows opened a console just for this program: it was started from the desktop, not in a terminal.
func doubleClicked() bool {
	var ids [2]uint32
	n, _, _ := windows.NewLazySystemDLL("kernel32.dll").NewProc("GetConsoleProcessList").Call(uintptr(unsafe.Pointer(&ids[0])), 2)
	return n == 1
}
