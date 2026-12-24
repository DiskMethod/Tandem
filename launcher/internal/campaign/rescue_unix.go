//go:build !windows

package campaign

import (
	"os"
	"os/exec"
	"strconv"
	"strings"
)

func recoveryTool() string {
	for _, tool := range []string{"/usr/bin/zenity", "/usr/bin/kdialog"} {
		if st, e := os.Stat(tool); e == nil && st.Mode().IsRegular() && st.Mode()&0111 != 0 {
			return tool
		}
	}
	return ""
}

func recoveryArgs(tool string, choices []string, prompt string) []string {
	if tool == "/usr/bin/zenity" {
		if len(choices) == 0 {
			return []string{"--entry", "--title", RecoveryTitle, "--width=510", "--text", prompt, "--ok-label=Review"}
		}
		args := []string{"--list", "--title", RecoveryTitle, "--width=760", "--height=340", "--text", coldInstructions,
			"--column=Index", "--column=Recovery points", "--hide-header", "--print-column=1", "--hide-column=1", "--ok-label=Next"}
		for i, c := range choices {
			args = append(args, strconv.Itoa(i+1), c)
		}
		return args
	}
	if len(choices) == 0 {
		return []string{"--title", RecoveryTitle, "--inputbox", prompt, ""}
	}
	args := []string{"--title", RecoveryTitle, "--menu", coldInstructions}
	for i, c := range choices {
		args = append(args, strconv.Itoa(i+1), c)
	}
	return args
}

func recoveryAnswer(choices []string, prompt string) (string, bool, error) {
	tool := recoveryTool()
	if tool == "" {
		return "", false, errNoRecoveryUI
	}
	out, e := exec.Command(tool, recoveryArgs(tool, choices, prompt)...).Output()
	if err, ok := e.(*exec.ExitError); ok && err.ExitCode() == 1 {
		return "", false, nil
	}
	if e != nil {
		return "", false, errNoRecoveryUI
	}
	return strings.TrimSpace(string(out)), true, nil
}

func pickColdPoint(labels []string) (int, error) {
	item, ok, e := recoveryAnswer(labels, "")
	if e != nil || !ok || item == "" {
		return -1, e
	}
	index, e := strconv.Atoi(item)
	if e != nil || index < 1 || index > len(labels) {
		return -1, errNoRecoveryUI
	}
	return index - 1, nil
}

func readColdCode(question string) (string, bool, error) {
	return recoveryAnswer(nil, question)
}
