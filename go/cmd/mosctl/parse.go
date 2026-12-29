package main

import (
	"fmt"
	"net"
	"net/netip"

	"github.com/saphalpdyl/mos/go/mospb"
)

func parseMAC(s string) ([]byte, error) {
	mac, err := net.ParseMAC(s)
	if err != nil {
		return nil, err
	}
	if len(mac) != 6 {
		return nil, fmt.Errorf("%q is not a 6-byte MAC", s)
	}

	return mac, nil
}

func parseIP6(s string) ([]byte, error) {
	ip, err := netip.ParseAddr(s)
	if err != nil {
		return nil, err
	}
	if !ip.Is6() {
		return nil, fmt.Errorf("%q is not an IPv6 address", s)
	}

	bytes := ip.As16()
	return bytes[:], nil
}

// Interface address: host bits are the address itself, e.g. 2001:db8::1/64
func parseIfaceAddr(s string) (*mospb.Ip6Prefix, error) {
	prefix, err := netip.ParsePrefix(s)
	if err != nil {
		return nil, err
	}
	if !prefix.Addr().Is6() {
		return nil, fmt.Errorf("%q is not an IPv6 prefix", s)
	}

	bytes := prefix.Addr().As16()
	return &mospb.Ip6Prefix{Addr: bytes[:], Len: uint32(prefix.Bits())}, nil
}

// Route prefix: host bits must be zero
func parsePrefix(s string) (*mospb.Ip6Prefix, error) {
	p, err := parseIfaceAddr(s)
	if err != nil {
		return nil, err
	}

	prefix, _ := netip.ParsePrefix(s)
	if prefix.Masked() != prefix {
		return nil, fmt.Errorf("%q has invalid prefix for a given prefix length", s)
	}
	return p, nil
}

func formatMAC(b []byte) string {
	if len(b) == 0 {
		return "-"
	}
	return net.HardwareAddr(b).String()
}

func formatIP6(b []byte) string {
	if len(b) != 16 {
		return "-"
	}
	return netip.AddrFrom16([16]byte(b)).String()
}

func formatPrefix(p *mospb.Ip6Prefix) string {
	if p == nil {
		return "-"
	}
	return fmt.Sprintf("%s/%d", formatIP6(p.Addr), p.Len)
}

func formatName(name string) string {
	if name == "" {
		return "-"
	}
	return name
}
