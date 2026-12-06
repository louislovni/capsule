package main

// The co-op relay for the game (relay/ in the repository, a Cloudflare Worker): pokedaisy.exe has no TLS, so it reaches
// the relay through this program. It connects to 127.0.0.1:CAPSULE_BRIDGE and says on the first line what it wants:
//
//	d <box>        a dial to that box: then the bytes both ways, as on a TCP connection
//	a <box> <id>   taking the dial <id> at its own box: the same
//	l <box>        listening at its own box: a line "c <id>" for each dial there
//	s              the friends' channel (social.go)
//
// A WebSocket client of its own below (the standard library has none): enough for the relay.

import (
	"bufio"
	"bytes"
	"crypto/rand"
	"crypto/tls"
	"encoding/base64"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"
)

// relayBase: CAPSULE_RELAY overrides it (tests).
var relayBase = func() string {
	if v := os.Getenv("CAPSULE_RELAY"); v != "" {
		return v
	}
	return "https://capsule-relay.louislovni-capsule.workers.dev"
}()

// relayLog: what the relay does for the game, in coop/relais.txt (this session's, for debugging a link that won't come up).
var relayLog = struct {
	sync.Mutex
	path string
	f    *os.File
}{}

func relayLogf(format string, args ...any) {
	relayLog.Lock()
	defer relayLog.Unlock()
	if relayLog.path == "" {
		return
	}
	if relayLog.f == nil {
		os.MkdirAll(filepath.Dir(relayLog.path), 0o755)
		f, err := os.Create(relayLog.path)
		if err != nil {
			relayLog.path = ""
			return
		}
		relayLog.f = f
	}
	fmt.Fprintf(relayLog.f, "%s %s\n", time.Now().Format("15:04:05.000"), fmt.Sprintf(format, args...))
}

// ---- WebSocket (RFC 6455), client side

type wsConn struct {
	c   net.Conn
	r   *bufio.Reader
	wmu sync.Mutex
}

var errWSStatus = errors.New("websocket refused")

func wsDial(link string) (*wsConn, error) {
	u, err := url.Parse(link)
	if err != nil {
		return nil, err
	}
	host := u.Hostname()
	port := u.Port()
	var conn net.Conn
	dialer := &net.Dialer{Timeout: 10 * time.Second}
	if u.Scheme == "http" || u.Scheme == "ws" {
		if port == "" {
			port = "80"
		}
		conn, err = dialer.Dial("tcp", net.JoinHostPort(host, port))
	} else {
		if port == "" {
			port = "443"
		}
		conn, err = tls.DialWithDialer(dialer, "tcp", net.JoinHostPort(host, port), &tls.Config{ServerName: host})
	}
	if err != nil {
		return nil, err
	}
	key := make([]byte, 16)
	rand.Read(key)
	conn.SetDeadline(time.Now().Add(10 * time.Second))
	fmt.Fprintf(conn, "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"+
		"Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nUser-Agent: capsule-pc\r\n\r\n",
		u.RequestURI(), u.Host, base64.StdEncoding.EncodeToString(key))
	r := bufio.NewReader(conn)
	resp, err := http.ReadResponse(r, nil)
	if err != nil {
		conn.Close()
		return nil, err
	}
	resp.Body.Close()
	if resp.StatusCode != 101 {
		conn.Close()
		return nil, fmt.Errorf("%w (%d)", errWSStatus, resp.StatusCode)
	}
	conn.SetDeadline(time.Time{})
	return &wsConn{c: conn, r: r}, nil
}

const (
	wsText   = 1
	wsBinary = 2
	wsClose  = 8
	wsPing   = 9
	wsPong   = 10
)

func (w *wsConn) write(op byte, data []byte) error {
	w.wmu.Lock()
	defer w.wmu.Unlock()
	head := []byte{0x80 | op}
	n := len(data)
	switch {
	case n < 126:
		head = append(head, 0x80|byte(n))
	case n < 65536:
		head = append(head, 0x80|126, byte(n>>8), byte(n))
	default:
		head = append(head, 0x80|127)
		head = binary.BigEndian.AppendUint64(head, uint64(n))
	}
	mask := make([]byte, 4)
	rand.Read(mask)
	head = append(head, mask...)
	out := make([]byte, len(head)+n)
	copy(out, head)
	for i := 0; i < n; i++ {
		out[len(head)+i] = data[i] ^ mask[i&3]
	}
	_, err := w.c.Write(out)
	return err
}

