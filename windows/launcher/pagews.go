package main

// The server side of a WebSocket (RFC 6455; relay.go has the client side), as little as the game's page needs: binary
// frames out (the pictures), the page's text frames in (the keys), ping / close. No library: the window's page is the
// only client, on this machine.

import (
	"bufio"
	"crypto/sha1"
	"encoding/base64"
	"encoding/binary"
	"errors"
	"io"
	"net"
	"net/http"
	"strings"
	"sync"
	"unicode/utf8"
)

type pageConn struct {
	c  net.Conn
	r  *bufio.Reader
	mu sync.Mutex // one message written at a time (the pictures', a pong)
}

func pageAccept(w http.ResponseWriter, r *http.Request) (*pageConn, error) {
	if !strings.EqualFold(r.Header.Get("Upgrade"), "websocket") || r.Header.Get("Sec-WebSocket-Key") == "" {
		http.Error(w, "websocket attendu", http.StatusBadRequest)
		return nil, errors.New("not a websocket")
	}
	h, ok := w.(http.Hijacker)
	if !ok {
		return nil, errors.New("no hijack")
	}
	c, rw, err := h.Hijack()
	if err != nil {
		return nil, err
	}
	sum := sha1.Sum([]byte(r.Header.Get("Sec-WebSocket-Key") + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"))
	accept := base64.StdEncoding.EncodeToString(sum[:])
	_, err = io.WriteString(c, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"+
		"Sec-WebSocket-Accept: "+accept+"\r\n\r\n")
	if err != nil {
		c.Close()
		return nil, err
	}
	return &pageConn{c: c, r: rw.Reader}, nil
}

func (ws *pageConn) write(opcode byte, payload []byte) error {
	if opcode == 0x1 && !utf8.Valid(payload) {
		// a text frame must be UTF-8: the page's browser drops the whole connection otherwise (1006, no pictures)
		payload = []byte(strings.ToValidUTF8(string(payload), "?"))
	}
	ws.mu.Lock()
	defer ws.mu.Unlock()
	var hdr [10]byte
	hdr[0] = 0x80 | opcode
	n := 2
	switch l := len(payload); {
	case l < 126:
		hdr[1] = byte(l)
	case l < 1<<16:
		hdr[1] = 126
		binary.BigEndian.PutUint16(hdr[2:], uint16(l))
		n = 4
	default:
		hdr[1] = 127
		binary.BigEndian.PutUint64(hdr[2:], uint64(l))
		n = 10
	}
	if _, err := ws.c.Write(hdr[:n]); err != nil {
		return err
	}
	_, err := ws.c.Write(payload)
	return err
}

// read: the next text or binary message (pings answered, a close ends it with io.EOF).
func (ws *pageConn) read() ([]byte, error) {
	for {
		var h [2]byte
		if _, err := io.ReadFull(ws.r, h[:]); err != nil {
			return nil, err
		}
		op, masked, l := h[0]&0x0F, h[1]&0x80 != 0, uint64(h[1]&0x7F)
		switch l {
		case 126:
			var b [2]byte
			if _, err := io.ReadFull(ws.r, b[:]); err != nil {
				return nil, err
			}
			l = uint64(binary.BigEndian.Uint16(b[:]))
		case 127:
			var b [8]byte
			if _, err := io.ReadFull(ws.r, b[:]); err != nil {
				return nil, err
			}
			l = binary.BigEndian.Uint64(b[:])
		}
		if l > 1<<20 {
			return nil, errors.New("message trop long")
		}
		var mask [4]byte
		if masked {
			if _, err := io.ReadFull(ws.r, mask[:]); err != nil {
				return nil, err
			}
		}
		p := make([]byte, l)
		if _, err := io.ReadFull(ws.r, p); err != nil {
			return nil, err
		}
		if masked {
			for i := range p {
				p[i] ^= mask[i%4]
			}
		}
		switch op {
		case 0x8:
			ws.write(0x8, nil)
			return nil, io.EOF
		case 0x9:
			ws.write(0xA, p)
		case 0x1, 0x2:
			return p, nil
		}
	}
}

func (ws *pageConn) close() { ws.c.Close() }
