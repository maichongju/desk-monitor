// Package tray shows the agent beside the clock of Windows: an icon that is blue while the display is connected and grey
// while it is not, and a menu with the connection, "Start with Windows" and Quit. Elsewhere it does nothing.
package tray

// Actions is what the menu does. The functions are called on the icon's own thread.
type Actions struct {
	Autostart    func() bool // whether it starts with Windows
	SetAutostart func(on bool) error
	Quit         func()
	Logf         func(format string, args ...any)
}

func words(linked bool) string {
	if linked {
		return "Connected to the display"
	}
	return "Looking for the display"
}
