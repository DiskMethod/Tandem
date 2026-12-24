//go:build !windows

package campaign

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

func confirmRecovery(text string) bool {
	if _, e := os.Stat("/usr/bin/zenity"); e == nil {
		return exec.Command("/usr/bin/zenity", "--question", "--default-cancel", "--no-markup", "--title", RecoveryTitle, "--text", text).Run() == nil
	}
	if _, e := os.Stat("/usr/bin/kdialog"); e == nil {
		return exec.Command("/usr/bin/kdialog", "--title", RecoveryTitle, "--warningyesno", text).Run() == nil
	}
	return false
}

func recoveryNotice(text string) {
	if _, e := os.Stat("/usr/bin/kdialog"); e == nil {
		_ = exec.Command("/usr/bin/kdialog", "--title", RecoveryTitle, "--msgbox", text).Run()
	} else {
		_ = exec.Command("/usr/bin/zenity", "--info", "--no-markup", "--title", RecoveryTitle, "--text", text).Run()
	}
}

func gameOpen() bool {
	// /proc/comm can only hold 15 bytes; do not inspect command lines.
	procs, _ := filepath.Glob("/proc/[0-9]*/comm")
	if len(procs) == 0 {
		return true
	}
	for _, f := range procs {
		buf, e := os.ReadFile(f)
		if e != nil {
			continue
		}
		switch strings.ToLower(strings.TrimSpace(string(buf))) {
		case "armoredcore6.exe", "armoredcore6.ex":
			return true
		}
	}
	return false
}
