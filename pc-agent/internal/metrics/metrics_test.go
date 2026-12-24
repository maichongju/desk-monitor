package metrics

import (
	"testing"
	"unicode/utf8"
)

func TestShortGPUName(t *testing.T) {
	for in, want := range map[string]string{
		"NVIDIA GeForce RTX 5070 Ti": "RTX 5070 Ti",
		"NVIDIA RTX A2000":           "RTX A2000",
		"GeForce GTX 1080":           "GTX 1080",
		"Tesla T4":                   "Tesla T4",
		"":                           "",
	} {
		if got := shortGPUName(in); got != want {
			t.Errorf("shortGPUName(%q) = %q, want %q", in, got, want)
		}
	}
	if n := utf8.RuneCountInString(shortGPUName("NVIDIA A very long name of a graphics card nobody made")); n != maxGPUName {
		t.Errorf("a long name has %d characters, want %d", n, maxGPUName)
	}
}

// On a machine with an NVIDIA card the numbers must make sense; without one there is no block at all.
func TestGPUOfThisMachine(t *testing.T) {
	var r gpuReader
	g := r.read()
	if g == nil {
		t.Skip("no NVIDIA card")
	}
	if g.Load == nil && g.Temp == nil {
		t.Error("a card without load and temperature")
	}
	if (g.VRAMUsedGB == nil) != (g.VRAMTotalGB == nil) {
		t.Error("used and total memory go together")
	}
	if g.VRAMUsedGB != nil && *g.VRAMUsedGB > *g.VRAMTotalGB {
		t.Errorf("%.1f GB used of %.1f", *g.VRAMUsedGB, *g.VRAMTotalGB)
	}
	if r.read() == nil {
		t.Error("the second reading failed")
	}
}
