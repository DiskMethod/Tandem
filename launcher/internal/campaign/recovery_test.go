package campaign

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"fmt"
	"math/rand/v2"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func testRecoveryStore(t *testing.T, root string, side int, sz int64) (vault, recoveryStore) {
	t.Helper()
	acct := fmt.Sprintf("7656119800000000%d", side+1)
	if err := os.MkdirAll(filepath.Join(root, acct), 0700); err != nil {
		t.Fatal(err)
	}
	v, e := localVault(root, acct, sz)
	if e != nil {
		t.Fatal(e)
	}
	s, e := pairedStore(v, stamp([]byte(fmt.Sprintf("pair%d", side))))
	if e != nil {
		t.Fatal(e)
	}
	return v, s
}

func saveText(t *testing.T, s recoveryStore, what string) string {
	t.Helper()
	b, e := os.ReadFile(filepath.Join(s.account, what))
	if e != nil {
		t.Fatal(e)
	}
	return string(b)
}

func savePilot(t *testing.T, s recoveryStore, side int, i int) {
	t.Helper()
	makeFile(t, filepath.Join(s.account, save), fmt.Sprintf("pilot-%d/m-%03d", side, i))
	if i > 1 {
		makeFile(t, filepath.Join(s.account, save+".bak"), fmt.Sprintf("pilot-%d/b-%03d", side, i-1))
	}
}

func testProgress(index int) progress {
	return progress{Cleared: (1 << index) - 1, Available: 1 << index, Chapter: uint32(index / 5), Cycle: 1}
}

type testWing struct {
	base vault
	ctrl recoveryController
	q    pointRequest
	r    pointResponse
}

type testDuo struct {
	now  time.Time
	side [2]testWing
}

func sampleDuo(t *testing.T) *testDuo {
	t.Helper()
	pair := &testDuo{now: time.Now()}
	for i := range pair.side {
		x := &pair.side[i]
		v, s := testRecoveryStore(t, t.TempDir(), i, 13)
		x.base = v
		x.ctrl.store = s
		x.q = pointRequest{Session: randomID(), Owner: [32]byte{byte(i + 1)}, Partner: [32]byte{4},
			Room: 11, Flags: atRest | atGarage | sameBooks, Book: testProgress(1), Magic: pointsMagic}
		if i == 0 {
			x.q.Flags |= leading
		}
		savePilot(t, s, i, 1)
		makeFile(t, filepath.Join(s.account, "AC60000.sl2"), "retail untouched")
	}
	return pair
}

func (d *testDuo) tick(t *testing.T, ms int, advance, rx int) {
	t.Helper()
	d.now = d.now.Add(time.Duration(ms) * time.Millisecond)
	next := [2]pointWire{d.side[1].r.Wire, d.side[0].r.Wire}
	for i := range d.side {
		if advance&(1<<i) == 0 {
			continue
		}
		x := &d.side[i]
		x.q.Serial++
		if rx&(1<<i) != 0 {
			x.q.Peer = next[i]
		}
		if !x.q.valid(x.q.Session) {
			t.Fatalf("pilot %d invalid request %+v", i, x.q)
		}
		x.r = x.ctrl.observe(x.q, d.now)
		if !x.r.Wire.valid(x.q.Room) {
			t.Fatalf("pilot %d invalid response %+v", i, x.r)
		}
		if x.r.Command == x.q.Command {
			x.q.Command = 0
			x.q.Action = 0
			x.q.Target = pointID{}
		}
	}
}

func (d *testDuo) steps(t *testing.T, n int) {
	t.Helper()
	for j := 0; j < n; j++ {
		d.tick(t, 230, 3, 3)
	}
}

