package campaign

// Two *different* point confirmations let the pilots select matching local
// snapshots even when one copy of AC6 cannot open. No login, password,
// save contents, reusable account token, server, clipboard or clock needed.
// They're a human pairing check, not authentication against someone with
// access to a pilot's own PC. A code is valid only for its recovery point.
import (
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/binary"
	"fmt"
	"math/big"
	"strconv"
	"strings"
)

type offlineCheck struct {
	Mine  uint32
	Nonce [8]byte
	Other pointID
}

func newCheck(host bool) (offlineCheck, error) {
	var proof offlineCheck
	if _, e := rand.Read(proof.Nonce[:]); e != nil {
		return proof, e
	}
	n, e := rand.Int(rand.Reader, big.NewInt(40000000))
	if e != nil {
		return proof, e
	}
	proof.Mine = 10000000 + uint32(n.Uint64())
	if !host {
		proof.Mine += 40000000
	}
	return proof, nil
}

// One opaque contribution per pilot in the normal point protocol. The
// local code itself is never exported. Include a random nonce so that
// two captures with the same number or story state get different IDs.
func contribution(nonce [8]byte, code uint32) (id pointID) {
	h := sha256.New()
	h.Write([]byte("Tandem.Duo.ColdConfirm.v1"))
	h.Write(nonce[:])
	_ = binary.Write(h, binary.LittleEndian, code)
	copy(id[:8], nonce[:])
	copy(id[8:], h.Sum(nil))
	return
}

func (p offlineCheck) salt() pointID                 { return contribution(p.Nonce, p.Mine) }
func (p offlineCheck) receipt(book progress) pointID { return p.receiptFor(GameplayID, book) }

func (p offlineCheck) receiptFor(content string, book progress) pointID {
	if p.Mine < 10000000 || p.Mine >= 90000000 || p.Other.empty() {
		return pointID{}
	}
	if p.Mine < 50000000 {
		return pointKeyFor(content, p.salt(), p.Other, book)
	}
	return pointKeyFor(content, p.Other, p.salt(), book)
}

func (p offlineCheck) display() string {
	return fmt.Sprintf("%04d %04d", p.Mine/10000, p.Mine%10000)
}

func (p offlineCheck) matches(entry string) bool {
	s := strings.TrimSpace(entry)
	if len(s) == 9 && (s[4] == '-' || s[4] == ' ') {
		s = s[:4] + s[5:]
	}
	if len(s) != 8 {
		return false
	}
	n, e := strconv.ParseUint(s, 10, 32)
	if e != nil || n < 10000000 || n >= 90000000 || (n < 50000000) == (p.Mine < 50000000) {
		return false
	}
	other := contribution([8]byte(p.Other[:8]), uint32(n))
	return subtle.ConstantTimeCompare(other[:], p.Other[:]) == 1
}
