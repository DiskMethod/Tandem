package campaign

import (
	"runtime"
	"syscall"
	"testing"
	"unsafe"
)

// WM_INITDIALOG is synchronous, before ShowWindow. Close the invisible
// fixture inside that message; no simulated user input or desktop access.
func TestColdNativeDialogs(t *testing.T) {
	d := coldDialog{choices: []string{"first point", "second point"}}
	d.initialized = func(h uintptr) {
		itemMessage.Call(h, idEntry, 0x186, 1, 0)
		d.handle(h, wmCommand, idContinue, 0)
		if d.index != 1 {
			endModal.Call(h, idCancel)
		}
	}
	if ok, e := d.run(); !ok || e != nil || d.index != 1 {
		t.Fatalf("native selection %v %v %d", ok, e, d.index)
	}
	d = coldDialog{choices: []string{"first point", "second point"}}
	d.initialized = func(h uintptr) {
		itemMessage.Call(h, idEntry, 0x186, 0, 0)
		d.handle(h, wmCommand, idEntry|lbnDoubleClick<<16, 0)
		if d.index != 0 {
			endModal.Call(h, idCancel)
		}
	}
	if ok, e := d.run(); !ok || e != nil || d.index != 0 {
		t.Fatalf("double click selection %v %v %d", ok, e, d.index)
	}
	d = coldDialog{question: "Synthetic check"}
	d.initialized = func(h uintptr) {
		code, _ := syscall.UTF16PtrFromString("1234 5678")
		winRecovery.NewProc("SetDlgItemTextW").Call(h, idEntry, uintptr(unsafe.Pointer(code)))
		runtime.KeepAlive(code)
		d.handle(h, wmCommand, idContinue, 0)
		if d.answer == "" {
			endModal.Call(h, idCancel)
		}
	}
	if ok, e := d.run(); !ok || e != nil || d.answer != "1234 5678" {
		t.Fatalf("native answer %v %v", ok, e)
	}
	d = coldDialog{question: "Synthetic cancellation"}
	d.initialized = func(h uintptr) { d.handle(h, wmCommand, idCancel, 0) }
	if ok, e := d.run(); ok || e != nil || d.answer != "" {
		t.Fatalf("native cancel %v %v", ok, e)
	}
}
