// Package icon draws the agent's icon, the blocks of the Home page: one large at the left, two small at the right. It is
// drawn for the size asked for, with the edges on whole pixels, so it is sharp at every display scale.
package icon

import (
	"bytes"
	"encoding/binary"
	"image"
	"image/color"
	"image/png"
	"math"
)

// Colors are those of the large block and of the small ones.
type Colors struct{ Large, Small color.NRGBA }

var (
	Linked = Colors{color.NRGBA{0x4C, 0x86, 0xF0, 0xFF}, color.NRGBA{0x7F, 0xAA, 0xF7, 0xFF}}
	Alone  = Colors{color.NRGBA{0x8A, 0x8F, 0x9C, 0xFF}, color.NRGBA{0xA6, 0xAB, 0xB6, 0xFF}} // no link to the display
)

// Draw makes the icon, size pixels wide and high. The shape is laid out on a grid of 16.
func Draw(size int, c Colors) *image.NRGBA {
	img := image.NewNRGBA(image.Rect(0, 0, size, size))
	unit := float64(size) / 16
	px := func(v float64) int { return max(1, int(math.Round(v*unit))) }
	side, top, gap, wide := px(1), px(2), px(2), px(6)
	bottom, right := size-top, size-side
	rowGap := gap
	if (bottom-top-rowGap)%2 != 0 { // both small blocks are equally high
		rowGap++
	}
	high := (bottom - top - rowGap) / 2
	block(img, image.Rect(side, top, side+wide, bottom), 1.6*unit, c.Large)
	block(img, image.Rect(side+wide+gap, top, right, top+high), 1.4*unit, c.Small)
	block(img, image.Rect(side+wide+gap, bottom-high, right, bottom), 1.4*unit, c.Small)
	return img
}

// Dot makes a round dot in the middle of a square, for the menu.
func Dot(size int, c color.NRGBA) *image.NRGBA {
	img := image.NewNRGBA(image.Rect(0, 0, size, size))
	in := size * 3 / 16
	block(img, image.Rect(in, in, size-in, size-in), float64(size-2*in)/2, c)
	return img
}

// block fills a rounded rectangle; only its corners have pixels that are partly covered.
func block(img *image.NRGBA, r image.Rectangle, radius float64, c color.NRGBA) {
	const n = 8 // samples per pixel, each way
	x0, y0, x1, y1 := float64(r.Min.X)+radius, float64(r.Min.Y)+radius, float64(r.Max.X)-radius, float64(r.Max.Y)-radius
	for y := r.Min.Y; y < r.Max.Y; y++ {
		for x := r.Min.X; x < r.Max.X; x++ {
			in := 0
			for i := range n * n {
				sx, sy := float64(x)+(float64(i%n)+.5)/n, float64(y)+(float64(i/n)+.5)/n
				dx, dy := max(x0-sx, sx-x1, 0), max(y0-sy, sy-y1, 0)
				if dx*dx+dy*dy <= radius*radius {
					in++
				}
			}
			px := c
			px.A = uint8(in * int(c.A) / (n * n))
			img.SetNRGBA(x, y, px)
		}
	}
}

// PNG is a picture as Windows takes it for an icon.
func PNG(img image.Image) []byte {
	var b bytes.Buffer
	_ = png.Encode(&b, img) // a buffer does not fail
	return b.Bytes()
}

// ICO is an icon file with one picture per size, 256 at most.
func ICO(c Colors, sizes ...int) []byte {
	var head, body bytes.Buffer
	put := func(v any) { _ = binary.Write(&head, binary.LittleEndian, v) }
	put([]uint16{0, 1, uint16(len(sizes))})
	for _, size := range sizes {
		data := PNG(Draw(size, c))
		put([]uint8{uint8(size), uint8(size), 0, 0}) // 256 is written as 0
		put([]uint16{1, 32})
		put([]uint32{uint32(len(data)), uint32(6 + 16*len(sizes) + body.Len())})
		body.Write(data)
	}
	return append(head.Bytes(), body.Bytes()...)
}
