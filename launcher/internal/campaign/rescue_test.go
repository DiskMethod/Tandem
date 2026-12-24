package campaign

import (
	"bytes"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

func TestColdRootUsesOnlyTheSelectedGame(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("Windows profiles are in the user config directory")
	}
	base, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	t.Setenv("XDG_DATA_HOME", base)
	t.Setenv("HOME", base)
	game := filepath.Join(base, "External library", "steamapps")
	home := filepath.Join(game, "common", "AC6", "Game", "Tandem")
	if err := os.MkdirAll(home, 0700); err != nil {
		t.Fatal(err)
	}
	// A second installation is complete. The one being recovered
	// has no game executable, app manifest, or working Proton tool.
	primary := filepath.Join(base, "Steam", "steamapps")
	makeFile(t, filepath.Join(primary, "common", "AC6", "Game", "armoredcore6.exe"), "other")
	profile := filepath.Join("compatdata", "1888160", "pfx", "drive_c", "users", "steamuser", "AppData", "Roaming", "ArmoredCore6")
	for _, apps := range []string{primary, game} {
		makeFile(t, filepath.Join(apps, profile, "marker"), "local")
	}
	if got, err := coldRoot(home); err != nil || got != filepath.Join(game, profile) {
		t.Fatalf("unexpected recovery location %q: %v", got, err)
	}
	if _, err := coldRoot(filepath.Dir(home)); err == nil {
		t.Fatal("incorrect layout fell back to a different installation")
	}
}

func TestColdMatching(t *testing.T) {
	book := testProgress(4)
	for i := 0; i < 64; i++ {
		l, e := newCheck(true)
		if e != nil {
			t.Fatal(e)
		}
		r, e := newCheck(false)
		if e != nil {
			t.Fatal(e)
		}
		l.Other = r.salt()
		r.Other = l.salt()
		if l.receipt(book) != r.receipt(book) || l.receipt(book).empty() || !l.matches(r.display()) || !r.matches(l.display()) || l.matches(l.display()) || r.matches(r.display()) {
			t.Fatal("independent human codes")
		}
		for _, bad := range []string{"", "1000000", "00000000", "4433x1122", "12\n123456", "0000-0000", "a       ", "+9000000", fmt.Sprint(r.Mine + 1)} {
			if l.matches(bad) {
				t.Fatal("bad confirmation")
			}
		}
		f := recoveryPoint{ID: l.receipt(book), Book: book, Created: 1, Check: l, Files: pairDigest{Main: stamp(nil)}}
		if !f.valid() {
			t.Fatal("receipt refused")
		}
		f.Check.Other[5] ^= 1
		if f.valid() || f.Check.matches(r.display()) {
			t.Fatal("foreign pairing")
		}
		f.Check = l
		f.Book.Cycle = 2
		if f.valid() {
			t.Fatal("wrong playthrough")
		}
	}
	if !IsRecoveryEntry(filepath.Join("Tandem Files", "Recover Campaign.exe")) ||
		!IsRecoveryEntry(filepath.Join("Tandem Files", "Recover Campaign")) ||
		IsRecoveryEntry(filepath.Join("Tandem Files", "Start Tandem.exe")) || IsRecoveryEntry("Recover Campaign") {
		t.Fatal("wrong launcher behavior")
	}
}

func TestColdBeforeImage(t *testing.T) {
	for _, what := range []string{"short", "empty", "large", "missing", ".bak only", "switch after approval"} {
		t.Run(what, func(t *testing.T) {
			d := sampleDuo(t)
			for i := range d.side {
				d.move(t, i, 2)
			}
			d.common(t, 1)
			x := &d.side[0]
			s := x.ctrl.store
			p := x.ctrl.db.Points[0]
			file := filepath.Join(s.account, save)
			old := "short"
			switch what {
			case "empty":
				old = ""
			case "large":
				old = strings.Repeat("damaged", 50000)
			case "missing", ".bak only":
				if e := os.Remove(file); e != nil {
					t.Fatal(e)
				}
			}
			if what != "missing" && what != ".bak only" {
				makeFile(t, file, old)
			}
			if what == "missing" {
				if e := os.Remove(file + ".bak"); e != nil {
					t.Fatal(e)
				}
			} else {
				makeFile(t, file+".bak", "bad")
			}
			closed := func() bool { return false }
			if e := s.authorize(p, closed); e != nil {
				t.Fatal(e)
			}
			db, e := s.read()
			if e != nil || len(db.Before) != 1 || !s.verifyBefore(db.Before[0]) {
				t.Fatal("missing original", e)
			}
			before := db.Before[0]
			if what == "missing" || what == ".bak only" {
				if before.Main != "" {
					t.Fatal("absent file represented as empty")
				}
			} else if before.Main != stamp([]byte(old)) {
				t.Fatal("did not keep damaged data")
			}
			if (before.Backup == "") != (what == "missing") {
				t.Fatal("incorrect backup presence")
			}
			if what == "switch after approval" {
				makeFile(t, file, "different data")
				if x.base.repair(closed) == nil || saveText(t, s, save) != "different data" {
					t.Fatal("clobbered new file")
				}
				return
			}
			// Simulate an interruption after the .bak replacement.
			makeFile(t, file+".bak", "pilot-0/b-001")
			if e := x.base.repair(closed); e != nil {
				t.Fatal("restart", e)
			}
			if saveText(t, s, save) != "pilot-0/m-002" || saveText(t, s, save+".bak") != "pilot-0/b-001" ||
				!s.verifyBefore(before) {
				t.Fatal("wrong recovery")
			}
		})
	}
}

