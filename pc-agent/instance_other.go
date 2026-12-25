//go:build !windows

package main

func onlyOne(string) (free func(), ok bool) { return func() {}, true }
func doubleClicked() bool                   { return false }
