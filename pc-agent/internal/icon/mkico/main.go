// Command mkico writes the icon file that is built into pc-agent.exe (see "The icon" in pc-agent/README.md).
package main

import (
	"log"
	"os"

	"pcagent/internal/icon"
)

func main() {
	if len(os.Args) != 2 {
		log.Fatal("use mkico file.ico")
	}
	if err := os.WriteFile(os.Args[1], icon.ICO(icon.Linked, 16, 20, 24, 32, 40, 48, 64, 128, 256), 0o644); err != nil {
		log.Fatal(err)
	}
}
