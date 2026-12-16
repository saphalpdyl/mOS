package mosclient

// One method per request in proto/mos.proto. Arguments and results are the proto structs, so
// the proto stays the one definition of every field.

import (
	"fmt"
	"strconv"

	"github.com/saphalpdyl/mos/go/mospb"
)

// mos.route_batch.routes max_count in proto/mos.options
const RouteBatchMax = 256

// set is for _set and _replace requests: returns the index mOS gave the object
func (c *Client) set(req *mospb.Request) (uint32, error) {
	reply, err := c.do(req)
	if err != nil {
		return 0, err
	}
	return reply.Index, nil
}

// ParseKey reads an object's own key as a user typed it: all ASCII digits is its index (slot),
// anything else its name. mOS refuses all-digit names, so the two never clash
func ParseKey(s string) (*mospb.Key, error) {
	if s == "" {
		return nil, fmt.Errorf("empty name")
	}

	for _, r := range s {
		if r < '0' || r > '9' {
			return &mospb.Key{Name: s}, nil
		}
	}

	index, err := strconv.ParseUint(s, 10, 32)
	if err != nil {
		return nil, fmt.Errorf("index %s: %w", s, err)
	}
	return &mospb.Key{Index: uint32(index)}, nil
}

func (c *Client) ok(req *mospb.Request) error {
	_, err := c.do(req)
	return err
}

func (c *Client) IfaceSet(i *mospb.Interface) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_IfaceSet{IfaceSet: i}})
}

func (c *Client) IfaceDel(name string) error {
	return c.ok(&mospb.Request{Op: &mospb.Request_IfaceDel{IfaceDel: name}})
}

func (c *Client) AdjSet(a *mospb.Adj) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_AdjSet{AdjSet: a}})
}

// AdjReplace is AdjSet, but an existing name is replaced instead of EEXIST
func (c *Client) AdjReplace(a *mospb.Adj) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_AdjReplace{AdjReplace: a}})
}

// AdjDel takes a name or an index, see ParseKey
func (c *Client) AdjDel(key string) error {
	k, err := ParseKey(key)
	if err != nil {
		return err
	}
	return c.ok(&mospb.Request{Op: &mospb.Request_AdjDel{AdjDel: k}})
}

func (c *Client) LkoSet(l *mospb.Lko) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_LkoSet{LkoSet: l}})
}

// LkoReplace is LkoSet, but an existing name is replaced instead of EEXIST
func (c *Client) LkoReplace(l *mospb.Lko) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_LkoReplace{LkoReplace: l}})
}

// LkoDel takes a name or an index, see ParseKey
func (c *Client) LkoDel(key string) error {
	k, err := ParseKey(key)
	if err != nil {
		return err
	}
	return c.ok(&mospb.Request{Op: &mospb.Request_LkoDel{LkoDel: k}})
}

func (c *Client) Seg6LocalSet(s *mospb.Seg6Local) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_Seg6LocalSet{Seg6LocalSet: s}})
}

// Seg6LocalReplace is Seg6LocalSet, but an existing name is replaced instead of EEXIST
func (c *Client) Seg6LocalReplace(s *mospb.Seg6Local) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_Seg6LocalReplace{Seg6LocalReplace: s}})
}

// Seg6LocalDel takes a name or an index, see ParseKey
func (c *Client) Seg6LocalDel(key string) error {
	k, err := ParseKey(key)
	if err != nil {
		return err
	}
	return c.ok(&mospb.Request{Op: &mospb.Request_Seg6LocalDel{Seg6LocalDel: k}})
}

func (c *Client) Seg6EncapSet(e *mospb.Seg6Encap) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_Seg6EncapSet{Seg6EncapSet: e}})
}

// Seg6EncapReplace is Seg6EncapSet, but an existing name is replaced instead of EEXIST
func (c *Client) Seg6EncapReplace(e *mospb.Seg6Encap) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_Seg6EncapReplace{Seg6EncapReplace: e}})
}

// Seg6EncapDel takes a name or an index, see ParseKey
func (c *Client) Seg6EncapDel(key string) error {
	k, err := ParseKey(key)
	if err != nil {
		return err
	}
	return c.ok(&mospb.Request{Op: &mospb.Request_Seg6EncapDel{Seg6EncapDel: k}})
}

func (c *Client) RouteAdd(r *mospb.Route) error {
	return c.ok(&mospb.Request{Op: &mospb.Request_RouteAdd{RouteAdd: r}})
}

func (c *Client) RouteDel(r *mospb.Route) error {
	return c.ok(&mospb.Request{Op: &mospb.Request_RouteDel{RouteDel: r}})
}

// RouteShow is the longest prefix match for r.Prefix's address in r.FibIndex: the route a
// packet to that address takes. The prefix length in r is ignored
func (c *Client) RouteShow(r *mospb.Route) (*mospb.Route, error) {
	reply, err := c.do(&mospb.Request{Op: &mospb.Request_RouteShow{RouteShow: r}})
	if err != nil {
		return nil, err
	}
	if len(reply.Routes) == 0 {
		return nil, fmt.Errorf("mOS sent no route")
	}
	return reply.Routes[0], nil
}

// RouteAddBatch adds routes RouteBatchMax at a time and returns how many were added.
// On an error, routes[added] is the one that failed.
func (c *Client) RouteAddBatch(routes []*mospb.Route) (int, error) {
	added := 0
	for added < len(routes) {
		end := min(added+RouteBatchMax, len(routes))

		reply, err := c.do(&mospb.Request{Op: &mospb.Request_RouteBatch{
			RouteBatch: &mospb.RouteBatch{Routes: routes[added:end]},
		}})
		added += int(reply.GetCount()) // 0 on a nil reply
		if err != nil {
			return added, err
		}
	}
	return added, nil
}

func (c *Client) DcoresStart() error {
	return c.ok(&mospb.Request{Op: &mospb.Request_DcoresStart{DcoresStart: true}})
}

// DcoresGetRuntime returns one entry per dcore in use
func (c *Client) DcoresGetRuntime() ([]*mospb.DcoreRuntime, error) {
	reply, err := c.do(&mospb.Request{Op: &mospb.Request_DcoresGetRuntime{}})
	if err != nil {
		return nil, err
	}
	return reply.Dcores, nil
}

// List fetches every page of one object type into one reply; only that type's list is filled
func (c *Client) List(t mospb.ObjectType) (*mospb.Reply, error) {
	all := &mospb.Reply{}

	// mOS replies one page at a time; next_cursor 0 means that was the last page
	var cursor uint32
	for {
		reply, err := c.do(&mospb.Request{Op: &mospb.Request_List{List: &mospb.List{Type: t, Cursor: cursor}}})
		if err != nil {
			return nil, err
		}

		all.Ifaces = append(all.Ifaces, reply.Ifaces...)
		all.Adjs = append(all.Adjs, reply.Adjs...)
		all.Lkos = append(all.Lkos, reply.Lkos...)
		all.Routes = append(all.Routes, reply.Routes...)
		all.Seg6Locals = append(all.Seg6Locals, reply.Seg6Locals...)
		all.Seg6Encaps = append(all.Seg6Encaps, reply.Seg6Encaps...)

		if reply.NextCursor == 0 {
			return all, nil
		}
		cursor = reply.NextCursor
	}
}
