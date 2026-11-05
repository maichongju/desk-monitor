package config

import (
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

func TestMissingFileIsNotPaired(t *testing.T) {
	f, err := Load(filepath.Join(t.TempDir(), "nope", "agent.json"))
	if err != nil || f != (File{}) {
		t.Errorf("got %+v, %v; want an empty file and no error", f, err)
	}
}

func TestSaveThenLoad(t *testing.T) {
	path := filepath.Join(t.TempDir(), "deep", "folder", "agent.json")
	want := File{URL: "ws://10.0.0.5:8080/ws", Token: "00112233445566778899aabbccddeeff"}
	if err := Save(path, want); err != nil {
		t.Fatal(err)
	}
	got, err := Load(path)
	if err != nil || got != want {
		t.Errorf("got %+v, %v; want %+v", got, err, want)
	}
	if _, err := os.Stat(path + ".tmp"); err == nil {
		t.Error("the temporary file was left behind")
	}
	if runtime.GOOS != "windows" { // Windows file modes do not carry owner-only bits; its folder rights do that
		if st, _ := os.Stat(path); st.Mode().Perm() != 0o600 {
			t.Errorf("mode %v, want 0600", st.Mode().Perm())
		}
	}
}

func TestSaveReplaces(t *testing.T) {
	path := filepath.Join(t.TempDir(), "agent.json")
	_ = Save(path, File{URL: "ws://a/ws", Token: "old"})
	_ = Save(path, File{URL: "ws://b/ws"})
	got, _ := Load(path)
	if got.Token != "" || got.URL != "ws://b/ws" {
		t.Errorf("got %+v", got)
	}
}

func TestDamagedFileSaysWhichOne(t *testing.T) {
	path := filepath.Join(t.TempDir(), "agent.json")
	_ = os.WriteFile(path, []byte("{not json"), 0o600)
	_, err := Load(path)
	if err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("error %v should name the file", err)
	}
}

func TestDefaultPathIsInTheConfigFolder(t *testing.T) {
	p, err := DefaultPath()
	if err != nil {
		t.Skip("no config folder on this machine:", err)
	}
	if filepath.Base(p) != "pc-agent.json" || filepath.Base(filepath.Dir(p)) != "desk-monitor" {
		t.Errorf("unexpected path %s", p)
	}
}
