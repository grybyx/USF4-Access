//go:build windows

package main

// Sprachausgabe ueber Prism (https://github.com/ethindp/prism, MPL-2.0): OneCore-Stimmen und Screenreader.
// Nur im 64-Bit-Server nutzbar, weil prism.dll nur fuer x64 vorliegt.

import (
	"fmt"
	"math"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"syscall"
	"time"
	"unsafe"
)

const (
	backendOneCore       = 0x6797D32F0D994CB4
	featIsScreenReader   = uint64(1) << 56
	featSupportsSpeaking = uint64(1) << 6
)

type prismAPI struct {
	configInit, init, create, createBest, initialize, name, features         *syscall.LazyProc
	speak, stop, isSpeaking, setVolume, setRate, countVoices, voiceName       *syscall.LazyProc
	voiceLang, setVoice, errorString, registryCount, registryIDAt, regName    *syscall.LazyProc
}

func loadPrism() (*prismAPI, error) {
	exe, _ := os.Executable()
	d := syscall.NewLazyDLL(filepath.Join(filepath.Dir(exe), "prism.dll"))
	if err := d.Load(); err != nil {
		return nil, err
	}
	p := &prismAPI{
		configInit: d.NewProc("prism_config_init"), init: d.NewProc("prism_init"),
		create: d.NewProc("prism_registry_create"), createBest: d.NewProc("prism_registry_create_best"),
		initialize: d.NewProc("prism_backend_initialize"), name: d.NewProc("prism_backend_name"),
		features: d.NewProc("prism_backend_get_features"), speak: d.NewProc("prism_backend_speak"),
		stop: d.NewProc("prism_backend_stop"), isSpeaking: d.NewProc("prism_backend_is_speaking"),
		setVolume: d.NewProc("prism_backend_set_volume"), setRate: d.NewProc("prism_backend_set_rate"),
		countVoices: d.NewProc("prism_backend_count_voices"), voiceName: d.NewProc("prism_backend_get_voice_name"),
		voiceLang: d.NewProc("prism_backend_get_voice_language"), setVoice: d.NewProc("prism_backend_set_voice"),
		errorString: d.NewProc("prism_error_string"), registryCount: d.NewProc("prism_registry_count"),
		registryIDAt: d.NewProc("prism_registry_id_at"), regName: d.NewProc("prism_registry_name"),
	}
	return p, nil
}

func cstr(p uintptr) string {
	if p == 0 {
		return ""
	}
	var b []byte
	for i := uintptr(0); i < 4096; i++ {
		c := *(*byte)(unsafe.Pointer(p + i))
		if c == 0 {
			break
		}
		b = append(b, c)
	}
	return string(b)
}
func utf8z(s string) []byte {
	s = strings.ReplaceAll(s, "\x00", " ")
	return append([]byte(s), 0)
}

type pvoice struct {
	idx  int
	name string
	lang string
}

