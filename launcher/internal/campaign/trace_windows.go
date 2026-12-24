package campaign

import (
	"errors"
	"os"
	"path/filepath"
	"syscall"
)

func lockBusy(err error) bool {
	const sharingViolation = syscall.Errno(32)
	return errors.Is(err, sharingViolation)
}

// A second launcher cannot open the same lock. Windows removes it even if
// the first launcher exits abnormally. Never reuse an existing file.
func lockLaunch(dir string) (*os.File, error) {
	name := filepath.Join(dir, ".tandem-launch.lock")
	path, err := syscall.UTF16PtrFromString(name)
	if err != nil {
		return nil, err
	}
	const deleteOnClose = 0x04000000
	handle, err := syscall.CreateFile(path, syscall.GENERIC_WRITE, 0, nil,
		syscall.CREATE_NEW, syscall.FILE_ATTRIBUTE_NORMAL|deleteOnClose, 0)
	if err != nil {
		return nil, err
	}
	return os.NewFile(uintptr(handle), name), nil
}

// MoveFileW (unlike os.Rename) does not replace an existing destination.
// The active observer also denies delete sharing, so a live trace cannot move.
func archiveTrace(src, dst string) error {
	from, err := syscall.UTF16PtrFromString(src)
	if err != nil {
		return err
	}
	to, err := syscall.UTF16PtrFromString(dst)
	if err != nil {
		return err
	}
	return syscall.MoveFile(from, to)
}
