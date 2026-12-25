package main

import (
	"os"
	"strings"
	"testing"
)

// The display and the agent are released together, under one number.
func TestSameVersionAsTheDisplay(t *testing.T) {
	b, err := os.ReadFile("../VERSION")
	if err != nil {
		t.Fatal(err)
	}
	if display := strings.TrimSpace(string(b)); display != version {
		t.Errorf("the agent is %s, the display %s", version, display)
	}
}