func prismLoop(mode string) {
	runtime.LockOSThread()
	fail := func(msg string) {
		logf("Prism: %s", msg)
		send("E " + msg)
		send("M none -")
		send("R 0")
		for range sapiCh {
		}
	}
	p, err := loadPrism()
	if err != nil {
		fail(fmt.Sprintf("prism.dll nicht ladbar: %v", err))
		return
	}
	var cfg [128]byte
	p.configInit.Call(uintptr(unsafe.Pointer(&cfg[0]))) // Rueckgabe als Struktur ueber versteckten Zeiger
	ctx, _, _ := p.init.Call(uintptr(unsafe.Pointer(&cfg[0])))
	if ctx == 0 {
		fail("prism_init fehlgeschlagen")
		return
	}
	n, _, _ := p.registryCount.Call(ctx)
	for i := uintptr(0); i < n; i++ {
		id, _, _ := p.registryIDAt.Call(ctx, i)
		nm, _, _ := p.regName.Call(ctx, id)
		logf("Prism-Backend %d: %s (%x)", i, cstr(nm), id)
	}
	var be uintptr
	if mode == "reader" {
		be, _, _ = p.createBest.Call(ctx)
	} else {
		oc := uint64(backendOneCore)
		be, _, _ = p.create.Call(ctx, uintptr(oc))
	}
	if be == 0 {
		fail("kein Prism-Backend verfuegbar")
		return
	}
	if r, _, _ := p.initialize.Call(be); int32(r) != 0 {
		es, _, _ := p.errorString.Call(r)
		logf("prism_backend_initialize: %s", cstr(es))
	}
	bname, _, _ := p.name.Call(be)
	feats, _, _ := p.features.Call(be)
	name := cstr(bname)
	isReader := uint64(feats)&featIsScreenReader != 0
	logf("Prism-Backend aktiv: %s, Merkmale %x, Screenreader %v", name, feats, isReader)
	if mode == "reader" && !isReader {
		send("E kein Screenreader gefunden, " + name + " wird benutzt")
	}
	send(fmt.Sprintf("M %s %s", mode, name))

	// Stimmen
	var voices []pvoice
	var cnt uintptr
	if r, _, _ := p.countVoices.Call(be, uintptr(unsafe.Pointer(&cnt))); int32(r) == 0 {
		for i := uintptr(0); i < cnt && i < 500; i++ {
			var np, lp uintptr
			p.voiceName.Call(be, i, uintptr(unsafe.Pointer(&np)))
			p.voiceLang.Call(be, i, uintptr(unsafe.Pointer(&lp)))
			lang := strings.ToLower(cstr(lp))
			l := "xx"
			if strings.HasPrefix(lang, "de") {
				l = "de"
			} else if strings.HasPrefix(lang, "en") {
				l = "en"
			}
			v := pvoice{idx: int(i), name: cstr(np), lang: l}
			logf("Stimme %d: %s [%s, %s]", i, v.name, l, lang)
			voices = append(voices, v)
		}
	}
	var sb strings.Builder
	for _, v := range voices {
		sb.WriteString(v.lang + "\t" + v.name + "\r\n")
	}
	os.WriteFile(filepath.Join(dataDir, "USF4AccessVoices.txt"), []byte(sb.String()), 0644)
	send(fmt.Sprintf("R %d", len(voices)))

	pref := map[string]string{}
	curVoice := -1
	pick := func(lang string) int {
		if nm := pref[lang]; nm != "" {
			for _, v := range voices {
				if v.name == nm {
					return v.idx
				}
			}
		}
		for _, v := range voices {
			if v.lang == lang {
				return v.idx
			}
		}
		return -1
	}
	canPoll := uint64(feats)&featSupportsSpeaking != 0 && !isReader
	speaking := false
	var estEnd time.Time
	tick := time.NewTicker(30 * time.Millisecond)
	defer tick.Stop()
	for {
		select {
		case m, ok := <-sapiCh:
			if !ok {
				return
			}
			switch r := m.(type) {
			case speakReq:
				if !isReader {
					if v := pick(r.lang); v >= 0 && v != curVoice {
						if e, _, _ := p.setVoice.Call(be, uintptr(v)); int32(e) == 0 {
							curVoice = v
						}
					}
				}
				b := utf8z(r.text)
				ir := uintptr(0)
				if r.interrupt {
					ir = 1
				}
				if e, _, _ := p.speak.Call(be, uintptr(unsafe.Pointer(&b[0])), ir); int32(e) != 0 {
					es, _, _ := p.errorString.Call(e)
					logf("Sprechen fehlgeschlagen: %s", cstr(es))
				}
				d := time.Duration(250+45*len([]rune(r.text))) * time.Millisecond
				if d > 10*time.Second {
					d = 10 * time.Second
				}
				if r.interrupt || time.Now().After(estEnd) {
					estEnd = time.Now().Add(d)
				} else {
					estEnd = estEnd.Add(d)
				}
			case stopReq:
				p.stop.Call(be)
				estEnd = time.Now()
			case rateReq:
				// Prism: 0,5 ist normal, die Skala ist exponentiell
				v := float32(0.5 + float64(r.v)/20.0)
				p.setRate.Call(be, uintptr(math.Float32bits(v)))
			case volReq:
				p.setVolume.Call(be, uintptr(math.Float32bits(float32(r.v)/100)))
			case voiceReq:
				pref[r.lang] = r.name
				logf("Stimme fuer %s: %q", r.lang, r.name)
			}
		case <-tick.C:
			now := false
			if canPoll {
				var b uint8
				if e, _, _ := p.isSpeaking.Call(be, uintptr(unsafe.Pointer(&b))); int32(e) == 0 {
					now = b != 0
				} else {
					now = time.Now().Before(estEnd)
				}
			} else {
				now = time.Now().Before(estEnd)
			}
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
