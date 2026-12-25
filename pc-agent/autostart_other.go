//go:build !windows

package main

import (
	"errors"
	"io"
)

var errNoAutostart = errors.New("autostart is only there on Windows so far")

func autostartOn(io.Writer) error     { return errNoAutostart }
func autostartOff(io.Writer) error    { return errNoAutostart }
func autostartStatus(io.Writer) error { return errNoAutostart }
func autostartLaunch() error          { return errNoAutostart }
func startsAtLogin() bool             { return false }
