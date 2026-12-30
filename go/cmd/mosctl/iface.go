package main

import (
	"fmt"
	"strings"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
)

var ifaceTypes = map[string]mospb.InterfaceType{
	"port": mospb.InterfaceType_INTERFACE_TYPE_PORT,
	"sub":  mospb.InterfaceType_INTERFACE_TYPE_SUB,
	"tun":  mospb.InterfaceType_INTERFACE_TYPE_TUN,
	"lo":   mospb.InterfaceType_INTERFACE_TYPE_LO,
}

func ifaceCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "iface", Short: "Interfaces"}

	var mac, backendArgs, tunSrc, tunDst string
	var mtu uint32
	var addrs []string

	set := &cobra.Command{
		Use:   "set <name> [type port|sub|tun|lo] [backend <name>]",
		Short: "Create an interface",
		Args:  cobra.MinimumNArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			kw, err := keywords(args[1:], "type", "backend")
			if err != nil {
				return err
			}

			typ := kw["type"]
			if typ == "" {
				typ = "port"
			}
			ifaceType, err := pick("type", ifaceTypes, typ)
			if err != nil {
				return err
			}

			iface := &mospb.Interface{
				Name:        args[0],
				Type:        ifaceType,
				Mtu:         mtu,
				Backend:     kw["backend"],
				BackendArgs: backendArgs,
			}

			if mac != "" {
				hw, err := parseMAC(mac)
				if err != nil {
					return err
				}
				iface.Mac = hw
			}

			for _, a := range addrs {
				prefix, err := parseIfaceAddr(a)
				if err != nil {
					return err
				}
				iface.Addrs = append(iface.Addrs, prefix)
			}

			if tunSrc != "" {
				if iface.TunSrc, err = parseIP6(tunSrc); err != nil {
					return err
				}
			}
			if tunDst != "" {
				if iface.TunDst, err = parseIP6(tunDst); err != nil {
					return err
				}
			}

			return printIndex(mos().IfaceSet(iface))
		},
	}
	set.Flags().Uint32Var(&mtu, "mtu", 0, "MTU, 0 keeps the device's")
	set.Flags().StringVar(&mac, "mac", "", "MAC, empty keeps the device's")
	set.Flags().StringArrayVar(&addrs, "addr", nil, "IPv6 address/prefix, repeat for more")
	set.Flags().StringVar(&backendArgs, "backend-args", "", "backend arguments, e.g. dev=0")
	set.Flags().StringVar(&tunSrc, "src", "", "tun only: outer source, one of mOS's addresses")
	set.Flags().StringVar(&tunDst, "dst", "", "tun only: outer destination (the peer)")

	cmd.AddCommand(ifaceListCmd(), ifaceGetCmd(), set, ifaceAddAddrCmd(), ifaceProtectCmd(),
		delCmd("an interface", "<name>", (*mosclient.Client).IfaceDel))
	return cmd
}

// Value is is_link_local
var addrScopes = map[string]bool{
	"global": false,
	"ll":     true,
}

func ifaceAddAddrCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "add-addr <name> <global|ll> <addr/len>[,<addr/len>...]",
		Short: "Add IPv6 addresses to an interface",
		Args:  cobra.ExactArgs(3),
		RunE: func(cmd *cobra.Command, args []string) error {
			linkLocal, err := pick("scope", addrScopes, args[1])
			if err != nil {
				return err
			}

			req := &mospb.InterfaceAddAddr{Name: args[0], IsLinkLocal: linkLocal}
			for _, a := range strings.Split(args[2], ",") {
				prefix, err := parseIfaceAddr(a)
				if err != nil {
					return err
				}
				req.Addrs = append(req.Addrs, prefix)
			}
			return mos().IfaceAddAddr(req)
		},
	}
}

func ifaceListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List interfaces",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_INTERFACE)
			if err != nil {
				return err
			}
			return printIfaces(all.Ifaces)
		},
	}
}

// mOS has no get op yet: lists every entry and keeps the match
func ifaceGetCmd() *cobra.Command {
	get := &cobra.Command{
		Use:   "get <name|index>",
		Short: "Show one interface",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			all, err := mos().List(mospb.ObjectType_OBJECT_INTERFACE)
			if err != nil {
				return err
			}
			for _, i := range all.Ifaces {
				if keyMatches(k, i.Name, i.Index) {
					return printIfaceDetail(i)
				}
			}
			return fmt.Errorf("no iface %s", args[0])
		},
	}
	return get
}

// fe80::/10
func isLinkLocal(p *mospb.Ip6Prefix) bool {
	return len(p.Addr) == 16 && p.Addr[0] == 0xfe && p.Addr[1]&0xc0 == 0x80
}

func printIfaceDetail(i *mospb.Interface) error {
	var ll, global []string
	for _, a := range i.Addrs {
		if isLinkLocal(a) {
			ll = append(ll, formatPrefix(a))
		} else {
			global = append(global, formatPrefix(a))
		}
	}

	out := newTable()
	fmt.Fprintf(out, "Name:\t%s\n", formatName(i.Name))
	fmt.Fprintf(out, "Index:\t%d\n", i.Index)
	fmt.Fprintf(out, "Type:\t%s\n", i.Type)
	fmt.Fprintf(out, "MTU:\t%d\n", i.Mtu)
	fmt.Fprintf(out, "MAC:\t%s\n", formatMAC(i.Mac))
	fmt.Fprintf(out, "Backend:\t%s\n", formatName(i.Backend))
	fmt.Fprintf(out, "Backend args:\t%s\n", formatName(i.BackendArgs))
	if err := out.Flush(); err != nil {
		return err
	}

	fmt.Printf("Link-local addresses (%d):\n", len(ll))
	for _, a := range ll {
		fmt.Printf("  %s\n", a)
	}
	fmt.Printf("Global addresses (%d):\n", len(global))
	for _, a := range global {
		fmt.Printf("  %s\n", a)
	}
	return nil
}

func printIfaces(ifaces []*mospb.Interface) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tNAME\tTYPE\tMTU\tMAC\tADDRS\tBACKEND\tARGS")
	for _, i := range ifaces {
		var addrs []string
		for _, a := range i.Addrs {
			addrs = append(addrs, formatPrefix(a))
		}
		fmt.Fprintf(out, "%d\t%s\t%s\t%d\t%s\t%s\t%s\t%s\n", i.Index, formatName(i.Name), i.Type,
			i.Mtu, formatMAC(i.Mac), formatName(strings.Join(addrs, ",")), formatName(i.Backend),
			formatName(i.BackendArgs))
	}
	return out.Flush()
}

func ifaceProtectCmd() *cobra.Command {
	var saOut string
	var saIn []string

	protect := &cobra.Command{
		Use:   "protect <tun>",
		Short: "Set a tun's IPsec SAs (replaces the old set; none unprotects it)",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			return printOK(mos().IpsecTunProtect(&mospb.IpsecTunProtect{
				TunName: args[0],
				SaOut:   saOut,
				SaIn:    saIn,
			}))
		},
	}
	protect.Flags().StringVar(&saOut, "sa-out", "", "outbound SA name")
	protect.Flags().StringSliceVar(&saIn, "sa-in", nil, "inbound SA names, up to 4 (e.g. old,new while rekeying)")

	return protect
}
