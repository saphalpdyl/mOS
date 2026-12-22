package main

import (
	"fmt"
	"strings"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mospb"
)

func neighCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "neigh", Short: "Neighbours mOS learned through ND (read-only)"}
	cmd.AddCommand(neighListCmd())
	return cmd
}

func neighListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List the neighbour cache",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_NEIGH)
			if err != nil {
				return err
			}
			return printNeighs(all.Neighs)
		},
	}
}

func printNeighs(neighs []*mospb.Neigh) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tIFACE\tADDRESS\tMAC\tSTATE\tROUTER\tADJ")
	for _, n := range neighs {
		router := "no"
		if n.IsRouter {
			router = "yes"
		}
		fmt.Fprintf(out, "%d\t%s\t%s\t%s\t%s\t%s\t%s\n", n.Index,
			refBoth(n.IfaceName, n.IfaceIndex), formatIP6(n.Addr), formatMAC(n.Mac),
			formatNeighState(n.State), router, refBoth(n.AdjName, n.AdjIndex))
	}
	return out.Flush()
}

// NEIGH_STATE_STALE -> STALE
func formatNeighState(s mospb.NeighState) string {
	return strings.TrimPrefix(s.String(), "NEIGH_STATE_")
}
