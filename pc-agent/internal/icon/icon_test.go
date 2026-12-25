package icon

import (
	"bytes"
	"encoding/binary"
	"image/png"
	"testing"
)

func TestTheBlocksAreSharpAndEven(t *testing.T) {
	for _, size := range []int{16, 20, 24, 28, 32, 40, 48, 64, 256} {
		img := Draw(size, Linked)
		col := size - size/4 // through the small blocks
		var runs []int
		for y, was := 0, false; y < size; y++ {
			a := img.NRGBAAt(col, y).A
			if a != 0 && a != 255 {
				t.Errorf("%d: a soft edge at row %d", size, y)
			}
			if a != 0 && !was {
				runs = append(runs, 0)
			}
			if was = a != 0; was {
				runs[len(runs)-1]++
			}
		}
		if len(runs) != 2 || runs[0] != runs[1] {
			t.Errorf("%d: the small blocks are %v high", size, runs)
		}
		if img.NRGBAAt(size/4, size/2) != Linked.Large || img.NRGBAAt(0, 0).A != 0 {
			t.Errorf("%d: the large block or the corner is wrong", size)
		}
	}
}

func TestIconFile(t *testing.T) {
	sizes := []int{16, 256}
	b := ICO(Linked, sizes...)
	if binary.LittleEndian.Uint16(b[4:]) != 2 || b[6] != 16 || b[6+16] != 0 {
		t.Fatalf("wrong head: % x", b[:38])
	}
	for i, size := range sizes {
		e := b[6+16*i:]
		n, at := binary.LittleEndian.Uint32(e[8:]), binary.LittleEndian.Uint32(e[12:])
		img, err := png.Decode(bytes.NewReader(b[at : at+n]))
		if err != nil || img.Bounds().Dx() != size {
			t.Errorf("picture %d: %v", size, err)
		}
	}
}
