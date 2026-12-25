package tray

import (
	"fmt"
	"image"
	"image/color"
	"runtime"
	"sync/atomic"
	"syscall"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"

	"pcagent/internal/icon"
)

var (
	user32  = windows.NewLazySystemDLL("user32.dll")
	shell32 = windows.NewLazySystemDLL("shell32.dll")
	gdi32   = windows.NewLazySystemDLL("gdi32.dll")

	setDpiAwareness  = user32.NewProc("SetProcessDpiAwarenessContext")
	dpiForSystem     = user32.NewProc("GetDpiForSystem")
	metricsForDpi    = user32.NewProc("GetSystemMetricsForDpi")
	registerMessage  = user32.NewProc("RegisterWindowMessageW")
	registerClass    = user32.NewProc("RegisterClassExW")
	createWindow     = user32.NewProc("CreateWindowExW")
	destroyWindow    = user32.NewProc("DestroyWindow")
	defWindowProc    = user32.NewProc("DefWindowProcW")
	getMessage       = user32.NewProc("GetMessageW")
	dispatchMessage  = user32.NewProc("DispatchMessageW")
	postMessage      = user32.NewProc("PostMessageW")
	postQuitMessage  = user32.NewProc("PostQuitMessage")
	setForeground    = user32.NewProc("SetForegroundWindow")
	setTimer         = user32.NewProc("SetTimer")
	killTimer        = user32.NewProc("KillTimer")
	createIcon       = user32.NewProc("CreateIconFromResourceEx")
	destroyIcon      = user32.NewProc("DestroyIcon")
	createPopupMenu  = user32.NewProc("CreatePopupMenu")
	destroyMenu      = user32.NewProc("DestroyMenu")
	appendMenu       = user32.NewProc("AppendMenuW")
	setMenuInfo      = user32.NewProc("SetMenuInfo")
	setMenuItemInfo  = user32.NewProc("SetMenuItemInfoW")
	trackPopupMenu   = user32.NewProc("TrackPopupMenuEx")
	shellNotifyIcon  = shell32.NewProc("Shell_NotifyIconW")
	createDIBSection = gdi32.NewProc("CreateDIBSection")
	deleteObject     = gdi32.NewProc("DeleteObject")
)

const (
	wmNull        = 0x0000
	wmDestroy     = 0x0002
	wmClose       = 0x0010
	wmContextMenu = 0x007B
	wmTimer       = 0x0113
	wmIcon        = 0x8000 + 1 // from the icon: a click, or its menu asked for
	wmLinked      = 0x8000 + 2 // from SetLinked
	ninSelect     = 0x0400     // a left click
	ninKeySelect  = 0x0401

	nimAdd, nimModify, nimDelete, nimSetVersion = 0, 1, 2, 4
	nifMessage, nifIcon, nifTip, nifShowTip     = 0x01, 0x02, 0x04, 0x80
	iconVersion                                 = 4

	smSmallIcon, smMenuCheck = 49, 71

	mfChecked, mfSeparator       = 0x008, 0x800
	tpmRightButton, tpmReturnCmd = 0x0002, 0x0100
	tpmBottom, tpmNoNotify       = 0x0020, 0x0080

	idStatus, idAutostart, idQuit = 1, 2, 3
	retryTimer, retryMS           = 1, 2000
)

// As in shellapi.h, winuser.h and wingdi.h.
type (
	notifyIconData struct {
		size                uint32
		window              uintptr
		id, flags, callback uint32
		icon                uintptr
		tip                 [128]uint16
		state, stateMask    uint32
		info                [256]uint16
		version             uint32
		infoTitle           [64]uint16
		infoFlags           uint32
		guid                windows.GUID
		balloon             uintptr
	}
	windowClass struct {
		size, style                        uint32
		proc                               uintptr
		classExtra, windowExtra            int32
		instance, icon, cursor, background uintptr
		menuName, className                *uint16
		smallIcon                          uintptr
	}
	message struct {
		window         uintptr
		id             uint32
		wParam, lParam uintptr
		time           uint32
		x, y           int32
		private        uint32
	}
	menuInfo struct {
		size, mask, style, maxHeight uint32
		background                   uintptr
		helpID                       uint32
		data                         uintptr
	}
	menuItemInfo struct {
		size, mask, kind, state, id uint32
		subMenu, checked, unchecked uintptr
		data                        uintptr
		text                        *uint16
		textLen                     uint32
		bitmap                      uintptr
	}
	bitmapInfo struct {
		size                   uint32
		width, height          int32
		planes, bits           uint16
		compression, imageSize uint32
		perMeterX, perMeterY   int32
		used, important        uint32
		colors                 [1]uint32
	}
)

