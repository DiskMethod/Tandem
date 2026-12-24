package campaign

import (
	"encoding/binary"
	"encoding/hex"
	"errors"
	"os"
	"path/filepath"
	"time"
)

// A new local mailbox per game launch, even if an old file was left
// behind after power loss. No dedicated server, network API or new app.
const (
	recoveryBeacon   = ".duo-run"
	recoveryRequest  = ".duo-local"
	recoveryResponse = ".duo-display"
)

// These values also appear in the local launcher diagnostics.
const (
	waitingForModule = iota
	servicingRequests
	inMission
)

// One worker serializes campaign selection and recovery. The title can
// reserve a slot before AC6 has confirmed which save it actually opened.
type saveWorker struct {
	review         copyReview
	library        libraryService
	play           Gameplay
	restart        transition
	profileSize    int64 // 0: retail file size
	support, root  string
	key            pointID
	owner, partner [32]byte
	serial         uint64
	controller     recoveryController
	quit, done     chan struct{}
	failed         bool // written by the worker; read only after done closes
	log            *report
	previous       uint32
	health         int
}

func startSaveWorker(support, root string, log *report) (*saveWorker, error) {
	return startWorker(support, root, log, Gameplay{})
}

func startWorker(support, root string, log *report, play Gameplay) (*saveWorker, error) {
	b := &saveWorker{play: play,
		support: support,
		root:    root,
		key:     randomID(),
		log:     log,
		health:  waitingForModule,
		quit:    make(chan struct{}),
		done:    make(chan struct{}),
	}
	if b.key.empty() || atomicBytes(filepath.Join(support, recoveryBeacon), b.key[:]) != nil {
		return nil, errRecovery
	}
	go b.run()
	return b, nil
}

func (b *saveWorker) run() {
	defer close(b.done)
	// An unexpected worker panic must not take the launch/report lock
	// down with it or execute a previously issued restore. This ends the
	// worker for the session, not the parent waiting to archive AC6.
	defer b.failClosed()
	poll := time.NewTicker(pointsPeriod)
	defer poll.Stop()
	next := time.Now().Add(time.Minute)
	for {
		select {
		case <-b.quit:
			return
		case now := <-poll.C:
			b.libraryPoll()
			b.poll()
			if !now.Before(next) {
				if b.log != nil {
					b.log.log("launcher.tick", b.health)
				}
				next = now.Add(time.Minute)
			}
		}
	}
}

func (b *saveWorker) failClosed() {
	if recover() != nil {
		b.failed = true
		b.controller.permit = nil
		if b.log != nil {
			// Never capture a panic value, path, request or stack.
			b.log.log("recovery.stopped", 1)
		}
	}
}

// A request is scoped to the primary Steam user observed *locally* in
// the game. The partner key only selects a subfolder within that user's
// Recovery history. Neither a string path nor a raw ID is accepted.
func (b *saveWorker) account(q pointRequest) (recoveryStore, error) {
	if !b.library.active(q.Campaign) {
		return recoveryStore{}, errRoster
	}
	v, e := b.pilot(q.Owner)
	if e != nil {
		return recoveryStore{}, e
	}
	l, e := readLibrary(v)
	if e != nil {
		return recoveryStore{}, e
	}
	card, ok := l.byID(q.Campaign)
	if !ok || !card.Initialized || card.gameplay() != b.play.Active {
		return recoveryStore{}, errRoster
	}
	sc, e := v.scope(card)
	if e != nil {
		return recoveryStore{}, e
	}
	return pairedStore(sc, hex.EncodeToString(q.Partner[:]))
}

func (b *saveWorker) transact(q pointRequest, t time.Time) pointResponse {
	if !b.library.active(q.Campaign) {
		// A delayed receipt for an earlier run is not a departure or
		// vote in this one, even when both Steam pilots are the same.
		return q.refusal(pointsUnavailable)
	}
	if b.controller.store.account == "" || b.owner != q.Owner || b.partner != q.Partner {
		// Changing pilots invalidates all local offers and permits. A
		// late frame cannot continue a transaction from a different room.
		b.controller = recoveryController{}
		store, err := b.account(q)
		if err != nil {
			if errors.Is(err, errProfile) {
				return q.refusal(pointsNoFile)
			}
			return q.refusal(pointsUnavailable)
		}
		b.controller.store = store
		b.partner = q.Partner
	}
	return b.controller.observe(q, t)
}

func (b *saveWorker) poll() {
	var q pointRequest
	data, e := safeRead(filepath.Join(b.support, recoveryRequest), pointsRequestBytes)
	if e != nil || len(data) != pointsRequestBytes {
		return
	}
	if _, e = binary.Decode(data, binary.LittleEndian, &q); e != nil || q.Serial <= b.serial ||
		!q.valid(b.key) || !b.library.active(q.Campaign) {
		return
	}
	b.serial = q.Serial
	r := b.transact(q, time.Now())
	data, e = binary.Append(nil, binary.LittleEndian, r)
	if e != nil || len(data) != pointsResponseBytes {
		return
	}
	if e = atomicBytes(filepath.Join(b.support, recoveryResponse), data); e != nil {
		return
	}
	state := servicingRequests
	if r.Wire.Flags&peerAway != 0 {
		state = inMission
	}
	if b.log != nil && state != b.health && (state == inMission || b.health == inMission) {
		b.log.log("recovery.service", state)
	}
	b.health = state
	if b.log != nil && r.Code != b.previous {
		b.previous = r.Code
		b.log.log("recovery.state", int(r.Code))
	}
}

func (b *saveWorker) finish() *restorePermit {
	close(b.quit)
	<-b.done
	// A withdrawal may have landed between the last poll and shutdown.
	// The last mailbox can veto an existing agreement, never create one.
	if b.controller.permit != nil {
		var q pointRequest
		data, err := safeRead(filepath.Join(b.support, recoveryRequest), pointsRequestBytes)
		n, decodeErr := binary.Decode(data, binary.LittleEndian, &q)
		if err != nil || decodeErr != nil || n != pointsRequestBytes || !q.valid(b.key) ||
			!b.library.active(q.Campaign) || q.Room != b.controller.room ||
			q.Owner != b.owner || q.Partner != b.partner || q.Serial < b.serial ||
			q.Flags&leftGarage != 0 || q.Action == pointCancel ||
			(q.Action == pointVote && q.Target != b.controller.permit.point.ID) {
			b.controller.permit = nil
		}
	}
	// Only clean our own closed session. A pending display is not a
	// durable approval; never execute a request that wasn't seen live.
	if raw, e := safeRead(filepath.Join(b.support, recoveryBeacon), 16); e == nil &&
		len(raw) == 16 && pointID(raw) == b.key {
		for _, name := range []string{recoveryRequest, recoveryResponse, libraryInbox, libraryOutbox} {
			path := filepath.Join(b.support, name)
			data, e := safeRead(path, libraryResponseBytes)
			if e == nil && len(data) >= 24 && pointID(data[8:24]) == b.key {
				_ = os.Remove(path)
			}
		}
		_ = os.Remove(filepath.Join(b.support, recoveryBeacon))
	}
	return b.controller.permit
}
