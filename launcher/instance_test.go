package main

import (
	"errors"
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

func TestKitLocation(t *testing.T) {
	home := filepath.Join(t.TempDir(), "AC6", "Game", "Tandem")
	for _, ext := range []string{"", ".exe"} {
		start := filepath.Join(home, "Start Tandem"+ext)
		recover := filepath.Join(home, "Tandem Files", "Recover Campaign"+ext)
		if root, helper := kitLocation(start); helper || root != home {
			t.Fatal("wrong launcher location", root)
		}
		if root, helper := kitLocation(recover); !helper || root != home {
			t.Fatal("recovery should use the same game as the launcher", root)
		}
	}
}

func TestOneStartAcrossRestarts(t *testing.T) {
	const child = "TANDEM_TEST_COMPETING_START"
	if root := os.Getenv(child); root != "" {
		if err := startOnce(root, func(string) error {
			return errors.New("second process reached startup")
		}); err != nil {
			t.Fatal(err)
		}
		return
	}
	home, other := t.TempDir(), t.TempDir()
	failed := errors.New("first startup failed")
	var calls int
	run := func(string) error { calls++; return nil }
	err := startOnce(home, func(root string) error {
		calls++
		// Simulate both the first scan and the gap between automatic restarts.
		for range 2 {
			cmd := exec.Command(os.Args[0], "-test.run=^TestOneStartAcrossRestarts$")
			cmd.Env = append(os.Environ(), child+"="+root)
			if out, err := cmd.CombinedOutput(); err != nil {
				t.Fatalf("duplicate: %v: %s", err, out)
			}
		}
		if err := startOnce(other, run); err != nil || calls != 2 {
			t.Fatalf("unrelated folder blocked: %v", err)
		}
		return failed
	})
	if !errors.Is(err, failed) || calls != 2 {
		t.Fatalf("first error lost: %v; calls=%d", err, calls)
	}
	if err := startOnce(home, run); err != nil || calls != 3 {
		t.Fatalf("not released on exit: %v; calls=%d", err, calls)
	}
	if err := startOnce(filepath.Join(home, "missing"), run); err == nil || calls != 3 {
		t.Fatal("a missing installation is not a second click")
	}
}
