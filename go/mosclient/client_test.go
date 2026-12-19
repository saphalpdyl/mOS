package mosclient

import (
	"encoding/binary"
	"errors"
	"io"
	"net"
	"syscall"
	"testing"

	"google.golang.org/protobuf/proto"

	"github.com/saphalpdyl/mos/go/mospb"
)

// fakeMctrl answers each request with the reply that answer() builds, framed like mctrl does
func fakeMctrl(t *testing.T, answer func(req *mospb.Request) *mospb.Reply) string {
	listener, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { listener.Close() })

	go func() {
		for {
			conn, err := listener.Accept()
			if err != nil {
				return
			}
			serve(conn, answer)
		}
	}()

	return listener.Addr().String()
}

// serve answers on one connection until it closes; a nil reply from answer drops the connection
func serve(conn net.Conn, answer func(req *mospb.Request) *mospb.Reply) {
	defer conn.Close()

	for {
		header := make([]byte, 4)
		if _, err := io.ReadFull(conn, header); err != nil {
			return
		}
		body := make([]byte, binary.BigEndian.Uint32(header))
		if _, err := io.ReadFull(conn, body); err != nil {
			return
		}

		req := &mospb.Request{}
		if err := proto.Unmarshal(body, req); err != nil {
			return
		}

		reply := answer(req)
		if reply == nil {
			return
		}
		out, _ := proto.Marshal(reply)
		binary.BigEndian.PutUint32(header, uint32(len(out)))
		conn.Write(header)
		conn.Write(out)
	}
}

func TestSetReturnsIndex(t *testing.T) {
	addr := fakeMctrl(t, func(req *mospb.Request) *mospb.Reply {
		if req.GetAdjSet().GetName() != "uplink" {
			return &mospb.Reply{Id: req.Id, Err: -int32(syscall.EINVAL)}
		}
		return &mospb.Reply{Id: req.Id, Result: &mospb.Reply_Set{Set: &mospb.SetResult{Index: 7}}}
	})

	client, err := Dial(addr)
	if err != nil {
		t.Fatal(err)
	}
	defer client.Close()

	index, err := client.AdjSet(&mospb.Adj{Name: "uplink"})
	if err != nil {
		t.Fatal(err)
	}
	if index != 7 {
		t.Fatalf("index = %d, want 7", index)
	}

	// A second request on the same connection gets the next id, or the reply check fails
	if _, err := client.AdjSet(&mospb.Adj{Name: "uplink"}); err != nil {
		t.Fatal(err)
	}
}

func TestErrnoBecomesError(t *testing.T) {
	addr := fakeMctrl(t, func(req *mospb.Request) *mospb.Reply {
		return &mospb.Reply{Id: req.Id, Err: -int32(syscall.EBUSY)}
	})

	client, err := Dial(addr)
	if err != nil {
		t.Fatal(err)
	}
	defer client.Close()

	err = client.AdjDel("uplink")
	if !errors.Is(err, syscall.EBUSY) {
		t.Fatalf("err = %v, want EBUSY", err)
	}
}

// mOS fails the 3rd route of the 2nd batch: RouteAddBatch must point at that route
func TestBatchReportsFailedRoute(t *testing.T) {
	addr := fakeMctrl(t, func(req *mospb.Request) *mospb.Reply {
		if req.Id == 2 {
			return &mospb.Reply{Id: req.Id, Err: -int32(syscall.ENOENT),
				Result: &mospb.Reply_Batch{Batch: &mospb.BatchResult{Count: 2}}}
		}
		n := uint32(len(req.GetRouteBatch().GetRoutes()))
		return &mospb.Reply{Id: req.Id, Result: &mospb.Reply_Batch{Batch: &mospb.BatchResult{Count: n}}}
	})

	routes := make([]*mospb.Route, RouteBatchMax+10)
	for i := range routes {
		routes[i] = &mospb.Route{LkoName: "lko1"}
	}

	added, err := New(addr).RouteAddBatch(routes)
	if !errors.Is(err, syscall.ENOENT) {
		t.Fatalf("err = %v, want ENOENT", err)
	}
	if added != RouteBatchMax+2 {
		t.Fatalf("added = %d, want %d", added, RouteBatchMax+2)
	}
}

func TestListFollowsCursor(t *testing.T) {
	addr := fakeMctrl(t, func(req *mospb.Request) *mospb.Reply {
		cursor := req.GetList().GetCursor()
		page := &mospb.AdjList{Adjs: []*mospb.Adj{{Index: cursor}}}
		if cursor < 2 {
			page.NextCursor = cursor + 1
		}
		return &mospb.Reply{Id: req.Id, Result: &mospb.Reply_Adjs{Adjs: page}}
	})

	all, err := New(addr).List(mospb.ObjectType_OBJECT_ADJ)
	if err != nil {
		t.Fatal(err)
	}
	if len(all.Adjs) != 3 {
		t.Fatalf("got %d adjs, want 3 (one per page)", len(all.Adjs))
	}
}

// mctrl drops the connection mid-request; the next call dials again
func TestRedialAfterDrop(t *testing.T) {
	drop := true
	addr := fakeMctrl(t, func(req *mospb.Request) *mospb.Reply {
		if drop {
			drop = false
			return nil
		}
		return &mospb.Reply{Id: req.Id}
	})

	client := New(addr)
	if err := client.AdjDel("uplink"); err == nil {
		t.Fatal("want an error from the dropped connection")
	}
	if err := client.AdjDel("uplink"); err != nil {
		t.Fatalf("after redial: %v", err)
	}
}
