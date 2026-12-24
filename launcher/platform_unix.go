//go:build !windows

package main

import (
	"errors"
	"os"
	"os/exec"
	"syscall"
)

func claimStart(home string) (func(), error) {
	dir, err := os.Open(home)
	if err != nil {
		return nil, err
	}
	if err := syscall.Flock(int(dir.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); err != nil {
		dir.Close()
		if errors.Is(err, syscall.EWOULDBLOCK) {
			return nil, nil
		}
		return nil, err
	}
	return func() { dir.Close() }, nil
}

func platformOptions(*exec.Cmd) {}

func notify(title, text string) {
	if _, e := os.Stat("/usr/bin/kdialog"); e == nil {
		_ = exec.Command("/usr/bin/kdialog", "--title", title, "--error", text).Run()
	} else if _, e = os.Stat("/usr/bin/zenity"); e == nil {
		_ = exec.Command("/usr/bin/zenity", "--error", "--no-markup", "--title", title, "--text", text).Run()
	}
}
