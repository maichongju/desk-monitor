// Package config keeps what the agent must remember between runs: which device it talks to and the token that
// device gave it when they were paired.
//
// The file is in the user's own configuration folder (%AppData% on Windows, ~/.config on Linux, ~/Library/Application
// Support on macOS) and readable by that user only. Moving the token into the system's credential store (DPAPI,
// Keychain, Secret Service) is a later step.
package config

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
)

// File is what is stored. An empty Token means not paired.
type File struct {
	URL   string `json:"url,omitempty"`   // the device's WebSocket address the token belongs to
	Token string `json:"token,omitempty"` // issued by the device at pairing
}

// DefaultPath is where the file lives unless the user names another.
func DefaultPath() (string, error) {
	dir, err := os.UserConfigDir()
	if err != nil {
		return "", err
	}
	return filepath.Join(dir, "desk-monitor", "pc-agent.json"), nil
}

// Load reads the file. A missing file is not an error: it is an agent that has never been paired.
func Load(path string) (File, error) {
	b, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		return File{}, nil
	}
	if err != nil {
		return File{}, err
	}
	var f File
	if err := json.Unmarshal(b, &f); err != nil {
		return File{}, fmt.Errorf("%s is not valid: %w", path, err)
	}
	return f, nil
}

// Save writes the file, creating its folder, readable by the user only. It replaces the old file in one step, so a
// crash cannot leave half a token behind.
func Save(path string, f File) error {
	if err := os.MkdirAll(filepath.Dir(path), 0o700); err != nil {
		return err
	}
	b, err := json.MarshalIndent(f, "", "  ")
	if err != nil {
		return err
	}
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, append(b, '\n'), 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, path)
}
