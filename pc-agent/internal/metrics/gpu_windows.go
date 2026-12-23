package metrics

import (
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

// The NVIDIA driver's own library (NVML), the source of nvidia-smi. It comes with the driver and needs no administrator.
// Graphics cards of other makers are not read.
var (
	nvml            = windows.NewLazySystemDLL("nvml.dll")
	nvmlInit        = nvml.NewProc("nvmlInit_v2")
	nvmlShutdown    = nvml.NewProc("nvmlShutdown")
	nvmlCount       = nvml.NewProc("nvmlDeviceGetCount_v2")
	nvmlByIndex     = nvml.NewProc("nvmlDeviceGetHandleByIndex_v2")
	nvmlName        = nvml.NewProc("nvmlDeviceGetName")
	nvmlUtilization = nvml.NewProc("nvmlDeviceGetUtilizationRates")
	nvmlTemperature = nvml.NewProc("nvmlDeviceGetTemperature")
	nvmlClock       = nvml.NewProc("nvmlDeviceGetClockInfo")
	nvmlMemory      = nvml.NewProc("nvmlDeviceGetMemoryInfo")
)

const (
	nvmlNameLen   = 96
	nvmlTempGPU   = 0 // nvmlTemperatureSensors_t: the chip
	nvmlClockCore = 0 // nvmlClockType_t: graphics
	gpuRetry      = 30 * time.Second
)

// As in nvml.h.
type (
	nvmlRates struct{ gpu, memory uint32 }
	nvmlBytes struct{ total, free, used uint64 }
)

// gpuReader keeps the driver's library open and remembers which card to read.
type gpuReader struct {
	open    bool
	device  uintptr
	name    string
	retryAt time.Time
}

// ok calls p, false when the library has no such function or it reports an error.
func ok(p *windows.LazyProc, args ...uintptr) bool {
	if p.Find() != nil {
		return false
	}
	r, _, _ := p.Call(args...)
	return r == 0
}

// start opens the library and picks the card with the most memory.
func (g *gpuReader) start() bool {
	if !ok(nvmlInit) {
		return false
	}
	var count uint32
	var most uint64
	ok(nvmlCount, uintptr(unsafe.Pointer(&count)))
	g.device = 0
	for i := range count {
		var device uintptr
		var mem nvmlBytes
		if !ok(nvmlByIndex, uintptr(i), uintptr(unsafe.Pointer(&device))) {
			continue
		}
		ok(nvmlMemory, device, uintptr(unsafe.Pointer(&mem)))
		if g.device == 0 || mem.total > most {
			g.device, most = device, mem.total
		}
	}
	if g.device == 0 {
		ok(nvmlShutdown)
		return false
	}
	var name [nvmlNameLen]byte
	g.name = ""
	if ok(nvmlName, g.device, uintptr(unsafe.Pointer(&name[0])), nvmlNameLen) {
		g.name = shortGPUName(windows.ByteSliceToString(name[:]))
	}
	return true
}

// read gives the card's numbers, nil without an NVIDIA card. When the card stops answering, as during a driver update,
// the library is opened again after a while.
func (g *gpuReader) read() *GPU {
	if !g.open {
		if time.Now().Before(g.retryAt) {
			return nil
		}
		g.retryAt = time.Now().Add(gpuRetry)
		if g.open = g.start(); !g.open {
			return nil
		}
	}
	out := &GPU{Name: g.name}
	any := false
	var rates nvmlRates
	if ok(nvmlUtilization, g.device, uintptr(unsafe.Pointer(&rates))) {
		out.Load, any = ptr(clamp(float64(rates.gpu), 0, 100)), true
	}
	var v uint32
	if ok(nvmlTemperature, g.device, nvmlTempGPU, uintptr(unsafe.Pointer(&v))) && v <= 150 {
		out.Temp, any = ptr(float64(v)), true
	}
	if ok(nvmlClock, g.device, nvmlClockCore, uintptr(unsafe.Pointer(&v))) && v <= 10000 {
		out.ClockGHz, any = ptr(float64(v)/1000), true
	}
	var mem nvmlBytes
	if ok(nvmlMemory, g.device, uintptr(unsafe.Pointer(&mem))) && mem.total > 0 {
		out.VRAMUsedGB, out.VRAMTotalGB = ptr(float64(min(mem.used, mem.total))/gb), ptr(float64(mem.total)/gb)
		any = true
	}
	if !any {
		ok(nvmlShutdown)
		g.open = false
		g.retryAt = time.Now().Add(gpuRetry)
		return nil
	}
	return out
}
