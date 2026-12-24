package campaign

import (
	"encoding/binary"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// A second in-memory adapter. No command, local Steam or game process.
// Use real locks, mailbox lifetime and trace archival in a disposable home.
type syntheticGame struct {
	t                                      *testing.T
	session                                campaignSession
	preparing, starting                    error
	exit                                   Exit
	handed, live, cleaned, started, waited bool
	pauses                                 int
}

func newSyntheticGame(t *testing.T) *syntheticGame {
	h := &syntheticGame{t: t}
	home := t.TempDir()
	support := filepath.Join(home, "module")
	users := filepath.Join(home, "profiles")
	for _, dir := range []string{support, users} {
		if e := os.Mkdir(dir, 0700); e != nil {
			t.Fatal(e)
		}
	}
	h.session = campaignSession{
		home: home, support: support,
		profiles: func() (string, error) { return users, nil },
		running:  func() bool { return h.live },
		pause: func(time.Duration) {
			h.checkActive()
			h.pauses++
			if h.pauses == 3 {
				h.live = false
			}
			if h.pauses > 3 {
				t.Fatal("session did not observe exit")
			}
		},
		notice: func(string) { t.Fatal("unexpected notice") },
	}
	return h
}

func (h *syntheticGame) Prepare() (func(), error) {
	if h.preparing != nil {
		return nil, h.preparing
	}
	if exists(filepath.Join(h.session.support, recoveryBeacon)) {
		h.t.Fatal("published before prepare")
	}
	return func() {
		if h.live || exists(filepath.Join(h.session.support, recoveryBeacon)) {
			h.t.Error("premature cleanup")
		}
		h.cleaned = true
	}, nil
}

func (h *syntheticGame) checkActive() {
	if h.cleaned {
		h.t.Fatal("front end cleaned up during the session")
	}
	data, err := os.ReadFile(filepath.Join(h.session.support, recoveryBeacon))
	if err != nil || len(data) != 16 {
		h.t.Fatal("mailbox not ready")
	}
	dir, _ := h.session.profiles()
	for _, path := range []string{dir, h.session.support} {
		if f, err := lockLaunch(path); err == nil {
			f.Close()
			h.t.Fatal("lost exclusivity")
		}
	}
}

func (h *syntheticGame) Start() error {
	h.checkActive()
	if h.starting != nil {
		return h.starting
	}
	h.started = true
	makeFile(h.t, filepath.Join(h.session.support, trace),
		"{\"event\":\"runtime.bind\",\"a\":63}\n{\"event\":\"field.ready\",\"a\":1}\n{\"event\":\"runtime.ui\",\"a\":1}\n")
	return nil
}

func (h *syntheticGame) Wait() Exit {
	if !h.started || h.waited {
		h.t.Fatal("invalid wait")
	}
	h.checkActive()
	h.waited = true
	h.live = h.handed
	return h.exit
}

func (h *syntheticGame) report() string {
	dirs, err := os.ReadDir(filepath.Join(h.session.home, "Reports"))
	if err != nil || len(dirs) != 1 {
		h.t.Fatalf("reports %d, %v", len(dirs), err)
	}
	name := filepath.Join(h.session.home, "Reports", dirs[0].Name())
	if exists(filepath.Join(name, "flight.ndjson")) != h.started {
		h.t.Fatal("trace lifetime")
	}
	log, e := os.ReadFile(filepath.Join(name, "launcher.ndjson"))
	if e != nil {
		h.t.Fatal(e)
	}
	return string(log)
}

func TestCampaignSessionLifetime(t *testing.T) {
	for _, handoff := range []bool{false, true} {
		for _, output := range []bool{false, true} {
			h := newSyntheticGame(t)
			h.handed = handoff
			if output {
				h.exit = Exit{Err: errors.New("inherited"), InheritedOutput: true}
			}
			err := h.session.run(h, time.Now())
			failed := output && !handoff
			if (err != nil) != failed || !h.waited || !h.cleaned || (h.pauses == 3) != handoff {
				t.Fatalf("lifecycle handoff=%t delay=%t err=%v", handoff, output, err)
			}
			log := h.report()
			if strings.Contains(log, "game.handoff") != handoff || !strings.Contains(log, "module.active") ||
				strings.Contains(log, "backup.after") == failed {
				t.Fatal(log)
			}
			if handoff && !failed && strings.Index(log, "game.closed") > strings.Index(log, "backup.after") {
				t.Fatal("backup ran before the game closed")
			}
		}
	}
}

func TestCampaignSessionFailedStart(t *testing.T) {
	h := newSyntheticGame(t)
	h.starting = errors.New("carrier unavailable")
	if e := h.session.run(h, time.Now()); !errors.Is(e, h.starting) || h.started || h.waited || !h.cleaned {
		t.Fatal(e)
	}
	if log := h.report(); !strings.Contains(log, "launch.failed") || strings.Contains(log, "module.missing") ||
		strings.Contains(log, "backup.after") {
		t.Fatal(log)
	}
	if f, e := lockLaunch(h.session.support); e != nil {
		t.Fatal(e)
	} else {
		f.Close()
	}
}

func TestSupportLockErrors(t *testing.T) {
	for _, tc := range []struct {
		cause error
		want  string
	}{
		{os.ErrPermission, "access denied"},
		{os.ErrNotExist, "missing"},
		{os.ErrExist, "busy"},
		{errors.New("device unavailable"), "cannot lock"},
	} {
		err := supportError(&os.PathError{Op: "open", Path: "unused", Err: tc.cause})
		if !strings.Contains(err.Error(), tc.want) {
			t.Errorf("%v: got %s", tc.cause, err)
		}
	}
}

func TestCampaignSessionPreflight(t *testing.T) {
	h := newSyntheticGame(t)
	h.live = true
	if h.session.run(h, time.Now()) == nil || h.cleaned || h.started {
		t.Fatal("existing game admitted")
	}
	h.live = false
	h.preparing = errors.New("unavailable")
	if !errors.Is(h.session.run(h, time.Now()), h.preparing) || h.started {
		t.Fatal("prepare failed open")
	}
	h.preparing = nil
	dir, _ := h.session.profiles()
	f, e := lockLaunch(dir)
	if e != nil {
		t.Fatal(e)
	}
	defer f.Close()
	if h.session.run(h, time.Now()) == nil || !h.cleaned || h.started {
		t.Fatal("shared profiles admitted")
	}
	if log := h.report(); strings.Contains(log, "module.missing") {
		t.Fatal(log)
	}
}

func TestCampaignSessionNeverUsesLiveFiles(t *testing.T) {
	h := newSyntheticGame(t)
	h.live = true
	if !errors.Is(h.session.afterGame(nil, nil, nil, nil), errRunning) {
		t.Fatal("new game raced exit")
	}
	h.live = false
	h.handed = true
	h.exit = Exit{Code: 2, Err: errors.New("exit error"), InheritedOutput: true}
	if !errors.Is(h.session.run(h, time.Now()), h.exit.Err) || !h.cleaned ||
		strings.Contains(h.report(), "backup.after") {
		t.Fatal("failed handoff accepted")
	}
}

// Run the two-pilot vote against numbered saves, not the emergency
// recovery dialog. One-sided approval, a failed exit or a changed slot
// must never replace a save or cause the launcher to open the game.
func TestAgreedLoadOnExit(t *testing.T) {
	d := sampleDuo(t)
	id := randomID()
	var pilots [2]*saveWorker
	for i := range d.side {
		b, q, _ := libraryFixture(t)
		q.ID = id
		pilots[i] = b
		libraryCall(t, b, q, lcCreate, 1)
		simulateSave(t, b, q, byte(i+1))
		libraryCall(t, b, q, lcBound, 2)
		libraryCall(t, b, q, lcEntered, 3)
		x := &d.side[i]
		x.q.Owner, x.q.Partner, x.q.Session, x.q.Campaign = q.Owner, q.Partner, b.key, id
		s, err := b.account(x.q)
		if err != nil {
			t.Fatal(err)
		}
		x.ctrl = recoveryController{store: s}
	}
	first := d.common(t, 1)
	for i := range d.side {
		x := &d.side[i]
		x.q.Book = testProgress(2)
		makeFile(t, filepath.Join(x.ctrl.store.account, x.ctrl.store.filenames()[0]), strings.Repeat("x", 16))
	}
	d.common(t, 2)
	d.command(0, first)
	d.steps(t, 6)
	if d.side[0].ctrl.permit != nil || d.side[1].ctrl.permit != nil {
		t.Fatal("request without consent")
	}
	d.command(1, first)
	d.steps(t, 14)
	for i, b := range pilots {
		x := &d.side[i]
		b.controller = x.ctrl
		p := b.controller.permit
		if p == nil {
			t.Fatal("missing approval")
		}
		// Simulate the very last request arriving between polls. It may
		// cancel an agreement but must not grant one.
		finish := func(q pointRequest) *restorePermit {
			worker := *b
			worker.owner, worker.partner = q.Owner, q.Partner
			worker.serial = q.Serial - 1
			worker.quit, worker.done = make(chan struct{}), make(chan struct{})
			close(worker.done)
			data, e := binary.Append(nil, binary.LittleEndian, q)
			if e != nil || atomicBytes(filepath.Join(worker.support, recoveryRequest), data) != nil {
				t.Fatal("stage exit request")
			}
			return worker.finish()
		}
		cancel := x.q
		cancel.Action, cancel.Command, cancel.Target = pointCancel, b.controller.command+1, pointID{}
		if finish(cancel) != nil || finish(x.q) != p {
			t.Fatal("missed late cancellation or dropped live agreement")
		}
		h := newSyntheticGame(t)
		out, err := openReport(h.session.home, h.session.support)
		if err != nil {
			t.Fatal(err)
		}
		defer out.file.Close()
		want := errors.New("carrier failed")
		if !errors.Is(h.session.afterGame(out, b, p, want), want) || h.session.restored {
			t.Fatal("failed exit")
		}
		b.library.bound = pointID{}
		if !errors.Is(b.applyAgreement(p, h.session.running), errRecovery) {
			t.Fatal("slot changed")
		}
		b.library.bound = id
		if !errors.Is(b.applyAgreement(p, func() bool { return true }), errRunning) {
			t.Fatal("game still open")
		}
		if got := saveText(t, p.store, p.store.filenames()[0]); got != strings.Repeat("x", 16) {
			t.Fatal("early replacement")
		}
		if err := h.session.afterGame(out, b, p, nil); err != nil || !h.session.restored {
			t.Fatal("clean load", err)
		}
		if got := saveText(t, p.store, p.store.filenames()[0]); got != strings.Repeat(string(rune(i+1)), 16) {
			t.Fatal("wrong pilot or point")
		}
		if !errors.Is(b.applyAgreement(p, h.session.running), errRecovery) {
			t.Fatal("permit reused")
		}
		db, e := p.store.read()
		if e != nil || db.Recheck == nil || *db.Recheck != first || len(db.Before) == 0 {
			t.Fatal("no verification or original copy")
		}
	}
}
