package main

import (
	"crypto/sha256"
	"fmt"
	"os/exec"
	"strings"
	"syscall"
	"unsafe"
)

// Existence, not thread ownership: keep the handle open only for this
// process. Even an unexpected exit leaves no stale "running" file.
func claimStart(home string) (func(), error) {
	key := sha256.Sum256([]byte(strings.ToLower(home)))
	name, err := syscall.UTF16PtrFromString(fmt.Sprintf(`Local\Tandem.Start.%x`, key))
	if err != nil {
		return nil, err
	}
	create := syscall.NewLazyDLL("kernel32.dll").NewProc("CreateMutexW")
	h, _, code := create.Call(0, 0, uintptr(unsafe.Pointer(name)))
	if h == 0 {
		return nil, code
	}
	release := func() { syscall.CloseHandle(syscall.Handle(h)) }
	if code == syscall.ERROR_ALREADY_EXISTS {
		release()
		return nil, nil
	}
	return release, nil
}

func platformOptions(cmd *exec.Cmd) { cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true} }

func notify(title, text string) {
	caption, _ := syscall.UTF16PtrFromString(title)
	body, _ := syscall.UTF16PtrFromString(text)
	_, _, _ = syscall.NewLazyDLL("user32.dll").NewProc("MessageBoxW").Call(0, uintptr(unsafe.Pointer(body)), uintptr(unsafe.Pointer(caption)), 0x10)
}