func (d *testDuo) common(t *testing.T, n int) pointID {
	t.Helper()
	d.steps(t, 23)
	var result pointID
	for i := range d.side {
		x := &d.side[i]
		if x.r.Code != pointsSafe || int(x.r.UI.Count) != n || x.r.UI.Flags&protectedNow == 0 {
			t.Fatalf("side %d markers %+v status %d, want %d, remote %d", i, x.r.UI, x.r.Code, n, d.side[1-i].r.Code)
		}
		if i == 1 && result != x.r.UI.Rows[0].ID {
			t.Fatal("different recovery point")
		}
		result = x.r.UI.Rows[0].ID
		if result.empty() {
			t.Fatal("missing receipt")
		}
	}
	return result
}

func (d *testDuo) move(t *testing.T, i int, stage int) {
	x := &d.side[i]
	x.q.Book = testProgress(stage)
	savePilot(t, x.ctrl.store, i, stage)
}

func (d *testDuo) command(i int, target pointID) {
	x := &d.side[i]
	x.q.Command = x.ctrl.command + 1
	x.q.Target = target
	x.q.Action = pointVote
	if target.empty() {
		x.q.Action = pointCancel
	}
}

func TestPointABI(t *testing.T) {
	for _, v := range []struct {
		value any
		size  int
	}{{pointRequest{}, pointsRequestBytes}, {pointResponse{}, pointsResponseBytes}, {pointWire{}, pointsWireBytes}} {
		if n := binary.Size(v.value); n != v.size {
			t.Fatalf("unexpected protocol size %d, want %d", n, v.size)
		}
	}
	session := randomID()
	w := pointWire{Room: 4, Serial: 2, Magic: pointsMagic}
	q := pointRequest{Magic: pointsMagic, Room: 4, Serial: 6, Owner: [32]byte{1}, Partner: [32]byte{7}, Peer: w, Session: session}
	if !q.valid(session) {
		t.Fatal("minimal valid request")
	}
	for i, mut := range []func(*pointRequest){
		func(q *pointRequest) { q.Action = pointVote },
		func(q *pointRequest) { q.Target = randomID() },
		func(q *pointRequest) { q.Flags = atGarage },
		func(q *pointRequest) { q.Peer.Book = testProgress(1) },
		func(q *pointRequest) { q.Peer.Flags = peerLocked },
		func(q *pointRequest) { q.Peer.Flags = peerReady },
		func(q *pointRequest) { q.Peer.Magic++ },
		func(q *pointRequest) { q.Peer.Room++ },
		func(q *pointRequest) { q.Peer.Choice = randomID(); q.Peer.Ballot = 3; q.Peer.Flags = peerRest },
		func(q *pointRequest) { q.Peer.History[2] = randomID(); q.Peer.History[4] = q.Peer.History[2] },
		func(q *pointRequest) { q.Peer.Pending = randomID(); q.Peer.History[0] = q.Peer.Pending },
		func(q *pointRequest) {
			q.Peer.Flags = peerGarage | peerRest
			q.Peer.Book = testProgress(1)
			q.Peer.Book.Locked = q.Peer.Book.Available
		},
		func(q *pointRequest) { q.Flags = 0xffffffff },
		func(q *pointRequest) { q.Session = randomID() },
		func(q *pointRequest) { q.Owner = [32]byte{} },
		func(q *pointRequest) { q.Flags = atGarage | atRest; q.Book = testProgress(59) },
		func(q *pointRequest) { q.Flags = atGarage | atRest; q.Book = progress{Chapter: 3} },
	} {
		changed := q
		mut(&changed)
		if changed.valid(session) {
			t.Fatalf("accepted bad packet %d", i)
		}
	}
}