// Tray is the icon. It lives on a thread of its own, as a window of Windows must.
type Tray struct {
	do       Actions
	window   atomic.Uintptr
	linked   atomic.Bool
	icons    [2]uintptr // without and with a link
	restarts uint32     // the message that says the taskbar was started anew
	shown    bool
	done     chan struct{}
}

// Start shows the icon. When it cannot be shown the agent goes on without it.
func Start(do Actions) *Tray {
	t := &Tray{do: do, done: make(chan struct{})}
	ready := make(chan error, 1)
	go t.run(ready)
	if err := <-ready; err != nil {
		do.Logf("no icon in the taskbar: %v", err)
	}
	return t
}

// SetLinked colours the icon.
func (t *Tray) SetLinked(on bool) {
	if t.linked.Swap(on) != on {
		if w := t.window.Load(); w != 0 {
			postMessage.Call(w, wmLinked, 0, 0)
		}
	}
}

// Stop takes the icon away; one that is left behind stays until the mouse passes over it.
func (t *Tray) Stop() {
	if w := t.window.Load(); w != 0 {
		postMessage.Call(w, wmClose, 0, 0)
		select {
		case <-t.done:
		case <-time.After(time.Second):
		}
	}
}

func (t *Tray) run(ready chan<- error) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	defer close(t.done)
	if setDpiAwareness.Find() == nil {
		setDpiAwareness.Call(^uintptr(3)) // per monitor, version 2 (-4): otherwise the icon and menu are stretched
	}
	followDarkMode()

	size := metric(smSmallIcon)
	for i, colors := range []icon.Colors{icon.Alone, icon.Linked} {
		data := icon.PNG(icon.Draw(size, colors))
		h, _, err := createIcon.Call(uintptr(unsafe.Pointer(&data[0])), uintptr(len(data)), 1, 0x00030000, uintptr(size), uintptr(size), 0)
		if h == 0 {
			ready <- fmt.Errorf("the icon: %w", err)
			return
		}
		defer destroyIcon.Call(h)
		t.icons[i] = h
	}
	name, _ := windows.UTF16PtrFromString("desk-monitor-pc-agent")
	created, _ := windows.UTF16PtrFromString("TaskbarCreated")
	id, _, _ := registerMessage.Call(uintptr(unsafe.Pointer(created)))
	t.restarts = uint32(id)
	class := windowClass{proc: windows.NewCallback(t.handle), className: name}
	class.size = uint32(unsafe.Sizeof(class))
	if r, _, err := registerClass.Call(uintptr(unsafe.Pointer(&class))); r == 0 {
		ready <- fmt.Errorf("the window class: %w", err)
		return
	}
	// Never shown, but not a message-only window: those are not told that the taskbar was started anew.
	w, _, err := createWindow.Call(0, uintptr(unsafe.Pointer(name)), uintptr(unsafe.Pointer(name)), 0, 0, 0, 0, 0, 0, 0, 0, 0)
	if w == 0 {
		ready <- fmt.Errorf("the window: %w", err)
		return
	}
	t.window.Store(w)
	t.show(w)
	ready <- nil
	for {
		var m message
		if r, _, _ := getMessage.Call(uintptr(unsafe.Pointer(&m)), 0, 0, 0); int32(r) <= 0 {
			return
		}
		dispatchMessage.Call(uintptr(unsafe.Pointer(&m)))
	}
}

func (t *Tray) handle(w uintptr, id uint32, wParam, lParam uintptr) uintptr {
	switch {
	case id == t.restarts && id != 0:
		t.shown = false
		t.show(w)
	case id == wmTimer:
		t.show(w)
	case id == wmLinked:
		if t.shown {
			t.notify(w, nimModify)
		}
	case id == wmIcon:
		switch uint32(lParam & 0xFFFF) {
		case wmContextMenu, ninSelect, ninKeySelect:
			t.menu(w, int(int16(wParam)), int(int16(wParam>>16)))
		}
	case id == wmClose:
		destroyWindow.Call(w)
	case id == wmDestroy:
		t.window.Store(0)
		t.notify(w, nimDelete)
		postQuitMessage.Call(0)
	default:
		r, _, _ := defWindowProc.Call(w, uintptr(id), wParam, lParam)
		return r
	}
	return 0
}

// show adds the icon, and tries again later when the taskbar is not ready yet (just after logging in).
func (t *Tray) show(w uintptr) {
	if t.shown = t.notify(w, nimAdd); !t.shown {
		setTimer.Call(w, retryTimer, retryMS, 0)
		return
	}
	killTimer.Call(w, retryTimer)
	t.notify(w, nimSetVersion)
}

