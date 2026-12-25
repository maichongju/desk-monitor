package main

import (
	"testing"

	"golang.org/x/sys/windows/registry"
)

func TestOnlyOneAgentPerDisplay(t *testing.T) {
	free, ok := onlyOne("ws://one.test/ws")
	if !ok {
		t.Fatal("the first was refused")
	}
	if _, ok := onlyOne("ws://one.test/ws"); ok {
		t.Error("a second for the same display was let in")
	}
	other, ok := onlyOne("ws://two.test/ws")
	if !ok {
		t.Error("another display was refused")
	}
	other()
	free()
	if again, ok := onlyOne("ws://one.test/ws"); !ok {
		t.Error("refused after the first ended")
	} else {
		again()
	}
}

func TestStartWithWindowsSwitch(t *testing.T) {
	was := runKey
	runKey = `Software\desk-monitor-pc-agent-test`
	t.Cleanup(func() {
		_ = registry.DeleteKey(registry.CURRENT_USER, runKey)
		runKey = was
	})
	if startsAtLogin() {
		t.Error("on before it was turned on")
	}
	for _, on := range []bool{true, false, true} {
		if err := setAutostart(on); err != nil || startsAtLogin() != on {
			t.Errorf("turned %v: reads %v, %v", on, startsAtLogin(), err)
		}
	}
	k, err := registry.OpenKey(registry.CURRENT_USER, runKey, registry.SET_VALUE)
	if err != nil {
		t.Fatal(err)
	}
	defer k.Close()
	if err := k.SetStringValue(runValue, launchCommand(`C:\elsewhere\pc-agent.exe`)); err != nil || startsAtLogin() {
		t.Errorf("a file that was moved counts as on (%v)", err)
	}
}
