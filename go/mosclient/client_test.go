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
		conn, err := listener.Accept()
		if err != nil {
			return
		}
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

			out, _ := proto.Marshal(answer(req))
			binary.BigEndian.PutUint32(header, uint32(len(out)))
			conn.Write(header)
			conn.Write(out)
		}
	}()

	return listener.Addr().String()
}

func TestSetReturnsIndex(t *testing.T) {
	addr := fakeMctrl(t, func(req *mospb.Request) *mospb.Reply {
		if req.GetAdjSet().GetName() != "uplink" {
			return &mospb.Reply{Id: req.Id, Err: -int32(syscall.EINVAL)}
		}
		return &mospb.Reply{Id: req.Id, Index: 7}
	})

	client, err := Dial(addr)
	if err != nil {
		t.Fatal(err)
	}
	defer client.Close()

	reply, err := client.Do(&mospb.Request{Op: &mospb.Request_AdjSet{AdjSet: &mospb.Adj{Name: "uplink"}}})
	if err != nil {
		t.Fatal(err)
	}
	if reply.Index != 7 {
		t.Fatalf("index = %d, want 7", reply.Index)
	}

	// A second request on the same connection gets the next id
	reply, err = client.Do(&mospb.Request{Op: &mospb.Request_AdjSet{AdjSet: &mospb.Adj{Name: "uplink"}}})
	if err != nil {
		t.Fatal(err)
	}
	if reply.Id != 2 {
		t.Fatalf("id = %d, want 2", reply.Id)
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

	_, err = client.Do(&mospb.Request{Op: &mospb.Request_AdjDel{AdjDel: "uplink"}})
	if !errors.Is(err, syscall.EBUSY) {
		t.Fatalf("err = %v, want EBUSY", err)
	}
}
