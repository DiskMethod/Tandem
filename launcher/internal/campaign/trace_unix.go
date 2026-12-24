//go:build !windows

package campaign

import (
	"errors"
	"os"
	"syscall"
)

func lockBusy(err error) bool { return errors.Is(err, syscall.EWOULDBLOCK) }

// A nonblocking directory lock lasts until the launcher closes the handle.
func lockLaunch(dir string) (*os.File, error) {
	f, err := os.Open(dir)
	if err != nil {
		return nil, err
	}
	if err := syscall.Flock(int(f.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); err != nil {
		f.Close()
		return nil, err
	}
	return f, nil
}

func archiveTrace(src, dst string) error {
	// Link refuses collisions. Keep the original if the archive cannot be made.
	if err := os.Link(src, dst); err != nil {
		return err
	}
	return os.Remove(src)
}