func TestPairedRollback(t *testing.T) {
	d := sampleDuo(t)
	id := d.common(t, 1)
	for i := range d.side {
		d.move(t, i, 2)
	}
	second := d.common(t, 2)
	if id == second {
		t.Fatal("id reused")
	}
	d.move(t, 0, 3)
	d.steps(t, 30)
	for i := range d.side {
		x := &d.side[i]
		if x.r.Code != pointsDifferent || x.r.UI.Count != 2 || len(x.ctrl.db.Points) != 2 {
			t.Fatal("divergent game overwrote the safe point")
		}
	}
	d.command(1, second)
	d.steps(t, 9)
	if d.side[0].r.Code != pointsInvited || d.side[1].r.Code != pointsVote {
		t.Fatal("missing human choice")
	}
	for _, x := range d.side {
		if x.ctrl.permit != nil {
			t.Fatal("unilateral restore")
		}
	}
	d.command(0, second)
	d.steps(t, 14)
	for i := range d.side {
		p := d.side[i].ctrl.permit
		if p == nil || p.point.ID != second || d.side[i].r.Code != pointsExit {
			t.Fatal("no two-way permit", i, d.side[i].r)
		}
		before := saveText(t, p.store, save)
		closed := func() bool { return false }
		if ok, e := p.apply(func() bool { return true }, func(string) bool { t.Fatal("asked while game open"); return true }); ok || !errors.Is(e, errRunning) {
			t.Fatal("applied live")
		}
		if ok, e := p.apply(closed, func(string) bool { return false }); e != nil || ok {
			t.Fatal("decline failed")
		}
		if saveText(t, p.store, save) != before {
			t.Fatal("early restore")
		}
		ok, e := p.apply(closed, func(s string) bool { return strings.Contains(s, strings.ToUpper(second.code())) })
		if !ok || e != nil {
			t.Fatalf("apply failed %v %v", ok, e)
		}
		if saveText(t, p.store, save) != fmt.Sprintf("pilot-%d/m-002", i) ||
			saveText(t, p.store, save+".bak") != fmt.Sprintf("pilot-%d/b-001", i) {
			t.Fatal("wrong local save pair")
		}
		if saveText(t, p.store, "AC60000.sl2") != "retail untouched" {
			t.Fatal("retail modified")
		}
		if db, e := p.store.read(); e != nil || len(db.Before) != 1 || db.Before[0].Main != stamp([]byte(before)) {
			t.Fatal("missing preimage")
		}
	}
}

func TestRestartAndDifferentRoles(t *testing.T) {
	d := sampleDuo(t)
	var ids []pointID
	for i := 1; i <= 8; i++ {
		for side := range d.side {
			d.move(t, side, i)
		}
		id := d.common(t, min(i, recoverDepth))
		ids = append(ids, id)
	}
	for i := range d.side {
		x := &d.side[i]
		store := x.ctrl.store
		x.ctrl = recoveryController{store: store}
		x.q.Room++
		x.q.Flags = atRest
		x.q.Book = progress{}
		x.q.Peer = pointWire{}
		x.r = pointResponse{}
	}
	d.side[1].q.Flags |= leading
	d.steps(t, 18)
	for i := range d.side {
		x := &d.side[i]
		if x.r.UI.Count != recoverDepth || x.r.Code != pointsTitle || x.r.UI.Rows[4].ID != ids[3] || x.r.Wire.has(ids[2]) {
			t.Fatal("rotation, relaunch or reversal")
		}
		objects, e := os.ReadDir(x.ctrl.store.home)
		if e != nil || len(objects) != 2*recoverDepth+2 { // two small indexes, not another set of files
			t.Fatalf("unbounded disk use %d %v", len(objects), e)
		}
		d.command(i, ids[3])
	}
	d.steps(t, 12)
	for _, x := range d.side {
		if x.ctrl.permit == nil || x.ctrl.permit.point.ID != ids[3] {
			t.Fatal("title restore")
		}
	}
}

