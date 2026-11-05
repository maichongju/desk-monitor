// Package metrics reads the numbers the device shows on its System page.
//
// A Sample mirrors the "sys" message of the PC link protocol (protocol/README.md). A block or field the agent cannot
// read is left out, never reported as 0: the device treats an absent value as "missing".
package metrics

// Sample is one reading. Nil blocks are omitted from the JSON.
type Sample struct {
	CPU   *CPU   `json:"cpu,omitempty"`
	RAM   *RAM   `json:"ram,omitempty"`
	Net   *Net   `json:"net,omitempty"`
	Disks []Disk `json:"disks,omitempty"`
}

// CPU: load in percent, 0..100.
type CPU struct {
	Load float64 `json:"load"`
}

// RAM in GB of 2^30 bytes, the figure Task Manager shows.
type RAM struct {
	UsedGB  float64 `json:"used_gb"`
	TotalGB float64 `json:"total_gb"`
}

// Net: the busiest adapter, in bytes per second.
type Net struct {
	Name      string  `json:"name"`
	DownBytes float64 `json:"down_bytes_s"`
	UpBytes   float64 `json:"up_bytes_s"`
}

// Disk: one fixed drive.
type Disk struct {
	ID      string  `json:"id"`
	UsedPct float64 `json:"used_pct"`
	TotalGB float64 `json:"total_gb"`
}

// Source gives the current reading. The link calls it once per sample.
type Source interface {
	Sample() Sample
}

const gb = 1 << 30

// truncate cuts s to at most n characters, the limits in the protocol.
func truncate(s string, n int) string {
	r := []rune(s)
	if len(r) > n {
		return string(r[:n])
	}
	return s
}

func clamp(v, lo, hi float64) float64 {
	return min(max(v, lo), hi)
}
