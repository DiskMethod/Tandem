//go:build windows

package campaign

// Two native modal dialogs. No script host, console, WebView or clipboard.
// Win32 DLGTEMPLATE fields are packed on WORD boundaries and each
// DLGITEMTEMPLATE begins on a DWORD boundary.
import (
	"runtime"
	"syscall"
	"unicode/utf16"
	"unsafe"
)

var (
	winRecovery = syscall.NewLazyDLL("user32.dll")
	showModal   = winRecovery.NewProc("DialogBoxIndirectParamW")
	itemMessage = winRecovery.NewProc("SendDlgItemMessageW")
	getAnswer   = winRecovery.NewProc("GetDlgItemTextW")
	endModal    = winRecovery.NewProc("EndDialog")
	getInstance = syscall.NewLazyDLL("kernel32.dll").NewProc("GetModuleHandleW")
)

const (
	wmInit         = 0x110
	wmCommand      = 0x111
	wmClose        = 0x10
	idContinue     = 1
	idCancel       = 2
	idEntry        = 51
	lbAdd          = 0x180
	lbCurrent      = 0x188
	lbnDoubleClick = 2
	ssText         = 0x82
	labelStyle     = 0x50000080
	buttonStyle    = 0x50010000
)

type dialogWords []uint16

func (d *dialogWords) label(s string) {
	*d = append(*d, utf16.Encode([]rune(s))...)
	*d = append(*d, 0)
}

func (d *dialogWords) item(style uint32, x, y, w, h, id, kind uint16, title string) {
	if len(*d)%2 != 0 {
		*d = append(*d, 0)
	}
	*d = append(*d, uint16(style), uint16(style>>16), 0, 0, x, y, w, h, id, 0xffff, kind)
	d.label(title)
	*d = append(*d, 0)
}

type coldDialog struct {
	choices  []string
	question string
	index    int
	answer   string
	// Native test callbacks can close synchronously in WM_INITDIALOG,
	// before display. Both production call sites leave this nil.
	initialized func(uintptr)
}

func (d *coldDialog) layout() dialogWords {
	const style uint32 = 0x80c808c0 // WS_POPUP/CAPTION/SYSMENU + centered, font, modal frame
	list := len(d.choices) > 0
	width, height := uint16(356), uint16(151)
	if list {
		width, height = 416, 177
	}
	data := dialogWords{uint16(style & 65535), uint16(style >> 16), 0, 0, 4, 0, 0, width, height, 0, 0}
	data.label(RecoveryTitle)
	data = append(data, 10)
	data.label("Segoe UI")
	next := "Review"
	if list {
		data.item(labelStyle, 12, 10, width-24, 20, 0xffff, ssText, coldInstructions)
		data.item(0x50a10101, 12, 32, width-24, 106, idEntry, 0x83, "") // single-select, LBS_NOTIFY
		next = "Next"
	} else {
		data.item(labelStyle, 12, 10, width-24, 76, 0xffff, ssText, d.question)
		data.item(0x50810080, 12, 91, width-24, 16, idEntry, 0x81, "")
	}
	data.item(buttonStyle|1, width-146, height-28, 62, 18, idContinue, 0x80, next)
	data.item(buttonStyle, width-74, height-28, 62, 18, idCancel, 0x80, "Cancel")
	return data
}

func (d *coldDialog) handle(hwnd, msg, wp, lp uintptr) uintptr {
	switch msg {
	case wmInit:
		for _, s := range d.choices {
			txt, e := syscall.UTF16PtrFromString(s)
			if e != nil {
				endModal.Call(hwnd, 3)
				return 1
			}
			n, _, _ := itemMessage.Call(hwnd, idEntry, lbAdd, 0, uintptr(unsafe.Pointer(txt)))
			runtime.KeepAlive(txt)
			if int32(n) < 0 {
				endModal.Call(hwnd, 3)
				return 1
			}
		}
		if len(d.choices) == 0 {
			itemMessage.Call(hwnd, idEntry, 0xc5, 16, 0)
		}
		if d.initialized != nil {
			d.initialized(hwnd)
		}
		return 1
	case wmCommand:
		switch uint16(wp) {
		case idEntry:
			if len(d.choices) == 0 || uint16(wp>>16) != lbnDoubleClick {
				return 0
			}
			fallthrough
		case idContinue:
			if len(d.choices) > 0 {
				n, _, _ := itemMessage.Call(hwnd, idEntry, lbCurrent, 0, 0)
				if int32(n) < 0 || n >= uintptr(len(d.choices)) {
					return 1
				}
				d.index = int(n)
			} else {
				var input [32]uint16
				n, _, _ := getAnswer.Call(hwnd, idEntry, uintptr(unsafe.Pointer(&input[0])), uintptr(len(input)))
				if n == 0 || n >= uintptr(len(input)) {
					return 1
				}
				d.answer = syscall.UTF16ToString(input[:n])
			}
			endModal.Call(hwnd, idContinue)
			return 1
		case idCancel:
			endModal.Call(hwnd, idCancel)
			return 1
		}
	case wmClose:
		endModal.Call(hwnd, idCancel)
		return 1
	}
	return 0
}

func (d *coldDialog) run() (bool, error) {
	d.index = -1
	data := d.layout()
	h, _, _ := getInstance.Call(0)
	fn := syscall.NewCallback(d.handle)
	ret, _, _ := showModal.Call(h, uintptr(unsafe.Pointer(&data[0])), 0, fn, 0)
	runtime.KeepAlive(data)
	if ret == idContinue {
		return true, nil
	}
	if ret == idCancel {
		return false, nil
	}
	return false, errNoRecoveryUI
}

func pickColdPoint(labels []string) (int, error) {
	d := coldDialog{choices: labels}
	ok, e := d.run()
	if !ok {
		return -1, e
	}
	return d.index, e
}

func readColdCode(question string) (string, bool, error) {
	d := coldDialog{question: question}
	ok, e := d.run()
	return d.answer, ok, e
}