// read: the next whole message (text or binary); pings answered on the way.
func (w *wsConn) read() (byte, []byte, error) {
	var msg []byte
	var op byte
	for {
		var h [2]byte
		if _, err := io.ReadFull(w.r, h[:]); err != nil {
			return 0, nil, err
		}
		fin, code := h[0]&0x80 != 0, h[0]&0x0F
		n := uint64(h[1] & 0x7F)
		if n == 126 {
			var b [2]byte
			if _, err := io.ReadFull(w.r, b[:]); err != nil {
				return 0, nil, err
			}
			n = uint64(binary.BigEndian.Uint16(b[:]))
		} else if n == 127 {
			var b [8]byte
			if _, err := io.ReadFull(w.r, b[:]); err != nil {
				return 0, nil, err
			}
			n = binary.BigEndian.Uint64(b[:])
		}
		if n > 4<<20 {
			return 0, nil, errors.New("websocket message too big")
		}
		var mask []byte
		if h[1]&0x80 != 0 {
			mask = make([]byte, 4)
			if _, err := io.ReadFull(w.r, mask); err != nil {
				return 0, nil, err
			}
		}
		payload := make([]byte, n)
		if _, err := io.ReadFull(w.r, payload); err != nil {
			return 0, nil, err
		}
		if mask != nil {
			for i := range payload {
				payload[i] ^= mask[i&3]
			}
		}
		switch code {
		case wsPing:
			w.write(wsPong, payload)
			continue
		case wsPong:
			continue
		case wsClose:
			w.write(wsClose, nil)
			return 0, nil, io.EOF
		case 0: // continuation
			msg = append(msg, payload...)
		default:
			op, msg = code, payload
		}
		if fin {
			return op, msg, nil
		}
	}
}

func (w *wsConn) close() { w.c.Close() }

// ---- the bridge

// startBridge: the local address pokedaisy.exe reaches the relay (and the friends) through; 0 when it can't listen.
func startBridge(social *Social) int {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return 0
	}
	go func() {
		for {
			c, err := ln.Accept()
			if err != nil {
				return
			}
			go bridge(c, social)
		}
	}()
	return ln.Addr().(*net.TCPAddr).Port
}

func bridge(local net.Conn, social *Social) {
	r := bufio.NewReader(local)
	line, err := r.ReadString('\n')
	if err != nil {
		local.Close()
		return
	}
	f := strings.Fields(line)
	if len(f) > 0 && f[0] != "s" && f[0] != "i" {
		relayLogf("game asks: %s", strings.TrimSpace(line))
	}
	switch {
	case len(f) == 2 && f[0] == "d":
		pipe(local, r, relayBase+"/d/"+f[1])
	case len(f) == 3 && f[0] == "a":
		pipe(local, r, relayBase+"/a/"+f[1]+"/"+f[2])
	case len(f) == 2 && f[0] == "l":
		listen(local, r, f[1])
	case len(f) == 1 && f[0] == "s":
		social.serve(local, r)
	case len(f) == 1 && f[0] == "i": // the game's companion data, a JSON line twice a second (Capsule's "En jeu")
		readAssist(local, r, social)
	default:
		local.Close()
	}
}

// pipe: the game's connection and the relay's WebSocket, joined (the game's first bytes wait for the relay).
func pipe(local net.Conn, r *bufio.Reader, link string) {
	ws, err := wsDial(link)
	if err != nil {
		relayLogf("%s: %v", link, err)
		local.Close()
		return
	}
	relayLogf("%s: open", link)
	defer relayLogf("%s: closed", link)
	done := make(chan struct{})
	go func() {
		defer close(done)
		buf := make([]byte, 32*1024)
		for {
			n, err := r.Read(buf)
			if n > 0 && ws.write(wsBinary, buf[:n]) != nil {
				return
			}
			if err != nil {
				return
			}
		}
	}()
	go func() {
		t := time.NewTicker(25 * time.Second) // the relay drops an idle socket
		defer t.Stop()
		for {
			select {
			case <-done:
				return
			case <-t.C:
				ws.write(wsText, []byte("p"))
			}
		}
	}()
	for {
		op, data, err := ws.read()
		if err != nil {
			break
		}
		if op == wsBinary {
			if _, err := local.Write(data); err != nil {
				break
			}
		}
	}
	ws.close()
	local.Close()
	<-done
}

// listen: the game's box at the relay; each dial there, a line to the game.
func listen(local net.Conn, r *bufio.Reader, box string) {
	ws, err := wsDial(relayBase + "/l/" + box)
	if err != nil {
		relayLogf("listen %s: %v", box, err)
		local.Close()
		return
	}
	relayLogf("listening at %s", box)
	defer relayLogf("listen %s: closed", box)
	go func() {
		io.Copy(io.Discard, r) // the game closing its end
		ws.close()
	}()
	go func() {
		for {
			time.Sleep(25 * time.Second)
			if ws.write(wsText, []byte("p")) != nil {
				return
			}
		}
	}()
	for {
		op, data, err := ws.read()
		if err != nil {
			break
		}
		if op == wsText && strings.HasPrefix(string(data), "c ") {
			relayLogf("dial in at %s: %s", box, data)
			if _, err := fmt.Fprintf(local, "%s\n", data); err != nil {
				break
			}
		}
	}
	ws.close()
	local.Close()
}

// readAssist: the game's companion data, line after line, handed to the window until the game closes it.
func readAssist(local net.Conn, r *bufio.Reader, social *Social) {
	defer local.Close()
	for {
		line, err := r.ReadBytes('\n')
		if err != nil {
			return
		}
		social.mu.Lock()
		f := social.onAssist
		social.mu.Unlock()
		if f != nil && len(line) > 2 {
			f(bytes.TrimSpace(line))
		}
	}
}
