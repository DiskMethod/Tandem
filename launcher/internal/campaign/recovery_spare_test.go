package campaign

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestColdSpare(t *testing.T) {
	if testing.Short() {
		t.Skip("full-size emergency backup index tests")
	}
	for _, issue := range []string{"missing", "corrupt", "interrupted", "both damaged", "live replacement", "wrong owner"} {
		t.Run(issue, func(t *testing.T) {
			d := sampleDuo(t)
			d.side[0].base.size = saveSize
			d.side[0].ctrl.store.size = saveSize
			if e := os.WriteFile(filepath.Join(d.side[0].base.account, save), fixtureSave(65), 0600); e != nil {
				t.Fatal(e)
			}
			id := d.common(t, 1)
			a, b := d.side[0], d.side[1]
			s := a.ctrl.store
			savePilot(t, s, 0, 2)
			target := a.ctrl.db.Points[0]
			code := b.ctrl.db.Points[0].Check.display()
			root := filepath.Dir(s.account)
			index := filepath.Join(s.home, recoverHistory)
			spare := filepath.Join(s.home, recoverSpare)
			closed := func() bool { return false }
			if issue == "interrupted" {
				if err := s.authorize(target, closed); err != nil {
					t.Fatal(err)
				}
			}
			if issue == "missing" {
				if e := os.Remove(index); e != nil {
					t.Fatal(e)
				}
			} else {
				makeFile(t, index, "bad list")
			}
			if _, e := s.read(); e == nil {
				t.Fatal("live path must not silently repair")
			}
			if issue == "interrupted" {
				if e := a.base.repair(closed); e != nil {
					t.Fatal(e)
				}
				if digest, err := s.currentMember(0); err != nil || digest != target.Files.Main {
					t.Fatal("resume failed")
				}
				return
			}
			if issue == "both damaged" || issue == "wrong owner" {
				if issue == "both damaged" {
					makeFile(t, spare, "bad")
				} else {
					if e := writeData(spare, b.ctrl.db); e != nil {
						t.Fatal(e)
					}
				}
				items, e := coldCandidates(root)
				if !errors.Is(e, errNoSharedPoints) || len(items) != 0 {
					t.Fatal("untrusted fallback")
				}
				return
			}
			items, e := coldCandidates(root)
			if e != nil || len(items) != 1 || !items[0].spare || items[0].point.ID != id {
				t.Fatal("missing cold fallback", e)
			}
			done, allow := false, false
			ui := coldUI{
				choose: func([]string) (int, error) { return 0, nil },
				code:   func(string) (string, bool, error) { return code, true, nil },
				confirm: func(text string) bool {
					if !strings.Contains(text, "list") {
						t.Fatal("list restoration undisclosed")
					}
					if allow && issue == "live replacement" {
						if e := writeData(index, a.ctrl.db); e != nil {
							t.Fatal(e)
						}
					}
					return allow
				},
				done: func(string) { done = true },
			}
			if e = runColdRecovery(root, closed, ui); e != nil || done {
				t.Fatal("decline changed files", e)
			}
			if _, e = s.read(); e == nil || saveText(t, s, save) != "pilot-0/m-002" {
				t.Fatal("decline rebuilt list")
			}
			allow = true
			e = runColdRecovery(root, closed, ui)
			if issue == "live replacement" {
				if e == nil || done || saveText(t, s, save) != "pilot-0/m-002" {
					t.Fatal("overwrote new list")
				}
				return
			}
			digest, err := s.currentMember(0)
			if e != nil || !done || err != nil || digest != target.Files.Main {
				t.Fatal("recovery failed", e)
			}
			current, e := s.read()
			if e != nil || current.Recheck == nil || *current.Recheck != id || !s.verifyBefore(current.Before[0]) {
				t.Fatal("lost before image or recheck", e)
			}
			if issue == "corrupt" {
				old, e := filepath.Glob(filepath.Join(s.home, "points-damaged-*.json"))
				if e != nil || len(old) != 1 {
					t.Fatal("missing old list")
				}
				raw, e := os.ReadFile(old[0])
				if e != nil || string(raw) != "bad list" {
					t.Fatal("lost damaged bytes")
				}
			}
		})
	}
}
