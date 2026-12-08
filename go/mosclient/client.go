package mosclient

import (
	"encoding/binary"
	"fmt"
	"io"
	"net"
	"syscall"
	"time"

	"google.golang.org/protobuf/proto"

	"github.com/saphalpdyl/mos/go/mospb"
)

// Largest reply mctrl can send (mos_reply_size in mos.pb.h, rounded up)
const maxReplySize = 16384

// Client talks to mctrl over one TCP connection, one request at a time.
// Every message on the wire is a 4-byte big-endian length followed by the protobuf bytes.
type Client struct {
	conn   net.Conn
	nextID uint32
}

func Dial(addr string) (*Client, error) {
	conn, err := net.DialTimeout("tcp", addr, 3*time.Second)
	if err != nil {
		return nil, err
	}

	return &Client{conn: conn}, nil
}

func (c *Client) Close() error {
	return c.conn.Close()
}

// Do sends req and waits for its reply. A negative errno from mOS comes back as an error.
func (c *Client) Do(req *mospb.Request) (*mospb.Reply, error) {
	c.nextID++
	req.Id = c.nextID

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

	if reply.Err != 0 {
		return reply, fmt.Errorf("mOS: %w", syscall.Errno(-reply.Err))
	}

	return reply, nil
}

func (c *Client) send(req *mospb.Request) error {
	body, err := proto.Marshal(req)
	if err != nil {
		return err
	}

	header := make([]byte, 4)
	binary.BigEndian.PutUint32(header, uint32(len(body)))

	if _, err := c.conn.Write(header); err != nil {
		return err
	}
	_, err = c.conn.Write(body)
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
