//go:build windows

// USF4AccessSpeech: Sprachserver fuer USF4Access.
// SAPI 5 (32 Bit) fuer Sprache, waveOut-Mixer fuer Toene. Befehle zeilenweise ueber stdin:
//
//	S <i|q> <de|en> <base64>   sprechen (i = unterbrechen, q = anhaengen)
//	X                          Sprache stoppen
//	C rate <-10..10>           Tempo
//	C volume <0..100>          Lautstaerke
//	C voice <de|en> <base64|-> Stimme je Sprache (- = Standard)
//	B f ms pan vol wave endf delay   Ton (wave 0 Sinus, 1 Dreieck, 2 Rechteck, 3 Rauschen)
//	Q                          beenden
//
// Antworten ueber stdout: "R <n>" bereit mit n Stimmen, "D1"/"D0" Sprache beginnt/endet, "E <text>" Fehler.
package main

import (
	"bufio"
	"encoding/base64"
	"fmt"
	"math"
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"
	"unsafe"
)

var (
	ole32              = syscall.NewLazyDLL("ole32.dll")
	procCoInitializeEx = ole32.NewProc("CoInitializeEx")
	procCoCreateInst   = ole32.NewProc("CoCreateInstance")
	procCoTaskMemFree  = ole32.NewProc("CoTaskMemFree")
	winmm              = syscall.NewLazyDLL("winmm.dll")
	procWaveOutOpen    = winmm.NewProc("waveOutOpen")
	procWaveOutPrep    = winmm.NewProc("waveOutPrepareHeader")
	procWaveOutWrite   = winmm.NewProc("waveOutWrite")
)

type GUID struct {
	D1 uint32
	D2 uint16
	D3 uint16
	D4 [8]byte
}

var (
	CLSID_SpVoice                = GUID{0x96749377, 0x3391, 0x11D2, [8]byte{0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}}
	IID_ISpVoice                 = GUID{0x6C44DF74, 0x72B9, 0x4992, [8]byte{0xA1, 0xEC, 0xEF, 0x99, 0x6E, 0x04, 0x22, 0xD4}}
	CLSID_SpObjectTokenCategory  = GUID{0xA910187F, 0x0C7A, 0x45AC, [8]byte{0x92, 0xCC, 0x59, 0xED, 0xAF, 0xB7, 0x7B, 0x53}}
	IID_ISpObjectTokenCategory   = GUID{0x2D3D3845, 0x39AF, 0x4850, [8]byte{0xBB, 0xF9, 0x40, 0xB4, 0x97, 0x80, 0x01, 0x1D}}
	dataDir                      string
	logFile                      *os.File
	outMu                        sync.Mutex
	logMu                        sync.Mutex
)

func logf(format string, a ...interface{}) {
	logMu.Lock()
	defer logMu.Unlock()
	if logFile != nil {
		fmt.Fprintf(logFile, "%s %s\r\n", time.Now().Format("15:04:05.000"), fmt.Sprintf(format, a...))
	}
}

func send(s string) {
	outMu.Lock()
	os.Stdout.Write([]byte(s + "\n"))
	outMu.Unlock()
}

// COM-Aufruf ueber die Vtable
func call(obj uintptr, idx int, args ...uintptr) uintptr {
	vtbl := *(*uintptr)(unsafe.Pointer(obj))
	fn := *(*uintptr)(unsafe.Pointer(vtbl + uintptr(idx)*unsafe.Sizeof(uintptr(0))))
	all := append([]uintptr{obj}, args...)
	r, _, _ := syscall.SyscallN(fn, all...)
	return r
}
func release(obj uintptr) {
	if obj != 0 {
		call(obj, 2)
	}
}
func failed(hr uintptr) bool { return int32(hr) < 0 }

