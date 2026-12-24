package campaign

import (
	"bytes"
	"crypto/aes"
	"crypto/cipher"
	"crypto/md5"
	"encoding/binary"
	"errors"
	"os"
	"path/filepath"
	"testing"
)

// Synthetic container. No tests open real save data.
func fixtureSave(seed byte) []byte {
	b := make([]byte, saveSize)
	le := binary.LittleEndian
	copy(b, "BND4")
	le.PutUint32(b[8:], 65536)
	le.PutUint32(b[12:], 11)
	le.PutUint64(b[16:], 64)
	copy(b[24:], "12345678")
	le.PutUint64(b[32:], 32)
	le.PutUint64(b[40:], saveDirectory)
	le.PutUint64(b[48:], 0x2001)
	block, _ := aes.NewCipher(formatAC6[:])
	at := saveDirectory
	for i, n := range gameEntrySize {
		row, name := b[64+32*i:], 416+26*i
		le.PutUint32(row, 64)
		le.PutUint32(row[4:], 0xffffffff)
		le.PutUint64(row[8:], uint64(n))
		le.PutUint32(row[16:], uint32(at))
		le.PutUint32(row[20:], uint32(name))
		for k, x := range "USER_DATA0" {
			le.PutUint16(b[name+2*k:], uint16(x))
		}
		le.PutUint16(b[name+20:], uint16('0'+i/10))
		le.PutUint16(b[name+22:], uint16('0'+i%10))
		iv := b[at : at+16]
		iv[8] = seed
		iv[9] = byte(i + 1)
		chunk := b[at+16 : at+n]
		le.PutUint32(chunk, uint32(n-32))
		chunk[4] = seed
		chunk[5] = byte(i)
		digest := md5.Sum(chunk[4 : len(chunk)-28])
		copy(chunk[len(chunk)-28:], digest[:])
		copy(chunk[len(chunk)-12:], bytes.Repeat([]byte{12}, 12))
		cipher.NewCBCEncrypter(block, iv).CryptBlocks(chunk, chunk)
		at += n
	}
	return b
}

func TestDuoIntegrity(t *testing.T) {
	b := fixtureSave(41)
	if !intactGameSave(b) || intactGameSave(b[1:]) || intactGameSave(nil) {
		t.Fatal("bad size handling")
	}
	for _, i := range []int{0, 12, 25, 64 + 8, 64 + 16, 64 + 20, 416, 702 - 3, 704, 736, saveSize - 1} {
		b[i] ^= 0x80
		if intactGameSave(b) {
			t.Fatal("damage missed", i)
		}
		b[i] ^= 0x80
	}
	if !intactGameSave(b) {
		t.Fatal("validator changed contents")
	}
	// The first checksum we compute cannot itself expose existing
	// corruption. Every game entry must also pass its internal check.
	at := saveDirectory
	block, _ := aes.NewCipher(formatAC6[:])
	buf := make([]byte, largestEntry)
	for i, size := range gameEntrySize {
		entry := b[at : at+size]
		for _, pos := range []int{0, 4, size / 2, size - 28, size - 1} {
			entry[pos] ^= 1
			if entryCheck(block, entry, buf) {
				t.Fatal("missed member damage", i, pos)
			}
			entry[pos] ^= 1
		}
		at += size
	}
}

func TestSameSizeCorruption(t *testing.T) {
	if testing.Short() {
		t.Skip("full save and rolling generation")
	}
	d := sampleDuo(t)
	x := &d.side[0]
	v, s := x.base, x.ctrl.store
	v.size = saveSize
	s.size = saveSize
	x.ctrl.store = s
	path := filepath.Join(s.account, save)
	data := fixtureSave(32)
	if e := os.WriteFile(path, data, 0600); e != nil {
		t.Fatal(e)
	}
	if e := v.backup(); e != nil {
		t.Fatal(e)
	}
	common := d.common(t, 1)
	index := filepath.Join(s.base, "backups.json")
	old, e := os.ReadFile(index)
	if e != nil {
		t.Fatal(e)
	}
	d.move(t, 1, 2)
	x.q.Book = testProgress(2)
	data[22100000] ^= 1
	if e := os.WriteFile(path, data, 0600); e != nil {
		t.Fatal(e)
	}
	if e := v.backup(); !errors.Is(e, errSaveIntegrity) {
		t.Fatal("damaged primary passed preflight", e)
	}
	after, e := os.ReadFile(index)
	if e != nil || !bytes.Equal(after, old) {
		t.Fatal("rotated over previous valid copy")
	}
	d.steps(t, 18)
	for i := range d.side {
		r := d.side[i].r
		if r.Code != pointsDamaged || (r.Wire.Flags&peerDamaged != 0) != (i == 0) ||
			r.UI.Count != 1 || r.UI.Rows[0].ID != common || r.UI.Flags&protectedNow != 0 {
			t.Fatal("damaged file not surfaced to both pilots", i, r.Code, r.Wire.Flags)
		}
		if i == 0 {
			w := r.Wire
			w.Salt = randomID()
			if w.valid(w.Room) {
				t.Fatal("a negative receipt cannot also propose a snapshot")
			}
		}
	}
	// A newly computed SHA-256 alone is not a valid archived target.
	tag := stamp(data)
	if e := os.WriteFile(filepath.Join(s.home, filenameFor(tag)), data, 0600); e != nil {
		t.Fatal(e)
	}
	if s.verify(pairDigest{Main: tag}) == nil {
		t.Fatal("damaged bytes passed archive validation")
	}
	if e := os.WriteFile(path+".bak", data, 0600); e != nil {
		t.Fatal(e)
	}
	if e := os.WriteFile(path, fixtureSave(33), 0600); e != nil {
		t.Fatal(e)
	}
	if e := v.backup(); e != nil {
		t.Fatal("bad optional companion blocked a valid primary", e)
	}
	st, e := s.files()
	if e != nil {
		t.Fatal(e)
	}
	if _, e := s.samplePair(st); !errors.Is(e, errSaveIntegrity) {
		t.Fatal("accepted a bad companion", e)
	}
	if e := os.WriteFile(path+".bak", fixtureSave(34), 0600); e != nil {
		t.Fatal(e)
	}
	d.steps(t, 48)
	for i := range d.side {
		if r := d.side[i].r; r.Code != pointsSafe || r.UI.Count != 2 || r.UI.Rows[1].ID != common {
			t.Fatal("did not recover from temporary damage", i, r.Code, r.UI.Count)
		}
	}
}
