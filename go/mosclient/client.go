package mosclient

import (
	"encoding/binary"
	"fmt"
	"io"
	"net"
	"sync"
	"syscall"
	"time"

	"google.golang.org/protobuf/proto"

	"github.com/saphalpdyl/mos/go/mospb"
)

// Largest reply mctrl can send (mos_reply_size in mos.pb.h, rounded up)
const maxReplySize = 16384

// Client talks to mctrl over one TCP connection, one request at a time; safe to share
// between goroutines. Every message on the wire is a 4-byte big-endian length followed by
// the protobuf bytes.
//
// A broken connection is closed and dialed again on the next call, so a Client outlives an
// mOS restart. An error reply from mOS keeps the connection.
type Client struct {
	mu     sync.Mutex
	addr   string
	conn   net.Conn // nil until the first call, and after a broken connection
	nextID uint32
}

// New returns a Client that dials addr on its first call
func New(addr string) *Client {
	return &Client{addr: addr}
}

// Dial is New plus dialing now, to find out right away whether mctrl answers
func Dial(addr string) (*Client, error) {
	c := New(addr)
	if err := c.dial(); err != nil {
		return nil, err
	}
	return c, nil
}

func (c *Client) Addr() string {
	return c.addr
}

func (c *Client) Close() error {
	c.mu.Lock()
	defer c.mu.Unlock()

	if c.conn == nil {
		return nil
	}
	err := c.conn.Close()
	c.conn = nil
	return err
}

func (c *Client) dial() error {
	conn, err := net.DialTimeout("tcp", c.addr, 3*time.Second)
	if err != nil {
		return err
	}
	c.conn = conn
	return nil
}

// do sends req and waits for its reply. A negative errno from mOS comes back as an error.
// Only this package builds requests; callers use the typed methods in api.go.
func (c *Client) do(req *mospb.Request) (*mospb.Reply, error) {
	c.mu.Lock()
	defer c.mu.Unlock()

	if c.conn == nil {
		if err := c.dial(); err != nil {
			return nil, err
		}
	}

	c.nextID++
	req.Id = c.nextID

	reply, err := c.roundTrip(req)
	if err != nil {
		// The stream may be out of step now; start over on the next call
		c.conn.Close()
		c.conn = nil
		return nil, err
	}

	if reply.Err != 0 {
		return reply, fmt.Errorf("mOS: %w", syscall.Errno(-reply.Err))
	}

	return reply, nil
}

func (c *Client) roundTrip(req *mospb.Request) (*mospb.Reply, error) {
	if err := c.send(req); err != nil {
		return nil, err
	}

	reply, err := c.receive()
	if err != nil {
		return nil, err
	}

	if reply.Id != req.Id {
		return nil, fmt.Errorf("reply id %d does not match request id %d", reply.Id, req.Id)
	}

	return reply, nil
}

func (c *Client) send(req *mospb.Request) error {
	body, err := proto.Marshal(req)
	if err != nil {
		return err
	}

	msg := binary.BigEndian.AppendUint32(nil, uint32(len(body)))
	_, err = c.conn.Write(append(msg, body...))
	return err
}

func (c *Client) receive() (*mospb.Reply, error) {
	c.conn.SetReadDeadline(time.Now().Add(5 * time.Second))

	header := make([]byte, 4)
	if _, err := io.ReadFull(c.conn, header); err != nil {
		return nil, err
	}

	n := binary.BigEndian.Uint32(header)
	if n > maxReplySize {
		return nil, fmt.Errorf("reply of %d bytes is too big", n)
	}

	body := make([]byte, n)
	if _, err := io.ReadFull(c.conn, body); err != nil {
		return nil, err
	}

	reply := &mospb.Reply{}
	if err := proto.Unmarshal(body, reply); err != nil {
		return nil, fmt.Errorf("bad reply: %w", err)
	}

	return reply, nil
}