func wstr(s string) *uint16 {
	s = strings.ReplaceAll(s, "\x00", " ")
	p, err := syscall.UTF16PtrFromString(s)
	if err != nil {
		p, _ = syscall.UTF16PtrFromString("")
	}
	return p
}
func fromW(p uintptr) string {
	if p == 0 {
		return ""
	}
	var buf []uint16
	for i := uintptr(0); i < 4096; i++ {
		c := *(*uint16)(unsafe.Pointer(p + i*2))
		if c == 0 {
			break
		}
		buf = append(buf, c)
	}
	return syscall.UTF16ToString(buf)
}

// ------------------------------------------------------------ SAPI
type voice struct {
	token uintptr
	name  string
	lang  string // de, en oder xx
	lcid  string
}

type speakReq struct {
	text      string
	lang      string
	interrupt bool
}

var (
	sapiCh = make(chan interface{}, 256)
)

type stopReq struct{}
type rateReq struct{ v int }
type volReq struct{ v int }
type voiceReq struct {
	lang string
	name string
}

func langOf(attr string) (string, string) {
	a := strings.TrimSpace(attr)
	if i := strings.IndexAny(a, ";,"); i >= 0 {
		a = a[:i]
	}
	v, err := strconv.ParseUint(a, 16, 32)
	if err != nil {
		return "xx", attr
	}
	switch v & 0x3ff {
	case 0x07:
		return "de", attr
	case 0x09:
		return "en", attr
	}
	return "xx", attr
}

func enumVoices(path string) []voice {
	var res []voice
	var cat uintptr
	hr, _, _ := procCoCreateInst.Call(uintptr(unsafe.Pointer(&CLSID_SpObjectTokenCategory)), 0, 1|4, uintptr(unsafe.Pointer(&IID_ISpObjectTokenCategory)), uintptr(unsafe.Pointer(&cat)))
	if failed(hr) || cat == 0 {
		logf("SpObjectTokenCategory fehlgeschlagen: %x", hr)
		return nil
	}
	defer release(cat)
	if hr := call(cat, 15, uintptr(unsafe.Pointer(wstr(path))), 0); failed(hr) { // SetId
		logf("SetId %s fehlgeschlagen: %x", path, hr)
		return nil
	}
	var enum uintptr
	if hr := call(cat, 18, 0, 0, uintptr(unsafe.Pointer(&enum))); failed(hr) || enum == 0 { // EnumTokens
		logf("EnumTokens fehlgeschlagen: %x", hr)
		return nil
	}
	defer release(enum)
	var n uint32
	call(enum, 8, uintptr(unsafe.Pointer(&n))) // GetCount
	for i := uint32(0); i < n; i++ {
		func() {
			defer func() {
				if r := recover(); r != nil {
					logf("Stimme %d: Fehler %v", i, r)
				}
			}()
			var tok uintptr
			if hr := call(enum, 7, uintptr(i), uintptr(unsafe.Pointer(&tok))); failed(hr) || tok == 0 { // Item
				return
			}
			var p uintptr
			name := ""
			if hr := call(tok, 6, 0, uintptr(unsafe.Pointer(&p))); !failed(hr) && p != 0 { // GetStringValue(NULL)
				name = fromW(p)
				procCoTaskMemFree.Call(p)
			}
			lang, lcid := "xx", ""
			var key uintptr
			if hr := call(tok, 9, uintptr(unsafe.Pointer(wstr("Attributes"))), uintptr(unsafe.Pointer(&key))); !failed(hr) && key != 0 { // OpenKey
				p = 0
				if hr := call(key, 6, uintptr(unsafe.Pointer(wstr("Language"))), uintptr(unsafe.Pointer(&p))); !failed(hr) && p != 0 {
					lang, lcid = langOf(fromW(p))
					procCoTaskMemFree.Call(p)
				}
				release(key)
			}
			if name == "" {
				release(tok)
				return
			}
			res = append(res, voice{token: tok, name: name, lang: lang, lcid: lcid})
		}()
	}
	return res
}