func TestColdEmergencyFullSize(t *testing.T) {
	if testing.Short() {
		t.Skip("full AC6 file sizes")
	}
	d := sampleDuo(t)
	closed := func() bool { return false }
	for i := range d.side {
		x := &d.side[i]
		x.base.size = saveSize
		x.ctrl.store.size = saveSize
		x.q.Flags |= storyList
		f := filepath.Join(x.ctrl.store.account, save)
		if e := os.WriteFile(f, fixtureSave(byte(51+i)), 0600); e != nil {
			t.Fatal(e)
		}
		if e := os.WriteFile(f+".bak", fixtureSave(byte(71+i)), 0600); e != nil {
			t.Fatal(e)
		}
	}
	id := d.common(t, 1)
	for i := range d.side {
		x := &d.side[i]
		s := x.ctrl.store
		f := filepath.Join(s.account, save)
		makeFile(t, f, "truncated co-op file")
		if e := os.Remove(f + ".bak"); e != nil {
			t.Fatal(e)
		}
		root := filepath.Dir(s.account)
		offered, e := coldCandidates(root)
		if e != nil || len(offered) != 1 || offered[0].point.ID != id {
			t.Fatal("previous point absent", e)
		}
		if history, e := s.read(); e != nil || history.Listed == nil || *history.Listed != id {
			t.Fatal("mission list confirmation missing from history", e)
		}
		wantCode := d.side[1-i].ctrl.db.Points[0].Check.display()
		own := offered[0].point.Check.display()
		accepted := false
		done := false
		entry := own
		req := coldUI{
			choose: func(labels []string) (int, error) {
				if len(labels) != 1 || !strings.Contains(labels[0], strings.ToUpper(id.code())) || strings.Contains(labels[0], own) || strings.Contains(labels[0], wantCode) {
					t.Fatal("choice label")
				}
				return 0, nil
			},
			code: func(question string) (string, bool, error) {
				if !strings.Contains(question, own) || strings.Contains(question, wantCode) {
					t.Fatal("displayed both codes")
				}
				return entry, true, nil
			},
			confirm: func(q string) bool {
				if !strings.Contains(q, strings.ToUpper(id.code())) || !strings.Contains(q, "purchases") ||
					!strings.Contains(q, "copy") || strings.Contains(q, " / ") {
					t.Fatal("unexpected recovery confirmation", q)
				}
				return accepted
			},
			done: func(string) { done = true },
		}
		if e := runColdRecovery(root, func() bool { return true }, req); !errors.Is(e, errRunning) {
			t.Fatal("allowed live recovery")
		}
		if e := runColdRecovery(root, closed, req); !errors.Is(e, errWrongPartnerCode) {
			t.Fatal("accepted own code", e)
		}
		entry = wantCode
		if e := runColdRecovery(root, closed, req); e != nil || done || saveText(t, s, save) != "truncated co-op file" {
			t.Fatal("decline changed file", e)
		}
		accepted = true
		if e := runColdRecovery(root, closed, req); e != nil || !done {
			t.Fatal("cold restore", e)
		}
		for j, name := range recoveryNames {
			p, e := os.ReadFile(filepath.Join(s.account, name))
			if e != nil || !bytes.Equal(p, fixtureSave(byte(51+i+20*j))) {
				t.Fatal("wrong pilot file")
			}
		}
		if saveText(t, s, "AC60000.sl2") != "retail untouched" {
			t.Fatal("changed sentinel")
		}
		db, e := s.read()
		if e != nil || len(db.Before) != 1 || db.Before[0].Main != stamp([]byte("truncated co-op file")) || db.Recheck == nil || *db.Recheck != id {
			t.Fatal("rescue didn't retain original or require a subsequent readback", e)
		}
		makeFile(t, filepath.Join(s.home, filenameFor(offered[0].point.Files.Backup)), "bad snapshot")
		if _, e := coldCandidates(root); !errors.Is(e, errNoSharedPoints) {
			t.Fatal("offered damaged point")
		}
	}
	t.Log("PASS: offline code pair, wrong self-code, cold decline, two personally restored 30,819,552-byte saves, missing .bak recovered, damaged history not offered")
}
