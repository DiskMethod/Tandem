package main

import (
	"bytes"
	"strings"
)

// Keep only a short tail in memory. Output can contain paths and environment
// variables, so log and display only recognized categories, never raw stderr.
type loaderOutput struct{ tail []byte }

func (out *loaderOutput) Write(p []byte) (int, error) {
	const max = 16384
	n := len(p)
	if n >= max {
		out.tail = append(out.tail[:0], p[n-max:]...)
	} else {
		if drop := len(out.tail) + n - max; drop > 0 {
			out.tail = out.tail[drop:]
		}
		out.tail = append(out.tail, p...)
	}
	return n, nil
}

func (out *loaderOutput) explain() string {
	msg := string(bytes.ToLower(out.tail))
	switch {
	case strings.Contains(msg, "compattoolmapping"):
		return "Steam has no readable Proton mapping for AC6."
	case strings.Contains(msg, "proton runtime"), strings.Contains(msg, "compat tool"), strings.Contains(msg, "toolmanifest"):
		return "Steam could not find AC6’s Proton runtime. Check Compatibility in Steam."
	case strings.Contains(msg, "couldn't find a valid steam"), strings.Contains(msg, "no game installation"), strings.Contains(msg, "steam directory"):
		return "The loader could not locate Steam or AC6."
	case strings.Contains(msg, "permission denied"), strings.Contains(msg, "access is denied"):
		return "The loader was denied file access. Check that Tandem is in a writable folder."
	case strings.Contains(msg, "profile") && strings.Contains(msg, "failed parsing"):
		return "The loader could not read the local mod profile."
	case strings.Contains(msg, "no such file or directory"):
		return "A required loader or game file could not be found."
	}
	return "The loader stopped unexpectedly. Make sure Steam is open and AC6 is closed."
}
