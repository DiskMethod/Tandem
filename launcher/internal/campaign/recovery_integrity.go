package campaign

// Read-only verification of the outer container and the game's own
// per-entry error checks. These checks can catch damage BEFORE a full-size
// but corrupt save is assigned its first Tandem SHA-256. They do not
// authenticate a save, interpret progress or prove that a mission works.
// No payload is sent to another computer, parsed for personal information,
// emitted, edited, or used as a replacement for an opaque original file.
//
// Public file format and AC6 format constant:
// https://elden-ring-save-manager.readthedocs.io/en/main/technical/save-format/
// https://elden-ring-save-manager.readthedocs.io/en/main/technical/save-format/ac6-sekiro/
// Container geometry verified separately on both supported launch paths.
import (
	"bytes"
	"crypto/aes"
	"crypto/cipher"
	"crypto/md5" // AC6's internal damage check only; Tandem receipts use SHA-256.
	"encoding/binary"
	"errors"
)

var errSaveIntegrity = errors.New("the local co-op save failed its internal file checks. Keep the files and use Recover Campaign with your wingmate")

var gameEntrySize = [...]int{
	786480, 16432, 4194352, 4194352, 4194352, 4194352, 4194352, 2097200, 4194352, 393264, 2359360,
}

const saveDirectory = 704
const largestEntry = 4194352

var formatAC6 = [16]byte{
	0xb1, 0x56, 0x87, 0x9f, 0x13, 0x48, 0x97, 0x98,
	0x70, 0x05, 0xc4, 0x87, 0x00, 0xae, 0xf8, 0x79,
}

func gameDirectory(b []byte) bool {
	if len(b) != saveSize || string(b[:4]) != "BND4" {
		return false
	}
	le := binary.LittleEndian
	if le.Uint32(b[4:]) != 0 || le.Uint32(b[8:]) != 65536 || le.Uint32(b[12:]) != uint32(len(gameEntrySize)) ||
		le.Uint64(b[16:]) != 64 || le.Uint64(b[32:]) != 32 || le.Uint64(b[40:]) != saveDirectory ||
		le.Uint64(b[48:]) != 0x2001 || le.Uint64(b[56:]) != 0 {
		return false
	}
	for _, digit := range b[24:32] {
		if digit < '0' || digit > '9' {
			return false
		}
	}
	offset := saveDirectory
	for i, n := range gameEntrySize {
		row := b[64+i*32:]
		name := 416 + i*26
		if le.Uint32(row) != 64 || le.Uint32(row[4:]) != 0xffffffff || le.Uint64(row[8:]) != uint64(n) ||
			le.Uint32(row[16:]) != uint32(offset) || le.Uint32(row[20:]) != uint32(name) ||
			le.Uint64(row[24:]) != 0 || n < 48 || n > largestEntry || n%16 != 0 || n > len(b)-offset {
			return false
		}
		const stem = "USER_DATA0"
		for j := 0; j < len(stem); j++ {
			if le.Uint16(b[name+j*2:]) != uint16(stem[j]) {
				return false
			}
		}
		if le.Uint16(b[name+20:]) != uint16('0'+i/10) || le.Uint16(b[name+22:]) != uint16('0'+i%10) ||
			le.Uint16(b[name+24:]) != 0 {
			return false
		}
		offset += n
	}
	return offset == len(b)
}

func entryCheck(block cipher.Block, entry, scratch []byte) bool {
	n := len(entry) - aes.BlockSize
	if n < 32 || n%aes.BlockSize != 0 || n > len(scratch) {
		return false
	}
	plain := scratch[:n]
	cipher.NewCBCDecrypter(block, entry[:aes.BlockSize]).CryptBlocks(plain, entry[aes.BlockSize:])
	// This length word is outside the checksum. All eleven members
	// include the 16-byte digest but not this word or their padding.
	if binary.LittleEndian.Uint32(plain) != uint32(n-16) {
		return false
	}
	for _, v := range plain[n-12:] {
		if v != 12 {
			return false
		}
	}
	h := md5.New()
	if _, err := h.Write(plain[4 : n-28]); err != nil {
		return false
	}
	return bytes.Equal(h.Sum(nil), plain[n-28:n-12])
}

func intactGameSave(b []byte) bool {
	if !gameDirectory(b) {
		return false
	}
	block, err := aes.NewCipher(formatAC6[:])
	if err != nil {
		return false
	}
	scratch := make([]byte, largestEntry-aes.BlockSize)
	defer clear(scratch)
	at := saveDirectory
	for _, n := range gameEntrySize {
		if !entryCheck(block, b[at:at+n], scratch) {
			return false
		}
		at += n
	}
	return true
}

// Archives in the small, deterministic unit fixtures model an opaque
// member of another fixed size. Production constructs only saveSize vaults.
func (v vault) intactMember(data []byte) bool {
	return int64(len(data)) == v.size && (v.size != saveSize || intactGameSave(data))
}

func (s recoveryStore) object(tag string) ([]byte, error) {
	data, err := s.vault.object(tag)
	if err != nil {
		return nil, err
	}
	if !s.intactMember(data) {
		return nil, errSaveIntegrity
	}
	return data, nil
}
