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
	return reply.GetSet().GetIndex(), nil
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

func (c *Client) IfaceAddAddr(a *mospb.InterfaceAddAddr) error {
	return c.ok(&mospb.Request{Op: &mospb.Request_IfaceAddAddr{IfaceAddAddr: a}})
}

func (c *Client) IfaceDel(name string) error {
	return c.ok(&mospb.Request{Op: &mospb.Request_IfaceDel{IfaceDel: name}})
}

// IpsecSAAdd installs an inbound SA; mOS picks the index, and the SPI is IpsecSPIBase + index
func (c *Client) IpsecSAAdd(a *mospb.IpsecSaAdd) (uint32, error) {
	return c.set(&mospb.Request{Op: &mospb.Request_IpsecSaAdd{IpsecSaAdd: a}})
}

// IpsecTunProtect sets a tun's whole protection; no SAs unprotects it
func (c *Client) IpsecTunProtect(p *mospb.IpsecTunProtect) error {
	return c.ok(&mospb.Request{Op: &mospb.Request_IpsecTunProtect{IpsecTunProtect: p}})
}

// IpsecSPIBase is MNET_IPSEC_SA_SPI_BASE: SPIs 0-255 are reserved (RFC 4303 2.1)
const IpsecSPIBase = 256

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
	routes := reply.GetRoutes().GetRoutes()
	if len(routes) == 0 {
		return nil, fmt.Errorf("mOS sent no route")
	}
	return routes[0], nil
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
		added += int(reply.GetBatch().GetCount()) // 0 on a nil reply
		if err != nil {
			return added, err
		}
	}
	return added, nil
}

// Ping asks mOS to send one ICMPv6 Echo Request to da
func (c *Client) Ping(da []byte, previousSessionID int32) (*mospb.PingSessionRequestReply, error) {
	reply, err := c.do(&mospb.Request{
		Op: &mospb.Request_Ping{
			Ping: &mospb.PingSessionRequest{
				Da:              da,
				FibIdx:          0,
				PreviousSession: previousSessionID,
			},
		},
	})

	if err != nil {
		return nil, err
	}
	return reply.GetPingResult(), nil
}

func (c *Client) PingPoll(identifier uint32) (*mospb.PingPollReply, error) {
	reply, err := c.do(&mospb.Request{
		Op: &mospb.Request_PingPoll{
			PingPoll: &mospb.PingPollRequest{
				Identifier: identifier,
			},
		},
	})

	if err != nil {
		return nil, err
	}
	return reply.GetPingPollReply(), nil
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
	return reply.GetDcores().GetDcores(), nil
}

// ElGetState returns the ccore event loop's counts and its first events
func (c *Client) ElGetState() (*mospb.ElState, error) {
	reply, err := c.do(&mospb.Request{Op: &mospb.Request_ElGetState{}})
	if err != nil {
		return nil, err
	}
	return reply.GetEl(), nil
}

// Lists is every page of one List call; only the requested type's slice is filled
type Lists struct {
	Ifaces     []*mospb.Interface
	Adjs       []*mospb.Adj
	Lkos       []*mospb.Lko
	Routes     []*mospb.Route
	Seg6Locals []*mospb.Seg6Local
	Seg6Encaps []*mospb.Seg6Encap
	Neighs     []*mospb.Neigh
	IpsecSAs   []*mospb.IpsecSa
}

// List fetches every page of one object type
func (c *Client) List(t mospb.ObjectType) (*Lists, error) {
	all := &Lists{}

	// mOS replies one page at a time; next_cursor 0 means that was the last page
	var cursor uint32
	for {
		reply, err := c.do(&mospb.Request{Op: &mospb.Request_List{List: &mospb.List{Type: t, Cursor: cursor}}})
		if err != nil {
			return nil, err
		}

		var next uint32
		switch r := reply.Result.(type) {
		case *mospb.Reply_Ifaces:
			all.Ifaces = append(all.Ifaces, r.Ifaces.Ifaces...)
			next = r.Ifaces.NextCursor
		case *mospb.Reply_Adjs:
			all.Adjs = append(all.Adjs, r.Adjs.Adjs...)
			next = r.Adjs.NextCursor
		case *mospb.Reply_Lkos:
			all.Lkos = append(all.Lkos, r.Lkos.Lkos...)
			next = r.Lkos.NextCursor
		case *mospb.Reply_Routes:
			all.Routes = append(all.Routes, r.Routes.Routes...)
			next = r.Routes.NextCursor
		case *mospb.Reply_Seg6Locals:
			all.Seg6Locals = append(all.Seg6Locals, r.Seg6Locals.Seg6Locals...)
			next = r.Seg6Locals.NextCursor
		case *mospb.Reply_Seg6Encaps:
			all.Seg6Encaps = append(all.Seg6Encaps, r.Seg6Encaps.Seg6Encaps...)
			next = r.Seg6Encaps.NextCursor
		case *mospb.Reply_Neighs:
			all.Neighs = append(all.Neighs, r.Neighs.Neighs...)
			next = r.Neighs.NextCursor
		case *mospb.Reply_IpsecSas:
			all.IpsecSAs = append(all.IpsecSAs, r.IpsecSas.IpsecSas...)
			next = r.IpsecSas.NextCursor
		default:
			return nil, fmt.Errorf("mOS sent no list")
		}

		if next == 0 {
			return all, nil
		}
		cursor = next
	}
}
