package steamlocate

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"syscall"
)

func clientRoots() []string {
	roots := []string{
		regPath(syscall.HKEY_CURRENT_USER, "SteamPath", 0),
		regPath(syscall.HKEY_LOCAL_MACHINE, "InstallPath", syscall.KEY_WOW64_32KEY),
		regPath(syscall.HKEY_LOCAL_MACHINE, "InstallPath", syscall.KEY_WOW64_64KEY),
	}
	for _, name := range []string{"ProgramFiles(x86)", "ProgramFiles", "ProgramW6432"} {
		if dir := os.Getenv(name); dir != "" {
			roots = append(roots, filepath.Join(dir, "Steam"))
		}
	}
	return roots
}

// Query only the two Steam directory values. No shell or registry enumeration.
func regPath(hive syscall.Handle, name string, view uint32) string {
	subkey, _ := syscall.UTF16PtrFromString(`Software\Valve\Steam`)
	value, _ := syscall.UTF16PtrFromString(name)
	var key syscall.Handle
	if syscall.RegOpenKeyEx(hive, subkey, 0, syscall.KEY_QUERY_VALUE|view, &key) != nil {
		return ""
	}
	defer syscall.RegCloseKey(key)
	var typ, size uint32
	if syscall.RegQueryValueEx(key, value, nil, &typ, nil, &size) != nil || typ != syscall.REG_SZ || size < 2 || size > 65536 {
		return ""
	}
	buf := make([]byte, size)
	if syscall.RegQueryValueEx(key, value, nil, &typ, &buf[0], &size) != nil || typ != syscall.REG_SZ || size%2 != 0 {
		return ""
	}
	chars := make([]uint16, size/2)
	for i := range chars {
		chars[i] = binary.LittleEndian.Uint16(buf[2*i:])
	}
	return syscall.UTF16ToString(chars)
}