func sapiLoop() {
	runtime.LockOSThread()
	procCoInitializeEx.Call(0, 0) // COINIT_MULTITHREADED
	var v uintptr
	hr, _, _ := procCoCreateInst.Call(uintptr(unsafe.Pointer(&CLSID_SpVoice)), 0, 1|4, uintptr(unsafe.Pointer(&IID_ISpVoice)), uintptr(unsafe.Pointer(&v)))
	if failed(hr) || v == 0 {
		logf("SpVoice konnte nicht erstellt werden: %x", hr)
		send(fmt.Sprintf("E SpVoice fehlgeschlagen %x", hr))
		send("R 0")
		for range sapiCh {
		}
		return
	}
	voices := enumVoices(`HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Speech\Voices`)
	logf("%d Stimmen gefunden.", len(voices))
	var sb strings.Builder
	for i, vc := range voices {
		logf("Stimme %d: %s [%s, %s]", i, vc.name, vc.lang, vc.lcid)
		sb.WriteString(vc.lang + "\t" + vc.name + "\r\n")
	}
	os.WriteFile(filepath.Join(dataDir, "USF4AccessVoices.txt"), []byte(sb.String()), 0644)
	send("M sapi SAPI 5")
	send(fmt.Sprintf("R %d", len(voices)))

	pref := map[string]string{}
	var curTok uintptr
	pick := func(lang string) uintptr {
		if name, ok := pref[lang]; ok && name != "" {
			for _, vc := range voices {
				if vc.name == name {
					return vc.token
				}
			}
		}
		for _, vc := range voices {
			if vc.lang == lang {
				return vc.token
			}
		}
		return 0
	}
	speaking := false
	tick := time.NewTicker(25 * time.Millisecond)
	defer tick.Stop()
	status := make([]byte, 128)
	for {
		select {
		case m, ok := <-sapiCh:
			if !ok {
				return
			}
			switch r := m.(type) {
			case speakReq:
				t := pick(r.lang)
				if t != 0 && t != curTok {
					if hr := call(v, 18, t); failed(hr) { // SetVoice
						logf("SetVoice fehlgeschlagen: %x", hr)
					} else {
						curTok = t
					}
				}
				flags := uintptr(1 | 0x10) // SPF_ASYNC | SPF_IS_NOT_XML
				if r.interrupt {
					flags |= 2 // SPF_PURGEBEFORESPEAK
				}
				if hr := call(v, 20, uintptr(unsafe.Pointer(wstr(r.text))), flags, 0); failed(hr) {
					logf("Speak fehlgeschlagen: %x", hr)
				}
			case stopReq:
				call(v, 20, 0, 1|2, 0)
			case rateReq:
				call(v, 28, uintptr(int32(r.v)))
			case volReq:
				call(v, 30, uintptr(uint16(r.v)))
			case voiceReq:
				pref[r.lang] = r.name
				logf("Stimme fuer %s: %q", r.lang, r.name)
			}
		case <-tick.C:
			var bm uintptr
			if hr := call(v, 22, uintptr(unsafe.Pointer(&status[0])), uintptr(unsafe.Pointer(&bm))); !failed(hr) { // GetStatus
				if bm != 0 {
					procCoTaskMemFree.Call(bm)
				}
				state := *(*uint32)(unsafe.Pointer(&status[12]))
				now := state == 2 // SPRS_IS_SPEAKING
				if now != speaking {
					speaking = now
					if now {
						send("D1")
					} else {
						send("D0")
					}
				}
			}
		}
	}
}

// ------------------------------------------------------------ Ton-Mixer (waveOut, 44,1 kHz, Stereo)
const rate = 44100

type toneT struct {
	start, length   int64
	f0, f1          float64
	pan, vol        float64
	wave            int
	phase           float64
	noise           uint32
}

var (
	tonesMu sync.Mutex
	tones   []*toneT
	samplePos int64
)

