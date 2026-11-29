package main

import (
	"bufio"
	"fmt"
	"net"
	"os"
	"strings"
	"testing"
	"time"
)

// With CAPSULE_RELAY set (a relay running, e.g. `npx wrangler dev` in relay/): a listener and a dialer through the bridge.
func TestBridgeThroughRelay(t *testing.T) {
	if os.Getenv("CAPSULE_RELAY") == "" {
		t.Skip("CAPSULE_RELAY not set")
	}
	port := startBridge(newSocial(nil))
	at := fmt.Sprintf("127.0.0.1:%d", port)
	box := strings.Repeat("cd", 16)
	l, _ := net.Dial("tcp", at)
	fmt.Fprintf(l, "l %s\n", box)
	time.Sleep(500 * time.Millisecond)
	d, _ := net.Dial("tcp", at)
	fmt.Fprintf(d, "d %s\n", box)
	d.Write([]byte("hello from the dialer"))
	l.SetReadDeadline(time.Now().Add(5 * time.Second))
	line, err := bufio.NewReader(l).ReadString('\n')
	if err != nil || !strings.HasPrefix(line, "c ") {
		t.Fatalf("listener: %q %v", line, err)
	}
	a, _ := net.Dial("tcp", at)
	fmt.Fprintf(a, "a %s %s\n", box, strings.TrimSpace(line[2:]))
	a.SetReadDeadline(time.Now().Add(5 * time.Second))
	buf := make([]byte, 100)
	n, err := a.Read(buf)
	if err != nil || string(buf[:n]) != "hello from the dialer" {
		t.Fatalf("taker got %q %v", buf[:n], err)
	}
	a.Write([]byte("and back"))
	d.SetReadDeadline(time.Now().Add(5 * time.Second))
	n, err = d.Read(buf)
	if err != nil || string(buf[:n]) != "and back" {
		t.Fatalf("dialer got %q %v", buf[:n], err)
	}
}
