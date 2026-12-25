//go:build !windows

package tray

type Tray struct{}

func Start(Actions) *Tray       { return &Tray{} }
func (*Tray) SetLinked(on bool) {}
func (*Tray) Stop()             {}
