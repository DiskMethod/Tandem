package campaign

import (
	"strings"
	"syscall"
	"unsafe"
)

func recoveryDialog(text string, flags uintptr) uintptr {
	title, _ := syscall.UTF16PtrFromString(RecoveryTitle)
	body, _ := syscall.UTF16PtrFromString(text)
	result, _, _ := syscall.NewLazyDLL("user32.dll").NewProc("MessageBoxW").Call(0, uintptr(unsafe.Pointer(body)), uintptr(unsafe.Pointer(title)), flags)
	return result
}

func confirmRecovery(text string) bool {
	// MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING; only IDYES consents.
	return recoveryDialog(text, 0x134) == 6
}

func recoveryNotice(text string) { recoveryDialog(text, 0x40) }
func gameOpen() bool {
	snap, e := syscall.CreateToolhelp32Snapshot(syscall.TH32CS_SNAPPROCESS, 0)
	if e != nil {
		return true
	}
	defer syscall.CloseHandle(snap)
	var p syscall.ProcessEntry32
	p.Size = uint32(unsafe.Sizeof(p))
	err := syscall.Process32First(snap, &p)
	for ; err == nil; err = syscall.Process32Next(snap, &p) {
		if strings.EqualFold(syscall.UTF16ToString(p.ExeFile[:]), "armoredcore6.exe") {
			return true
		}
	}
	return err != syscall.ERROR_NO_MORE_FILES
}