func TestNoPrematureCheckpoint(t *testing.T) {
	d := sampleDuo(t)
	d.steps(t, 5)
	for j := 0; j < 18; j++ {
		d.tick(t, 190, 3, 1)
	}
	if len(d.side[0].ctrl.db.Points)+len(d.side[1].ctrl.db.Points) != 0 {
		t.Fatal("one-way publication")
	}
	first := d.common(t, 1)
	for i := range d.side {
		d.side[i].q.Book = testProgress(2)
	}
	d.steps(t, 30)
	for _, x := range d.side {
		if x.r.UI.Count != 1 || x.r.UI.Rows[0].ID != first || x.r.Code == pointsSafe {
			t.Fatal("relabeled stale save")
		}
	}
	// Keep writing to one pilot's save; the other cannot commit alone.
	d.move(t, 1, 2)
	for i := 0; i < 30; i++ {
		savePilot(t, d.side[0].ctrl.store, 0, 10+i)
		d.steps(t, 1)
	}
	for _, x := range d.side {
		if x.r.UI.Count != 1 {
			t.Fatal("published an unstable snapshot")
		}
	}
	d.move(t, 0, 2)
	d.steps(t, 35)
	d.common(t, 2)
}

func TestPointVoteWithdraw(t *testing.T) {
	d := sampleDuo(t)
	a := d.common(t, 1)
	for i := range d.side {
		d.move(t, i, 2)
	}
	b := d.common(t, 2)
	d.command(0, a)
	d.command(1, b)
	d.steps(t, 8)
	for _, x := range d.side {
		if x.ctrl.permit != nil || x.r.Code != pointsConflict {
			t.Fatal("conflicting votes")
		}
	}
	d.command(0, pointID{})
	d.command(1, pointID{})
	d.steps(t, 20)
	d.command(0, a)
	d.command(1, a)
	d.steps(t, 3)
	d.command(1, pointID{})
	d.steps(t, 15)
	for _, x := range d.side {
		if x.ctrl.permit != nil {
			t.Fatal("continued after withdrawal")
		}
	}
	d.command(0, b)
	d.steps(t, 1)
	for i := 0; i < 23; i++ {
		d.tick(t, 200, 3, 2)
	}
	for _, x := range d.side {
		if x.ctrl.permit != nil || x.ctrl.vote.ballot != 0 {
			t.Fatal("vote survived one-way loss")
		}
	}
}

func TestRepairJournal(t *testing.T) {
	for _, tc := range []string{"before writes", "backup replaced", "both replaced", "external change", "corrupt target", "corrupt journal", "symlink", "refuse live"} {
		t.Run(tc, func(t *testing.T) {
			d := sampleDuo(t)
			d.common(t, 1)
			s := d.side[0].ctrl.store
			v := d.side[0].base
			p := d.side[0].ctrl.db.Points[0]
			savePilot(t, s, 0, 3)
			ready := func() bool { return false }
			if e := s.authorize(p, ready); e != nil {
				t.Fatal(e)
			}
			if !exists(v.journalPath()) {
				t.Fatal("missing transaction")
			}
			fail := false
			file := filepath.Join(s.account, save)
			switch tc {
			case "backup replaced", "both replaced":
				if e := os.Remove(file + ".bak"); e != nil {
					t.Fatal(e)
				}
				if tc == "both replaced" {
					makeFile(t, file, "pilot-0/m-001")
				}
			case "external change":
				makeFile(t, file, "other-data-01")
				fail = true
			case "corrupt target":
				makeFile(t, filepath.Join(s.home, filenameFor(p.Files.Main)), "XXXXXXXXXXXXX")
				fail = true
			case "corrupt journal":
				raw, e := os.ReadFile(v.journalPath())
				if e != nil {
					t.Fatal(e)
				}
				raw = bytes.Replace(raw, []byte("Schema"), []byte("SChema"), 1)
				makeFile(t, v.journalPath(), string(raw))
				fail = true
			case "symlink":
				if e := os.Remove(file); e != nil {
					t.Fatal(e)
				}
				if os.Symlink(filepath.Join(s.account, "AC60000.sl2"), file) != nil {
					t.Skip("links not available")
				}
				fail = true
			case "refuse live":
				ready = func() bool { return true }
				fail = true
			}
			before := saveText(t, s, save)
			e := v.repair(ready)
			if fail {
				if e == nil || !exists(v.journalPath()) || saveText(t, s, save) != before || !exists(file+".bak") {
					t.Fatal("unsafe repair", e)
				}
			} else if e != nil || exists(v.journalPath()) || saveText(t, s, save) != "pilot-0/m-001" ||
				exists(file+".bak") || v.repair(ready) != nil {
				t.Fatal("bad idempotent recovery", e)
			}
		})
	}
}

