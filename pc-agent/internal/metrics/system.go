package metrics

import (
	"slices"
	"strings"
	"time"

	"github.com/shirou/gopsutil/v4/cpu"
	"github.com/shirou/gopsutil/v4/disk"
	"github.com/shirou/gopsutil/v4/mem"
	psnet "github.com/shirou/gopsutil/v4/net"
)

const (
	maxDisks    = 8
	maxDiskID   = 7
	maxNetName  = 23
	minNetSpan  = 200 * time.Millisecond // shorter than this the byte counters give noisy rates
	counterRoom = 1 << 62
)

// System reads the real machine through gopsutil, the same way on Windows, Linux and macOS.
type System struct {
	prev   map[string]psnet.IOCountersStat
	prevAt time.Time
	gpu    gpuReader
}

func NewSystem() *System {
	s := &System{}
	cpu.Percent(0, false) // the first call only sets the baseline the next one is measured against
	s.prev, s.prevAt = netCounters(), time.Now()
	return s
}

func (s *System) Sample() Sample {
	var out Sample
	if p, err := cpu.Percent(0, false); err == nil && len(p) == 1 {
		out.CPU = &CPU{Load: clamp(p[0], 0, 100)}
	}
	if v, err := mem.VirtualMemory(); err == nil && v.Total > 0 {
		out.RAM = &RAM{UsedGB: float64(min(v.Used, v.Total)) / gb, TotalGB: float64(v.Total) / gb}
	}
	out.GPU = s.gpu.read()
	out.Net = s.network()
	out.Disks = disks()
	return out
}

// netCounters returns the byte counters of every adapter that is not a loopback.
func netCounters() map[string]psnet.IOCountersStat {
	all, err := psnet.IOCounters(true)
	if err != nil {
		return nil
	}
	m := make(map[string]psnet.IOCountersStat, len(all))
	for _, c := range all {
		lower := strings.ToLower(c.Name)
		if lower == "lo" || strings.Contains(lower, "loopback") {
			continue
		}
		m[c.Name] = c
	}
	return m
}

// network reports the rates of the main adapter since the last call. nil when there is nothing to compare.
func (s *System) network() *Net {
	now := time.Now()
	cur := netCounters()
	span := now.Sub(s.prevAt)
	prev := s.prev
	if span < minNetSpan {
		return nil // keep the old baseline: the next call measures over a longer span
	}
	s.prev, s.prevAt = cur, now

	// The main adapter is the one that has carried the most bytes since boot. Picking by the latest traffic instead
	// would jump to a VPN or virtual adapter during every quiet moment.
	var main string
	var mostEver float64
	for name, c := range cur {
		if _, ok := prev[name]; !ok {
			continue
		}
		if ever := float64(c.BytesRecv) + float64(c.BytesSent); main == "" || ever > mostEver {
			main, mostEver = name, ever
		}
	}
	if main == "" {
		return nil
	}
	secs := span.Seconds()
	down := delta(cur[main].BytesRecv, prev[main].BytesRecv)
	up := delta(cur[main].BytesSent, prev[main].BytesSent)
	return &Net{Name: truncate(main, maxNetName), DownBytes: clamp(down/secs, 0, 1e10), UpBytes: clamp(up/secs, 0, 1e10)}
}

// delta is the growth of a counter; a counter that went backwards (adapter reset) counts as no traffic.
func delta(cur, prev uint64) float64 {
	if cur < prev || cur-prev > counterRoom {
		return 0
	}
	return float64(cur - prev)
}

// disks lists the fixed drives, sorted by id, at most maxDisks.
func disks() []Disk {
	parts, err := disk.Partitions(false)
	if err != nil {
		return nil
	}
	var out []Disk
	for _, p := range parts {
		id := p.Mountpoint
		if id == "" || !isFixedDrive(id) {
			continue // card-reader slots with no card, USB sticks, optical drives, network drives
		}
		if len(id) > maxDiskID || slices.ContainsFunc(out, func(d Disk) bool { return d.ID == id }) {
			continue // the protocol's id is short (a drive letter); long Unix mount paths are left out for now
		}
		u, err := disk.Usage(p.Mountpoint)
		if err != nil || u.Total == 0 {
			continue
		}
		out = append(out, Disk{ID: id, UsedPct: clamp(u.UsedPercent, 0, 100), TotalGB: float64(u.Total) / gb})
	}
	slices.SortFunc(out, func(a, b Disk) int { return strings.Compare(a.ID, b.ID) })
	if len(out) > maxDisks {
		out = out[:maxDisks]
	}
	return out
}
