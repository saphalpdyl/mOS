package main

import (
	"fmt"
	"os"
	"strings"
	"text/tabwriter"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

var listTypes = map[string]mospb.ObjectType{
	"iface":      mospb.ObjectType_OBJECT_INTERFACE,
	"adj":        mospb.ObjectType_OBJECT_ADJ,
	"lko":        mospb.ObjectType_OBJECT_LKO,
	"route":      mospb.ObjectType_OBJECT_ROUTE,
	"seg6-local": mospb.ObjectType_OBJECT_SEG6_LOCAL,
	"seg6-encap": mospb.ObjectType_OBJECT_SEG6_ENCAP,
}

func listCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list <iface|adj|lko|route|seg6-local|seg6-encap>",
		Short: "List objects of one type",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			objType, err := pick("type", listTypes, args[0])
			if err != nil {
				return err
			}

			all, err := mos().List(objType)
			if err != nil {
				return err
			}

			out := tabwriter.NewWriter(os.Stdout, 0, 4, 2, ' ', 0)
			printHeader(out, objType)
			printRows(out, all)
			return out.Flush()
		},
	}
}

func printHeader(out *tabwriter.Writer, objType mospb.ObjectType) {
	switch objType {
	case mospb.ObjectType_OBJECT_INTERFACE:
		fmt.Fprintln(out, "INDEX\tNAME\tTYPE\tMTU\tMAC\tADDRS\tBACKEND\tARGS")
	case mospb.ObjectType_OBJECT_ADJ:
		fmt.Fprintln(out, "INDEX\tNAME\tIFACE\tMAC")
	case mospb.ObjectType_OBJECT_LKO:
		fmt.Fprintln(out, "INDEX\tNAME\tTYPE\tTARGET")
	case mospb.ObjectType_OBJECT_ROUTE:
		fmt.Fprintln(out, "FIB\tPREFIX\tLKO")
	case mospb.ObjectType_OBJECT_SEG6_LOCAL:
		fmt.Fprintln(out, "INDEX\tNAME\tBEHAVIOR\tADJ\tVRF")
	case mospb.ObjectType_OBJECT_SEG6_ENCAP:
		fmt.Fprintln(out, "INDEX\tNAME\tBEHAVIOR\tSRC\tSIDS")
	}
}

// Only one of the lists in a reply is filled, so printing all of them prints just that one
func printRows(out *tabwriter.Writer, reply *mospb.Reply) {
	for _, i := range reply.Ifaces {
		var addrs []string
		for _, a := range i.Addrs {
			addrs = append(addrs, formatPrefix(a))
		}
		fmt.Fprintf(out, "%d\t%s\t%s\t%d\t%s\t%s\t%s\t%s\n", i.Index, formatName(i.Name), i.Type,
			i.Mtu, formatMAC(i.Mac), formatName(strings.Join(addrs, ",")), formatName(i.Backend), formatName(i.BackendArgs))
	}

	for _, a := range reply.Adjs {
		fmt.Fprintf(out, "%d\t%s\t%s (%d)\t%s\n", a.Index, formatName(a.Name),
			formatName(a.IfaceName), a.IfaceIndex, formatMAC(a.FarDa))
	}

	for _, l := range reply.Lkos {
		fmt.Fprintf(out, "%d\t%s\t%s\t%s (%d)\n", l.Index, formatName(l.Name), l.Type,
			formatName(l.TargetName), l.TargetIndex)
	}

	for _, r := range reply.Routes {
		fmt.Fprintf(out, "%d\t%s\t%s (%d)\n", r.FibIndex, formatPrefix(r.Prefix),
			formatName(r.LkoName), r.LkoIndex)
	}

	for _, s := range reply.Seg6Locals {
		fmt.Fprintf(out, "%d\t%s\t%s\t%s (%d)\t%d\n", s.Index, formatName(s.Name), s.Behavior,
			formatName(s.AdjName), s.AdjIndex, s.VrfIndex)
	}

	for _, e := range reply.Seg6Encaps {
		var sids []string
		for _, sid := range e.Sids {
			sids = append(sids, formatIP6(sid))
		}
		fmt.Fprintf(out, "%d\t%s\t%s\t%s\t%s\n", e.Index, formatName(e.Name), e.Behavior,
			formatIP6(e.EncapSa), formatName(strings.Join(sids, ",")))
	}
}