func TestAccountAndMailbox(t *testing.T) {
	root, home := t.TempDir(), t.TempDir()
	id := "70000000000000001"
	if e := os.MkdirAll(filepath.Join(root, id), 0700); e != nil {
		t.Fatal(e)
	}
	b := saveWorker{root: root, support: home, key: randomID()}
	q := pointRequest{Session: b.key, Magic: pointsMagic, Room: 11, Serial: 3, Flags: atRest,
		Owner: sha256.Sum256(append(b.key[:16:16], id...)), Partner: sha256.Sum256([]byte("bound"))}
	q.Campaign = mailboxCampaign(t, &b, q.Owner, q.Partner)
	send := func(q pointRequest) {
		data, e := binary.Append(nil, binary.LittleEndian, q)
		if e != nil {
			t.Fatal(e)
		}
		if e = atomicBytes(filepath.Join(home, recoveryRequest), data); e != nil {
			t.Fatal(e)
		}
		b.poll()
	}
	send(q)
	out := filepath.Join(home, recoveryResponse)
	data, e := os.ReadFile(out)
	if e != nil || len(data) != pointsResponseBytes {
		t.Fatal("invalid response", e)
	}
	var response pointResponse
	if _, e = binary.Decode(data, binary.LittleEndian, &response); e != nil || response.Serial != 3 || response.Session != q.Session || response.Wire.Serial != 3 {
		t.Fatal(e)
	}
	if bytes.Contains(data, []byte(id)) || bytes.Contains(data, q.Owner[:]) || bytes.Contains(data, q.Partner[:]) {
		t.Fatal("identity leak")
	}
	if filepath.Base(b.controller.store.home) != hex.EncodeToString(q.Partner[:]) {
		t.Fatal("wrong pairing")
	}
	invalid := q
	invalid.Session = randomID()
	invalid.Serial = 4
	send(invalid)
	invalid = q
	invalid.Campaign = randomID()
	invalid.Serial = 999
	send(invalid)
	q.Serial = 2
	send(q)
	if b.serial != 3 {
		t.Fatal("replay or stale beacon accepted")
	}
	if err := os.MkdirAll(filepath.Join(root, "70000000000000002"), 0700); err != nil {
		t.Fatal(err)
	}
	q.Serial = 5
	q.Owner = sha256.Sum256(append(b.key[:16:16], "70000000000000002"...))
	send(q)
	if b.controller.loaded {
		t.Fatal("rebound active Steam user")
	}
}

func TestFaultyLinkRecovers(t *testing.T) {
	n := 24
	if testing.Short() {
		n = 4
	}
	for seed := 1; seed <= n; seed++ {
		d := sampleDuo(t)
		prng := rand.New(rand.NewPCG(uint64(seed), 0x54434f4f50))
		for j := 0; j < 55; j++ {
			d.tick(t, 70+prng.IntN(235), 1+prng.IntN(3), prng.IntN(4))
		}
		id := d.common(t, 1)
		d.command(0, id)
		d.command(1, id)
		for j := 0; j < 35; j++ {
			d.tick(t, 120+prng.IntN(125), 1+prng.IntN(3), prng.IntN(4))
		}
		d.steps(t, 22)
		for i, x := range d.side {
			if x.ctrl.permit != nil && x.ctrl.permit.point.ID != id {
				t.Fatalf("seed %d/%d bad target", seed, i)
			}
			if saveText(t, x.ctrl.store, save) != fmt.Sprintf("pilot-%d/m-001", i) {
				t.Fatal("changed file before game exit")
			}
		}
	}
}
