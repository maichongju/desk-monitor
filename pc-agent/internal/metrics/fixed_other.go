//go:build !windows

package metrics

// isFixedDrive: gopsutil already lists only physical file systems on Linux and macOS, so every mount passes. Removable
// media may need a filter here once the agent is tried on those systems.
func isFixedDrive(string) bool { return true }
