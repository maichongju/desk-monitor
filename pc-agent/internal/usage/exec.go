package usage

import (
	"context"
	"os"
	"os/exec"
	"time"
)

// command prepares one run of an installed tool: no shell, nothing on its input unless the caller opens it, no window,
// and killed when ctx ends.
func command(ctx context.Context, dir, name string, args ...string) (*exec.Cmd, error) {
	path, err := exec.LookPath(name)
	if err != nil {
		return nil, err
	}
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return nil, err
	}
	cmd := exec.CommandContext(ctx, path, args...)
	cmd.Dir = dir
	cmd.WaitDelay = 2 * time.Second // a child of the tool may hold the pipe open
	hideWindow(cmd)
	return cmd, nil
}
