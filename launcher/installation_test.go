package main

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func makeFile(t *testing.T, name, contents string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(name), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(name, []byte(contents), 0600); err != nil {
		t.Fatal(err)
	}
}

func TestExactFile(t *testing.T) {
	f := filepath.Join(t.TempDir(), "player")
	makeFile(t, f, "first")
	h := sha256.Sum256([]byte("first"))
	want := hex.EncodeToString(h[:])
	if err := checkFile(f, want); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(f, f+".alias"); err == nil && checkFile(f+".alias", want) == nil {
		t.Fatal("accepted symlink")
	}
	makeFile(t, f, "other")
	if checkFile(f, want) == nil {
		t.Fatal("accepted modified kit")
	}
}

func TestIncompleteKit(t *testing.T) {
	old := moduleSHA
	defer func() { moduleSHA = old }()
	for _, s := range []string{"", "D", "dd", strings.Repeat("0", 64)} {
		moduleSHA = s
		if _, err := preflight(t.TempDir(), "windows"); err == nil {
			t.Fatal("accepted unsupported kit")
		}
	}
}

func TestLoaderErrorDoesNotExposePaths(t *testing.T) {
	var o loaderOutput
	o.Write([]byte("sensitive file"))
	o.Write([]byte(strings.Repeat("A", 19000)))
	o.Write([]byte("PROTON RUNTIME error; SECRET"))
	if len(o.tail) != 16384 || !strings.Contains(o.explain(), "Proton") || strings.Contains(o.explain(), "SECRET") {
		t.Fatal("loader output escaped or was not classified")
	}
}

func TestContentMapSpan(t *testing.T) {
	dir := t.TempDir()
	path := filepath.Join(dir, "test.bin")
	if err := os.WriteFile(path, make([]byte, mapLength+5), 0600); err != nil {
		t.Fatal(err)
	}
	for _, pos := range []int64{-1, 0, 5, 6, mapStart} {
		if checkMapSpan(path, pos) == nil {
			t.Fatal("unapproved maps accepted", pos)
		}
	}
}

func TestMatchingProfile(t *testing.T) {
	for path, sum := range map[string]string{"tandem.me3": profileSHA, "tandem-armoury.me3": armouryProfileSHA, "tandem-inferno.me3": infernoProfileSHA} {
		if err := checkFile(path, sum); err != nil {
			t.Fatal(err)
		}
	}
}

func TestPartialLauncherUpdate(t *testing.T) {
	root := t.TempDir()
	second := filepath.Join(root, "Tandem Files", "Recover Campaign.exe")
	makeFile(t, filepath.Join(root, "Start Tandem.exe"), "one")
	if checkLaunchers(root, "windows") == nil {
		t.Fatal("missing recovery file accepted")
	}
	makeFile(t, second, "two")
	if checkLaunchers(root, "windows") == nil {
		t.Fatal("wrong version accepted")
	}
	makeFile(t, second, "one")
	if err := checkLaunchers(root, "windows"); err != nil {
		t.Fatal(err)
	}
}

func TestMissingModuleReportedBeforeLoader(t *testing.T) {
	for _, system := range []string{"windows", "linux"} {
		t.Run(system, func(t *testing.T) {
			root := t.TempDir()
			p := launchPlan{home: root, support: filepath.Join(root, "Tandem Files")}
			if err := os.MkdirAll(filepath.Join(p.support, "bin", "win64"), 0700); err != nil {
				t.Fatal(err)
			}
			if err := p.checkKit(system); err == nil || !strings.Contains(err.Error(), "tandem.dll") {
				t.Fatal("unexpected first error", err)
			}
			if _, err := os.Stat(filepath.Join(root, "Reports")); !os.IsNotExist(err) {
				t.Fatal("installation check modified reports")
			}
		})
	}
}