func addTone(f0, f1 float64, ms int, pan, vol float64, wave int, delay int) {
	if ms <= 0 || vol <= 0 {
		return
	}
	if ms > 5000 {
		ms = 5000
	}
	tonesMu.Lock()
	t := &toneT{start: samplePos + int64(delay)*rate/1000 + 256, length: int64(ms) * rate / 1000, f0: f0, f1: f1, pan: pan, vol: vol, wave: wave, noise: 0x12345}
	if len(tones) < 64 {
		tones = append(tones, t)
	}
	tonesMu.Unlock()
}

func strongPan(p float64) (float64, float64) {
	if p > 1 {
		p = 1
	}
	if p < -1 {
		p = -1
	}
	s := math.Copysign(math.Pow(math.Abs(p), 0.6), p)
	a := (s + 1) * math.Pi / 4
	return math.Cos(a), math.Sin(a)
}

func mix(buf []int16) {
	frames := len(buf) / 2
	tonesMu.Lock()
	defer tonesMu.Unlock()
	acc := make([]float64, len(buf))
	alive := tones[:0]
	for _, t := range tones {
		l, r := strongPan(t.pan)
		for i := 0; i < frames; i++ {
			n := samplePos + int64(i) - t.start
			if n < 0 || n >= t.length {
				continue
			}
			x := float64(n) / float64(t.length)
			f := t.f0 + (t.f1-t.f0)*x
			t.phase += 2 * math.Pi * f / rate
			if t.phase > 2*math.Pi {
				t.phase -= 2 * math.Pi
			}
			var s float64
			switch t.wave {
			case 1:
				s = 2*math.Abs(2*(t.phase/(2*math.Pi))-1) - 1
			case 2:
				if t.phase < math.Pi {
					s = 0.6
				} else {
					s = -0.6
				}
			case 3:
				t.noise ^= t.noise << 13
				t.noise ^= t.noise >> 17
				t.noise ^= t.noise << 5
				s = (float64(t.noise%2000)/1000 - 1) * 0.7
			default:
				s = math.Sin(t.phase)
			}
			env := 1.0
			att := float64(rate) * 0.004
			relN := float64(rate) * 0.008
			if float64(n) < att {
				env = float64(n) / att
			}
			if rem := float64(t.length - n); rem < relN {
				env = math.Min(env, rem/relN)
			}
			v := s * env * t.vol
			acc[2*i] += v * l
			acc[2*i+1] += v * r
		}
		if samplePos+int64(frames) < t.start+t.length {
			alive = append(alive, t)
		}
	}
	tones = alive
	for i := range buf {
		v := acc[i]
		if v > 1 || v < -1 {
			v = math.Tanh(v)
		}
		buf[i] = int16(v * 30000)
	}
	samplePos += int64(frames)
}

type waveHdr struct {
	data          uintptr
	bufferLength  uint32
	bytesRecorded uint32
	user          uintptr
	flags         uint32
	loops         uint32
	next          uintptr
	reserved      uintptr
}

