package campaign

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"testing"
	"time"
)

// A forced exit leaves both kinds of replies on disk. The next session
// starts with a different identity and cannot inherit a restore decision.
func TestInterruptedWorkerRestart(t *testing.T) {
	support, profiles := t.TempDir(), t.TempDir()
	previous := pointID{1, 2, 3}
	// Both requests would be valid if the same pilots opened the same
	// campaign. Only their session should disqualify them.
	vote := pointRequest{
		Magic: pointsMagic, Session: previous, Serial: 1, Room: 7,
		Owner: [32]byte{8}, Partner: [32]byte{9}, Campaign: pointID{10},
		Flags: atRest, Command: 1, Action: pointVote, Target: pointID{42},
	}
	list := libraryRequest{Magic: libraryMagic, Session: previous, Serial: 1, Op: lcList, Owner: vote.Owner}
	if !vote.valid(previous) || !list.valid(previous) {
		t.Fatal("invalid previous session fixture")
	}
	leftovers := map[string]any{
		recoveryBeacon:   previous,
		recoveryRequest:  vote,
		recoveryResponse: pointResponse{Magic: pointsMagic, Session: previous, Serial: 1, Code: pointsExit},
		libraryInbox:     list,
		libraryOutbox:    libraryResponse{Magic: libraryMagic, Session: previous, Serial: 1},
	}
	for name, value := range leftovers {
		data, err := binary.Append(nil, binary.LittleEndian, value)
		if err != nil {
			t.Fatal(err)
		}
		makeFile(t, filepath.Join(support, name), string(data))
	}
	worker, err := startSaveWorker(support, profiles, nil)
	if err != nil {
		t.Fatal(err)
	}
	permit := worker.finish()
	if worker.failed || permit != nil || worker.key == previous || worker.key.empty() || exists(filepath.Join(support, recoveryBeacon)) {
		t.Fatal("previous session remained active after restart")
	}
	// Exercise both polls deterministically after the goroutine has joined.
	worker.library.selected, worker.library.bound = vote.Campaign, vote.Campaign
	for _, name := range []string{recoveryRequest, libraryInbox} {
		if !exists(filepath.Join(support, name)) {
			t.Fatalf("previous session input %s was unexpectedly removed", name)
		}
	}
	worker.libraryPoll()
	worker.poll()
	if worker.serial != 0 || worker.library.serial != 0 || worker.controller.permit != nil {
		t.Fatal("accepted a request from the interrupted session")
	}
	if entries, err := os.ReadDir(profiles); err != nil || len(entries) != 0 {
		t.Fatal("unexpected profile changes", err)
	}
}

// The rollback offer cannot survive a launcher worker fault. No crash
// text, file name or session ID is recorded; the parent keeps the log.
func TestRecoveryWorkerStopsClosed(t *testing.T) {
	file := filepath.Join(t.TempDir(), "service.ndjson")
	f, e := os.OpenFile(file, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0600)
	if e != nil {
		t.Fatal(e)
	}
	defer f.Close()
	b := saveWorker{log: &report{file: f, start: time.Now()}}
	permit := &restorePermit{}
	b.controller.permit = permit
	worker := func(fault bool) {
		defer b.failClosed()
		if fault {
			panic("secret test panic text")
		}
	}
	worker(false)
	if b.controller.permit != permit {
		t.Fatal("normal exit dropped a valid permit")
	}
	worker(true)
	if b.controller.permit != nil {
		t.Fatal("fault left a stale permit")
	}
	session := campaignSession{running: func() bool { return false }}
	if err := session.afterGame(b.log, &b, nil, nil); !errors.Is(err, errWorkerStopped) {
		t.Fatalf("worker failure lost on clean loader exit: %v", err)
	}
	b.log.log("launch.exit", 0)
	if e = f.Close(); e != nil {
		t.Fatal(e)
	}
	data, e := os.ReadFile(file)
	if e != nil || bytes.Contains(data, []byte("secret")) {
		t.Fatal("unsafe failure report")
	}
	lines := bytes.Split(bytes.TrimSpace(data), []byte{'\n'})
	if len(lines) != 2 {
		t.Fatal("missing worker/parent record")
	}
	for i, want := range []string{"recovery.stopped", "launch.exit"} {
		var r stepRecord
		if json.Unmarshal(lines[i], &r) != nil || r.Name != want || r.Code != 1-i {
			t.Fatal("bad failure record")
		}
	}
}

func TestMissingCampaignDoesNotReportExitBackup(t *testing.T) {
	home := t.TempDir()
	out, err := openReport(home, home)
	if err != nil {
		t.Fatal(err)
	}
	b := saveWorker{log: out}
	b.library.visited = map[pointID]vault{{1}: {account: filepath.Join(home, "missing")}}
	session := campaignSession{running: func() bool { return false }}
	err = session.afterGame(out, &b, nil, nil)
	if closeErr := out.file.Close(); closeErr != nil {
		t.Fatal(closeErr)
	}
	if !errors.Is(err, errSlot) {
		t.Fatalf("expected a missing save slot, got %v", err)
	}
	data, err := os.ReadFile(filepath.Join(out.dir, "launcher.ndjson"))
	if err != nil || !bytes.Contains(data, []byte("backup.refused")) || bytes.Contains(data, []byte("backup.after")) {
		t.Fatalf("exit backup misreported: %s (%v)", data, err)
	}
}
