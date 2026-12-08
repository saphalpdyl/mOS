package main

import (
	"fmt"
	"os"
	"text/tabwriter"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

// show lists the whole type and keeps the one entry that matches; mOS has no "get" yet
func showCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "show <iface|adj|lko|route|seg6-local|seg6-encap> <name, or prefix for routes>",
		Short: "Show one object",
		Args:  cobra.ExactArgs(2),
		RunE: func(cmd *cobra.Command, args []string) error {
			objType, ok := listTypes[args[0]]
			if !ok {
				return fmt.Errorf("unknown type %q (iface, adj, lko, route, seg6-local, seg6-encap)", args[0])
			}
			want := args[1]

			all, err := listAll(objType)
			if err != nil {
				return err
			}

			found := &mospb.Reply{}
			for _, i := range all.Ifaces {
				if i.Name == want {
					found.Ifaces = append(found.Ifaces, i)
				}
			}
			for _, a := range all.Adjs {
				if a.Name == want {
					found.Adjs = append(found.Adjs, a)
				}
			}
			for _, l := range all.Lkos {
				if l.Name == want {
					found.Lkos = append(found.Lkos, l)
				}
			}
			for _, r := range all.Routes {
				if formatPrefix(r.Prefix) == want {
					found.Routes = append(found.Routes, r)
				}
			}
			for _, s := range all.Seg6Locals {
				if s.Name == want {
					found.Seg6Locals = append(found.Seg6Locals, s)
				}
			}
			for _, e := range all.Seg6Encaps {
				if e.Name == want {
					found.Seg6Encaps = append(found.Seg6Encaps, e)
				}
			}

			if len(found.Ifaces)+len(found.Adjs)+len(found.Lkos)+len(found.Routes)+
				len(found.Seg6Locals)+len(found.Seg6Encaps) == 0 {
				return fmt.Errorf("no %s named %q", args[0], want)
			}

			out := tabwriter.NewWriter(os.Stdout, 0, 4, 2, ' ', 0)
			printHeader(out, objType)
			printRows(out, found)
			return out.Flush()
		},
	}
}