func mixerLoop() {
	runtime.LockOSThread()
	type wfx struct {
		tag            uint16
		channels       uint16
		samplesPerSec  uint32
		avgBytesPerSec uint32
		blockAlign     uint16
		bitsPerSample  uint16
		cbSize         uint16
	}
	f := wfx{1, 2, rate, rate * 4, 4, 16, 0}
	var h uintptr
	r, _, _ := procWaveOutOpen.Call(uintptr(unsafe.Pointer(&h)), 0xFFFFFFFF, uintptr(unsafe.Pointer(&f)), 0, 0, 0)
	if r != 0 {
		logf("waveOutOpen fehlgeschlagen: %d", r)
		send(fmt.Sprintf("E waveOutOpen %d", r))
		return
	}
	const nbuf = 4
	const frames = 882 // 20 ms
	var bufs [nbuf][]int16
	var hdrs [nbuf]*waveHdr
	for i := 0; i < nbuf; i++ {
		bufs[i] = make([]int16, frames*2)
		hdrs[i] = &waveHdr{data: uintptr(unsafe.Pointer(&bufs[i][0])), bufferLength: frames * 4}
		procWaveOutPrep.Call(h, uintptr(unsafe.Pointer(hdrs[i])), unsafe.Sizeof(*hdrs[i]))
		mix(bufs[i])
		procWaveOutWrite.Call(h, uintptr(unsafe.Pointer(hdrs[i])), unsafe.Sizeof(*hdrs[i]))
	}
	logf("Ton-Mixer bereit.")
	for {
		did := false
		for i := 0; i < nbuf; i++ {
			if hdrs[i].flags&1 != 0 { // WHDR_DONE
				hdrs[i].flags &^= 1
				mix(bufs[i])
				procWaveOutWrite.Call(h, uintptr(unsafe.Pointer(hdrs[i])), unsafe.Sizeof(*hdrs[i]))
				did = true
			}
		}
		if !did {
			time.Sleep(2 * time.Millisecond)
		}
	}
}

// ------------------------------------------------------------ Hauptprogramm
func main() {
	mode := "sapi"
	for i := 1; i < len(os.Args); i++ {
		if os.Args[i] == "--data" && i+1 < len(os.Args) {
			dataDir = os.Args[i+1]
			i++
		} else if os.Args[i] == "--mode" && i+1 < len(os.Args) {
			mode = os.Args[i+1]
			i++
		}
	}
	if dataDir == "" {
		exe, _ := os.Executable()
		dataDir = filepath.Dir(exe)
	}
	logFile, _ = os.Create(filepath.Join(dataDir, "USF4AccessSpeech.log"))
	logf("USF4AccessSpeech 0.2.1 gestartet (%s, Modus %s), Daten: %s", runtime.GOARCH, mode, dataDir)
	defer func() {
		if r := recover(); r != nil {
			logf("Absturz: %v", r)
		}
	}()
	if mode == "onecore" || mode == "reader" {
		go prismLoop(mode)
	} else {
		go sapiLoop()
	}
	go mixerLoop()
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<20)
	for sc.Scan() {
		line := strings.TrimRight(sc.Text(), "\r")
		if line == "" {
			continue
		}
		parts := strings.Fields(line)
		switch parts[0] {
		case "S":
			if len(parts) < 4 {
				continue
			}
			b, err := base64.StdEncoding.DecodeString(parts[3])
			if err != nil {
				logf("Base64-Fehler: %v", err)
				continue
			}
			sapiCh <- speakReq{text: string(b), lang: parts[2], interrupt: parts[1] == "i"}
		case "X":
			sapiCh <- stopReq{}
		case "C":
			if len(parts) < 3 {
				continue
			}
			switch parts[1] {
			case "rate":
				v, _ := strconv.Atoi(parts[2])
				sapiCh <- rateReq{v}
			case "volume":
				v, _ := strconv.Atoi(parts[2])
				sapiCh <- volReq{v}
			case "voice":
				if len(parts) < 4 {
					continue
				}
				name := ""
				if parts[3] != "-" {
					b, _ := base64.StdEncoding.DecodeString(parts[3])
					name = string(b)
				}
				sapiCh <- voiceReq{lang: parts[2], name: name}
			}
		case "B":
			if len(parts) < 8 {
				continue
			}
			fl := func(s string) float64 { v, _ := strconv.ParseFloat(s, 64); return v }
			ms, _ := strconv.Atoi(parts[2])
			wave, _ := strconv.Atoi(parts[5])
			delay, _ := strconv.Atoi(parts[7])
			addTone(fl(parts[1]), fl(parts[6]), ms, fl(parts[3]), fl(parts[4]), wave, delay)
		case "Q":
			logf("Beenden auf Anforderung.")
			return
		}
	}
	logf("Eingabe geschlossen, Ende.")
}