func (t *Tray) notify(w uintptr, what uintptr) bool {
	linked := t.linked.Load()
	d := notifyIconData{window: w, id: 1, flags: nifMessage | nifIcon | nifTip | nifShowTip, callback: wmIcon, icon: t.icons[0], version: iconVersion}
	if linked {
		d.icon = t.icons[1]
	}
	d.size = uint32(unsafe.Sizeof(d))
	text, _ := windows.UTF16FromString("PC agent: " + words(linked))
	copy(d.tip[:len(d.tip)-1], text)
	r, _, _ := shellNotifyIcon.Call(what, uintptr(unsafe.Pointer(&d)))
	return r != 0
}

func (t *Tray) menu(w uintptr, x, y int) {
	m, _, _ := createPopupMenu.Call()
	if m == 0 {
		return
	}
	defer destroyMenu.Call(m)
	linked, starts := t.linked.Load(), t.do.Autostart()
	add := func(flags, id uintptr, text string) {
		p, _ := windows.UTF16PtrFromString(text)
		appendMenu.Call(m, flags, id, uintptr(unsafe.Pointer(p)))
	}
	add(0, idStatus, words(linked)) // does nothing; a disabled line would lose the colour of its dot
	add(mfSeparator, 0, "")
	check := uintptr(0)
	if starts {
		check = mfChecked
	}
	add(check, idAutostart, "Start with Windows")
	add(mfSeparator, 0, "")
	add(0, idQuit, "Quit")

	// The dot stands in the column of the check mark.
	info := menuInfo{mask: 0x10, style: 0x04000000} // MIM_STYLE, MNS_CHECKORBMP
	info.size = uint32(unsafe.Sizeof(info))
	setMenuInfo.Call(m, uintptr(unsafe.Pointer(&info)))
	dot := icon.Alone.Large
	if linked {
		dot = color.NRGBA{0x46, 0xC0, 0x7A, 0xFF}
	}
	if b := bitmap(icon.Dot(metric(smMenuCheck), dot)); b != 0 {
		defer deleteObject.Call(b)
		item := menuItemInfo{mask: 0x80, bitmap: b} // MIIM_BITMAP
		item.size = uint32(unsafe.Sizeof(item))
		setMenuItemInfo.Call(m, idStatus, 0, uintptr(unsafe.Pointer(&item)))
	}

	setForeground.Call(w) // or the menu stays when one clicks elsewhere
	chosen, _, _ := trackPopupMenu.Call(m, tpmRightButton|tpmReturnCmd|tpmBottom|tpmNoNotify, uintptr(x), uintptr(y), w, 0)
	postMessage.Call(w, wmNull, 0, 0)
	switch chosen {
	case idAutostart:
		if err := t.do.SetAutostart(!starts); err != nil {
			t.do.Logf("cannot change starting with Windows: %v", err)
		}
	case idQuit:
		t.do.Quit()
	}
}

func metric(which uintptr) int {
	if metricsForDpi.Find() == nil && dpiForSystem.Find() == nil {
		dpi, _, _ := dpiForSystem.Call()
		if v, _, _ := metricsForDpi.Call(which, dpi); v > 0 {
			return int(v)
		}
	}
	return 16
}

// followDarkMode lets the menu be dark when the apps of Windows are. There is no documented call for a menu; without this one
// it is light.
func followDarkMode() {
	if windows.RtlGetVersion().BuildNumber < 18362 { // before, the number meant something else
		return
	}
	ux, err := windows.LoadLibraryEx("uxtheme.dll", 0, windows.LOAD_LIBRARY_SEARCH_SYSTEM32)
	if err != nil {
		return
	}
	if setAppMode, err := windows.GetProcAddressByOrdinal(ux, 135); err == nil {
		syscall.SyscallN(setAppMode, 1) // allow dark
	}
}

// bitmap makes a picture for a menu: 32 bits, the colours multiplied by their coverage.
func bitmap(img *image.NRGBA) uintptr {
	size := img.Bounds().Dx()
	head := bitmapInfo{width: int32(size), height: -int32(size), planes: 1, bits: 32}
	head.size = uint32(unsafe.Offsetof(head.colors))
	var bits unsafe.Pointer
	b, _, _ := createDIBSection.Call(0, uintptr(unsafe.Pointer(&head)), 0, uintptr(unsafe.Pointer(&bits)), 0, 0)
	if b == 0 || bits == nil {
		return 0
	}
	out := unsafe.Slice((*uint32)(bits), size*size)
	for i := range out {
		r, g, bl, a := img.NRGBAAt(i%size, i/size).RGBA()
		out[i] = a>>8<<24 | r>>8<<16 | g>>8<<8 | bl>>8
	}
	return b
}
