package main

import (
	"fmt"

	"github.com/spf13/cobra"

	"github.com/saphalpdyl/mos/go/mosclient"
	"github.com/saphalpdyl/mos/go/mospb"
)

const etherTypeIPv6 = 0x86dd

func adjCmd() *cobra.Command {
	cmd := &cobra.Command{Use: "adj", Short: "Adjacencies (next hops)"}

	cmd.AddCommand(
		adjListCmd(),
		adjGetCmd(),
		adjSetCmd("set <name>", "Create an adjacency; fails if the name exists", (*mosclient.Client).AdjSet),
		adjSetCmd("replace <name|index>", "Replace an adjacency, or create it if the name is new",
			(*mosclient.Client).AdjReplace),
		delCmd("an adjacency", "<name|index>", (*mosclient.Client).AdjDel),
	)
	return cmd
}

// adjSetCmd is "set" or "replace"; both take the same flags
func adjSetCmd(use, short string, send func(*mosclient.Client, *mospb.Adj) (uint32, error)) *cobra.Command {
	var iface, mac string

	set := &cobra.Command{
		Use:   use,
		Short: short,
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			adj := &mospb.Adj{
				Name:      k.Name,
				Index:     k.Index,
				IfaceName: iface,
				EtherType: etherTypeIPv6,
			}

			if mac != "" {
				hw, err := parseMAC(mac)
				if err != nil {
					return err
				}
				adj.IsStaticDa = true
				adj.FarDa = hw
			}

			return printIndex(send(mos(), adj))
		},
	}
	set.Flags().StringVar(&iface, "iface", "", "interface to send out of (required)")
	set.Flags().StringVar(&mac, "mac", "", "next hop's MAC, leave out if not known")
	set.MarkFlagRequired("iface")

	return set
}

func adjListCmd() *cobra.Command {
	return &cobra.Command{
		Use:   "list",
		Short: "List adjacencies",
		Args:  cobra.NoArgs,
		RunE: func(cmd *cobra.Command, args []string) error {
			all, err := mos().List(mospb.ObjectType_OBJECT_ADJ)
			if err != nil {
				return err
			}
			return printAdjs(all.Adjs, refBoth)
		},
	}
}

// mOS has no get op yet: lists every entry and keeps the match
func adjGetCmd() *cobra.Command {
	var showName bool

	get := &cobra.Command{
		Use:   "get <name|index>",
		Short: "Show one adjacency",
		Args:  cobra.ExactArgs(1),
		RunE: func(cmd *cobra.Command, args []string) error {
			k, err := mosclient.ParseKey(args[0])
			if err != nil {
				return err
			}

			all, err := mos().List(mospb.ObjectType_OBJECT_ADJ)
			if err != nil {
				return err
			}
			for _, a := range all.Adjs {
				if keyMatches(k, a.Name, a.Index) {
					return printAdjs([]*mospb.Adj{a}, refStyle(showName))
				}
			}
			return fmt.Errorf("no adj %s", args[0])
		},
	}
	get.Flags().BoolVarP(&showName, "showname", "s", false,
		"names instead of indexes for what it points at (the index when it has no name)")
	return get
}

func printAdjs(adjs []*mospb.Adj, ref func(name string, index uint32) string) error {
	out := newTable()
	fmt.Fprintln(out, "INDEX\tNAME\tIFACE\tMAC")
	for _, a := range adjs {
		fmt.Fprintf(out, "%d\t%s\t%s\t%s\n", a.Index, formatName(a.Name),
			ref(a.IfaceName, a.IfaceIndex), formatMAC(a.FarDa))
	}
	return out.Flush()
}
