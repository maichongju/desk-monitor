//go:build !windows

package metrics

// gpuReader: the graphics card is read on Windows only so far.
type gpuReader struct{}

func (*gpuReader) read() *GPU { return nil }
