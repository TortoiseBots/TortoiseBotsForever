package main

import (
	"net"
	"strconv"
	"testing"
)

func TestListenHTTPTakesNextFreePort(t *testing.T) {
	busy, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer busy.Close()
	taken := busy.Addr().(*net.TCPAddr).Port

	ln, port, err := listenHTTP("127.0.0.1", taken, false)
	if err != nil {
		t.Skipf("no free port above %d: %v", taken, err)
	}
	defer ln.Close()
	if port <= taken || port >= taken+httpPortSpan {
		t.Fatalf("port %d is busy: got %d, want one of the next %d", taken, port, httpPortSpan-1)
	}
}

func TestListenHTTPKeepsAFreePort(t *testing.T) {
	probe, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	free := probe.Addr().(*net.TCPAddr).Port
	probe.Close()

	ln, port, err := listenHTTP("127.0.0.1", free, false)
	if err != nil {
		t.Fatal(err)
	}
	defer ln.Close()
	if port != free {
		t.Fatalf("free port %d: got %d", free, port)
	}
}

// The worldserver's auto-start chose a port; another program takes it before the dashboard binds. With -http-port-exact
// the dashboard must fail rather than move up: the next port may be the worldserver's own (review of eddc58d47, e.g.
// chosen 8095 with WorldServerPort 8096, which the world opens only after the dashboard started).
func TestListenHTTPExactNeverTakesAHigherPort(t *testing.T) {
	chosen, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer chosen.Close() // taken between selection and bind
	port := chosen.Addr().(*net.TCPAddr).Port
	if port+1 > 65535 {
		t.Skip("no port above the chosen one")
	}
	next, err := net.Listen("tcp", net.JoinHostPort("127.0.0.1", strconv.Itoa(port+1)))
	if err != nil {
		t.Skipf("port %d is not free on this machine: %v", port+1, err)
	}
	next.Close() // free now, as the world port is before the world opens it

	ln, got, err := listenHTTP("127.0.0.1", port, true)
	if err == nil {
		ln.Close()
		t.Fatalf("chosen port %d was taken: listenHTTP exact bound %d, want an error", port, got)
	}
	// The next port is still free for the program that owns it.
	again, err := net.Listen("tcp", net.JoinHostPort("127.0.0.1", strconv.Itoa(port+1)))
	if err != nil {
		t.Fatalf("port %d was taken by the dashboard: %v", port+1, err)
	}
	again.Close()
}

func TestListenHTTPExactKeepsAFreePort(t *testing.T) {
	probe, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	free := probe.Addr().(*net.TCPAddr).Port
	probe.Close()

	ln, port, err := listenHTTP("127.0.0.1", free, true)
	if err != nil {
		t.Fatal(err)
	}
	defer ln.Close()
	if port != free {
		t.Fatalf("free port %d: got %d", free, port)
	}
}
